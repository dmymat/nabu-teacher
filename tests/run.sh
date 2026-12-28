#!/bin/sh
# Тести на ПК: текст + рендер обличчя в tests/out/faces.png
set -e
cd "$(dirname "$0")"; mkdir -p out
g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined test_text.cpp ../main/text.cpp ../main/face.cpp -o out/t
./out/t
python3 - <<'P' || true
from PIL import Image
import glob
n = "idle listen think speak happy sad surprised love strict sleep setup error".split()
im = Image.new("L", (4*400, 3*210), 60)
for i, x in enumerate(n):
    im.paste(Image.open(f"out/{x}.pbm").convert("L").resize((384, 192)), (i % 4*400+8, i//4*210+9))
im.save("out/faces.png")
P
