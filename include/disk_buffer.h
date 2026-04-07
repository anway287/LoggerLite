#pragma once
#include "log_message.h"
#include <string>
#include <vector>
#include <pthread.h>

// Append-only disk spool for resilient log delivery.
// When the client loses its TCP connection the sender thread calls append()
// instead of dropping messages. On reconnect, drain() recovers all spooled
// messages (and clears the spool file) so they can be retransmitted.
class DiskBuffer {
public:
    explicit DiskBuffer(const std::string& path);
    ~DiskBuffer();

    void append(const LogMessage& msg);

    // Read all spooled messages and truncate the spool file atomically.
    std::vector<LogMessage> drain();

    bool has_pending() const;

private:
    std::string             path_;
    mutable pthread_mutex_t mtx_;
};
