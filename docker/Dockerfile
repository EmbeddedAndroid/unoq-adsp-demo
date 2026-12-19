# Zephyr Hexagon build/test container (x86_64: the Hexagon LLVM toolchain
# and the Hexagon SDK ship x86_64 Linux binaries only).
FROM ubuntu:24.04
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      git cmake ninja-build gperf ccache dfu-util device-tree-compiler wget curl \
      python3 python3-pip python3-venv python3-dev xz-utils zstd file make gcc g++ \
      libsdl2-dev libmagic1 libglib2.0-0 libpixman-1-0 libfdt1 libslirp0 \
      ca-certificates perl bc rsync patch locales \
    && rm -rf /var/lib/apt/lists/* && locale-gen en_US.UTF-8
ENV LANG=en_US.UTF-8
# Hexagon LLVM cross toolchain (bundles qemu-system-hexagon), version per
# boards/qemu/hexagon/doc/index.rst
ARG TC_VER=22.1.4
RUN mkdir -p /opt/hexagon-toolchain && \
    wget -q -O /tmp/tc.tar.zst https://artifacts.codelinaro.org/artifactory/codelinaro-toolchain-for-hexagon/${TC_VER}_/clang+llvm-${TC_VER}-cross-hexagon-unknown-linux-musl.tar.zst && \
    tar -xf /tmp/tc.tar.zst -C /opt/hexagon-toolchain --strip-components=2 && rm /tmp/tc.tar.zst
# Hexagon SDK (hexagon-clang for H2)
ARG SDK_VER=6.4.0.2
RUN mkdir -p /opt/hexagon-sdk && \
    wget -q -O /tmp/sdk.tar.xz https://github.com/snapdragon-toolchain/hexagon-sdk/releases/download/v${SDK_VER}/hexagon-sdk-v${SDK_VER}-amd64-lnx.tar.xz && \
    tar -xf /tmp/sdk.tar.xz -C /opt/hexagon-sdk && rm /tmp/sdk.tar.xz
COPY req/ /tmp/req/
RUN python3 -m venv /opt/venv && /opt/venv/bin/pip install -q west pyelftools && \
    /opt/venv/bin/pip install -q -r /tmp/req/requirements-base.txt -r /tmp/req/requirements-build-test.txt -r /tmp/req/requirements-run-test.txt
ENV PATH=/opt/venv/bin:$PATH \
    ZEPHYR_TOOLCHAIN_VARIANT=hexagon \
    HEXAGON_TOOLCHAIN_PATH=/opt/hexagon-toolchain
WORKDIR /work
# aarch64 cross gcc for the static board-side helper (dut/memdump.c)
RUN apt-get update && apt-get install -y --no-install-recommends gcc-aarch64-linux-gnu libc6-dev-arm64-cross \
    && rm -rf /var/lib/apt/lists/*
# The LLVM 22.1.4 Hexagon release links libc++/libc++abi/libunwind from
# the host (RUNPATH $ORIGIN/../lib has none of them); its bundled
# qemu-system-hexagon needs fuse3, iscsi, aio, uring and jack.
RUN apt-get update && apt-get install -y --no-install-recommends libc++1 libc++abi1 libunwind-18 \
      libfuse3-3 libiscsi7 libaio1t64 liburing2 libjack-jackd2-0 \
    && rm -rf /var/lib/apt/lists/* \
    && ln -s libaio.so.1t64 /usr/lib/x86_64-linux-gnu/libaio.so.1
# hexagon-sim from the SDK (H2 runs it to generate asm_offsets.h) links
# ncurses/tinfo 5, which noble no longer ships; the 6 ABI serves it.
RUN apt-get update && apt-get install -y --no-install-recommends libncurses6 libtinfo6 \
    && rm -rf /var/lib/apt/lists/* \
    && ln -s libncurses.so.6 /usr/lib/x86_64-linux-gnu/libncurses.so.5 \
    && ln -s libtinfo.so.6 /usr/lib/x86_64-linux-gnu/libtinfo.so.5
RUN git config --system --add safe.directory '*'
