#include "process.hpp"

#include <chrono>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace sim {

#ifdef _WIN32
static std::mutex g_spawnMutex;  // inheritable handles must not leak into another game's child

bool BotProcess::start() {
    std::lock_guard<std::mutex> lk(g_spawnMutex);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE inR, inW, outR, outW, errR, errW;
    if (!CreatePipe(&inR, &inW, &sa, 1 << 20)) return false;
    if (!CreatePipe(&outR, &outW, &sa, 1 << 20)) return false;
    if (!CreatePipe(&errR, &errW, &sa, 1 << 20)) return false;
    SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR;
    si.hStdOutput = outW;
    si.hStdError = errW;
    PROCESS_INFORMATION pi{};
    std::string cmdline = cmd_;
    BOOL okp = CreateProcessA(nullptr, cmdline.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                              &si, &pi);
    CloseHandle(inR);
    CloseHandle(outW);
    CloseHandle(errW);
    if (!okp) {
        CloseHandle(inW);
        CloseHandle(outR);
        CloseHandle(errR);
        return false;
    }
    CloseHandle(pi.hThread);
    proc_ = pi.hProcess;
    inW_ = inW;
    outR_ = outR;
    errR_ = errR;
    started_ = true;
    outThread_ = std::thread([this] { readLoop(false); });
    errThread_ = std::thread([this] { readLoop(true); });
    return true;
}

bool BotProcess::write(const std::string& s) {
    DWORD done = 0;
    size_t off = 0;
    while (off < s.size()) {
        if (!WriteFile((HANDLE)inW_, s.data() + off, (DWORD)(s.size() - off), &done, nullptr)) return false;
        off += done;
    }
    return true;
}

void BotProcess::readLoop(bool isErr) {
    char buf[4096];
    HANDLE h = (HANDLE)(isErr ? errR_ : outR_);
    while (true) {
        DWORD n = 0;
        if (!ReadFile(h, buf, sizeof(buf), &n, nullptr) || n == 0) break;
        std::lock_guard<std::mutex> lk(m_);
        if (isErr) {
            if (errBuf_.size() < (1 << 16)) errBuf_.append(buf, n);
            continue;
        }
        for (DWORD i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                if (!partial_.empty() && partial_.back() == '\r') partial_.pop_back();
                lines_.push_back(partial_);
                partial_.clear();
            } else
                partial_ += buf[i];
        }
        cv_.notify_all();
    }
    if (!isErr) {
        std::lock_guard<std::mutex> lk(m_);
        eof_ = true;
        cv_.notify_all();
    }
}

void BotProcess::stop() {
    if (!started_) return;
    started_ = false;
    TerminateProcess((HANDLE)proc_, 0);
    WaitForSingleObject((HANDLE)proc_, 2000);
    CloseHandle((HANDLE)inW_);
    if (outThread_.joinable()) outThread_.join();
    if (errThread_.joinable()) errThread_.join();
    CloseHandle((HANDLE)outR_);
    CloseHandle((HANDLE)errR_);
    CloseHandle((HANDLE)proc_);
}
#else
// Linux: bots are started from several game threads at once.
//  - All pipe ends are created with O_CLOEXEC (atomically, pipe2), so a bot started by another thread never
//    inherits another game's pipes. Before, the ends were plain pipe() + a later fcntl, and a fork in another
//    thread in between copied them into an unrelated bot: that bot kept the other game's stdin open (no EOF)
//    and its stdout open, so stop() waited forever for the reader thread.
//  - dup2 onto 0/1/2 clears O_CLOEXEC, so only the bot's own stdin/stdout/stderr survive exec.
//  - The child gets its own process group and stop() kills the whole group: /bin/sh (dash) may fork the bot
//    instead of exec-ing it, and killing only sh left the bot running with the pipes open.
bool BotProcess::start() {
    static std::once_flag sigOnce;
    std::call_once(sigOnce, [] { signal(SIGPIPE, SIG_IGN); });
    int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1};
    auto closeAll = [&] {
        for (int fd : {in[0], in[1], out[0], out[1], err[0], err[1]})
            if (fd >= 0) close(fd);
    };
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || pipe2(err, O_CLOEXEC)) {
        closeAll();
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        closeAll();
        return false;
    }
    if (pid == 0) {
        setpgid(0, 0);
        signal(SIGPIPE, SIG_DFL);
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        execl("/bin/sh", "sh", "-c", cmd_.c_str(), (char*)nullptr);
        _exit(127);
    }
    setpgid(pid, pid);  // also from the parent, so the group exists before stop() can run
    close(in[0]);
    close(out[1]);
    close(err[1]);
    pid_ = pid;
    inW_ = in[1];
    outR_ = out[0];
    errR_ = err[0];
    started_ = true;
    outThread_ = std::thread([this] { readLoop(false); });
    errThread_ = std::thread([this] { readLoop(true); });
    return true;
}

bool BotProcess::write(const std::string& s) {
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = ::write(inW_, s.data() + off, s.size() - off);
        if (n <= 0) return false;
        off += (size_t)n;
    }
    return true;
}

void BotProcess::readLoop(bool isErr) {
    char buf[4096];
    int fd = isErr ? errR_ : outR_;
    while (true) {
        ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n <= 0) break;
        std::lock_guard<std::mutex> lk(m_);
        if (isErr) {
            if (errBuf_.size() < (1 << 16)) errBuf_.append(buf, (size_t)n);
            continue;
        }
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                if (!partial_.empty() && partial_.back() == '\r') partial_.pop_back();
                lines_.push_back(partial_);
                partial_.clear();
            } else
                partial_ += buf[i];
        }
        cv_.notify_all();
    }
    if (!isErr) {
        std::lock_guard<std::mutex> lk(m_);
        eof_ = true;
        cv_.notify_all();
    }
}

void BotProcess::stop() {
    if (!started_) return;
    started_ = false;
    kill(-pid_, SIGKILL);  // the whole group: sh and the bot it may have forked
    kill(pid_, SIGKILL);
    waitpid(pid_, nullptr, 0);
    close(inW_);
    if (outThread_.joinable()) outThread_.join();
    if (errThread_.joinable()) errThread_.join();
    close(outR_);
    close(errR_);
}
#endif

bool BotProcess::play(int, const std::string& input, bool firstTurn, std::string& out, std::string& err,
                      double& ms) {
    if (dead_) return false;
    auto t0 = std::chrono::steady_clock::now();
    if (!write(input)) {
        dead_ = true;
        return false;
    }
    int limit = firstTurn ? firstTimeout_ : turnTimeout_;
    std::unique_lock<std::mutex> lk(m_);
    auto ready = [&] { return !lines_.empty() || eof_; };
    if (limit > 0) {
        if (!cv_.wait_for(lk, std::chrono::milliseconds(limit), ready)) {
            dead_ = true;
            err = errBuf_;
            errBuf_.clear();
            return false;
        }
    } else
        cv_.wait(lk, ready);
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    err = errBuf_;
    errBuf_.clear();
    if (lines_.empty()) {
        dead_ = true;
        return false;
    }
    out = lines_.front();
    lines_.pop_front();
    return true;
}

}  // namespace sim
