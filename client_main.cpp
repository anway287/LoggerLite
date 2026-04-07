#include "log_client.h"
#include <iostream>
#include <cstdlib>
#include <csignal>
#include <unistd.h>

static LogClient* g_client = nullptr;

static void sig_handler(int) {
    std::cout << "\n[LogClient] Flushing and stopping...\n";
    if (g_client) g_client->flush_and_stop();
    std::exit(0);
}

static LogLevel parse_level(const std::string& s) {
    if (s == "DEBUG") return LogLevel::DEBUG;
    if (s == "WARN")  return LogLevel::WARN;
    if (s == "ERROR") return LogLevel::ERROR;
    if (s == "FATAL") return LogLevel::FATAL;
    return LogLevel::INFO;
}

int main(int argc, char* argv[]) {
    std::string host      = "127.0.0.1";
    uint16_t    port      = 9000;
    std::string node_id   = "node-1";
    std::string disk_path = "client_spool.log";

    if (argc > 1) host      = argv[1];
    if (argc > 2) port      = static_cast<uint16_t>(std::atoi(argv[2]));
    if (argc > 3) node_id   = argv[3];
    if (argc > 4) disk_path = argv[4];

    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT,  sig_handler);
    std::signal(SIGTERM, sig_handler);

    LogClient client(node_id, host, port, disk_path);
    g_client = &client;

    std::cout << "LoggerLite client [" << node_id << "]\n"
              << "  server : " << host << ':' << port << '\n'
              << "  spool  : " << disk_path << '\n'
              << "  usage  : LEVEL message  (e.g. \"INFO hello\")\n"
              << "  levels : DEBUG INFO WARN ERROR FATAL\n"
              << "  Ctrl+C to flush and quit\n\n";

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;

        size_t sp       = line.find(' ');
        std::string lvl_s = (sp == std::string::npos) ? line : line.substr(0, sp);
        std::string text  = (sp == std::string::npos) ? ""   : line.substr(sp + 1);

        // If first token isn't a recognised level, treat the whole line as INFO.
        bool has_level = (lvl_s == "DEBUG" || lvl_s == "INFO" || lvl_s == "WARN"
                          || lvl_s == "ERROR" || lvl_s == "FATAL");
        if (!has_level) {
            text  = line;
            lvl_s = "INFO";
        }

        client.log(parse_level(lvl_s), text);
    }

    return 0;
}
