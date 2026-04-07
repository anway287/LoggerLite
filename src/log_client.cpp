#include "log_client.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <iostream>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static bool send_all(int fd, const void* buf, size_t len) {
    const char* p = static_cast<const char*>(buf);
    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n <= 0) return false;
        p   += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

bool LogClient::send_frame(int fd, const std::string& data) {
    uint32_t net_len = htonl(static_cast<uint32_t>(data.size()));
    return send_all(fd, &net_len, 4) && send_all(fd, data.data(), data.size());
}

LogClient::LogClient(const std::string& node_id,
                     const std::string& host,
                     uint16_t           port,
                     const std::string& disk_path)
    : node_id_(node_id), host_(host), port_(port), queue_(8192)
{
    pthread_mutex_init(&sock_mtx_, nullptr);
    if (!disk_path.empty())
        disk_buf_ = std::make_unique<DiskBuffer>(disk_path);

    pthread_create(&sender_tid_, nullptr, sender_fn, this);
}

LogClient::~LogClient() {
    flush_and_stop();
    pthread_mutex_destroy(&sock_mtx_);
}

void LogClient::log(LogLevel level, const std::string& text) {
    LogMessage msg;
    msg.level     = level;
    msg.timestamp = std::time(nullptr);
    msg.node_id   = node_id_;
    msg.text      = text;

    // Non-blocking push; if the queue is full, spill directly to disk.
    if (!queue_.push(msg, 0)) {
        if (disk_buf_) {
            disk_buf_->append(msg);
        } else {
            std::cerr << "[LogClient:" << node_id_
                      << "] Output queue full — message dropped\n";
        }
    }
}

void LogClient::flush_and_stop() {
    if (stop_flag_.exchange(true)) return;  // idempotent
    queue_.stop();
    pthread_join(sender_tid_, nullptr);
    disconnect();
}

void* LogClient::sender_fn(void* arg) {
    static_cast<LogClient*>(arg)->run_sender();
    return nullptr;
}

bool LogClient::connect_to_server() {
    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    std::string port_str = std::to_string(port_);

    if (getaddrinfo(host_.c_str(), port_str.c_str(), &hints, &res) != 0)
        return false;

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return false; }

#ifdef SO_NOSIGPIPE
    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof(opt));
#endif

    if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        ::close(fd);
        freeaddrinfo(res);
        return false;
    }
    freeaddrinfo(res);

    pthread_mutex_lock(&sock_mtx_);
    sock_fd_   = fd;
    connected_ = true;
    pthread_mutex_unlock(&sock_mtx_);

    std::cout << "[LogClient:" << node_id_ << "] Connected to "
              << host_ << ':' << port_ << '\n';
    return true;
}

void LogClient::disconnect() {
    pthread_mutex_lock(&sock_mtx_);
    if (sock_fd_ >= 0) {
        ::close(sock_fd_);
        sock_fd_   = -1;
        connected_ = false;
    }
    pthread_mutex_unlock(&sock_mtx_);
}

bool LogClient::send_message(const LogMessage& msg) {
    pthread_mutex_lock(&sock_mtx_);
    int fd = sock_fd_;
    pthread_mutex_unlock(&sock_mtx_);
    if (fd < 0) return false;
    return send_frame(fd, msg.serialize());
}

void LogClient::run_sender() {
    // --- Startup recovery: retransmit any messages left from a previous run ---
    if (disk_buf_ && disk_buf_->has_pending()) {
        std::cout << "[LogClient:" << node_id_
                  << "] Recovering spooled messages from disk...\n";
        if (connect_to_server()) {
            for (const auto& m : disk_buf_->drain()) {
                if (!send_message(m)) {
                    disk_buf_->append(m);  // re-spool on failure
                    disconnect();
                    break;
                }
            }
        }
    }

    // --- Main send loop ---
    while (!stop_flag_) {
        // (Re)connect if needed — back-off 1 s between retries.
        if (!connected_) {
            if (!connect_to_server()) {
                struct timespec ts{1, 0};
                nanosleep(&ts, nullptr);
                continue;
            }
            // Drain disk spool after reconnect.
            if (disk_buf_ && disk_buf_->has_pending()) {
                for (const auto& m : disk_buf_->drain()) {
                    if (!send_message(m)) {
                        disk_buf_->append(m);
                        disconnect();
                        break;
                    }
                }
            }
        }

        LogMessage msg;
        // Poll with 200 ms timeout so we regularly check stop_flag_.
        if (!queue_.pop(msg, 200)) continue;

        if (!send_message(msg)) {
            disconnect();
            // Spool the unsent message so it isn't lost.
            if (disk_buf_) disk_buf_->append(msg);
            else           queue_.push(msg, 0);  // best-effort re-enqueue
        }
    }

    // --- Shutdown: persist anything still in the queue to disk ---
    if (disk_buf_) {
        LogMessage msg;
        while (queue_.pop(msg, 0)) {
            if (!connected_ || !send_message(msg))
                disk_buf_->append(msg);
        }
    }
}
