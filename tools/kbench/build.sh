#!/bin/bash
# Vmax: build the static kbench binary with the tree's prebuilt clang
set -e
cd "$(dirname "$(realpath "$0")")"
top=$PWD; while [ "$top" != / ] && [ ! -f "$top/build/envsetup.sh" ]; do top=$(dirname "$top"); done
CLANG=${CLANG:-$top/prebuilts/clang/host/linux-x86/clang-r536225/bin/clang}
"$CLANG" --target=aarch64-linux-gnu -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic \
	-nostdlib -static -fuse-ld=lld -Wall -Wextra -Wno-unused-parameter -o kbench kbench.c
echo "built $(pwd)/kbench"
