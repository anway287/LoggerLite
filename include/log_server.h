#pragma once
#include <string>
#include <vector>
#include <atomic>
#include <pthread.h>
#include <cstdint>

// TCP log server.
// Each connecting client gets its own pthread. All received log lines are
// appended to a shared log file under a mutex, ensuring consistent ordering
// from concurrent multi-node streams.
class LogServer {
public:
    LogServer(uint16_t port, const std::string& log_file);
    ~LogServer();

    void start();  // blocking accept loop; returns after stop() is called
    void stop();   // signal the accept loop to exit (safe from signal handler)

private:
    struct ClientCtx {
        int        fd;
        LogServer* server;
    };

    static void* client_thread_fn(void* arg);
    void         handle_client(int fd);
    void         write_log(const std::string& formatted_line);

    // Length-prefixed framing: 4-byte big-endian length followed by payload.
    static bool recv_frame(int fd, std::string& out);

    uint16_t          port_;
    std::string       log_file_;
    int               listen_fd_ = -1;
    std::atomic<bool> running_{false};
    pthread_mutex_t   log_mtx_;
    pthread_mutex_t   threads_mtx_;
    std::vector<pthread_t> client_threads_;
};
