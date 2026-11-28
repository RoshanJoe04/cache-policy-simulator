#include <chrono>
#include <cstdlib>
#include <functional>  // std::ref
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "cache_policy.h"
#include "fifo_cache.h"
#include "lfu_cache.h"
#include "lru_cache.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

// Run one policy over the request stream and print its report. Templated so
// the driver can read each concrete class's evictions() without growing the
// base interface; the access/insert logic itself stays behind the Strategy
// pointer-free interface (compiler resolves the concrete type at compile time).
template <typename Policy>
void run_policy(const std::vector<int>& requests, Policy& policy) {
    std::size_t hits = 0;
    for (int key : requests) {
        if (policy.access(key)) {
            ++hits;
        } else {
            policy.insert(key);
        }
    }

    const std::size_t total = requests.size();
    const std::size_t misses = total - hits;
    const double hit_rate = total == 0 ? 0.0 : 100.0 * static_cast<double>(hits) / total;

    std::cout << "Policy    : " << policy.name() << "\n"
              << "Hits      : " << hits << "\n"
              << "Misses    : " << misses << "\n"
              << "Evictions : " << policy.evictions() << "\n"
              << "Total req : " << total << "\n"
              << "Hit rate  : " << std::fixed << std::setprecision(1) << hit_rate << "%\n"
              << std::string(30, '-') << "\n";
}

// Worker for the thread-safety demo: hammer access/insert on a shared policy.
// Every miss inserts, and the capacity is tiny, so the cache constantly thrashes
// and the check-then-act race window is maximally wide.
void worker(LRUCachePolicy& cache, int seed, int iters, int key_lo, int key_hi,
            std::size_t& hits_out) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dist(key_lo, key_hi);
    std::size_t hits = 0;
    for (int i = 0; i < iters; ++i) {
        const int key = dist(rng);
        if (cache.access(key))
            ++hits;
        else
            cache.insert(key);
    }
    hits_out = hits;
}

// Same workload against the RAW, unsynchronized LRUCache -- to demonstrate the
// race the mutex prevents. This is undefined behaviour; it may print a capacity
// violation or may crash outright. That is the point.
void worker_unsafe(LRUCache& cache, int seed, int iters, int key_lo, int key_hi) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dist(key_lo, key_hi);
    for (int i = 0; i < iters; ++i) {
        const int key = dist(rng);
        if (!cache.get(key))
            cache.put(key);
    }
}

// Runs the raw (unsynchronized) LRUCache under multithreaded stress. This is
// only invoked as the child of a "--unsafe" self-spawn, because touching the
// shared list/map from several threads is undefined behaviour and typically
// aborts the process via heap corruption -- which would also kill the parent's
// output. Isolating it lets the parent always complete and report the outcome.
// Result is printed on std::cerr (unbuffered) so it survives a crash.
void unsafe_stress(int cap) {
    constexpr int kThreads = 4;
    constexpr int kIters = 50000;
    LRUCache raw(cap);
    std::vector<std::thread> pool;
    for (int t = 0; t < kThreads; ++t)
        pool.emplace_back(worker_unsafe, std::ref(raw), t + 1, kIters, 0, 100);
    for (std::thread& th : pool)
        th.join();
    std::cerr << "child survived; final size=" << raw.size()
              << " (cap " << cap << ")\n";
}

struct ChildResult {
    bool launched = false;
    bool timed_out = false;
    int code = 0;  // exit code; on POSIX, negative = killed by that signal
};

// Re-runs this executable with "--unsafe" WITHOUT going through a shell (so
// no quoting/injection issues with unusual paths) and kills it if it has not
// finished within timeout_ms: a corrupted std::list can make the child spin
// forever instead of crashing, which used to hang the whole demo.
ChildResult run_unsafe_child(const char* exe_path, int timeout_ms) {
    ChildResult r;
#ifdef _WIN32
    (void)exe_path;
    char self[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, self, MAX_PATH);
    if (n == 0 || n == MAX_PATH)
        return r;
    std::string cmdline = std::string("\"") + self + "\" --unsafe";
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(self, &cmdline[0], nullptr, nullptr, FALSE, 0, nullptr,
                        nullptr, &si, &pi))
        return r;
    r.launched = true;
    if (WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeout_ms)) ==
        WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
        r.timed_out = true;
    }
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    r.code = static_cast<int>(exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
#else
    std::cout << std::flush;  // don't duplicate buffered output into the child
    const pid_t pid = fork();
    if (pid < 0)
        return r;
    if (pid == 0) {
        char flag[] = "--unsafe";
        char* args[] = {const_cast<char*>(exe_path), flag, nullptr};
        execv("/proc/self/exe", args);  // Linux: exact binary, any argv[0]
        execvp(exe_path, args);         // elsewhere: fall back to argv[0]
        _exit(127);
    }
    int status = 0;
    pid_t done = 0;
    for (int waited = 0; waited < timeout_ms; waited += 20) {
        done = waitpid(pid, &status, WNOHANG);
        if (done != 0)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (done == 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        r.launched = true;
        r.timed_out = true;
        return r;
    }
    if (done < 0)
        return r;
    if (WIFEXITED(status)) {
        r.code = WEXITSTATUS(status);
        r.launched = r.code != 127;  // 127 = exec failed
    } else if (WIFSIGNALED(status)) {
        r.launched = true;
        r.code = -WTERMSIG(status);
    }
#endif
    return r;
}

void demo_thread_safety(const char* exe_path) {
    std::cout << "\n=== Thread-safety demo (LRU) ===\n" << std::flush;

    // Safe path, in-process and reliable: one mutex-protected policy shared by
    // all threads. The capacity invariant (size <= cap) must hold.
    constexpr int kThreads = 4;
    constexpr int kIters = 50000;
    constexpr int kCap = 2;  // tiny cache => wide check-then-act race window
    {
        LRUCachePolicy safe(kCap);
        std::vector<std::thread> pool;
        std::vector<std::size_t> hits(kThreads, 0);
        for (int t = 0; t < kThreads; ++t)
            pool.emplace_back(worker, std::ref(safe), t + 1, kIters, 0, 100,
                              std::ref(hits[t]));
        for (std::thread& th : pool)
            th.join();

        std::size_t total = 0;
        for (std::size_t h : hits)
            total += h;
        const int size = safe.size();
        std::cout << "safe  : size=" << size << " (cap " << kCap
                  << ") hits=" << total << " evictions=" << safe.evictions()
                  << (size <= kCap ? "  -> invariant holds\n"
                                     : "  -> INVARIANT BROKEN\n")
                  << std::flush;
    }

    // Unsafe path: the identical workload against the raw LRUCache, in a child
    // so the parent never dies. Concurrent access is UB; expect a crash (or,
    // occasionally, a "survived" run that still produced a wrong result).
    std::cout << "unsafe: spawning child with the raw (unsynchronized) LRUCache...\n"
              << std::flush;
    const ChildResult r = run_unsafe_child(exe_path, /*timeout_ms=*/10000);

    if (!r.launched)
        std::cout << "  -> could not launch the child process\n";
    else if (r.timed_out)
        std::cout << "  -> child hung and was killed after 10 s: the corrupted "
                     "list/map sent it into an endless loop. This is the data "
                     "race the mutex prevents.\n";
    else if (r.code == 0)
        std::cout << "  -> child finished without crashing (still UB; nondeterministic)\n";
    else
        std::cout << "  -> child terminated abnormally (exit code " << r.code
                  << "): concurrent mutation corrupted the list/map. This is the "
                     "data race the mutex prevents.\n";
    std::cout << std::flush;
}

}  // namespace

int main(int argc, char** argv) {
    // Child mode for the thread-safety demo (see demo_thread_safety).
    if (argc > 1 && std::string(argv[1]) == "--unsafe") {
#ifdef _WIN32
        // A crash here is expected; don't let Windows Error Reporting open a
        // "stopped working" dialog that blocks the parent until dismissed.
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
        unsafe_stress(/*cap=*/2);
        return 0;
    }

    const int capacity = 3;
    // Classic OS page-replacement request string (also used in the LFU/FIFO/LRU
    // textbooks); nice because the three policies score differently.
    const std::vector<int> requests = {
        7, 0, 1, 2, 0, 3, 0, 4, 2, 3,
        0, 3, 2, 1, 2, 0, 1, 7, 0, 1};

    std::cout << "Capacity  : " << capacity << "\n"
              << "Requests  : " << requests.size() << "\n\n";

    LRUCachePolicy lru(capacity);
    LFUCachePolicy lfu(capacity);
    FIFOCachePolicy fifo(capacity);

    run_policy(requests, lru);
    run_policy(requests, lfu);
    run_policy(requests, fifo);

    demo_thread_safety(argv[0]);
    return 0;
}
