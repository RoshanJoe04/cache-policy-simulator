#ifndef LRU_CACHE_H
#define LRU_CACHE_H

#include <cstddef>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>

#include "cache_policy.h"

// ---------------------------------------------------------------------------
// Standalone LRU cache (the whiteboard version): HashMap + doubly-linked list.
//
// Why this pair:
//   - unordered_map alone gives O(1) lookup but NO ordering, so you could never
//     answer "which key is least recently used?" without an O(n) scan.
//   - The list provides order. We splice (move) a node to the front in O(1)
//     because we already hold a pointer to it -- this is why we use a list and
//     not a vector: erase/insert on a vector shifts elements (O(n)) and
//     invalidates iterators.
//   - map_ stores a std::list iterator per key -- the safe-C++ equivalent of
//     "unordered_map<int, Node*>" in the raw hand-rolled version.
//
// Every operation is average-case O(1): a map lookup plus a splice/push/pop.
// ---------------------------------------------------------------------------
class LRUCache {
public:
    // Clamp to >= 1. A capacity of 0 would break the eviction-first invariant:
    // put() sees size >= cap, evicts (a no-op on an empty cache), then inserts
    // anyway -- so the cache would grow unbounded. Rejecting the value up front
    // keeps every later operation honest.
    explicit LRUCache(int capacity) : cap_(capacity < 1 ? 1 : capacity) {}

    bool get(int key);  // true on hit; promotes key to most-recent
    void put(int key);  // insert, or refresh recency if already present
    void evict();       // drop the least-recently-used entry

    int size() const { return static_cast<int>(map_.size()); }
    int capacity() const { return cap_; }
    std::size_t evictions() const { return evictions_; }

private:
    using List = std::list<int>;
    using Iter = List::iterator;

    int cap_;
    List list_;                          // front = most recently used
    std::unordered_map<int, Iter> map_;  // key -> its node in the list
    std::size_t evictions_ = 0;
};

// Thin adapter that wires the standalone LRUCache into the CachePolicy
// interface (composition, not reimplementation -- the O(1) core lives once).
//
// Thread safety lives HERE, at the boundary, not inside LRUCache:
//   - LRUCache stays the pure, whiteboard-able algorithm class.
//   - A single coarse mutex guards each whole public operation, so no caller can
//     observe a half-updated state. The race it prevents: check-then-act on the
//     capacity (two threads both see "not full" and skip eviction) plus
//     concurrent mutation of the shared list/map (corrupted links, split
//     iterators, lost entries).
// Cost: every call is serialized (one lock at a time) -- correct and simple,
// low throughput under contention. Fine-grained or lock-free variants are
// considerably harder to get right.
class LRUCachePolicy : public CachePolicy {
public:
    explicit LRUCachePolicy(int capacity) : cache_(capacity) {}

    bool access(int key) override {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_.get(key);
    }
    void insert(int key) override {
        std::lock_guard<std::mutex> lock(mutex_);
        cache_.put(key);
    }
    void remove() override {
        std::lock_guard<std::mutex> lock(mutex_);
        cache_.evict();
    }
    std::string name() const override { return "LRU"; }  // immutable, no lock

    std::size_t evictions() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_.evictions();
    }
    int size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cache_.size();
    }
    int capacity() const { return cache_.capacity(); }  // immutable, no lock

private:
    LRUCache cache_;
    mutable std::mutex mutex_;
};

#endif
