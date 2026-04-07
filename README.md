# LoggerLite

A centralized, resilient logging system written in C++17. Multiple nodes ship structured log records over TCP to a single server. The client never blocks the application — a dedicated sender thread handles all network I/O, spills to disk when the server is unreachable, and replays those records automatically on reconnect.

---

## Features

- **Centralized multi-node collection** — any number of clients connect to one server; all records land in a single, consistently-ordered log file.
- **Non-blocking client API** — application threads enqueue with `log()` and return immediately. A bounded in-memory output queue absorbs bursts.
- **Disk resilience** — if the queue fills or the TCP connection drops, messages are appended to a local spool file instead of being dropped.
- **Automatic recovery** — on reconnect, spooled messages are drained and retransmitted before any new messages are sent. Crash-time spool is also recovered on the next process startup.
- **Multi-threaded server** — each client gets its own pthread; the shared log file is protected by a mutex for consistent ordering across concurrent streams.
- **Length-prefixed framing** — 4-byte big-endian length prefix before every payload, so log text can contain any byte sequence including newlines and `|` characters.

---

## Architecture

```
 Node A                         Node B
┌──────────────────┐           ┌──────────────────┐
│  Application     │           │  Application     │
│  log(INFO, ...)  │           │  log(WARN, ...)  │
└────────┬─────────┘           └────────┬─────────┘
         │  lock-free enqueue            │
    ┌────▼─────┐                    ┌────▼─────┐
    │ LogQueue │  (bounded FIFO)    │ LogQueue │
    └────┬─────┘                    └────┬─────┘
         │  sender pthread               │  sender pthread
    ┌────▼──────────┐              ┌────▼──────────┐
    │  DiskBuffer   │◄─ on fail    │  DiskBuffer   │◄─ on fail
    │  (spool file) │              │  (spool file) │
    └───────────────┘              └───────────────┘
         │  TCP (framed)                 │  TCP (framed)
         └──────────────┬────────────────┘
                        │
               ┌────────▼────────┐
               │    LogServer    │
               │  accept loop    │
               │  ┌───────────┐  │
               │  │ pthread 1 │  │  ← Node A handler
               │  ├───────────┤  │
               │  │ pthread 2 │  │  ← Node B handler
               │  └───────────┘  │
               │  shared mutex   │
               └────────┬────────┘
                        │
                  central.log
```

### Component breakdown

| File | Responsibility |
|---|---|
| `include/log_message.h` | `LogMessage` struct + `serialize` / `deserialize` for wire and disk transport |
| `include/log_queue.h` | Thread-safe bounded FIFO; pthreads mutex + two condvars (`not_full`, `not_empty`) |
| `include/disk_buffer.h` | Append-only spool file; `drain()` reads all records and truncates atomically |
| `include/log_server.h` | TCP accept loop; per-client pthreads; mutex-guarded log file writer |
| `include/log_client.h` | Resilient client: in-memory queue → sender pthread → disk spool on failure |

---

## Building

### Prerequisites

| Tool | Minimum version |
|---|---|
| C++ compiler | clang++ / g++ with C++17 support |
| make | any POSIX make |
| cmake *(optional)* | 3.14+ |

### With make (recommended)

```bash
cd LoggerLite
make
```

Produces two binaries: `log_server` and `log_client`.

### With CMake

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Clean

```bash
make clean
```

---

## Usage

### 1. Start the server

```bash
./log_server [PORT] [LOG_FILE]
```

| Argument | Default | Description |
|---|---|---|
| `PORT` | `9000` | TCP port to listen on |
| `LOG_FILE` | `central.log` | Path to the output log file |

```bash
./log_server 9000 central.log
# [LogServer] Listening on :9000  →  central.log
```

### 2. Start a client

```bash
./log_client [HOST] [PORT] [NODE_ID] [SPOOL_FILE]
```

| Argument | Default | Description |
|---|---|---|
| `HOST` | `127.0.0.1` | Server hostname or IP |
| `PORT` | `9000` | Server port |
| `NODE_ID` | `node-1` | Identifier stamped on every record from this node |
| `SPOOL_FILE` | `client_spool.log` | Local path for disk-buffered messages (set to empty string `""` to disable) |

```bash
./log_client 127.0.0.1 9000 node-1 spool-node1.log
```

Then type log messages interactively:

```
INFO  application started
WARN  cache miss rate above threshold
ERROR failed to connect to database
FATAL unrecoverable state — shutting down
DEBUG internal counter = 42
```

If the first token is a recognised level (`DEBUG`, `INFO`, `WARN`, `ERROR`, `FATAL`) it is stripped and used as the level; everything else is the message. Lines that don't start with a level token are logged as `INFO`.

Press **Ctrl+C** to flush any remaining in-memory messages to the spool file and exit cleanly.

### 3. Programmatic API

```cpp
#include "log_client.h"

LogClient client("node-api", "10.0.0.1", 9000, "spool.log");

client.info("service started");
client.warn("retry attempt 3");
client.error("upstream timeout");

// Or with explicit level:
client.log(LogLevel::DEBUG, "counter = " + std::to_string(counter));

// Flush + tear down before program exits:
client.flush_and_stop();
```

---

## Log format

Each record written to `central.log`:

```
[2026-04-07 12:07:44] [INFO ] [node-1          ] application started
[2026-04-07 12:07:44] [WARN ] [node-2          ] high memory usage
[2026-04-07 12:07:45] [ERROR] [node-1          ] upstream timeout
```

```
[TIMESTAMP]  [LEVEL] [NODE_ID (16-char padded)]  MESSAGE
```

---

## Resilience walkthrough

### Scenario: server goes down mid-run

```
Client                          Server
  │                               │
  │──── INFO msg1 ───────────────►│  ✓ delivered
  │                               │
  │                           (crashes)
  │
  │  [queue_.push → sender tries send → fails]
  │  [disk_buf_->append(msg2)]       ← spooled to disk
  │  [disk_buf_->append(msg3)]       ← spooled to disk
  │
  │                           (restarts)
  │
  │──── TCP reconnect ────────────►│
  │  [disk_buf_->drain() → replay]  │
  │──── INFO msg2 (recovered) ───►│  ✓ delivered
  │──── INFO msg3 (recovered) ───►│  ✓ delivered
  │──── INFO msg4 (live) ────────►│  ✓ delivered
```

### Scenario: process crashes with messages in-flight

On the next startup, before entering the main send loop, the client checks `disk_buf_->has_pending()`. Any messages written during the previous crash are replayed to the server before new messages are accepted.

### Scenario: output queue overflow

If the in-memory queue is full (e.g., the network is very slow), `log()` falls back to `disk_buf_->append()` directly — the calling thread is never blocked for more than the time it takes to write one line to disk.

---

## Design notes

**Why pthreads instead of `std::thread`?**
Explicit use of `pthread_mutex_t` and `pthread_cond_t` gives direct control over timed waits (`pthread_cond_timedwait`) needed for the bounded queue and the sender's reconnect back-off, without pulling in extra abstractions.

**Why length-prefixed framing?**
Log messages may contain newlines or `|` characters. A 4-byte length prefix is the simplest framing that handles arbitrary payloads with no escaping.

**Why a per-record `fopen`/`fclose` on the server?**
Each `write_log` call opens and flushes the file independently. This guarantees every record hits disk even if the server process is killed — no buffered data is lost.

---

## Project structure

```
LoggerLite/
├── include/
│   ├── log_message.h
│   ├── log_queue.h
│   ├── disk_buffer.h
│   ├── log_server.h
│   └── log_client.h
├── src/
│   ├── log_message.cpp
│   ├── log_queue.cpp
│   ├── disk_buffer.cpp
│   ├── log_server.cpp
│   └── log_client.cpp
├── server_main.cpp
├── client_main.cpp
├── Makefile
└── CMakeLists.txt
```
