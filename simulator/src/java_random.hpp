// java.util.Random (legacy LCG) ported bit-for-bit.
// The referee builds its map with `new Random(gameManager.getSeed())`.
#pragma once
#include <cstdint>

class JavaRandom {
public:
    explicit JavaRandom(int64_t seed) { setSeed(seed); }

    void setSeed(int64_t seed) { state_ = ((uint64_t)seed ^ MULT) & MASK; }

    int next(int bits) {
        state_ = (state_ * MULT + ADD) & MASK;
        return (int32_t)(uint32_t)(state_ >> (48 - bits));
    }

    // Random.nextInt(int bound)
    int nextInt(int bound) {
        if ((bound & -bound) == bound) return (int)(((int64_t)bound * (int64_t)next(31)) >> 31);
        int bits, val;
        do {
            bits = next(31);
            val = bits % bound;
        } while ((int32_t)((uint32_t)bits - (uint32_t)val + (uint32_t)(bound - 1)) < 0);
        return val;
    }

    // Random.nextDouble()
    double nextDouble() {
        int64_t hi = (int64_t)next(26);
        int64_t lo = (int64_t)next(27);
        return (double)((hi << 27) + lo) * (1.0 / (double)(1LL << 53));
    }

private:
    static constexpr uint64_t MULT = 0x5DEECE66DULL;
    static constexpr uint64_t ADD = 0xBULL;
    static constexpr uint64_t MASK = (1ULL << 48) - 1;
    uint64_t state_;
};
