#!/bin/sh
# Builds the PC version of MoriaDeck (for screenshots and for testing the web page): build/host/moriadeck
set -e
cd "$(dirname "$0")/.."
mkdir -p build/host
gcc -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -D_GNU_SOURCE -o build/host/moriadeck \
    host/host.c game/*.c -lm
echo "built build/host/moriadeck"
# memory check build: gcc -O1 -g -fsanitize=address,undefined -D_GNU_SOURCE -o build/host/moriadeck_asan host/host.c game/*.c -lm
