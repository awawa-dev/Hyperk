// Local opt-in dual-network profile. Independent, wrap-safe retry timer.
#pragma once
#include <stdint.h>
namespace DualDirect {
// IPv4 masks are contiguous; an unknown mask fails closed.
constexpr bool overlaps(uint32_t first, uint32_t firstMask, uint32_t second, uint32_t secondMask) {
    const uint32_t common = firstMask & secondMask;
    return common == 0 || (first & common) == (second & common);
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
