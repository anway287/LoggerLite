#include "log_server.h"
#include <iostream>
#include <csignal>
#include <cstdlib>

static LogServer* g_server = nullptr;

static void sig_handler(int) {
    std::cout << "\n[LogServer] Shutting down...\n";
    if (g_server) g_server->stop();
}

int main(int argc, char* argv[]) {
    uint16_t    port     = 9000;
    std::string log_file = "central.log";

    if (argc > 1) port     = static_cast<uint16_t>(std::atoi(argv[1]));
    if (argc > 2) log_file = argv[2];

    // Ignore SIGPIPE so broken client connections don't kill the server.
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT,  sig_handler);
    std::signal(SIGTERM, sig_handler);

    try {
        LogServer server(port, log_file);
        g_server = &server;
        server.start();
    } catch (const std::exception& e) {
        std::cerr << "[LogServer] Fatal: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
