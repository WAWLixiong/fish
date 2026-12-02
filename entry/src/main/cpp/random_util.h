#pragma once

#include <cstdint>
#include <cmath>

#include "math_types.h"

namespace aq {

// Tiny deterministic RNG so the aquarium layout is identical on every launch.
class Rng {
public:
    explicit Rng(uint32_t seed = 0x9e3779b9u) {
        state_ = seed ? seed : 0x9e3779b9u;
    }

    uint32_t nextUInt() {
        uint32_t x = state_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state_ = x;
        return x;
    }

    float next() { return static_cast<float>(nextUInt() & 0x00ffffffu) / 16777216.0f; }

    float range(float lo, float hi) { return lo + (hi - lo) * next(); }

    int rangeInt(int lo, int hi) {
        if (hi <= lo) {
            return lo;
        }
        return lo + static_cast<int>(nextUInt() % static_cast<uint32_t>(hi - lo));
    }

    Vec3 inBox(const Vec3& center, const Vec3& extents) {
        return {center.x + range(-extents.x, extents.x),
                center.y + range(-extents.y, extents.y),
                center.z + range(-extents.z, extents.z)};
    }

private:
    uint32_t state_;
};

inline float hash01(int x) {
    uint32_t h = static_cast<uint32_t>(x) * 747796405u + 2891336453u;
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    return static_cast<float>(h & 0x00ffffffu) / 16777216.0f;
}

inline float hash01(float x) {
    return hash01(static_cast<int>(x * 1000.0f));
}

} // namespace aq
