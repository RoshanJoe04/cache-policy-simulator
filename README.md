# Cache Simulator

A focused C++ cache-replacement-policy simulator built for SDE-1 coding-interview
prep. It implements the three all-time-favourite policies behind one interface and
lets you compare them on a request stream.

The whole point is **defensibility**: every policy is O(1) per operation with a
design you can whiteboard from memory in 15–20 minutes.

## Quick start

```bash
g++ -std=c++17 -Wall -Wextra \
    main.cpp lru_cache.cpp lfu_cache.cpp fifo_cache.cpp \
    -o cache_sim
./cache_sim
```

On Linux/glibc add `-pthread` to the link line if needed (MinGW-w64 links `std::thread`
without it).

### Tests

```bash
g++ -std=c++17 -O2 -I. tests/policy_test.cpp lru_cache.cpp lfu_cache.cpp fifo_cache.cpp -o policy_test
./policy_test
```

A randomized differential test checks every policy against a slow, obviously
correct reference model (linear scan) over thousands of random
access/insert/remove sequences, plus a regression test for LFU `remove()`.

## Files

| File | Purpose |
|------|---------|
| `cache_policy.h` | `CachePolicy` interface — the Strategy base class |
| `lru_cache.h/.cpp` | standalone `LRUCache` (whiteboard version, not thread-safe) + `LRUCachePolicy` adapter (thread-safe) |
| `lfu_cache.h/.cpp` | `LFUCachePolicy` — frequency buckets + `minFreq` |
| `fifo_cache.h/.cpp` | `FIFOCachePolicy` — queue + membership set |
| `main.cpp` | driver: policy comparison report + thread-safety demo |
| `tests/policy_test.cpp` | differential tests against a reference model |

## Architecture

- **Strategy pattern**: the driver talks only to `CachePolicy` (`access` /
  `insert` / `remove` / `name`). Swapping a policy is adding a subclass, never
  touching the driver.
- **Composition, not duplication**: `LRUCachePolicy` wraps the standalone
  `LRUCache`; the O(1) core is written once. This is a good talking point —
  "adapter + strategy, reuse the core."
- **Interface semantics**: `access(key)` returns hit/miss and updates *state on
  hit only*. `insert(key)` evicts internally when full, so callers never reason
  about capacity. `remove()` is the explicit single eviction (for manual use).
- **Hits/misses are counted by the driver**; each concrete class reports
  `evictions()` (the one figure a caller can't derive). The interface stays
  exactly as specified — `evictions()` is a concrete-only method.
- **Thread safety lives at the adapter boundary.** `LRUCachePolicy` wraps the raw
  `LRUCache` with a coarse `std::mutex`; the algorithm class stays pure. See
  *Thread safety* below.

## Thread safety (Stage 3)

`LRUCachePolicy` guards each whole public operation with a single `std::mutex`
(`access`/`insert`/`remove`, plus the `size`/`evictions` readers). The standalone
`LRUCache`, `LFU`, and `FIFO` are deliberately left unsynchronized — the same
mutex would apply to any of them.

**Why a mutex here.** Every public method is a *complete* operation: lock once,
do the whole read-modify-write, unlock. No caller can observe a half-updated
cache, so coarse locking is already correct.

**What race it prevents.**
1. *Check-then-act on capacity*: two threads both see `size < cap`, both skip the
   eviction, and both insert — capacity is violated.
2. *Concurrent mutation of the shared structures*: simultaneous `get`/`put`/`evict`
   on the same list and `unordered_map` corrupt links and buckets. This is
   undefined behaviour and in practice crashes with heap corruption.

`main.cpp` demonstrates both paths: 4 threads hammer a capacity-2 cache. The
mutex-protected policy finishes with `size=2` (invariant holds); the identical
workload against the raw `LRUCache` runs in an isolated child process
(`cache_sim --unsafe`) and typically aborts with heap corruption (exit code
`-1073740940` on Windows). The child isolation exists so the demo never kills
the parent's output.

**Cost of coarse-grained locking.** All calls are serialized — one lock at a
time — so contention caps throughput; the mutex is the whole design's throughput
bottleneck. Fine-grained alternatives (per-segment locks on the hash map, or a
lock-free structure) give higher concurrency but are much harder to get right.
For a cache interview, "correct with a single coarse lock, then discuss finer
graining" is the defensible answer.

## Complexity (average case)

| Policy | access | insert | evict | Structures | Eviction rule |
|--------|--------|--------|-------|------------|---------------|
| **LRU** | O(1) | O(1) | O(1) | HashMap + doubly-linked list | evict the least-recently-used |
| **LFU** | O(1) | O(1) | O(1) | HashMap + frequency buckets + `minFreq` | evict least-frequent; LRU tie-break in that bucket |
| **FIFO** | O(1) | O(1) | O(1) | Queue + HashSet | evict the oldest *inserted* |

All operations are O(1) **average case** because they ride on `std::unordered_map`
(hash-table) lookups. `LFU`'s `minFreq_` resets to 1 on every insert and rises
by exactly one when a hit empties the minimum bucket, so the insert and access
paths never search for it. One exception: an *explicit* `remove()` that empties
the minimum bucket must find the next-lowest frequency, which can be far higher
(1 -> 1,000,000), so it scans the live keys: O(capacity) in that case only.

### Sample output (capacity 3, classic page-replacement string)

Each policy prints a block like this (summarised in the table below):

```
Policy    : LRU
Hits      : 8
Misses    : 12
Evictions : 9
Total req : 20
Hit rate  : 40.0%
------------------------------
```

| Policy | Hits | Misses | Evictions | Hit rate |
|--------|------|--------|-----------|----------|
| LRU    | 8    | 12     | 9         | 40.0%    |
| LFU    | 9    | 11     | 8         | 45.0%    |
| FIFO   | 5    | 15     | 12        | 25.0%    |

(Evictions = misses − capacity, because the first 3 misses fill empty slots.)

LFU wins here because a few hot keys (`1`, `2`, `0`, `3`) dominate, and LFU keeps
them around by frequency — whereas FIFO throws out anything regardless of use.

## Why these data structures

- **LRU — HashMap + DLL.** The map gives O(1) lookup but *no ordering*; alone you
  couldn't say "which key is least recently used?" without an O(n) scan. The list
  adds recency, and we splice a node to the front in O(1) because we store its
  iterator/pointer in the map (`unordered_map<int, Node*>` in the raw version).
  Vector fails: `erase`/`insert` shift elements (O(n)) and invalidate iterators.
- **LFU — frequency buckets.** A naive (key → freq, lastUse) store must *scan*
  for the minimum frequency on eviction (O(n)). Buckets make it O(1): each key's
  map entry holds an iterator to its own node in `buckets_[freq]`, so promoting
  freq → freq+1 is `erase(it)` + `push_front`. Evict the *back* of `buckets_[minFreq_]`
  → least-recently-used among the least-frequently-used.
- **FIFO — queue + set.** The queue is insertion order itself; the set gives O(1)
  membership for `access`.

## Likely interview follow-ups

**1. How would you make this thread-safe?**
Wrap each policy in a coarse `std::mutex` protecting `access`/`insert`/`remove`;
the adapter class (`LRUCachePolicy`) locks once per public call. Correct because
every public method is a complete operation — no caller can observe a
half-updated state. The race it prevents: two threads calling `access`+`insert`
concurrently corrupting the list/map (two misses inserting at once, split list
pointers, eviction vs. lookup). Coarse locking costs serialization, so it's
correct but low-throughput; a fine-grained design (per-segment locks or lock-free
hashtable) is a lot harder to get right.

**2. How would you extend LRU to LFU in O(1)?**
Add frequency to each entry, then bucket entries by frequency so we know where to
evict in O(1); within a bucket keep recency order for the tie-break. Dedicated
`min_freq` counter. See `lfu_cache.h` — this policy *is* that extension.

**3. Why not a min-heap for LFU?**
A heap gives O(log n) per `bump`/`evict`, and the heap key (freq, lastUse) changes
on every hit, so you'd need heap-updates and stale-entry lazy deletions — more
code, O(log n) worst-case. Frequency buckets are O(1) amortized and simpler to
defend under time pressure.

**4. What's the difference between FIFO and LRU, and why does LRU do better?**
FIFO evicts by *insertion order*, ignoring how often a key is touched; a hot key
can be replaced the moment an older hot key leaves. LRU evicts by *recency of
use*, so recently-touched (likely hot) keys survive. Recency vs. frequency is a
separate trade-off: when a few keys dominate, LFU can beat LRU — exactly the run
above. (Don't confuse this with *Belady's anomaly*, which is FIFO getting *more*
misses when given *more* capacity; LRU is a stack algorithm and never does that.)

## Why the "standalone LRU" exists

Interviews ask "design LRU cache" with `get(key)`/`put(key)` — `lru_cache.h`'s
`LRUCache` is that clean answer. `LRUCachePolicy` is a ~10-line adapter that slots
it into the simulator. If you can reproduce `LRUCache` from memory, the rest of
the project is just a wrapper.