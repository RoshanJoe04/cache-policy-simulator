#include "fifo_cache.h"

bool FIFOCachePolicy::access(int key) {
    return present_.find(key) != present_.end();
}

void FIFOCachePolicy::insert(int key) {
    if (present_.find(key) != present_.end())
        return;  // already cached: FIFO order ignores uses (see CachePolicy)
    if (static_cast<int>(present_.size()) >= cap_)
        remove();
    queue_.push(key);
    present_.insert(key);
}

void FIFOCachePolicy::remove() {
    if (present_.empty())
        return;
    int victim = queue_.front();
    queue_.pop();
    present_.erase(victim);
    ++evictions_;
}