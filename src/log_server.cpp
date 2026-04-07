#include "log_server.h"
#include "log_message.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iostream>
#include <stdexcept>

// Portable send without SIGPIPE (macOS lacks MSG_NOSIGNAL).
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static bool recv_all(int fd, void* buf, size_t len) {
    char* p = static_cast<char*>(buf);
    while (len > 0) {
        ssize_t n = recv(fd, p, len, MSG_WAITALL);
        if (n <= 0) return false;
        p   += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

// Length-prefixed frame: 4-byte big-endian length + payload bytes.
bool LogServer::recv_frame(int fd, std::string& out) {
    uint32_t net_len = 0;
    if (!recv_all(fd, &net_len, 4)) return false;
    uint32_t len = ntohl(net_len);
    if (len == 0 || len > 1'048'576u) return false;  // sanity: max 1 MiB
    out.resize(len);
    return recv_all(fd, &out[0], len);
}

LogServer::LogServer(uint16_t port, const std::string& log_file)
    : port_(port), log_file_(log_file)
{
    pthread_mutex_init(&log_mtx_,     nullptr);
    pthread_mutex_init(&threads_mtx_, nullptr);
}

LogServer::~LogServer() {
    stop();
    pthread_mutex_destroy(&log_mtx_);
    pthread_mutex_destroy(&threads_mtx_);
}

void LogServer::start() {
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0)
        throw std::runtime_error("socket() failed: " + std::string(strerror(errno)));

    int opt = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#ifdef SO_NOSIGPIPE
    setsockopt(listen_fd_, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof(opt));
#endif

    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port        = htons(port_);

    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind() failed: " + std::string(strerror(errno)));

    if (listen(listen_fd_, 128) < 0)
        throw std::runtime_error("listen() failed");

    running_ = true;
    std::cout << "[LogServer] Listening on :" << port_
              << "  →  " << log_file_ << '\n';

    while (running_) {
        sockaddr_in client_addr{};
        socklen_t   client_len = sizeof(client_addr);
        int cfd = accept(listen_fd_,
                         reinterpret_cast<sockaddr*>(&client_addr),
                         &client_len);
        if (cfd < 0) {
            if (running_) std::perror("[LogServer] accept");
            break;
        }

        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, ip, sizeof(ip));
        std::cout << "[LogServer] Client connected: " << ip << '\n';

        auto* ctx = new ClientCtx{cfd, this};
        pthread_t tid;
        pthread_create(&tid, nullptr, client_thread_fn, ctx);
        pthread_detach(tid);

        pthread_mutex_lock(&threads_mtx_);
        client_threads_.push_back(tid);
        pthread_mutex_unlock(&threads_mtx_);
    }
}

void LogServer::stop() {
    running_ = false;
    if (listen_fd_ >= 0) {
        ::shutdown(listen_fd_, SHUT_RDWR);
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
}

void* LogServer::client_thread_fn(void* arg) {
    auto* ctx = static_cast<ClientCtx*>(arg);
    ctx->server->handle_client(ctx->fd);
    delete ctx;
    return nullptr;
}

void LogServer::handle_client(int fd) {
    std::string frame;
    while (recv_frame(fd, frame)) {
        try {
            LogMessage msg = LogMessage::deserialize(frame);

            char tbuf[32];
            struct tm tm_info{};
            localtime_r(&msg.timestamp, &tm_info);
            strftime(tbuf, sizeof(tbuf), "%Y-%m-%d %H:%M:%S", &tm_info);

            char line[4096];
            snprintf(line, sizeof(line), "[%s] [%s] [%-16s] %s\n",
                     tbuf,
                     LogMessage::level_str(msg.level),
                     msg.node_id.c_str(),
                     msg.text.c_str());

            write_log(line);
            std::cout << line;  // echo to server stdout
        } catch (const std::exception& e) {
            std::cerr << "[LogServer] Parse error: " << e.what() << '\n';
        }
    }
    ::close(fd);
    std::cout << "[LogServer] Client disconnected\n";
}

void LogServer::write_log(const std::string& formatted_line) {
    pthread_mutex_lock(&log_mtx_);
    std::ofstream f(log_file_, std::ios::app);
    if (f) f << formatted_line;
    pthread_mutex_unlock(&log_mtx_);
}
