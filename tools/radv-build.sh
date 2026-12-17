#!/bin/bash
# Cross-build only RADV. Keep Haiku's original Gallium, EGL and GL from the port.
set -euo pipefail
d=$PWD/root/boot/system
lib=$d/develop/lib
hdr=$d/develop/headers
args=(--target=x86_64-unknown-haiku --sysroot="$PWD/root" -B"$lib" -DB_USE_POSITIVE_POSIX_ERRORS)
cpp=$(dirname "$(find "$d/develop/tools" -type f -name vector -print -quit)")
test -f "$cpp/x86_64-unknown-haiku/bits/c++config.h"
test -f "$lib/libposix_error_mapper.a"
mkdir -p "$lib/pkgconfig" "$hdr/libdrm" "$hdr/sys" "$hdr/linuxkpi"
cp drm/{xf86drm.h,xf86drmMode.h} "$hdr/"
cp drm/include/drm/*.h drm/amdgpu/amdgpu.h drm/libsync.h "$hdr/libdrm/"
cp drm/haiku/sys/ioccom.h "$hdr/sys/"
cp src/libs/compat/linuxkpi/include/linuxkpi/uapi.h "$hdr/linuxkpi/"
elf=port/port/libelf-mini
clang "${args[@]}" -O2 -fPIC -c "$elf/libelf.c" -I"$elf" -o elf.o
llvm-ar rcs "$lib/libelf.a" elf.o
cp "$elf/libelf.h" "$elf/gelf.h" "$hdr/"
for name in libelf libdrm libdrm_amdgpu; do
    v=2.4.134
    [[ $name == libelf ]] && v=0.8.13
    cat >"$lib/pkgconfig/$name.pc" <<PC
Name: $name
Description: $name for Haiku
Version: $v
Libs: -L/boot/system/develop/lib -l${name#lib}
Cflags: -I/boot/system/develop/headers -I/boot/system/develop/headers/libdrm
PC
done
cat > cross.ini <<INI
[binaries]
c = ['clang', '--target=x86_64-unknown-haiku', '--sysroot=$PWD/root', '-B$lib']
cpp = ['clang++', '--target=x86_64-unknown-haiku', '--sysroot=$PWD/root', '-B$lib']
ar = 'llvm-ar'
strip = 'llvm-strip'
pkg-config = 'pkg-config'
[properties]
sys_root = '$PWD/root'
pkg_config_libdir = '$lib/pkgconfig'
[built-in options]
c_args = ['-DB_USE_POSITIVE_POSIX_ERRORS']
cpp_args = ['-DB_USE_POSITIVE_POSIX_ERRORS', '-isystem', '$cpp', '-isystem', '$cpp/x86_64-unknown-haiku']
c_link_args = ['$lib/libposix_error_mapper.a', '-lbsd']
cpp_link_args = ['$lib/libposix_error_mapper.a', '-lbsd']
[host_machine]
system = 'haiku'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
INI
meson setup build mesa --cross-file cross.ini --buildtype=release -Db_ndebug=true \
    -Dplatforms= -Dvulkan-drivers=amd -Dgallium-drivers= -Dopengl=false \
    -Dgles1=disabled -Dgles2=disabled -Degl=disabled -Dglx=disabled -Dgbm=disabled \
    -Dllvm=disabled -Damd-use-llvm=false -Dvideo-codecs=h264dec,h265dec,vp9dec,av1dec \
    -Dzlib=disabled -Dzstd=disabled -Dexpat=disabled -Dxmlconfig=disabled -Dvalgrind=disabled \
    -Dlibunwind=disabled -Dlmsensors=disabled -Dbuild-tests=false -Dshader-cache=disabled \
    -Dvulkan-layers= -Dtools=
ninja -C build -j"${RADV_JOBS:-6}" src/amd/vulkan/libvulkan_radeon.so
