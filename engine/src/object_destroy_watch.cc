#include "object_destroy_watch.h"

#include <stdint.h>

namespace fallout {

// Baseline behavior (fixed 32-slot table) kept here so pre-fix tests can fail
// on runtime assertions for depth overflow and non-LIFO destruction.

namespace {

    constexpr int kMaxWatches = 32;
    const void* gObjs[kMaxWatches] = {};
    bool gDestroyed[kMaxWatches] = {};
    int gCount = 0;

} // namespace

ScopedObjectDestroyWatch::ScopedObjectDestroyWatch(const void* obj)
    : obj_(obj)
{
    if (obj != nullptr && gCount < kMaxWatches) {
        int slot = gCount++;
        gObjs[slot] = obj;
        gDestroyed[slot] = false;
        prev_ = reinterpret_cast<ScopedObjectDestroyWatch*>(static_cast<intptr_t>(slot + 1));
    }
}

ScopedObjectDestroyWatch::~ScopedObjectDestroyWatch()
{
    if (prev_ != nullptr) {
        int slot = static_cast<int>(reinterpret_cast<intptr_t>(prev_)) - 1;
        prev_ = nullptr;
        if (slot == gCount - 1) {
            gObjs[slot] = nullptr;
            gDestroyed[slot] = false;
            gCount--;
        }
    }
}

bool ScopedObjectDestroyWatch::destroyed() const
{
    if (prev_ == nullptr) {
        return false;
    }
    int slot = static_cast<int>(reinterpret_cast<intptr_t>(prev_)) - 1;
    return slot >= 0 && slot < gCount && gDestroyed[slot];
}

void notifyObjectWatchDestroyed(const void* dying)
{
    if (dying == nullptr) {
        return;
    }
    for (int i = 0; i < gCount; i++) {
        if (gObjs[i] == dying) {
            gDestroyed[i] = true;
        }
    }
}

} // namespace fallout
