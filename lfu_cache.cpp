#include "lfu_cache.h"

bool LFUCachePolicy::access(int key) {
    auto found = map_.find(key);
    if (found == map_.end())
        return false;

    Entry& e = found->second;
    std::list<int>& oldBucket = buckets_[e.freq];
    oldBucket.erase(e.it);  // O(1): we stored the iterator

    // If we emptied the minimum bucket, the key just promoted to the next
    // frequency, so minFreq_ can only rise by one.
    if (oldBucket.empty() && e.freq == minFreq_)
        ++minFreq_;

    ++e.freq;
    buckets_[e.freq].push_front(key);  // most-recent goes to the front
    e.it = buckets_[e.freq].begin();
    return true;
}

void LFUCachePolicy::insert(int key) {
    if (map_.find(key) != map_.end())
        return;  // already cached; access() refreshes it
    if (static_cast<int>(map_.size()) >= cap_)
        remove();  // evict least frequently used (LRU tie-break) first

    buckets_[1].push_front(key);
    map_[key] = Entry{1, buckets_[1].begin()};
    minFreq_ = 1;  // the newest key is always the global minimum
}

void LFUCachePolicy::remove() {
    if (map_.empty())
        return;
    while (buckets_[minFreq_].empty())
        ++minFreq_;

    int victim = buckets_[minFreq_].back();  // LRU among the min-frequency keys
    buckets_[minFreq_].pop_back();
    map_.erase(victim);
    ++evictions_;
}