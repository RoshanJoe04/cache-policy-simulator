// Randomized differential test: each O(1) policy is checked against a slow,
// obviously-correct reference model (linear scan) on thousands of random
// access/insert/remove sequences, plus a regression test for LFU remove().
//
// Build & run from the repo root:
//   g++ -std=c++17 -O2 -I. tests/policy_test.cpp lru_cache.cpp lfu_cache.cpp fifo_cache.cpp -o policy_test
//   ./policy_test
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

#include "fifo_cache.h"
#include "lfu_cache.h"
#include "lru_cache.h"

namespace {

enum class Kind { LRU, LFU, FIFO };

// Reference model: a flat vector scanned linearly. Slow but easy to trust.
struct Reference {
    struct Entry {
        int key;
        long freq, last_use, inserted;
    };
    int cap;
    Kind kind;
    long clock = 0;
    std::vector<Entry> entries;
    std::size_t evictions = 0;

    Reference(int c, Kind k) : cap(c < 1 ? 1 : c), kind(k) {}

    Entry* find(int key) {
        for (Entry& e : entries)
            if (e.key == key) return &e;
        return nullptr;
    }
    bool access(int key) {
        ++clock;
        Entry* e = find(key);
        if (!e) return false;
        ++e->freq;
        e->last_use = clock;
        return true;
    }
    void insert(int key) {
        ++clock;
        if (Entry* e = find(key)) {
            if (kind != Kind::FIFO) {  // a re-insert counts as a use
                ++e->freq;
                e->last_use = clock;
            }
            return;
        }
        if (static_cast<int>(entries.size()) >= cap) remove();
        entries.push_back({key, 1, clock, clock});
    }
    void remove() {
        if (entries.empty()) return;
        auto victim = std::min_element(
            entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) {
                switch (kind) {
                    case Kind::LRU: return a.last_use < b.last_use;
                    case Kind::FIFO: return a.inserted < b.inserted;
                    case Kind::LFU:
                        if (a.freq != b.freq) return a.freq < b.freq;
                        return a.last_use < b.last_use;  // LRU tie-break
                }
                return false;
            });
        entries.erase(victim);
        ++evictions;
    }
};

template <typename Policy>
bool step(Policy& p, Reference& ref, int op, int key) {
    if (op < 5) return p.access(key) == ref.access(key);
    if (op < 9) {
        p.insert(key);
        ref.insert(key);
    } else {
        p.remove();
        ref.remove();
    }
    return p.evictions() == ref.evictions;
}

bool differential_test() {
    std::mt19937 rng(12345);
    for (int round = 0; round < 3000; ++round) {
        const int cap = static_cast<int>(rng() % 6);  // includes 0 (clamped to 1)
        const int keys = 1 + static_cast<int>(rng() % 10);
        LRUCachePolicy lru(cap);
        LFUCachePolicy lfu(cap);
        FIFOCachePolicy fifo(cap);
        Reference rlru(cap, Kind::LRU), rlfu(cap, Kind::LFU), rfifo(cap, Kind::FIFO);
        for (int i = 0; i < 400; ++i) {
            const int op = static_cast<int>(rng() % 10);
            const int key = static_cast<int>(rng() % keys);
            if (!step(lru, rlru, op, key) || !step(lfu, rlfu, op, key) ||
                !step(fifo, rfifo, op, key)) {
                std::printf("FAIL: mismatch in round %d, step %d\n", round, i);
                return false;
            }
        }
    }
    std::puts("ok   differential test (LRU/LFU/FIFO vs reference)");
    return true;
}

// Regression: remove() used to walk minFreq_ up one frequency at a time to
// find the next non-empty bucket, so a second explicit remove() after a hot
// key had built up a huge count took time proportional to that count.
bool lfu_remove_is_fast() {
    LFUCachePolicy c(2);
    c.insert(1);
    c.insert(2);
    for (int i = 0; i < 50000000; ++i) c.access(2);
    const auto t0 = std::chrono::steady_clock::now();
    c.remove();  // evicts 1 (freq 1)
    c.remove();  // evicts 2 (freq ~50M)
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0).count();
    if (c.access(1) || c.access(2) || ms > 5.0) {
        std::printf("FAIL: LFU remove() took %.2f ms or left keys behind\n", ms);
        return false;
    }
    std::puts("ok   LFU remove() after a high-frequency key");
    return true;
}

}  // namespace

int main() {
    const bool ok = differential_test() & lfu_remove_is_fast();
    std::puts(ok ? "all tests passed" : "TESTS FAILED");
    return ok ? 0 : 1;
}
