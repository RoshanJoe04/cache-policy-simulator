# Learning Guide: Cache Simulator

This guide is for someone **new to programming projects**. It explains what this
project does, how to build and run it, the C++ ideas it uses, and how each file
works. Read it top to bottom once, then use it as a reference while you read the
code.

---

## 1. The big idea, in plain words

A **cache** is a small, fast storage space that keeps copies of things you
use often, so you don't have to fetch them from somewhere slow.

Imagine a desk that fits **3 books** while the library shelf holds hundreds.
When you want a book:

- If it's already on your desk, that's a **hit**. Fast, nothing to do.
- If it isn't, that's a **miss**. You fetch it from the shelf. If the desk is
  already full, you must put one book back first. That's an **eviction**.

The interesting question is **which book to put back**. A rule for choosing it
is called a **replacement policy**. This project implements three:

| Policy | Rule for what to throw out | Desk analogy |
|--------|----------------------------|--------------|
| **FIFO** (First In, First Out) | the item that came in **earliest** | put back the book you picked up first, even if you're still using it |
| **LRU** (Least Recently Used) | the item **not touched for the longest time** | put back the book you haven't opened in a while |
| **LFU** (Least Frequently Used) | the item used the **fewest times** | put back the book you've opened the fewest times |

The program feeds the same list of 20 requests to all three policies and
prints how many hits each one got. More hits = a better policy *for that
request pattern*.

This exact simulation is also how real systems are designed: CPU caches,
web browsers, databases and operating systems (page replacement) all face the
same question.

---

## 2. Building and running it

### What "building" means
C++ source code (`.cpp`/`.h` files) is text. A **compiler** (here `g++`)
translates it into an executable program (`.exe` on Windows). You have g++
installed via MSYS2.

### The command
Open a terminal in the project folder and run:

```powershell
g++ -std=c++17 -Wall -Wextra main.cpp lru_cache.cpp lfu_cache.cpp fifo_cache.cpp -o cache_sim.exe
```

What each piece means:

| Piece | Meaning |
|-------|---------|
| `g++` | the C++ compiler |
| `-std=c++17` | use the 2017 version of the C++ language |
| `-Wall -Wextra` | turn on warnings (the compiler points out suspicious code) |
| `main.cpp lru_cache.cpp ...` | every `.cpp` file that makes up the program |
| `-o cache_sim.exe` | name of the output program |

Then run it:

```powershell
.\cache_sim.exe
```

### ⚠️ "An Application Control policy has blocked this file"
On your PC, Windows **Smart App Control** blocks any newly compiled `.exe` that
isn't digitally signed, so the program won't start, even though it built
correctly. That's a Windows security setting, not a bug in the code. Your
options:
- Run it on another machine, in WSL (Linux on Windows), or in an online
  compiler such as Compiler Explorer or OnlineGDB (paste all the files in).
- Turn off Smart App Control in *Windows Security → App & browser control*.
  Only do this if you understand the trade-off. **On many Windows versions it
  can't be turned back on without reinstalling Windows**, so the online or WSL
  options are usually the better choice.

### What the output looks like
```
Capacity  : 3
Requests  : 20

Policy    : LRU
Hits      : 8
Misses    : 12
Evictions : 9
Total req : 20
Hit rate  : 40.0%
------------------------------
... (same block for LFU: 9 hits, and FIFO: 5 hits)

=== Thread-safety demo (LRU) ===
safe  : size=2 (cap 2) hits=... evictions=...  -> invariant holds
unsafe: spawning child with the raw (unsynchronized) LRUCache...
  -> child terminated abnormally (...)
```
The thread-safety part is explained in section 6.

---

## 3. Map of the files

| File | What it is | Read it... |
|------|------------|-----------|
| `README.md` | the project's main documentation | first |
| `cache_policy.h` | the **interface**: the list of operations every policy must provide | 2nd (it's tiny) |
| `fifo_cache.h` / `.cpp` | FIFO policy: simplest, start here | 3rd |
| `lru_cache.h` / `.cpp` | LRU policy, plus a thread-safe wrapper | 4th |
| `lfu_cache.h` / `.cpp` | LFU policy: the trickiest | 5th |
| `main.cpp` | the program's entry point: runs the comparison and the thread demo | last |
| `EMBEDDED_INTERVIEW_PREP.md` | advanced interview notes (read after this guide) | later |
| `.gitignore` | tells git to ignore build outputs like `*.exe` | n/a |
| `.git/` (hidden folder) | git's internal database of your project history. Don't edit by hand | n/a |
| `opencode` | a one-line file that isn't part of the program (probably left behind by a tool); safe to ignore | n/a |

### Why `.h` and `.cpp` pairs?
- A **header** (`.h`) *declares* things: "there is a class called
  `FIFOCachePolicy` and it has these functions."
- A **source file** (`.cpp`) *defines* them: the actual code inside the
  functions.
- Other files `#include` the header to learn what exists, without needing the
  implementation. The compiler later connects ("links") everything together.

The lines `#ifndef FIFO_CACHE_H / #define FIFO_CACHE_H / ... #endif` are an
**include guard**. They stop the same header from being pasted in twice, which
would cause "already defined" errors.

---

## 4. C++ concepts you'll meet (mini primer)

You don't need to master these before reading the code. Look one up when you
first run into it.

### Classes and objects
A **class** is a blueprint that bundles data with the functions that use it.
`FIFOCachePolicy fifo(3);` creates an **object** (one actual cache) with
capacity 3.
- `public:` members can be used by anyone; `private:` ones only by the class
  itself.
- A name ending in `_` (like `cap_`, `queue_`) is this project's convention for
  "private data member."

### Constructors and the capacity clamp
```cpp
explicit FIFOCachePolicy(int capacity) : cap_(capacity < 1 ? 1 : capacity) {}
```
This runs when the object is created. `a ? b : c` means "if a then b else c",
so a capacity of 0 or less becomes 1. Without this, a size-0 cache would grow
forever (that was a real bug fixed in an earlier commit).

### Interfaces, `virtual`, `override` (the Strategy pattern)
`cache_policy.h` defines `CachePolicy` with functions marked `= 0`
("pure virtual"). That means: *"I don't implement this; every subclass must."*
`class LRUCachePolicy : public CachePolicy` says "LRU **is a** CachePolicy",
and `override` marks the functions it supplies.

Why bother? Code that only knows "some CachePolicy" can work with any of
them. Swapping the eviction rule doesn't touch the code that uses it. This
design is called the **Strategy pattern**.

### Templates
```cpp
template <typename Policy>
void run_policy(const std::vector<int>& requests, Policy& policy)
```
`Policy` is a placeholder type. The compiler generates one copy of the function
for LRU, one for LFU and one for FIFO. It's used here because `evictions()`
isn't part of the shared interface, but each concrete class has it.

### References (`&`) and `const`
`Policy& policy` means "work on the caller's actual object, don't make a copy."
`const std::vector<int>&` means "read it, but promise not to change it."

### The standard library containers (the important part)
| Container | Think of it as | Used for |
|-----------|----------------|----------|
| `std::vector<int>` | a resizable array | the request list |
| `std::queue<int>` | a line at a shop: add at back, remove at front | FIFO order |
| `std::unordered_set<int>` | a bag you can ask "is X in here?" instantly | FIFO membership |
| `std::unordered_map<K,V>` | a dictionary: key → value, instant lookup | LRU/LFU lookups |
| `std::list<int>` | a chain of linked boxes; you can unhook/move a box without shifting others | LRU recency order, LFU buckets |

An **iterator** is a "bookmark" pointing at one element inside a container.
LRU and LFU store iterators in their maps so they can jump straight to an
element's place in the list instead of searching for it.

### Big-O notation: "O(1)"
A way of describing how work grows as data grows. **O(1)** = constant time: as
fast with a million items as with three. **O(n)** = time grows with the number
of items (e.g. scanning a list). The whole point of this project's data
structure choices is that every operation is O(1).

---

## 5. How each policy works

All three implement the same four operations:

| Operation | Meaning |
|-----------|---------|
| `access(key)` | "Do you have this?" Returns `true` (hit) or `false` (miss). On a hit, LRU/LFU update their bookkeeping |
| `insert(key)` | add a key; if full, evict one first |
| `remove()` | evict one key according to the policy's rule |
| `name()` | returns "LRU", "LFU" or "FIFO" for printing |

The driver in `main.cpp` does this for each request:
```cpp
if (policy.access(key)) ++hits;   // hit
else policy.insert(key);          // miss -> bring it in
```

### FIFO: `fifo_cache.cpp` (start here, ~20 lines)
- `queue_` remembers insertion order, `present_` answers "is it here?".
- `access` only checks membership. Using a key does **not** protect it.
- `insert`: if full, `remove()`; then push to the back of the queue.
- `remove`: pop the front of the queue (the oldest) and erase it from the set.

### LRU: `lru_cache.cpp`
Two structures working together:
- `list_`: keys ordered from **most recently used (front)** to **least
  recently used (back)**.
- `map_`: key → iterator pointing at that key's box in the list.

| Operation | Steps |
|-----------|-------|
| `get` (hit) | find in map, `splice` its box to the front of the list (moves it without copying) |
| `put` (new key) | if full: evict; push key on the front; store its iterator in the map |
| `evict` | the back of the list is the LRU key → erase from map, pop from list |

**Why not just the map?** A map has no order, so finding the
least-recently-used item would mean checking every entry (O(n)).
**Why a list and not a vector?** Moving an item to the front of a vector shifts
every other element (O(n)). A list just re-links two pointers (O(1)).

#### Worked example: LRU with capacity 3
Cache contents are shown **most-recent first**.

| # | Request | Result | Evicted | Cache after |
|---|---------|--------|---------|-------------|
| 1 | 7 | miss | - | 7 |
| 2 | 0 | miss | - | 0 7 |
| 3 | 1 | miss | - | 1 0 7 |
| 4 | 2 | miss | 7 | 2 1 0 |
| 5 | 0 | HIT | - | 0 2 1 |
| 6 | 3 | miss | 1 | 3 0 2 |
| 7 | 0 | HIT | - | 0 3 2 |
| 8 | 4 | miss | 2 | 4 0 3 |
| 9 | 2 | miss | 3 | 2 4 0 |
| 10 | 3 | miss | 0 | 3 2 4 |
| 11 | 0 | miss | 4 | 0 3 2 |
| 12 | 3 | HIT | - | 3 0 2 |
| 13 | 2 | HIT | - | 2 3 0 |
| 14 | 1 | miss | 0 | 1 2 3 |
| 15 | 2 | HIT | - | 2 1 3 |
| 16 | 0 | miss | 3 | 0 2 1 |
| 17 | 1 | HIT | - | 1 0 2 |
| 18 | 7 | miss | 2 | 7 1 0 |
| 19 | 0 | HIT | - | 0 7 1 |
| 20 | 1 | HIT | - | 1 0 7 |

Total: **8 hits, 12 misses, 9 evictions**, matching the program output.
👉 *Exercise:* do the same table by hand for FIFO (you should get 5 hits).

### LFU: `lfu_cache.cpp` (the hardest one)
Every key has a **frequency** (how many times it has been used). Keys are
grouped into **buckets** by frequency:

```
buckets_[1] = [ 4 ]        <- used once
buckets_[2] = [ 3, 2 ]     <- used twice (front = most recent)
minFreq_    = 1            <- lowest frequency currently in the cache
```

| Operation | Steps |
|-----------|-------|
| `access` (hit) | take the key out of bucket *f*, put it at the front of bucket *f+1*. If bucket *f* became empty, delete it, and if *f* was the minimum, `minFreq_` goes up by one |
| `insert` | if full: `remove()`. New key goes into bucket 1, so `minFreq_ = 1` |
| `remove` | go to bucket `minFreq_`, evict its **back** (the least recently used among the least frequently used). This is the **tie-break**. If that emptied the bucket and keys remain, find the new lowest frequency by scanning the keys (only needed when `remove()` is called directly; `insert` resets `minFreq_` to 1 anyway) |

Each map entry stores the key's frequency **and** an iterator to its box in its
bucket, so every step is O(1).

### The thread-safe wrapper: `LRUCachePolicy` in `lru_cache.h`
`LRUCachePolicy` doesn't re-implement LRU. It **contains** an `LRUCache`
(composition) and adds a **mutex** around each call.

---

## 6. Threads and the "unsafe" demo (`main.cpp`)

**Threads** let a program do several things at the same time. Here 4 threads
hammer the same cache 50,000 times each.

**The danger (a data race):** if two threads modify the same list at the
same moment, they can both rewire pointers halfway and corrupt it. The program
might crash, or worse, silently give wrong answers. In C++ this is
*undefined behaviour*: anything can happen.

**The fix:** a `std::mutex` is like the single key to a bathroom. Only one
thread can hold it at a time.
```cpp
std::lock_guard<std::mutex> lock(mutex_);   // take the key; returns it automatically at the end of the function
return cache_.get(key);
```

**The demo does two runs:**
1. **Safe:** 4 threads share `LRUCachePolicy` (with the mutex). The size never
   exceeds the capacity, so it prints "invariant holds."
2. **Unsafe:** the same work on the raw `LRUCache` (no mutex). This usually
   crashes. So it doesn't kill the main program, `main` **launches a second
   copy of itself** with the argument `--unsafe` (via `std::system`) and only
   reports how that child process ended. Look at the top of `main()`: if
   `argv[1]` is `--unsafe`, the program just runs the crash test and exits.

`argc`/`argv` are how a C++ program receives its command-line arguments:
`argv[0]` is the program's own path and `argv[1]` is the first argument.

---

## 7. Git basics (and what was broken)

**Git** records snapshots ("commits") of your project, so you can see history
and undo mistakes. **GitHub** is a website that hosts a copy (your `origin`
remote is `github.com/RoshanJoe04/CS_Project`).

Git keeps its database in a hidden folder called **`.git`**. In your project,
the *contents* of that folder (`HEAD`, `config`, `objects/`, `refs/`, `hooks/`,
`index`, `logs/`...) had ended up loose in the main project folder, so git
didn't recognise the project as a repository at all. They've been moved back
into `.git/`, and your history (2 commits) is intact.

Everyday commands:

```powershell
git status
```
shows what changed since the last commit.

```powershell
git diff
```
shows the exact line changes.

```powershell
git add main.cpp README.md LEARNING_GUIDE.md
```
stages files for the next commit.

```powershell
git commit -m "Describe what you changed"
```
saves a snapshot.

```powershell
git push
```
uploads your commits to GitHub.

---

## 8. What was fixed in this pass

The three algorithms themselves were **correct**. Their results match the
textbook answers for this request string (LRU 8, LFU 9, FIFO 5 hits). The
problems were around them:

| # | Problem | Fix |
|---|---------|-----|
| 1 | Git's internal files were spread across the project folder, so git couldn't see the repository | moved them back into `.git/` |
| 2 | On Linux/macOS, `std::system()` returns an encoded "wait status", not the plain exit code, so the demo misreported how the child ended (e.g. a normal exit code 1 shows as 256), and couldn't tell "didn't start" apart from "crashed" | decode it with `WIFEXITED`/`WEXITSTATUS`/`WIFSIGNALED`; report launch failures separately |
| 3 | `main.cpp` used `std::ref` without including `<functional>` (it only compiled by luck, via another header) | added `#include <functional>` |
| 4 | Hardening: the Windows child-process command now gets an extra pair of outer quotes, the standard way to keep `cmd.exe` from mangling a quoted path | done |
| 5 | README sample output didn't match the real output format | replaced with the real format plus a summary table |
| 6 | README wrongly called the LFU-vs-LRU example "Belady's anomaly" | corrected (Belady's anomaly is FIFO getting *more* misses with *more* capacity) |

---

## 9. A learning path (suggested exercises)

Do these in order. Each takes 15–60 minutes.

1. **Trace by hand.** Do the FIFO table from section 5 on paper. Then try LFU
   for the first 8 requests.
2. **Change the inputs.** In `main.cpp`, change `capacity` to 4, rebuild and
   see how the hit rates change. Try a request list like
   `1,2,3,4,1,2,3,4,...` with capacity 3. Why does LRU score 0%?
3. **Add printing.** Add `std::cout << "evicting " << victim << "\n";` in
   `LRUCache::evict()` and compare the output to the table in section 5.
4. **Add a policy.** Create `random_cache.h/.cpp` that evicts a random key.
   Copy FIFO's structure, inherit from `CachePolicy`, add it to `main.cpp` and
   to the build command.
5. **Write LRU from memory.** Close the file and rewrite `LRUCache` from
   scratch. This is a very common interview question ("LeetCode 146: LRU
   Cache").
6. **Read `EMBEDDED_INTERVIEW_PREP.md`** once the above feels comfortable.

---

## 10. Glossary

| Term | Meaning |
|------|---------|
| **Cache** | small fast storage holding copies of frequently used data |
| **Hit / Miss** | requested item was / wasn't already in the cache |
| **Eviction** | removing an item to make room |
| **Capacity** | maximum number of items the cache holds |
| **Hit rate** | hits ÷ total requests × 100% |
| **Compiler** | turns source code into a runnable program |
| **Header file (.h)** | declares what exists; included by other files |
| **Class / Object** | blueprint / an actual instance built from it |
| **Interface** | a class that only lists required functions (`= 0`) |
| **Strategy pattern** | swapping behaviour by plugging in different classes behind one interface |
| **Template** | code written once that works for many types |
| **Iterator** | a bookmark pointing to an element in a container |
| **O(1) / O(n)** | constant time / time grows with the number of items |
| **Thread** | an independent line of execution inside a program |
| **Data race** | two threads touching the same data at once, at least one writing |
| **Mutex** | a lock that lets only one thread at a time into a section of code |
| **Undefined behaviour (UB)** | code whose result C++ doesn't define: may crash, may look fine |
| **Git / commit / remote** | version control / a saved snapshot / a copy hosted elsewhere (GitHub) |
