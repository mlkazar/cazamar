# Stage 1: Pull the official multi-arch FDB image to extract libfdb_c.so
ARG FDB_VERSION=7.3.77
FROM foundationdb/foundationdb:${FDB_VERSION} AS fdb-source

# Stage 2: Build your C++ development environment
#FROM ubuntu:24.04
FROM debian:bookworm-slim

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

# 3. Add gRPC and Protocol Buffers compiler/headers (works on both arm64 and amd64)
RUN apt-get update && apt-get install -y --no-install-recommends \
    libgrpc++-dev \
    libprotobuf-dev \
    protobuf-compiler \
    protobuf-compiler-grpc \
    && rm -rf /var/lib/apt/lists/*

#4. Setup basic web service and authentication.
# ---- build stage ----
RUN apt-get update && apt-get install -y --no-install-recommends \
      g++ libssl-dev nlohmann-json3-dev ca-certificates wget \
    && rm -rf /var/lib/apt/lists/*

# cpp-httplib is a single header; pin a release
RUN wget -q -O /usr/local/include/httplib.h \
      https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.18.3/httplib.h

#COPY main.cpp .
#RUN g++ -std=c++17 -O2 main.cpp -o app -lssl -lcrypto -pthread

WORKDIR /workspace

# ---- runtime stage ----
#RUN apt-get update && apt-get install -y --no-install-recommends \
#      libssl3 ca-certificates \
#    && rm -rf /var/lib/apt/lists/* \
#    && useradd -r -u 10001 appuser
#COPY --from=build /src/app /usr/local/bin/app
#USER appuser
#EXPOSE 8080
#ENTRYPOINT ["/usr/local/bin/app"]

CMD ["/bin/bash"]
