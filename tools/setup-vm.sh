#!/bin/bash
# setup-vm.sh: provision a fresh CIL xeon lease (ubuntu-24.04) for the
# unoq-adsp-demo Hexagon builds. Re-runnable; pins every source so a lost
# VM rebuilds the same tree. Container copied from zephyr-hexagon-hw.
set -euo pipefail
ZEPHYR_SHA=${ZEPHYR_SHA:-1806ef86003089850b6e460fd17d7313c132cb5d}
H2_REF=${H2_REF:-h2-bcain-1-june-2026}
EI_SHA=${EI_SHA:-0d65818df15d2ec8e07f83727f12254fba68700e}
PICOLIBC_SHA=${PICOLIBC_SHA:-01254932e8e81085817ed61fd858648584ffe37c}
MOJO_VER=${MOJO_VER:-1.2.0}
W=$HOME/work
sudo apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq docker.io docker-compose-v2 git \
	gcc python3-venv >/dev/null
sudo usermod -aG docker $USER || true
mkdir -p $W && cd $W
[ -d zephyr ] || git clone -q https://github.com/zephyrproject-rtos/zephyr.git
git -C zephyr fetch -q origin && git -C zephyr checkout -q $ZEPHYR_SHA
[ -d zephyr/hexagon-hypervisor ] || git clone -q https://github.com/androm3da/hexagon-hypervisor.git zephyr/hexagon-hypervisor
git -C zephyr/hexagon-hypervisor checkout -q $H2_REF
# Hexagon tools 8.6.05 for H2 on the v66 ADSP (the SDK 6.x compiler is v68+)
if [ ! -x $W/tools-8.6.05/Tools/bin/hexagon-clang ]; then
	mkdir -p $W/tools-8.6.05 && cd $W/tools-8.6.05
	curl -sfL -o t.tgz https://softwarecenter.qualcomm.com/api/download/software/tools/Hexagon_open_access/Linux/Debian/8.6.05/Hexagon_open_access.Core.8.6.05.Linux-Any.tar.gz
	echo "f11ec009ebe184aa11be1a16424037567d69756d316bb67e2672ba79367124d4  t.tgz" | sha256sum -c
	tar xzf t.tgz && rm t.tgz && cd $W
fi
# Edge Impulse export (motion model + SDK) and picolibc for the v66 build
[ -d ei-export ] || git clone -q https://github.com/edgeimpulse/firmware-nordic-nrf52840dk-nrf5340dk.git ei-export
git -C ei-export fetch -q origin && git -C ei-export checkout -q $EI_SHA
mkdir -p modules
[ -d modules/picolibc ] || git clone -q https://github.com/zephyrproject-rtos/picolibc.git modules/picolibc
git -C modules/picolibc checkout -q -- . && git -C modules/picolibc checkout -q $PICOLIBC_SHA
git -C modules/picolibc apply $W/patches/picolibc-hexagon-ieeefp.patch
# Mojo for the Mojo Mandelbrot kernel (tools/mojo2hexagon.sh) and its host
# test (tools/tests/fx-kernel-test.sh)
[ -x $HOME/mojo-venv/bin/mojo ] || { python3 -m venv $HOME/mojo-venv &&
	$HOME/mojo-venv/bin/pip install -q "mojo==$MOJO_VER"; }
mkdir -p $W/docker/req && cp zephyr/scripts/requirements-{base,build-test,run-test}.txt $W/docker/req/
cd $W/docker && sudo docker compose build -q
echo "setup done: zephyr $(git -C $W/zephyr rev-parse --short HEAD) h2 $(git -C $W/zephyr/hexagon-hypervisor rev-parse --short HEAD)" \
	"ei $(git -C $W/ei-export rev-parse --short HEAD) picolibc $(git -C $W/modules/picolibc rev-parse --short HEAD)" \
	"$($HOME/mojo-venv/bin/mojo --version)"
