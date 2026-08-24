#ifndef LFU_CACHE_H
#define LFU_CACHE_H

#include <cstddef>
#include <list>
#include <string>
#include <unordered_map>

#include "cache_policy.h"

// ---------------------------------------------------------------------------
// LFU via frequency buckets.
//
//   buckets_[f]  = keys whose access count is exactly f, most-recent at FRONT.
//   map_[key]    = { frequency f, iterator into buckets_[f] }
//   minFreq_     = lowest non-empty bucket, i.e. the one we evict from.
//
// Why buckets (and not "min-heap of (freq, key)"):
//   A naive LFU stores (key -> freq, lastUse) and scans for the min on eviction
//   -- O(n). Frequency buckets make every operation O(1): because each key's
//   map entry stores an iterator into its exact list node, bumping a key from
//   bucket f to f+1 is just erase(iter) + push_front, both O(1).
//
// Eviction tie-break (LRU-within-frequency): entries inside a bucket are
// recency-ordered, so we evict the BACK of minFreq_ -- the least recently used
// among the least frequently used. The classic O(1) follow-up question.
// ---------------------------------------------------------------------------
class LFUCachePolicy : public CachePolicy {
public:
    // Clamp to >= 1: see LRUCache for why non-positive capacities are rejected.
    explicit LFUCachePolicy(int capacity) : cap_(capacity < 1 ? 1 : capacity) {}

    bool access(int key) override;
    void insert(int key) override;
    void remove() override;
    std::string name() const override { return "LFU"; }

    std::size_t evictions() const { return evictions_; }

private:
    struct Entry {
        int freq = 0;
        std::list<int>::iterator it;
    };

    int cap_;
    int minFreq_ = 0;
    std::unordered_map<int, Entry> map_;
    std::unordered_map<int, std::list<int>> buckets_;
    std::size_t evictions_ = 0;
};

#endif
