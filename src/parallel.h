// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "kernels.h"

namespace irodori {

#ifdef _WIN32
void run_workers(int workers, void (*run)(void *), void * context);
inline thread_local bool in_parallel_loop = false;
#endif

/** Runs fn(i) for i in [0, n), the items taken in turn by threads() threads. */
template <typename F> void parallel_for(int64_t n, F && fn) {
    const int workers = (int) std::min<int64_t>(threads(), n);
#ifdef _WIN32
    // A decoder tile already owns a worker. Its kernels must not submit more work and wait for it.
    if (workers <= 1 || in_parallel_loop) {
#else
    if (workers <= 1) {
#endif
        for (int64_t i = 0; i < n; i++) fn(i);
        return;
    }
    std::atomic<int64_t> next{0};
    auto work = [&] {
#ifdef _WIN32
        struct Scope {
            Scope() { in_parallel_loop = true; }
            ~Scope() { in_parallel_loop = false; }
        } scope;
#endif
        for (int64_t i; (i = next.fetch_add(1)) < n;) fn(i);
    };
#ifdef _WIN32
    run_workers(workers, [](void * context) { (*static_cast<decltype(work) *>(context))(); }, &work);
#else
    std::vector<std::thread> pool;
    for (int w = 1; w < workers; w++) pool.emplace_back(work);
    work();
    for (std::thread & t : pool) t.join();
#endif
}

}  // namespace irodori
