#include "log_message.h"
#include <sstream>
#include <stdexcept>

const char* LogMessage::level_str(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::DEBUG: return "DEBUG";
        case LogLevel::INFO:  return "INFO ";
        case LogLevel::WARN:  return "WARN ";
        case LogLevel::ERROR: return "ERROR";
        case LogLevel::FATAL: return "FATAL";
    }
    return "?????";
}

std::string LogMessage::serialize() const {
    std::ostringstream oss;
    oss << static_cast<int>(level) << '|'
        << static_cast<long>(timestamp) << '|'
        << node_id << '|'
        << text;
    return oss.str();
}

LogMessage LogMessage::deserialize(const std::string& s) {
    // Split on the first three '|' only; TEXT may contain '|' freely.
    size_t p1 = s.find('|');
    size_t p2 = (p1 != std::string::npos) ? s.find('|', p1 + 1) : std::string::npos;
    size_t p3 = (p2 != std::string::npos) ? s.find('|', p2 + 1) : std::string::npos;

    if (p1 == std::string::npos || p2 == std::string::npos || p3 == std::string::npos)
        throw std::runtime_error("Malformed log message: " + s);

    LogMessage msg;
    msg.level     = static_cast<LogLevel>(std::stoi(s.substr(0, p1)));
    msg.timestamp = static_cast<time_t>(std::stol(s.substr(p1 + 1, p2 - p1 - 1)));
    msg.node_id   = s.substr(p2 + 1, p3 - p2 - 1);
    msg.text      = s.substr(p3 + 1);
    return msg;
}
