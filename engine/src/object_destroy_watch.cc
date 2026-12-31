#include "object_destroy_watch.h"

namespace fallout {

namespace {

    // Intrusive doubly-linked list of stack-allocated watch nodes.
    // Supports unlimited nesting depth, non-LIFO destruction and zero heap allocation.
    ScopedObjectDestroyWatch* gWatchHead = nullptr;

} // namespace

ScopedObjectDestroyWatch::ScopedObjectDestroyWatch(const void* obj)
    : obj_(obj)
{
    if (obj_ != nullptr) {
        prev_ = nullptr;
        next_ = gWatchHead;
        if (gWatchHead != nullptr) {
            gWatchHead->prev_ = this;
        }
        gWatchHead = this;
    }
}

ScopedObjectDestroyWatch::~ScopedObjectDestroyWatch()
{
    if (obj_ == nullptr) {
        return;
    }
    if (prev_ != nullptr) {
        prev_->next_ = next_;
    } else {
        gWatchHead = next_;
    }
    if (next_ != nullptr) {
        next_->prev_ = prev_;
    }
    prev_ = nullptr;
    next_ = nullptr;
}

bool ScopedObjectDestroyWatch::destroyed() const
{
    return obj_ != nullptr && destroyed_;
}

void notifyObjectWatchDestroyed(const void* dying)
{
    if (dying == nullptr) {
        return;
    }
    for (ScopedObjectDestroyWatch* node = gWatchHead; node != nullptr; node = node->next_) {
        if (node->obj_ == dying) {
            node->destroyed_ = true;
        }
    }
}

} // namespace fallout
