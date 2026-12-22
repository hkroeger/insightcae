#include "insightthread.h"

namespace insight {

Thread::Thread()
{}


Thread::~Thread()
{
    if (thread_.joinable())
    {
        // join() is an interruption point: an interrupt of the
        // calling thread must not throw from this destructor
        // (it might be called during stack unwinding => std::terminate)
        boost::this_thread::disable_interruption di;
        thread_.join();
    }
}

void Thread::interrupt()
{
    thread_.interrupt();
}


/**
   * @brief join
   * join thread and rethrow any exception, if there was no handler set
   * @return
   */
void Thread::join()
{
    thread_.join();
    if (exception_) std::rethrow_exception(exception_);
}

} // namespace insight
