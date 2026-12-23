#!/usr/bin/bash
set -eu
export PATH=/usr/bin HOME=/tmp/home XDG_RUNTIME_DIR=/tmp/runtime
export PYTHONDONTWRITEBYTECODE=1
exec /usr/bin/python /mnt/private_vkms_swarm_guest.py
