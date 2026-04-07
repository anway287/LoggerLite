#pragma once
#include <string>
#include <ctime>

enum class LogLevel : int {
    DEBUG = 0,
    INFO  = 1,
    WARN  = 2,
    ERROR = 3,
    FATAL = 4
};

// A single structured log record — serializable for wire/disk transport.
struct LogMessage {
    LogLevel    level     = LogLevel::INFO;
    time_t      timestamp = 0;
    std::string node_id;
    std::string text;

    // Wire format: "LEVEL|TIMESTAMP|NODE_ID|TEXT"
    // TEXT may contain '|'; only the first three delimiters are significant.
    std::string       serialize()                    const;
    static LogMessage deserialize(const std::string& s);
    static const char* level_str(LogLevel lvl);
};
