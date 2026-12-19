#!/bin/bash
# openocd-cross.sh OUT: static aarch64 OpenOCD (linuxgpiod adapter) cross-built
# on x86 in debian:trixie with the arm64 libgpiod from Debian multiarch.
# Faster alternative to openocd-arm64.Dockerfile (qemu-user).
set -euo pipefail
OUT=$(readlink -f ${1:?out}); mkdir -p $OUT
REF=${OPENOCD_REF:-master}
sudo docker run --rm --platform linux/amd64 -v $OUT:/out debian:trixie-slim bash -euo pipefail -c "
dpkg --add-architecture arm64
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends build-essential gcc-aarch64-linux-gnu libc6-dev-arm64-cross \
  autoconf automake libtool pkg-config git ca-certificates texinfo libgpiod-dev:arm64 file >/dev/null
git clone -q https://github.com/EmbeddedAndroid/openocd.git /src && cd /src && git checkout -q $REF
git submodule update -q --init --recursive
git rev-parse HEAD > /out/openocd.sha
./bootstrap nosubmodule >/dev/null
PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig PKG_CONFIG='pkg-config --static' \
  ./configure --host=aarch64-linux-gnu --enable-linuxgpiod --enable-internal-jimtcl --disable-werror \
  --disable-doxygen-html --disable-doxygen-pdf --disable-internal-libjaylink --disable-jlink \
  --prefix=/opt/openocd LDFLAGS=-static > /out/configure.log 2>&1
make -j\$(nproc) > /out/make.log 2>&1
rm -f src/openocd && make src/openocd LDFLAGS=-all-static >> /out/make.log 2>&1
make install > /dev/null
aarch64-linux-gnu-strip /opt/openocd/bin/openocd
mkdir -p /out/openocd && cp -a /opt/openocd/. /out/openocd/ && cp /out/openocd.sha /out/openocd/
file /out/openocd/bin/openocd; aarch64-linux-gnu-readelf -d /out/openocd/bin/openocd | grep NEEDED || echo static
"
