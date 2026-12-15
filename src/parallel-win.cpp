#include "parallel.h"

#include <atomic>
#include <stdexcept>
#include <windows.h>

namespace irodori {

namespace {

thread_local bool running = false;

struct Work {
    void (*run)(void *);
    void * context;
};

void CALLBACK process(PTP_CALLBACK_INSTANCE, void * data, PTP_WORK) {
    const auto & work = *static_cast<const Work *>(data);
    work.run(work.context);
}

}  // namespace

bool in_parallel() { return running; }

void run_parallel(int64_t n, int workers, void (*call)(void *, int64_t), void * ctx) {
    std::atomic<int64_t> next{0};
    auto run = [&] {
        running = true;
        for (int64_t i; (i = next.fetch_add(1, std::memory_order_relaxed)) < n;) call(ctx, i);
        running = false;
    };
    Work work{[](void * context) { (*static_cast<decltype(run) *>(context))(); }, &run};
    PTP_WORK task = CreateThreadpoolWork(process, &work, nullptr);
    if (!task) throw std::runtime_error("cannot create a thread pool task");
    for (int i = 1; i < workers; i++) SubmitThreadpoolWork(task);
    run();
    WaitForThreadpoolWorkCallbacks(task, FALSE);
    CloseThreadpoolWork(task);
}

}  // namespace irodori
