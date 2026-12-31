// Local opt-in dual-network profile. Independent, wrap-safe retry timer.
#pragma once
#include <stdint.h>
namespace DualDirect {
class Retry {
    uint32_t last = 0;
    bool attempted = false;
public:
    bool due(uint32_t now, uint32_t interval) {
        if (!attempted || static_cast<uint32_t>(now - last) >= interval) {
            attempted = true; last = now; return true;
        }
        return false;
    }
    void reset() { attempted = false; }
};
}
