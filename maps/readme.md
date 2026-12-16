Maps FoundationDB C++ Development Setup

Local multi-architecture Docker environment for developing C++ applications against FoundationDB 7.3.77 on macOS (Apple Silicon / Intel) and Linux.

1. Project Files


Dockerfile (Builds maps-fdb:7.3.77)

Pulls the native libfdb_c.so library from the official FoundationDB image and installs the matching 7.3.77 C headers alongside g++, clang, cmake, ninja, and gdb.
dockerfile
# Stage 1: Pull the official multi-arch FDB image to extract libfdb_c.so
ARG FDB_VERSION=7.3.77
FROM foundationdb/foundationdb:${FDB_VERSION} AS fdb-source

# Stage 2: Build your C++ development environment
FROM ubuntu:24.04

ARG FDB_VERSION=7.3.77
ENV DEBIAN_FRONTEND=noninteractive

# Install standard C++ build tools, debuggers, and utilities
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    clang \
    cmake \
    ninja-build \
    gdb \
    git \
    curl \
    ca-certificates \
    pkg-config \
    && rm -rf /var/lib/apt/lists/*

# 1. Copy the native shared library (works for both arm64 and amd64)
COPY --from=fdb-source /usr/lib/libfdb_c.so /usr/local/lib/libfdb_c.so
RUN ldconfig

# 2. Extract the official C headers from the matching .deb client package
RUN mkdir -p /tmp/fdb /usr/local/include/foundationdb && \
    curl -fsSL "https://github.com/apple/foundationdb/releases/download/${FDB_VERSION}/foundationdb-clients_${FDB_VERSION}-1_amd64.deb" \
      -o /tmp/fdb/clients.deb && \
    dpkg-deb -x /tmp/fdb/clients.deb /tmp/fdb/extracted && \
    cp -r /tmp/fdb/extracted/usr/include/foundationdb/* /usr/local/include/foundationdb/ && \
    rm -rf /tmp/fdb

WORKDIR /workspace
CMD ["/bin/bash"]
Use code with caution.

docker-compose.yml

Runs the FoundationDB 7.3.77 server alongside your maps-fdb:7.3.77 C++ container, shares /var/fdb/fdb.cluster, and initializes the database cleanly on macOS Docker Desktop.
yaml
services:
  fdb-server:
    image: foundationdb/foundationdb:7.3.77
    container_name: fdb-server
    stop_grace_period: 30s
    environment:
      - FDB_NETWORKING_MODE=container
    volumes:
      - fdb-data:/var/fdb
    healthcheck:
      test: ["CMD-SHELL", "fdbcli --exec 'configure new single memory; status' | grep -q 'Healthy'"]
      interval: 2s
      timeout: 5s
      retries: 10

  dev:
    image: maps-fdb:7.3.77
    container_name: maps-dev
    depends_on:
      fdb-server:
        condition: service_healthy
    environment:
      - FDB_CLUSTER_FILE=/var/fdb/fdb.cluster
    volumes:
      - .:/workspace
      - fdb-data:/var/fdb
    stdin_open: true
    tty: true

volumes:
  fdb-data:
Use code with caution.
(Note: If you want disk-backed storage instead of memory on macOS Docker Desktop, pass --knob_disable_posix_kernel_aio=1 or --knob_use_o_direct=0 to fdbserver and use configure new single ssd.)

test_fdb.cpp (Minimal Smoke Test)

Connects via FDB_CLUSTER_FILE (nullptr), writes a key-value pair, and reads it back.
cpp
#define FDB_API_VERSION 730
#include <foundationdb/fdb_c.h>
#include <cstring>
#include <iostream>
#include <thread>

void check(fdb_error_t err, const char* step) {
    if (err) {
        std::cerr << step << " failed: " << fdb_get_error(err) << "\n";
        std::exit(1);
    }
}

int main() {
    check(fdb_select_api_version(FDB_API_VERSION), "select_api_version");
    check(fdb_setup_network(), "setup_network");

    std::thread net_thread([]() { fdb_run_network(); });

    FDBDatabase* db = nullptr;
    check(fdb_create_database(nullptr, &db), "create_database");

    FDBTransaction* tr = nullptr;
    check(fdb_database_create_transaction(db, &tr), "create_transaction");

    // 1. Write a key-value pair
    const char* key = "hello";
    const char* val = "foundationdb";
    fdb_transaction_set(tr,
        reinterpret_cast<const uint8_t*>(key), std::strlen(key),
        reinterpret_cast<const uint8_t*>(val), std::strlen(val));

    FDBFuture* commit_fut = fdb_transaction_commit(tr);
    check(fdb_future_block_until_ready(commit_fut), "block_commit");
    check(fdb_future_get_error(commit_fut), "commit_error");
    fdb_future_destroy(commit_fut);

    // 2. Read the key back
    fdb_transaction_reset(tr);
    FDBFuture* get_fut = fdb_transaction_get(tr,
        reinterpret_cast<const uint8_t*>(key), std::strlen(key), 0);
    check(fdb_future_block_until_ready(get_fut), "block_get");
    check(fdb_future_get_error(get_fut), "get_error");

    fdb_bool_t present = 0;
    const uint8_t* out_val = nullptr;
    int out_len = 0;
    check(fdb_future_get_value(get_fut, &present, &out_val, &out_len), "get_value");

    if (present) {
        std::cout << "Success! Read back: "
                  << std::string(reinterpret_cast<const char*>(out_val), out_len) << "\n";
    } else {
        std::cerr << "Key not found!\n";
    }

    // 3. Clean up
    fdb_future_destroy(get_fut);
    fdb_transaction_destroy(tr);
    fdb_database_destroy(db);
    check(fdb_stop_network(), "stop_network");
    net_thread.join();
    return 0;
}
Use code with caution.

2. Essential Commands


Build the Dev Image (One-Time Setup)

bash
docker build -t maps-fdb:7.3.77 .
Use code with caution.

Start Your Development Shell

bash
docker compose run --rm dev
Use code with caution.

Compile & Run Inside the Container (/workspace)

bash
g++ -std=c++20 test_fdb.cpp -lfdb_c -pthread -o test_fdb
./test_fdb
Use code with caution.

Check Server Status From Mac Terminal

bash
docker exec fdb-server fdbcli --exec "status"
Use code with caution.

Stop Services & Reset Database

1. Exit the maps-dev container shell (exit) first so the volume is released.
2. Stop containers (keep volume):bash
docker compose down
Use code with caution.
3. Stop containers and wipe the database volume (-v):bash
docker compose down -v
Use code with caution.

3. Target Architecture Notes

• App API (iOS, C++, Python): Native gRPC (HTTP/2 + Protocol Buffers) exposed via reverse proxy (Caddy/Nginx) with TLS and token/mTLS authentication.
• Admin UI (Browser): Standard HTTPS endpoint isolated from the public internet (accessible over Tailscale/WireGuard VPN or Zero-Trust auth).
• Container Networking: Expose application ports via ports: in docker-compose.yml (e.g., "50051:50051"); keep fdb-server private on the internal Docker bridge network.