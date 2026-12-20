#pragma once

#include <chrono>
#include "Logger.h"

// Enabled per world at startup. Keep payloads, chat and account data out of this trace.
namespace InventoryTrace {
    inline bool enabled = false;
    inline long long Milliseconds() {
        using namespace std::chrono;
        return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }
}

#define INVENTORY_TRACE(message, ...) do { if (InventoryTrace::enabled) { LOG("[inventory] ms=%lld " message, InventoryTrace::Milliseconds(), __VA_ARGS__); } } while (0)
