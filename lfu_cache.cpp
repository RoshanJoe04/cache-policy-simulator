#include "lfu_cache.h"

bool LFUCachePolicy::access(int key) {
    auto found = map_.find(key);
    if (found == map_.end())
        return false;

    Entry& e = found->second;
    const int old_freq = e.freq;
    std::list<int>& old_bucket = buckets_[old_freq];
    old_bucket.erase(e.it);  // O(1): we stored the iterator

    // Drop the bucket entry itself once empty -- otherwise buckets_ accumulates
    // one dead list per frequency ever seen. If we emptied the minimum bucket,
    // the key just promoted to the next frequency, so minFreq_ rises by one.
    if (old_bucket.empty()) {
        buckets_.erase(old_freq);
        if (old_freq == minFreq_)
            ++minFreq_;
    }

    ++e.freq;
    std::list<int>& new_bucket = buckets_[e.freq];
    new_bucket.push_front(key);  // most-recent goes to the front
    e.it = new_bucket.begin();
    return true;
}

void LFUCachePolicy::insert(int key) {
    if (map_.find(key) != map_.end()) {
        access(key);  // already cached: counts as a use (see CachePolicy)
        return;
    }
    if (static_cast<int>(map_.size()) >= cap_)
        remove();  // evict least frequently used (LRU tie-break) first

    buckets_[1].push_front(key);
    map_[key] = Entry{1, buckets_[1].begin()};
    minFreq_ = 1;  // the newest key is always the global minimum
}

void LFUCachePolicy::remove() {
    if (map_.empty())
        return;
    // find(), not operator[]: scanning with [] would *insert* an empty list at
    // every frequency we skip past, growing buckets_ while searching.
    auto bucket = buckets_.find(minFreq_);
    while (bucket == buckets_.end() || bucket->second.empty()) {
        ++minFreq_;
        bucket = buckets_.find(minFreq_);
    }

    int victim = bucket->second.back();  // LRU among the min-frequency keys
    bucket->second.pop_back();
    if (bucket->second.empty())
        buckets_.erase(bucket);
    map_.erase(victim);
    ++evictions_;
}