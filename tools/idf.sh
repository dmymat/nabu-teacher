#!/bin/sh
# Запускає idf.py в офіційному контейнері: tools/idf.sh build
cd "$(dirname "$0")/.." || exit 1
DEV=""
for d in /dev/ttyACM* /dev/ttyUSB*; do [ -e "$d" ] && DEV="$DEV --device=$d"; done
[ -t 0 ] && TTY=-it
exec docker run --rm $TTY $DEV -v "$PWD":/project -w /project -u "$(id -u):$(id -g)" \
  --group-add dialout -e HOME=/tmp -e IDF_COMPONENT_CACHE_PATH=/tmp/cc --tmpfs /opt/esp/root_managed_components:mode=1777 espressif/idf:release-v5.5 idf.py "$@"
