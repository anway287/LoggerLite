#pragma once
#include "log_message.h"
#include "log_queue.h"
#include "disk_buffer.h"
#include <string>
#include <atomic>
#include <memory>
#include <pthread.h>
#include <cstdint>

// Resilient TCP log client.
//
// Resilience model:
//  1. Application threads enqueue via log() — never blocked by the network.
//  2. A dedicated sender pthread drains the queue and ships to the server.
//  3. On disconnect the sender spools messages to disk (DiskBuffer).
//  4. On reconnect, disk messages are recovered and retransmitted first.
//  5. On shutdown (flush_and_stop), any remaining in-memory messages are
//     also persisted to disk so no records are lost.
class LogClient {
public:
    // disk_buffer_path: if empty, disk spooling is disabled (messages may be
    // lost while disconnected if the in-memory queue overflows).
    LogClient(const std::string& node_id,
              const std::string& server_host,
              uint16_t           server_port,
              const std::string& disk_buffer_path = "");
    ~LogClient();

    void log(LogLevel level, const std::string& text);
    void flush_and_stop();

    void debug(const std::string& t) { log(LogLevel::DEBUG, t); }
    void info (const std::string& t) { log(LogLevel::INFO,  t); }
    void warn (const std::string& t) { log(LogLevel::WARN,  t); }
    void error(const std::string& t) { log(LogLevel::ERROR, t); }
    void fatal(const std::string& t) { log(LogLevel::FATAL, t); }

    bool connected() const { return connected_.load(); }

private:
    static void* sender_fn(void* arg);
    void         run_sender();
    bool         connect_to_server();
    void         disconnect();
    bool         send_message(const LogMessage& msg);
    static bool  send_frame(int fd, const std::string& data);

    std::string                 node_id_;
    std::string                 host_;
    uint16_t                    port_;
    int                         sock_fd_ = -1;
    pthread_mutex_t             sock_mtx_;
    LogQueue                    queue_;
    std::unique_ptr<DiskBuffer> disk_buf_;
    pthread_t                   sender_tid_{};
    std::atomic<bool>           stop_flag_{false};
    std::atomic<bool>           connected_{false};
};
