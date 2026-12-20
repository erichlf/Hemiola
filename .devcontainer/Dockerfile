FROM ubuntu:latest

USER root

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