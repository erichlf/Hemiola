# hadolint ignore=DL3007
FROM ubuntu:latest

USER root

# hadolint ignore=DL3008
RUN DEBIAN_FRONTEND=noninteractive \
    apt-get update && \
    apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    clang \
    clang-format \
    clangd \
    cmake \
    curl \
    gdb \
    git \
    libclang-rt-dev \
    libgtest-dev \
    libicu-dev \
    libsystemd-dev \
    pkg-config \
    valgrind

RUN useradd -m hemiola

USER hemiola