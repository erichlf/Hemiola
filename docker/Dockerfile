# checkov:skip=CKV_DOCKER_2: Development container image; no long-running service to health check.
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

# hadolint ignore=DL3008
RUN apt-get update && \
    apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    clang \
    clangd \
    cmake \
    curl \
    g++-aarch64-linux-gnu \
    gcc-aarch64-linux-gnu \
    gdb \
    git \
    libgtest-dev \
    libicu-dev \
    libsystemd-dev \
    pkg-config \
    python3 \
    python3-pip \
    valgrind \
    xz-utils && \
    rm -rf /var/lib/apt/lists/*

RUN pip install --no-cache-dir clang-format==22.1.5

# ARMv6 toolchain for the Pi Zero, pinned and checksummed as in the CI cross job.
RUN tmpdir="$(mktemp -d)" && \
    curl -fsSL -o "$tmpdir/toolchain.tar.xz" \
    https://github.com/tttapa/docker-arm-cross-toolchain/releases/download/1.3.0/x-tools-armv6-rpi-linux-gnueabihf-gcc12.tar.xz && \
    printf '%s  %s\n' "3b4045afe0e2590bc2cc845c258f2473e44f264ace3cb0f680ae1fa56d96d398" "$tmpdir/toolchain.tar.xz" > "$tmpdir/toolchain.sha256" && \
    sha256sum -c "$tmpdir/toolchain.sha256" && \
    tar -xJf "$tmpdir/toolchain.tar.xz" -C /opt && \
    rm -rf "$tmpdir"

# Target libsystemd for both cross builds, via the script the CI cross job uses.
COPY scripts/provision-cross-libsystemd.sh /tmp/provision-cross-libsystemd.sh
RUN bash /tmp/provision-cross-libsystemd.sh aarch64 && \
    HEMIOLA_ARMHF_SYSROOT=/opt/x-tools/armv6-rpi-linux-gnueabihf/armv6-rpi-linux-gnueabihf/sysroot \
    bash /tmp/provision-cross-libsystemd.sh armhf && \
    rm /tmp/provision-cross-libsystemd.sh

RUN useradd -m -s /bin/bash hemiola

USER hemiola
WORKDIR /home/hemiola
CMD ["bash"]
