# Firmware build container (TF-A, OP-TEE, U-Boot for the UNO Q) for
# tools/build-fw.sh.
FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
	build-essential gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu bc bison flex \
	libssl-dev libgnutls28-dev python3 python3-cryptography python3-pyelftools \
	python3-setuptools python3-dev swig device-tree-compiler git ca-certificates \
	uuid-dev libncurses-dev xxd cpio file && rm -rf /var/lib/apt/lists/*
