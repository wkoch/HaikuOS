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
compile_module() {
    local name=$1
    shift
    g++ -std=gnu++17 -O2 -fPIC -D_KERNEL_MODE -fno-exceptions -fno-rtti \
        -ffreestanding -fno-semantic-interposition -fno-tree-vectorize \
        -mno-red-zone -fno-omit-frame-pointer "${includes[@]}" \
        -shared -nostdlib -Wl,--no-undefined,-soname,"$name",-z,max-page-size=0x1000 \
        "$(gcc -print-file-name=crtbeginS.o)" "$lib/haiku_version_glue.o" \
        "$@" "$lib/_KERNEL_" -lgcc \
        "$(gcc -print-file-name=crtendS.o)" -o "$name.bin"
}
if [[ ${1:-} == --edu ]]; then
    compile_module probook_edu -DPROBOOK_TEST_VM Edu.cpp
    exit
fi
# Check the staged add-on from this exact Haiku revision for native taps.
tap_flags=()
if grep -q 'fTapFingers' sim/movement_maker.h; then
    tap_flags+=(-DPROBOOK_NATIVE_TAPS)
fi
compile_module i2c_hid "${tap_flags[@]}" i2c_hid/*.cpp hid_shared/*.cpp
compile_module pch_i2c -iquote acpica -iquote acpica/platform pch/*.cpp
if [[ ${1:-} != --lab-input ]]; then
    compile_module probook_gpu Renoir.cpp
fi
