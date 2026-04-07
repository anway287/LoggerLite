#include "log_queue.h"
#include <cerrno>
#include <ctime>

// Build an absolute deadline from now + ms milliseconds.
struct timespec LogQueue::deadline(int ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec  += ms / 1000;
    ts.tv_nsec += static_cast<long>(ms % 1000) * 1'000'000L;
    if (ts.tv_nsec >= 1'000'000'000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1'000'000'000L;
    }
    return ts;
}

LogQueue::LogQueue(size_t capacity) : cap_(capacity) {
    pthread_mutex_init(&mtx_,      nullptr);
    pthread_cond_init (&not_full_,  nullptr);
    pthread_cond_init (&not_empty_, nullptr);
}

LogQueue::~LogQueue() {
    stop();
    pthread_cond_destroy (&not_empty_);
    pthread_cond_destroy (&not_full_);
    pthread_mutex_destroy(&mtx_);
}

void LogQueue::stop() {
    pthread_mutex_lock(&mtx_);
    stopped_ = true;
    pthread_cond_broadcast(&not_full_);
    pthread_cond_broadcast(&not_empty_);
    pthread_mutex_unlock(&mtx_);
}

bool LogQueue::push(const LogMessage& msg, int timeout_ms) {
    pthread_mutex_lock(&mtx_);
    while (buf_.size() >= cap_ && !stopped_) {
        if (timeout_ms < 0) {
            pthread_cond_wait(&not_full_, &mtx_);
        } else if (timeout_ms == 0) {
            pthread_mutex_unlock(&mtx_);
            return false;
        } else {
            struct timespec ts = deadline(timeout_ms);
            int rc = pthread_cond_timedwait(&not_full_, &mtx_, &ts);
            if (rc == ETIMEDOUT) { pthread_mutex_unlock(&mtx_); return false; }
        }
    }
    if (stopped_) { pthread_mutex_unlock(&mtx_); return false; }

    buf_.push(msg);
    pthread_cond_signal(&not_empty_);
    pthread_mutex_unlock(&mtx_);
    return true;
}

bool LogQueue::pop(LogMessage& out, int timeout_ms) {
    pthread_mutex_lock(&mtx_);
    while (buf_.empty() && !stopped_) {
        if (timeout_ms < 0) {
            pthread_cond_wait(&not_empty_, &mtx_);
        } else if (timeout_ms == 0) {
            pthread_mutex_unlock(&mtx_);
            return false;
        } else {
            struct timespec ts = deadline(timeout_ms);
            int rc = pthread_cond_timedwait(&not_empty_, &mtx_, &ts);
            if (rc == ETIMEDOUT) { pthread_mutex_unlock(&mtx_); return false; }
        }
    }
    if (buf_.empty()) { pthread_mutex_unlock(&mtx_); return false; }

    out = buf_.front();
    buf_.pop();
    pthread_cond_signal(&not_full_);
    pthread_mutex_unlock(&mtx_);
    return true;
}

size_t LogQueue::size() const {
    pthread_mutex_lock(&mtx_);
    size_t s = buf_.size();
    pthread_mutex_unlock(&mtx_);
    return s;
}

bool LogQueue::empty() const { return size() == 0; }

bool LogQueue::full() const {
    pthread_mutex_lock(&mtx_);
    bool f = buf_.size() >= cap_;
    pthread_mutex_unlock(&mtx_);
    return f;
}
