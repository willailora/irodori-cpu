#include "parallel.h"

#include <stdexcept>
#include <windows.h>

namespace irodori {

namespace {

struct Work {
    void (*run)(void *);
    void * context;
};

void CALLBACK process(PTP_CALLBACK_INSTANCE, void * data, PTP_WORK) {
    const auto & work = *static_cast<const Work *>(data);
    work.run(work.context);
}

}  // namespace

void run_workers(int workers, void (*run)(void *), void * context) {
    Work work{run, context};
    PTP_WORK task = CreateThreadpoolWork(process, &work, nullptr);
    if (!task) throw std::runtime_error("cannot create a thread pool task");
    for (int i = 1; i < workers; i++) SubmitThreadpoolWork(task);
    run(context);
    WaitForThreadpoolWorkCallbacks(task, FALSE);
    CloseThreadpoolWork(task);
}

}  // namespace irodori
