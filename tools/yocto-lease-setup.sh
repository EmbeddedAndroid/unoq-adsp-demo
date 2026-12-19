#!/bin/bash
# yocto-lease-setup.sh: provision a fresh CIL xeon lease (ubuntu-24.04) for
# the demo image build: docker + kas-container 5.3. The lane repo arrives as
# a tarball in ~/demo (laptop is authoritative). Re-runnable.
set -euo pipefail
sudo apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq docker.io git >/dev/null
sudo usermod -aG docker $USER || true
mkdir -p ~/bin ~/yocto/dl ~/yocto/sstate
[ -x ~/bin/kas-container ] || { curl -fsSL -o ~/bin/kas-container https://raw.githubusercontent.com/siemens/kas/5.3/kas-container && chmod +x ~/bin/kas-container; }
echo setup done
