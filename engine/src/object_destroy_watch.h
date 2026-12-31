#ifndef FALLOUT_OBJECT_DESTROY_WATCH_H_
#define FALLOUT_OBJECT_DESTROY_WATCH_H_

namespace fallout {

// Tracks whether a specific object pointer is freed by objectDeallocate()
// within a stack scope (e.g., while executing a script that may destroy it).
// Nodes live on the caller's stack; registry never heap-allocates.
class ScopedObjectDestroyWatch {
public:
    explicit ScopedObjectDestroyWatch(const void* obj);
    ~ScopedObjectDestroyWatch();

    ScopedObjectDestroyWatch(const ScopedObjectDestroyWatch&) = delete;
    ScopedObjectDestroyWatch& operator=(const ScopedObjectDestroyWatch&) = delete;

    bool destroyed() const;

private:
    friend void notifyObjectWatchDestroyed(const void* dying);

    const void* obj_ = nullptr;
    bool destroyed_ = false;
    ScopedObjectDestroyWatch* prev_ = nullptr;
    ScopedObjectDestroyWatch* next_ = nullptr;
};

// Called by objectDeallocate() just before freeing the object to mark every
// active watch pointing at [dying] (without dereferencing [dying]).
void notifyObjectWatchDestroyed(const void* dying);

} // namespace fallout

#endif /* FALLOUT_OBJECT_DESTROY_WATCH_H_ */
