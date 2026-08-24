#include "lru_cache.h"

bool LRUCache::get(int key) {
    auto it = map_.find(key);
    if (it == map_.end())
        return false;
    // splice is O(1): we hold the node, so no search needed.
    list_.splice(list_.begin(), list_, it->second);
    return true;
}

void LRUCache::put(int key) {
    auto it = map_.find(key);
    if (it != map_.end()) {
        list_.splice(list_.begin(), list_, it->second);  // just refresh recency
        return;
    }
    if (size() >= cap_)
        evict();  // only one eviction possible: adding one key to a full cache
    list_.push_front(key);
    map_[key] = list_.begin();
}

void LRUCache::evict() {
    if (map_.empty())
        return;
    const int victim = list_.back();  // least recently used sits at the tail
    map_.erase(victim);
    list_.pop_back();
    ++evictions_;
}