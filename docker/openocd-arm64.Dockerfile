# Static aarch64 OpenOCD with the linuxgpiod adapter, for SWD to the UNO Q
# STM32U585 from the QRB2210 Linux side. Built under qemu-user on x86;
# the result is one static binary plus the tcl scripts, so it runs on
# any of the board's root filesystems.
FROM --platform=linux/arm64 debian:trixie-slim AS build
RUN apt-get update -qq && apt-get install -y --no-install-recommends -qq \
      build-essential autoconf automake libtool pkg-config git ca-certificates \
      libgpiod-dev texinfo file && rm -rf /var/lib/apt/lists/*
ARG OPENOCD_REPO=https://github.com/EmbeddedAndroid/openocd.git
ARG OPENOCD_REF=master
WORKDIR /src
RUN git clone -q $OPENOCD_REPO openocd && git -C openocd checkout -q $OPENOCD_REF && \
    git -C openocd submodule update -q --init --recursive && \
    git -C openocd rev-parse HEAD > /src/openocd.sha
WORKDIR /src/openocd
RUN ./bootstrap nosubmodule
RUN ./configure --enable-linuxgpiod --enable-internal-jimtcl --disable-werror \
      --disable-doxygen-html --disable-doxygen-pdf --disable-internal-libjaylink \
      --disable-jlink --prefix=/opt/openocd LDFLAGS=-static PKG_CONFIG="pkg-config --static"
RUN make -j"$(nproc)" && make install && strip /opt/openocd/bin/openocd && \
    cp /src/openocd.sha /opt/openocd/ && file /opt/openocd/bin/openocd
FROM scratch
COPY --from=build /opt/openocd /openocd
