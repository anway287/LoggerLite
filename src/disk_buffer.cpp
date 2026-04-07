#include "disk_buffer.h"
#include <fstream>

DiskBuffer::DiskBuffer(const std::string& path) : path_(path) {
    pthread_mutex_init(&mtx_, nullptr);
}

DiskBuffer::~DiskBuffer() {
    pthread_mutex_destroy(&mtx_);
}

void DiskBuffer::append(const LogMessage& msg) {
    pthread_mutex_lock(&mtx_);
    std::ofstream f(path_, std::ios::app);
    if (f) f << msg.serialize() << '\n';
    pthread_mutex_unlock(&mtx_);
}

std::vector<LogMessage> DiskBuffer::drain() {
    pthread_mutex_lock(&mtx_);
    std::vector<LogMessage> result;
    {
        std::ifstream f(path_);
        std::string line;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            try { result.push_back(LogMessage::deserialize(line)); }
            catch (...) { /* skip corrupt lines */ }
        }
    }
    // Truncate the spool file after a successful read.
    std::ofstream f(path_, std::ios::trunc);
    pthread_mutex_unlock(&mtx_);
    return result;
}

bool DiskBuffer::has_pending() const {
    pthread_mutex_lock(&mtx_);
    std::ifstream f(path_);
    bool has = f && f.peek() != std::ifstream::traits_type::eof();
    pthread_mutex_unlock(&mtx_);
    return has;
}
