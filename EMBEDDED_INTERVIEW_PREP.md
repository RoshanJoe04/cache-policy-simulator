# Embedded Systems & Firmware Interview Preparation Guide
**Project:** Cache Replacement Policy Simulator (C++17)  
**Target Role:** Embedded Software / Firmware Engineer  

---

## Table of Contents
1. [The 60-Second Elevator Pitch (Embedded Angle)](#1-the-60-second-elevator-pitch-embedded-angle)
2. [Software Architecture & Design Patterns](#2-software-architecture--design-patterns)
3. [Deep Dive: The Three Eviction Algorithms](#3-deep-dive-the-three-eviction-algorithms)
   - [LRU (Least Recently Used)](#lru-least-recently-used)
   - [LFU (Least Frequently Used)](#lfu-least-frequently-used)
   - [FIFO (First-In, First-Out)](#fifo-first-in-first-out)
4. [Concurrency, Data Races & The Child-Process Crash Harness](#4-concurrency-data-races--the-child-process-crash-harness)
5. [The Embedded Systems Lens (Crucial for Embedded Interviews)](#5-the-embedded-systems-lens-crucial-for-embedded-interviews)
   - [Heap Allocation & Memory Fragmentation](#heap-allocation--memory-fragmentation)
   - [Worst-Case Execution Time (WCET) vs. Average Case](#worst-case-execution-time-wcet-vs-average-case)
   - [Interrupt Service Routines (ISRs) & Mutex Deadlocks](#interrupt-service-routines-isrs--mutex-deadlocks)
   - [Priority Inversion & Priority Inheritance](#priority-inversion--priority-inheritance)
   - [Hardware Caches & Pseudo-LRU (Tree-PLRU)](#hardware-caches--pseudo-lru-tree-plru)
   - [DMA & Cache Coherence (Flush vs. Invalidate)](#dma--cache-coherence-flush-vs-invalidate)
   - [Spatial Locality, False Sharing & Cache Lines](#spatial-locality-false-sharing--cache-lines)
   - [`volatile` vs. `std::atomic` vs. `std::mutex`](#volatile-vs-stdatomic-vs-stdmutex)
6. [Bare-Metal Alternative: Static Intrusive Index-Based Pool](#6-bare-metal-alternative-static-intrusive-index-based-pool)
7. [Empirical Results & Edge Cases](#7-empirical-results--edge-cases)
8. [Top 15 Technical Interview Questions & High-Impact Answers](#8-top-15-technical-interview-questions--high-impact-answers)
9. [Interview Day Quick-Review Checklist](#9-interview-day-quick-review-checklist)

---

## 1. The 60-Second Elevator Pitch (Embedded Angle)

When the interviewer asks: **"Walk me through this project."**

> *"I designed and implemented an in-memory **Cache Replacement Policy Simulator** in modern C++17 to model, evaluate, and benchmark eviction behavior (**LRU, LFU, and FIFO**) on memory request streams.*
>
> *Architecturally, I decoupled the eviction algorithms from the simulation driver using the **Strategy Pattern**, and separated raw algorithmic efficiency from concurrency concerns using the **Adapter Pattern**.*
>
> *Every policy guarantees **strict $O(1)$ average-case time complexity** for both lookups and evictions. For LFU, I avoided the naive $O(\log N)$ min-heap by using a **frequency-bucket doubly-linked list system with a tracking minimum-frequency pointer**.*
>
> *To explore systems-level concurrency, I added a multi-threaded stress harness demonstrating the exact failure modes of race conditions—specifically **check-then-act capacity violations and heap corruption**—and proved how coarse-grained RAII synchronization maintains thread safety invariants under heavy thrashing.*
>
> *While this simulation is implemented using standard C++ STL for rapid policy modeling, I understand the concrete hardware and embedded trade-offs: dynamic heap allocation vs. static pools, non-deterministic hash collisions vs. fixed set-associativity, and interrupt/RTOS synchronization."*

---

## 2. Software Architecture & Design Patterns

```
                 +-----------------------+
                 |       main.cpp        |
                 | (Driver / Evaluator)  |
                 +-----------+-----------+
                             |
                   Interacts via virtual
                     interface methods
                             |
                             v
                 +-----------------------+
                 | <<interface>>         |
                 |     CachePolicy       |
                 |-----------------------|
                 | + access(key): bool   |
                 | + insert(key): void   |
                 | + remove(): void      |
                 | + name(): string      |
                 +-----------+-----------+
                             |
        +--------------------+--------------------+
        |                    |                    |
        v                    v                    v
+---------------+    +---------------+    +-------------------+
|  FIFOCache    |    |  LFUCache     |    |  LRUCachePolicy   | (Adapter + Mutex)
|  (Queue+Set)  |    | (Bucket Map)  |    +---------+---------+
+---------------+    +---------------+              |
                                                    | Wraps & locks
                                                    v
                                          +-------------------+
                                          |     LRUCache      | (Standalone pure O(1)
                                          | (Map + List)      |  whiteboard version)
                                          +-------------------+
```

### Architectural Principles:
1. **Strategy Pattern (`CachePolicy` base class)**:
   - Contract: `access(key)` (returns hit/miss; updates internal state on hit only), `insert(key)` (evicts internally when full), `remove()` (explicit single eviction), `name()`.
   - The driver evaluates any replacement strategy polymorphically without knowing how it works internally.
2. **Adapter Pattern (`LRUCachePolicy` wrapping `LRUCache`)**:
   - Keeps `LRUCache` as a pure, whiteboard-ready data-structure algorithm.
   - `LRUCachePolicy` provides the thread-safe adapter layer guarding operations with `std::mutex`.
3. **Metrics Separation**:
   - The driver counts hits and misses from `access(key)`.
   - The policy only tracks internal details that callers cannot compute externally (`evictions()`).

---

## 3. Deep Dive: The Three Eviction Algorithms

### LRU (Least Recently Used)
* **Principle**: Evict the item that hasn't been accessed for the longest time.
* **Data Structures**:
  1. `std::list<int> list_`: Doubly-linked list of keys. Front = Most Recently Used (MRU), Back = Least Recently Used (LRU).
  2. `std::unordered_map<int, std::list<int>::iterator> map_`: Hash table mapping key $\rightarrow$ iterator to its node in `list_`.
* **Complexity**: $O(1)$ average time for `get`, `put`, `evict`.
* **The Key C++ Detail**:
  - Uses **`list_.splice(list_.begin(), list_, it->second)`**.
  - *Why splice?* It moves the existing list node directly by rewiring pointers. It requires **zero dynamic memory reallocation/deallocation**, zero copying, and preserves iterator validity.
* **Flow**:
  - `get(key)`: If key exists in `map_`, `splice` its node to `list_.begin()` (MRU). Return `true`.
  - `put(key)`: If key exists, `splice` to front. If not, check `if (size() >= cap_) evict()`, then `list_.push_front(key)` and store iterator in `map_[key]`.
  - `evict()`: Read `victim = list_.back()`, `map_.erase(victim)`, `list_.pop_back()`, increment `evictions_`.

---

### LFU (Least Frequently Used)
* **Principle**: Evict the item with the lowest access frequency. Tie-break using LRU (least recently used among those with equal frequency).
* **The Naive Problem vs. The $O(1)$ Solution**:
  - Naive: Min-Heap of `(freq, key)` $\rightarrow O(\log N)$ on every hit because frequency changes, requiring reheapifying.
  - Whiteboard $O(1)$ Solution: **Frequency Buckets**.
* **Data Structures**:
  1. `buckets_`: `std::unordered_map<int, std::list<int>>`
     - Key = Frequency $f$.
     - Value = Doubly-linked list of keys with frequency $f$ (Front = MRU, Back = LRU).
  2. `map_`: `std::unordered_map<int, Entry>` where `Entry { int freq; std::list<int>::iterator it; }`.
  3. `minFreq_`: Integer tracking the global minimum frequency currently in the cache.
* **How `minFreq_` is Maintained in $O(1)$**:
  - **On `insert(new_key)`**: Starts with frequency 1. Thus, `minFreq_ = 1` unconditionally.
  - **On `access(existing_key)`**: Key moves from bucket $f$ to bucket $f+1$. If bucket $f$ becomes empty AND $f == \text{minFreq\_}$, then `++minFreq_`.
* **Critical Code Gotcha**:
  - In `remove()`, use `buckets_.find(minFreq_)`, **never** `buckets_[minFreq_]`.
  - In C++, `operator[]` inserts a default-constructed empty list if the key is missing, polluting the map during lookups.

---

### FIFO (First-In, First-Out)
* **Principle**: Evict the oldest inserted key regardless of access count.
* **Data Structures**: `std::queue<int> queue_` (tracks insertion order) + `std::unordered_set<int> present_` ($O(1)$ membership check).
* **Role**: Baseline control in benchmarking. Shows that ignoring recency and frequency causes poor hit rates under skewed workloads.

---

## 4. Concurrency, Data Races & The Child-Process Crash Harness

### What Happens Without Locks (Data Races)
When 4 threads hammer an unsynchronized `LRUCache`:
1. **Check-Then-Act Race Condition**:
   - Thread A and Thread B both execute `if (size() >= cap_)` simultaneously.
   - Both see `size < cap`. Both proceed to insert without evicting.
   - **Result**: The cache size exceeds capacity (invariant broken).
2. **Internal Memory / Pointer Corruption**:
   - `std::list` pointer rewiring (`prev`/`next`) is not atomic. Concurrent modifications cause dangling pointers, cycles, or lost nodes.
   - `std::unordered_map` rehashing while another thread reads/inserts causes memory leaks, infinite loops in bucket chains, and heap corruption (`STATUS_HEAP_CORRUPTION` / exit code `-1073740940`).

### The Clever Child-Process Architecture in `main.cpp`
* In `main.cpp`, the unsynchronized stress test runs via:
  ```cpp
  const std::string cmd = std::string("\"") + exe_path + "\" --unsafe";
  const int code = std::system(cmd.c_str());
  ```
* **Why run it in a child process?**
  - Concurrently mutating standard library containers without synchronization is **Undefined Behavior (UB)**.
  - In practice, it causes an immediate OS abort/crash (SIGSEGV / heap corruption).
  - Isolating it in a spawned child process allows the child to crash while the parent cleanly catches the non-zero exit code and continues the benchmark report.

### Concurrency Trade-Offs (Coarse vs. Fine-Grained)
* **Coarse Lock (`std::mutex`)**:
  - *Pros*: Simple, provably correct, no lock-ordering deadlocks.
  - *Cons*: Serializes all operations. Read throughput cannot scale across cores because `access(key)` requires an exclusive write lock to update LRU recency.
* **Alternative 1: Sharded / Striped Cache**:
  - Divide the cache into $K$ independent sub-caches (`hash(key) % K`), each with its own mutex (similar to Guava Cache or Java's ConcurrentHashMap). Reduces lock contention by $K\times$.
* **Alternative 2: Lock-Free Read Buffers (Caffeine-style)**:
  - Reads only acquire a shared lock (or are lock-free) and record accessed keys into a lock-free ring buffer. A single background thread or periodic batch operation applies the recency updates to the LRU list.

---

## 5. The Embedded Systems Lens (Crucial for Embedded Interviews)

Embedded interviewers look at systems code differently than backend interviewers. Here are the core concepts and trade-offs you must articulate:

### Heap Allocation & Memory Fragmentation
* **The Problem with STL**:
  - `std::list` allocates a separate heap node for every node insertion.
  - `std::unordered_map` allocates dynamic bucket arrays and node wrappers.
* **Why it's unacceptable in safety-critical / bare-metal embedded**:
  1. **Memory Fragmentation**: Interleaved `malloc`/`free` calls cause external fragmentation; allocations fail even if total free memory is sufficient.
  2. **Non-deterministic Latency**: `malloc()` traversal of free lists has variable execution times.
  3. **Safety Standards**: Standards like MISRA C++ and DO-178C strictly forbid dynamic heap allocation after system initialization.
* **The Embedded Solution**: Pre-allocate a **fixed static pool** at compile time in `.bss` and manage elements via an intrusive free list.

---

### Worst-Case Execution Time (WCET) vs. Average Case
* `std::unordered_map` is $O(1)$ *average*, but **$O(N)$ worst-case**.
* In a hard real-time system (e.g., motor control or airbag deployment), if a hash table suffers collision clustering or triggers an automatic rehash, execution latency can jump from 500 nanoseconds to 5 milliseconds.
* That causes an RTOS deadline miss, which can lead to physical system failure.
* Embedded designs use **direct-mapped arrays, N-way set-associative caches**, or **bounded-probe open-addressing hash tables**.

---

### Interrupt Service Routines (ISRs) & Mutex Deadlocks
* **Rule 1 of Embedded Programming**: **Never sleep, block, or wait inside an ISR.**
* A `std::mutex` puts the calling thread into a blocked/sleeping state if the lock is held.
* **What happens if an ISR calls `cache.access(key)`?**
  - If a thread was preempted while holding the mutex, and the ISR tries to acquire it, the ISR blocks waiting for the thread to release it.
  - But the thread can never run because the ISR is running and won't yield the CPU!
  - **Result: Instant, unrecoverable system deadlock.**
* **Correct Synchronization for ISR + Thread**:
  1. Single-core: Disable interrupts during pointer updates (`taskENTER_CRITICAL()` in FreeRTOS, `__disable_irq()` in CMSIS).
  2. Multi-core: Use spinlocks with interrupt disabling.
  3. Lock-free Single-Producer Single-Consumer (SPSC) ring buffer to send events from the ISR to a worker thread (Bottom-Half / Deferred Procedure Call).

---

### Priority Inversion & Priority Inheritance
* **The Problem**:
  - Low-priority task $L$ acquires the cache mutex.
  - Medium-priority task $M$ wakes up and preempts $L$ (doing unrelated long-running work).
  - High-priority task $H$ needs the cache and tries to acquire the mutex $\rightarrow$ blocked by $L$.
  - Now, $H$ is effectively blocked waiting for $M$ to finish, inverting priority!
* **The RTOS Solution**:
  - **Priority Inheritance**: Task $L$ temporarily inherits the high priority of task $H$ until it releases the mutex, preventing $M$ from preempting it.
  - In FreeRTOS: Always use `xSemaphoreCreateMutex()` (supports priority inheritance), never binary semaphores.

---

### Hardware Caches & Pseudo-LRU (Tree-PLRU)
In real silicon (e.g., ARM Cortex-A72 L1/L2 caches, 8-way or 16-way set-associative):
* **Why hardware does NOT use true LRU**:
  - Tracking true LRU among 8 ways requires $8! = 40,320$ states $\rightarrow \lceil\log_2(40,320)\rceil = 16$ bits per cache line. This costs too many silicon gates, dynamic power, and routing complexity.
* **Tree-PLRU (Bit-Tree Pseudo-LRU)**:
  - Uses a binary tree of $N-1$ decision bits for an $N$-way set (only **7 bits** for an 8-way cache!).
  - Each node in the tree is 1 bit pointing left (0) or right (1).
  - **On Access**: As a way is accessed, flip the bits on the path pointing *away* from it.
  - **On Eviction**: Traverse the tree following the bits to find the pseudo-least-recently-used way.

---

### DMA & Cache Coherence (Flush vs. Invalidate)
* Direct Memory Access (DMA) transfers data directly between hardware peripherals (SPI, UART, Ethernet, PCIe) and physical RAM, bypassing CPU L1/L2 caches.
* **Cache Clean (Flush / Write-Back)**:
  - When CPU writes data to cache, dirty cache lines must be flushed to physical RAM *before* DMA reads from RAM. Otherwise, DMA transmits stale data.
* **Cache Invalidate**:
  - When DMA writes new incoming data to RAM, the CPU's cache lines for that memory range must be *invalidated*. Otherwise, the CPU reads old cached data instead of new DMA data.

---

### Spatial Locality, False Sharing & Cache Lines
* **Hardware Cache Line Size**: Typically 64 bytes.
* **Spatial Locality**: Storing nodes in contiguous memory ensures that when node $i$ is fetched, nodes $i+1, i+2$ are automatically loaded into the L1 cache. `std::list` scatters nodes randomly in heap memory, causing constant cache line misses.
* **False Sharing**:
  - In multi-core systems, if Thread 1 on Core 0 modifies variable `A`, and Thread 2 on Core 1 modifies variable `B`, and `A` and `B` reside on the **same 64-byte cache line**, the cores will bounce the cache line back and forth via cache coherence protocols (MESI/MOESI).
  - Solution: Use `alignas(64)` to align independent variables or per-thread state to distinct cache lines.

---

### `volatile` vs. `std::atomic` vs. `std::mutex`

| Feature | `volatile` | `std::atomic` | `std::mutex` |
| :--- | :--- | :--- | :--- |
| **Purpose** | Prevents compiler from optimizing away reads/writes to memory-mapped registers | Lock-free thread-safe operations on single variables | Mutual exclusion for arbitrary critical sections |
| **Guarantees Atomicity?** | **NO** (reading a 64-bit int on 32-bit MCU causes torn reads) | **YES** | **YES** |
| **Memory Barriers / Ordering?**| **NO** (CPU can reorder instructions across it) | **YES** (`acquire`, `release`, `seq_cst`) | **YES** (full barrier on lock/unlock) |
| **Safe for ISRs?** | Yes (for shared flags with atomic width) | Yes | **NO** (never block in ISR) |

---

## 6. Bare-Metal Alternative: Static Intrusive Index-Based Pool

Here is how to rewrite the LRU cache for a resource-constrained microcontroller (e.g., STM32, ARM Cortex-M, 32KB RAM) with **0 dynamic allocations**:

```cpp
#include <cstdint>
#include <array>

// Compile-time fixed capacity; no heap allocation
template <uint16_t Capacity>
class EmbeddedLRU {
public:
    static constexpr uint16_t NULL_IDX = 0xFFFF;

    struct Node {
        int key;
        int value;
        uint16_t prev; // Index into pool_, not a 64-bit pointer!
        uint16_t next;
    };

    EmbeddedLRU() {
        // Initialize free list
        for (uint16_t i = 0; i < Capacity - 1; ++i) {
            pool_[i].next = i + 1;
        }
        pool_[Capacity - 1].next = NULL_IDX;
        free_head_ = 0;
        head_ = NULL_IDX;
        tail_ = NULL_IDX;
        lookup_.fill(NULL_IDX);
    }

    bool get(int key, int& out_value) {
        uint16_t idx = lookup_key(key);
        if (idx == NULL_IDX) return false;
        
        out_value = pool_[idx].value;
        move_to_head(idx);
        return true;
    }

    void put(int key, int value) {
        uint16_t idx = lookup_key(key);
        if (idx != NULL_IDX) {
            pool_[idx].value = value;
            move_to_head(idx);
            return;
        }

        if (free_head_ == NULL_IDX) {
            // Cache full: evict tail (LRU)
            evict();
        }

        // Allocate from free list
        idx = free_head_;
        free_head_ = pool_[free_head_].next;

        pool_[idx].key = key;
        pool_[idx].value = value;
        attach_head(idx);
        set_lookup(key, idx);
    }

private:
    std::array<Node, Capacity> pool_; // Statically allocated in .bss
    uint16_t head_;     // MRU
    uint16_t tail_;     // LRU
    uint16_t free_head_;

    // Embedded lookup: direct-mapped or fixed-bucket array
    static constexpr size_t TABLE_SIZE = Capacity * 2;
    std::array<uint16_t, TABLE_SIZE> lookup_;

    uint16_t lookup_key(int key) {
        return lookup_[static_cast<size_t>(key) % TABLE_SIZE];
    }

    void set_lookup(int key, uint16_t idx) {
        lookup_[static_cast<size_t>(key) % TABLE_SIZE] = idx;
    }

    void move_to_head(uint16_t idx) {
        if (idx == head_) return;
        detach(idx);
        attach_head(idx);
    }

    void detach(uint16_t idx) {
        if (pool_[idx].prev != NULL_IDX)
            pool_[pool_[idx].prev].next = pool_[idx].next;
        else
            head_ = pool_[idx].next;

        if (pool_[idx].next != NULL_IDX)
            pool_[pool_[idx].next].prev = pool_[idx].prev;
        else
            tail_ = pool_[idx].prev;
    }

    void attach_head(uint16_t idx) {
        pool_[idx].next = head_;
        pool_[idx].prev = NULL_IDX;
        if (head_ != NULL_IDX)
            pool_[head_].prev = idx;
        head_ = idx;
        if (tail_ == NULL_IDX)
            tail_ = idx;
    }

    void evict() {
        if (tail_ == NULL_IDX) return;
        uint16_t victim = tail_;
        detach(victim);
        set_lookup(pool_[victim].key, NULL_IDX);

        // Return to free list
        pool_[victim].next = free_head_;
        free_head_ = victim;
    }
};
```

### Why Embedded Interviewers Love This:
1. **Zero dynamic allocation**: No `malloc`, no `free`, no heap fragmentation.
2. **Deterministic timing**: Every operation takes a fixed number of CPU cycles.
3. **RAM Optimization**: 16-bit indices (`uint16_t`) instead of 64-bit pointers save 8 bytes per node (50% reduction in pointer overhead).
4. **Cache locality**: All nodes live in one contiguous buffer.

---

## 7. Empirical Results & Edge Cases

### Simulation Results on Textbook Page String
Workload: `[7, 0, 1, 2, 0, 3, 0, 4, 2, 3, 0, 3, 2, 1, 2, 0, 1, 7, 0, 1]` (20 requests, capacity = 3).
* **LFU**: 9 hits (45.0% hit rate)
* **LRU**: 8 hits (40.0% hit rate)
* **FIFO**: 5 hits (25.0% hit rate)

### Key Insights:
1. **Why LFU won**: Frequent keys (`0, 2, 3`) accumulated high frequency counts and were protected from one-off cold misses (`4, 7`).
2. **Frequency Starvation (LFU failure mode)**: If a key is accessed 10,000 times during boot and never again, it stays in the cache forever. Solution: Frequency aging (decaying frequency periodically, e.g., halving counts every $N$ requests).
3. **Cyclic Scans (LRU failure mode)**: A sequential loop over $N+1$ items with cache capacity $N$ results in a **0% hit rate** (every access misses).
4. **Belady’s Anomaly**:
   - Phenomenon where increasing cache capacity causes *more* misses.
   - **FIFO suffers from Belady's Anomaly**.
   - **LRU and LFU do NOT** because they are *Stack Algorithms* (the set of items in a cache of size $K$ is always a strict subset of items in a cache of size $K+1$).

---

## 8. Top 15 Technical Interview Questions & High-Impact Answers

#### Q1: "Why did you clamp the capacity to $\ge 1$ in the constructor?"
> *"If capacity is 0, `put()` checks `if (size() >= cap_) evict()`. On an empty cache, `evict()` is a no-op, but the code proceeds to insert the key anyway. The cache would grow unboundedly, breaking the capacity invariant."*

#### Q2: "Why use `std::list::splice` in LRU instead of `erase` and `push_front`?"
> *"Splice transfers list nodes in $O(1)$ by updating pointer links directly without deallocating or reallocating memory, and without invalidating iterators."*

#### Q3: "What is the worst-case time complexity of your `LRUCache::get()`?"
> *"Average-case is $O(1)$. Worst-case is $O(N)$ if all keys hash to the same bucket in `std::unordered_map`. In embedded systems, we avoid this using fixed N-way associative sets or bounded Robin Hood hash tables."*

#### Q4: "Can you call your `LRUCachePolicy::access` from an Interrupt Service Routine?"
> *"No. An ISR cannot block or sleep. If the mutex is already held by a preempted thread, the ISR will block indefinitely, causing an immediate deadlock. For ISR contexts, we disable interrupts or use lock-free ring buffers."*

#### Q5: "What is Priority Inversion and how do you prevent it with mutexes?"
> *"Priority inversion occurs when a low-priority thread holding a mutex is preempted by a medium-priority thread, indirectly blocking a high-priority thread waiting for the mutex. It is solved using Priority Inheritance, where the low-priority thread temporarily inherits the highest blocked priority."*

#### Q6: "Why don't hardware caches use true LRU for 8-way associativity?"
> *"True LRU requires tracking $N!$ states ($8! = 40,320$), requiring too many storage bits and complex logic gates per set. Hardware uses Tree-PLRU, which requires only $N-1$ bits (7 bits for 8 ways) arranged as a binary decision tree."*

#### Q7: "What is the difference between Write-Back and Write-Through cache?"
> *"Write-Through writes every update immediately to main memory. Write-Back marks the cache line with a Dirty Bit and only writes to main memory when the line is evicted, reducing bus bandwidth."*

#### Q8: "Why does DMA require explicit cache maintenance?"
> *"DMA bypasses CPU L1/L2 caches. Before DMA transmits data from RAM, the CPU must flush/clean dirty cache lines to RAM. After DMA receives data into RAM, the CPU must invalidate its cache lines to avoid reading stale data."*

#### Q9: "What is False Sharing and how do you prevent it?"
> *"False sharing happens when independent variables used by different CPU cores reside on the same 64-byte cache line. Cores repeatedly invalidate each other's L1 cache lines. We prevent it using `alignas(64)` to align independent variables to distinct cache lines."*

#### Q10: "What does the `volatile` keyword do in C++?"
> *"It tells the compiler not to optimize or reorder reads/writes to that variable, ensuring every access hits memory/registers (critical for memory-mapped I/O). It does NOT provide atomicity, thread safety, or CPU memory barriers."*

#### Q11: "Why did you spawn a child process for the unsafe stress test?"
> *"Concurrent modification of unsynchronized STL containers causes undefined behavior, typically terminating the process with a heap corruption abort. Spawning a child process (`--unsafe`) isolates the crash so the parent benchmark driver finishes cleanly."*

#### Q12: "How does LFU maintain $O(1)$ without a min-heap?"
> *"By grouping keys into frequency buckets (`unordered_map<int, std::list<int>>`). Promoting a key from frequency $f$ to $f+1$ is an $O(1)$ splice. `minFreq_` is tracked directly: it resets to 1 on insertions, and increments when the current minimum bucket becomes empty on an access."*

#### Q13: "What is Belady's Anomaly?"
> *"It is the counterintuitive phenomenon where increasing cache capacity increases the number of misses. It can occur in FIFO, but cannot occur in LRU or LFU because they are stack algorithms."*

#### Q14: "How would you handle Time-To-Live (TTL) expiration?"
> *"Store an expiration timestamp in each entry. Use passive/lazy eviction (check expiration on `get()` and discard if expired) combined with active eviction (a periodic sweep or min-heap of timestamps to purge expired keys)."*

#### Q15: "What is the memory overhead of a 64-bit pointer in an embedded cache?"
> *"On a 64-bit architecture, each pointer is 8 bytes. A doubly linked list requires `prev` and `next` (16 bytes per node just for pointers). On an MCU with 32KB RAM, replacing 64-bit pointers with 16-bit array indices cuts pointer overhead by 75%."*

---

## 9. Interview Day Quick-Review Checklist

- [ ] **Elevator Pitch**: Practice the 60-second summary out loud twice.
- [ ] **Data Structures**:
  - LRU = `unordered_map` + `std::list` (splice is $O(1)$).
  - LFU = `unordered_map` to `Entry` + `unordered_map` to frequency `list` + `minFreq_`.
  - FIFO = `std::queue` + `std::unordered_set`.
- [ ] **Embedded Triggers**:
  - If asked about memory $\rightarrow$ Mention **static pools, 0 dynamic allocations, 16-bit indices**.
  - If asked about interrupts $\rightarrow$ State clearly: **"Never acquire a mutex in an ISR."**
  - If asked about hardware $\rightarrow$ Mention **Cache lines (64 bytes), Tree-PLRU, and DMA flush/invalidate**.
- [ ] **Concurrency**:
  - Two races: **Check-then-act capacity breach** and **heap/pointer corruption**.
  - Child process isolation for crash containment.
