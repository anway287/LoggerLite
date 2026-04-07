CXX      := clang++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -pthread -Iinclude
LDFLAGS  := -pthread

COMMON_SRCS := src/log_message.cpp src/log_queue.cpp src/disk_buffer.cpp
SERVER_SRCS := server_main.cpp src/log_server.cpp $(COMMON_SRCS)
CLIENT_SRCS := client_main.cpp src/log_client.cpp $(COMMON_SRCS)

.PHONY: all clean

all: log_server log_client

log_server: $(SERVER_SRCS) include/*.h
	$(CXX) $(CXXFLAGS) -o $@ $(SERVER_SRCS) $(LDFLAGS)

log_client: $(CLIENT_SRCS) include/*.h
	$(CXX) $(CXXFLAGS) -o $@ $(CLIENT_SRCS) $(LDFLAGS)

clean:
	rm -f log_server log_client central.log client_spool.log
