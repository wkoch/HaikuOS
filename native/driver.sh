#!/bin/bash
# Build against the installed Haiku x86_64 development kit.
set -euo pipefail
cd "$(dirname "$0")"
headers=/boot/system/develop/headers/private
lib=/boot/system/develop/lib
includes=(-I. -Ii2c_hid -Ihid_shared)
for dir in . kernel kernel/arch/x86 kernel/arch/x86/64 kernel/util input drivers device i2c system system/arch/x86_64 shared libroot; do
    includes+=("-I$headers/$dir")
done
g++ -std=gnu++17 -O2 -fPIC -D_KERNEL_MODE -fno-exceptions -fno-rtti \
    -ffreestanding -fno-semantic-interposition -fno-tree-vectorize \
    -mno-red-zone -fno-omit-frame-pointer "${includes[@]}" \
    -shared -nostdlib -Wl,--no-undefined,-soname,i2c_hid,-z,max-page-size=0x1000 \
    "$(gcc -print-file-name=crtbeginS.o)" "$lib/haiku_version_glue.o" \
    i2c_hid/*.cpp hid_shared/*.cpp "$lib/_KERNEL_" -lgcc \
    "$(gcc -print-file-name=crtendS.o)" -o i2c_hid.bin
