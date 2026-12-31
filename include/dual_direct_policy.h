// Local opt-in dual-network profile. Independent, wrap-safe retry timer.
#pragma once
#include <stdint.h>
namespace DualDirect {
// Unknown or malformed IPv4 masks fail closed.
constexpr bool validMask(uint32_t mask) {
    const uint32_t hostBits = ~mask;
    return mask != 0 && (hostBits & (hostBits + 1)) == 0;
}
constexpr bool overlaps(uint32_t first, uint32_t firstMask, uint32_t second, uint32_t secondMask) {
    if (!validMask(firstMask) || !validMask(secondMask)) return true;
    const uint32_t common = firstMask & secondMask;
    return (first & common) == (second & common);
}

class Retry {
    uint32_t last = 0;
    bool attempted = false;
public:
    bool due(uint32_t now, uint32_t interval) {
        if (!attempted || static_cast<uint32_t>(now - last) >= interval) {
            attempted = true;
            last = now;
            return true;
        }
        return false;
    }
    void reset() {
        attempted = false;
    }
};
}
