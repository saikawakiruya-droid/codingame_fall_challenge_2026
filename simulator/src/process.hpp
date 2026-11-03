// A bot running as a child process, talking over stdin/stdout (Windows and POSIX).
#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "engine.hpp"

namespace sim {

class BotProcess : public Agent {
public:
    // timeouts in ms; <= 0 means no limit
    BotProcess(std::string command, int firstTimeoutMs, int turnTimeoutMs)
        : cmd_(std::move(command)), firstTimeout_(firstTimeoutMs), turnTimeout_(turnTimeoutMs) {}
    ~BotProcess() override { stop(); }

    bool start();
    bool play(int frame, const std::string& input, bool firstTurn, std::string& out, std::string& err,
              double& ms) override;
    void stop() override;

private:
    bool write(const std::string& s);
    void readLoop(bool isErr);

    std::string cmd_;
    int firstTimeout_, turnTimeout_;
    bool started_ = false, dead_ = false;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<std::string> lines_;
    std::string partial_, errBuf_;
    bool eof_ = false;
    std::thread outThread_, errThread_;
#ifdef _WIN32
    void* proc_ = nullptr;
    void* inW_ = nullptr;
    void* outR_ = nullptr;
    void* errR_ = nullptr;
#else
    int pid_ = -1;
    int inW_ = -1, outR_ = -1, errR_ = -1;
#endif
};

}  // namespace sim
