#ifndef FIFO_CACHE_H
#define FIFO_CACHE_H

#include <cstddef>
#include <queue>
#include <string>
#include <unordered_set>

#include "cache_policy.h"

// FIFO: a plain queue (insertion order) plus a set for O(1) membership.
// Evicts the oldest INSERTED entry regardless of how often it was used.
// Deliberately the simplest baseline so the Strategy comparison is meaningful:
// no recency or frequency bookkeeping at all. O(1) for every operation.
class FIFOCachePolicy : public CachePolicy {
public:
    // Clamp to >= 1: see LRUCache for why non-positive capacities are rejected.
    explicit FIFOCachePolicy(int capacity) : cap_(capacity < 1 ? 1 : capacity) {}

    bool access(int key) override;  // membership only -- FIFO ignores use order
    void insert(int key) override;
    void remove() override;
    std::string name() const override { return "FIFO"; }

    std::size_t evictions() const { return evictions_; }

private:
    int cap_;
    std::queue<int> queue_;
    std::unordered_set<int> present_;
    std::size_t evictions_ = 0;
};

#endif
