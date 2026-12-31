#!/bin/sh
# Тести на ПК: текст + рендер обличчя в tests/out/faces.png
set -e
cd "$(dirname "$0")"; mkdir -p out
F="-std=c++20 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined"
# памʼять, теми, інструменти: cJSON беремо з образу ESP-IDF один раз
[ -f out/cJSON.c ] || docker run --rm --entrypoint tar espressif/idf:release-v5.5 -C /opt/esp/idf/components/json/cJSON -c cJSON.c cJSON.h | tar -x -C out
[ out/cJSON.o -nt out/cJSON.c ] || gcc -w -O1 -c out/cJSON.c -o out/cJSON.o
# дві незалежні частини йдуть одночасно; не зібралося = помилка
(g++ $F test_text.cpp ../main/text.cpp ../main/face.cpp -o out/t && ./out/t) & T=$!
(g++ $F -Istub -Iout test_memory.cpp ../main/memory.cpp ../main/topics.cpp ../main/skills.cpp ../main/reminders.cpp ../main/text.cpp out/cJSON.o -o out/m && ./out/m) & M=$!
wait $T; wait $M
python3 - <<'P' || true
from PIL import Image
import glob
n = "idle listen think speak happy sad surprised love strict sleep setup error ip_idle ip_speak ip_listen seek joined update".split()
im = Image.new("L", (4*400, 5*210), 60)
for i, x in enumerate(n):
    im.paste(Image.open(f"out/{x}.pbm").convert("L").resize((384, 192)), (i % 4*400+8, i//4*210+9))
im.save("out/faces.png")
P
