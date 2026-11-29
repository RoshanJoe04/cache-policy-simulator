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
    // Invariant: whenever the cache is non-empty, buckets_[minFreq_] exists and
    // is non-empty, so the victim is found in O(1) with no scanning.
    auto bucket = buckets_.find(minFreq_);
    int victim = bucket->second.back();  // LRU among the min-frequency keys
    bucket->second.pop_back();
    map_.erase(victim);
    ++evictions_;

    if (bucket->second.empty()) {
        buckets_.erase(bucket);
        // On the insert() path the new key resets minFreq_ to 1 right after
        // this, so nothing else is needed. An explicit remove() has no such
        // reset, and the next-lowest frequency can be arbitrarily far above the
        // old one (e.g. 1 -> 1,000,000). Stepping minFreq_ up one at a time
        // would cost O(max frequency); scanning the live keys instead is bounded
        // by the capacity.
        if (!map_.empty()) {
            int lowest = map_.begin()->second.freq;
            for (const auto& kv : map_)
                if (kv.second.freq < lowest)
                    lowest = kv.second.freq;
            minFreq_ = lowest;
        }
    }
}
