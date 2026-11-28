#ifndef CACHE_POLICY_H
#define CACHE_POLICY_H

#include <string>

// Strategy pattern: every replacement policy plugs in behind this interface.
// A policy is owned by the driver, which feeds it a stream of key accesses.
//
// Contract:
//   access(key)  -> true  on hit, false on miss. Policy updates its internal
//                   bookkeeping on hit only (e.g. LRU recency, LFU frequency).
//   insert(key)  -> bring a key into the cache. When at capacity the policy
//                   evicts first (per its own rule) so the caller never has to
//                   reason about capacity. Inserting a key that is ALREADY
//                   cached counts as one use of it, exactly like access():
//                   LRU refreshes recency, LFU bumps frequency, FIFO (which
//                   ignores use order) leaves it where it is.
//   remove()     -> explicitly evict one entry per this policy (no-op if empty).
class CachePolicy {
public:
    virtual bool access(int key) = 0;
    virtual void insert(int key) = 0;
    virtual void remove() = 0;
    virtual std::string name() const = 0;
    virtual ~CachePolicy() = default;
};

#endif
