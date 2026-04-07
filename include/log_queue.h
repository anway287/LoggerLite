#pragma once
#include "log_message.h"
#include <queue>
#include <pthread.h>
#include <cstddef>

// Thread-safe bounded FIFO queue backed by pthreads mutex + condvars.
// Used as the client-side output queue to absorb bursts and decouple
// the application threads from the network sender thread.
class LogQueue {
public:
    explicit LogQueue(size_t capacity = 8192);
    ~LogQueue();

    // push: returns false on timeout or after stop() is called.
    // timeout_ms < 0 → block indefinitely.
    bool push(const LogMessage& msg, int timeout_ms = -1);

    // pop: returns false on timeout or when stopped & empty.
    bool pop(LogMessage& out, int timeout_ms = -1);

    size_t size()  const;
    bool   empty() const;
    bool   full()  const;

    // Unblock all waiting threads; subsequent push/pop return false.
    void stop();

private:
    static struct timespec deadline(int ms);

    std::queue<LogMessage> buf_;
    size_t                 cap_;
    bool                   stopped_ = false;
    mutable pthread_mutex_t mtx_;
    pthread_cond_t          not_full_;
    pthread_cond_t          not_empty_;
};
