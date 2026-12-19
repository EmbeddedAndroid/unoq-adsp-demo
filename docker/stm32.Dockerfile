# Reproducible Zephyr 4.4 build image for the Arduino UNO Q (STM32U585) stimulus
# MCU. Self-contained: pins Zephyr-SDK 1.0.1 (the version the EmbeddedAndroid
# can-unoq fork's SDK_VERSION requires) + the arm-zephyr-eabi toolchain, on
# Python 3.12 (Zephyr 4.4 needs >=3.12). The build host is linux-x86_64
# (the firmware target is ARM Cortex-M, cross-compiled).
FROM python:3.12-slim-bookworm
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      git cmake ninja-build gperf ccache dfu-util device-tree-compiler wget \
      xz-utils file make gcc g++ libmagic1 curl ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Zephyr SDK 1.0.1: minimal base + arm-zephyr-eabi toolchain (x86_64 host). SDK
# 1.0 groups toolchains under gnu/<arch>-zephyr-*/, so the toolchain tarball (top
# dir arm-zephyr-eabi/) is extracted into gnu/. The SDK's own host tools are
# skipped; apt provides dtc/gperf/ninja, and ZEPHYR_SDK_INSTALL_DIR lets
# Zephyr's FindZephyr-sdk locate the toolchain without the cmake package registry.
ARG SDK=1.0.1
ARG HOSTARCH=x86_64
ARG BASE=https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v1.0.1
RUN mkdir -p /opt/toolchains && cd /opt/toolchains \
    && wget -q ${BASE}/zephyr-sdk-${SDK}_linux-${HOSTARCH}_minimal.tar.xz \
    && tar xf zephyr-sdk-${SDK}_linux-${HOSTARCH}_minimal.tar.xz \
    && rm -f *.tar.xz \
    && cd zephyr-sdk-${SDK} && mkdir -p gnu \
    && wget -qO- ${BASE}/toolchain_gnu_linux-${HOSTARCH}_arm-zephyr-eabi.tar.xz | tar xJ -C gnu \
    && echo "arm gcc:" && gnu/arm-zephyr-eabi/bin/arm-zephyr-eabi-gcc --version | head -1
ENV ZEPHYR_SDK_INSTALL_DIR=/opt/toolchains/zephyr-sdk-1.0.1
ENV ZEPHYR_TOOLCHAIN_VARIANT=zephyr

# Python build deps (Zephyr 4.4 scripts/requirements-base.txt).
RUN pip install --no-cache-dir \
      "pyelftools>=0.29" "PyYAML>=6.0" pykwalify jsonschema canopen packaging \
      "patool>=2.0.0" "psutil>=5.6.6" pylink-square pyserial "requests>=2.32.4" \
      semver "tqdm>=4.67.1" anytree intelhex "west>=0.14.0"

WORKDIR /ws
