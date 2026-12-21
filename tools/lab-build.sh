#!/bin/bash
# Only inside the isolated QEMU builder. Port 2 holds a fresh nightly copy.
set -euo pipefail
[[ $1 == --vm && -f /probook/lab-build.sh ]]
cd /probook
if [[ ${2:-} != compile ]]; then
    cp /boot/_packages_/*.hpkg /system/packages/
    cat >"$HOME/config/settings/boot/UserBootscript" <<'BOOT'
#!/bin/bash
sleep 4
mountvolume probook
bash /probook/lab-build.sh --vm compile >/probook/lab.log 2>&1
sync
shutdown
BOOT
    sync
    shutdown -r
    exit
fi
exec >lab.log 2>&1
uname -svm
uname -v | grep -q hrev60317
bash kit/build.sh --lab-input
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-unused-parameter video/firefox_compositor.cpp -lbe -o test-window
./test-window
g++ -std=c++17 -O2 -Wall -Wextra -Werror -DMOZ_WIDGET_HAIKU video/swgl.cpp -o test-swgl
./test-swgl
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -Ivideo video/Decode.cpp -o probook-video -lgame -lbe
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -Ivideo \
    video/firefox/Surface.cpp codec/libavcodec.so.63 codec/libavutil.so.61 -lgame -lbe -lnetwork -o probook-surface
trap 'echo "Erro na linha $LINENO"' ERR
volume=/dev/disk/scsi/0/2/0/0
target=$(df -P | awk -v dev="$volume" '$1 == dev {print $NF}')
if [[ -z $target ]]; then
    target=$(mktemp -d)
    mount -t bfs "$volume" "$target"
fi
[[ $target == /* && $target != /boot && ! -L $target ]]
packages="$target/system/packages"
ls "$packages"/haiku-*.hpkg
test -e "$packages"/haiku-r1~beta6_hrev60317-*.hpkg
df -P
ls -lh "$packages" | grep -E 'mesa|vulkan|libdrm|gcc_syslibs|sqlite|libpng16' || true
# Keep the stable kernel drivers out of the nightly.
work=$(mktemp -d)
(cd "$work" && package extract /probook/probook_gpu-*.hpkg)
test -f "$work/bin/probook-sdma"
for folder in home home/config home/config/settings home/config/settings/boot home/config/settings/kernel home/config/settings/kernel/drivers ; do
    [[ ! -L "$target/$folder" ]]
    mkdir -p "$target/$folder"
done
settings="$target/home/config/settings"
test ! -e "$settings/kernel/drivers/amdgpu"
echo 'devices 1636' >"$settings/kernel/drivers/amdgpu"
[[ ! -L "$settings/boot/UserBootscript" ]]
cat lab-report.sh >>"$settings/boot/UserBootscript"
chmod +x "$settings/boot/UserBootscript"
# Only remove packages superseded by the pinned port on this disposable copy.
rm -f "$packages"/{mesa,mesa_devel,mesa_swpipe,libdrm,vulkan_loader}-*.hpkg
# The nightly has 181 MiB free. Only ship the firmware families used by Renoir.
firmware=$(mktemp -d)
# Extract the original archive on the temporary target. After activating
# gcc the builder no longer has enough room for the full firmware set.
unpacked=$(mktemp -d "$target/.firmware-XXXXXX")
(cd "$unpacked" && package extract /probook/amdgpu_firmware-*.hpkg)
mkdir "$work/renoir"
for file in "$unpacked"/data/firmware/amdgpu/{renoir,raven,raven2,picasso}_*.bin; do
    [[ -f $file ]] && cp -L "$file" "$work/renoir/"
done
ls "$work"/renoir/renoir_*.bin
mkdir -p "$firmware/data/firmware"
cp -R "$unpacked/data/licenses" "$firmware/data/"
[[ $unpacked == "$target"/.firmware-?????? ]]
rm -r "$unpacked"
mv "$work/renoir" "$firmware/data/firmware/amdgpu"
cp "$work/data/licenses/libdrm" "$firmware/data/licenses/"
# The Haiku runtime loader searches %A/lib first. Only the lab Firefox
# sees these libraries. Preserve the operating system's libavcodec.so.60.
mkdir -p "$firmware/bin" "$firmware/apps/Firefox/lib"
mkdir -p "$firmware/data/probook"
cp -R video/samples "$firmware/data/probook/video"
cp probook-surface "$firmware/apps/Firefox/"
chmod +x "$firmware/apps/Firefox/probook-surface"
cp codec/libavcodec.so.63 codec/libavutil.so.61 "$firmware/apps/Firefox/lib/"
chmod +x "$firmware/apps/Firefox/lib/"*.so.*
cp ffvpx/{dav1d-license,ffvpx-license} "$firmware/data/licenses/"
cp codec/FFmpeg-LGPL "$firmware/data/licenses/"
cp "$work/bin/probook-sdma" "$firmware/bin/"
cp probook-video "$firmware/bin/"
chmod +x "$firmware/bin/"probook-{sdma,video}
cat > "$firmware/.PackageInfo" <<'INFO'
name probook_radeon
version 0.27.0-1
architecture x86_64
summary "Testes de vídeo H.264, SDMA e firmwares AMD para o ProBook"
description "Firmware AMD de 20261019 e FFmpeg 9.1 modificado para Vulkan Video no Firefox."
vendor "ProBook Haiku"
packager "ProBook Haiku"
copyrights {
 "ProBook Haiku contributors"
 "Advanced Micro Devices, Inc."
 "FFmpeg developers"
}
licenses {
 "MIT"
 "AMD firmware"
 "libdrm"
 "FFmpeg-LGPL"
 "ffvpx-license"
 "dav1d-license"
}
provides {
 probook_radeon = 0.27.0
}
requires {
 haiku
 amdgpu_linux
 libdrm
 vulkan_loader
}
INFO
(cd "$firmware" && package create -q "$packages/probook_radeon-0.27.0-1-x86_64.hpkg")
# Repack only the Vulkan driver. Use staging space on the disposable target.
mesa=$(mktemp -d "$target/.mesa-XXXXXX")
(cd "$mesa" && package extract /probook/mesa_radeon-26.2.6-1-x86_64.hpkg)
cp radv/mesa.PackageInfo "$mesa/.PackageInfo"
mkdir -p "$mesa/data/licenses"
cp radv/port-license radv/mesa-license "$mesa/data/licenses/"
cp radv/libvulkan_radeon.so "$mesa/lib/"
(cd "$mesa" && package create -q "$packages/mesa_radeon-26.2.6-2-x86_64.hpkg")
[[ $mesa == "$target"/.mesa-?????? ]]
rm -r "$mesa"
rm -f "$packages"/{gcc_syslibs,libpng16,sqlite}-*.hpkg
for file in amdgpu_linux-*.hpkg libdrm-*.hpkg vulkan_loader-*.hpkg kit/probook_i2c-*.hpkg probook_{tools,reader,teclado}-*.hpkg browser/*.hpkg; do
    name=${file##*/}
    if [[ $file == browser/* ]] && compgen -G "$packages/${name%%-*}-*.hpkg" >/dev/null; then
        echo "Mantido da nightly: ${name%%-*}"
        continue
    fi
    echo "Install $name"
    if [[ $name == firefox-161.0-1-x86_64.hpkg ]]; then
        # Update a disposable package copy. Preserve Firefox resources and metadata.
        ff=$(mktemp -d)
        mkdir -p "$ff/apps/Firefox/lib"
        cp ffvpx/libmozavcodec.so "$ff/apps/Firefox/lib/"
        chmod +x "$ff/apps/Firefox/lib/libmozavcodec.so"
        (cd "$ff" && package add -f -q "/probook/$file" apps/Firefox/lib/libmozavcodec.so)
    fi
    cp "$file" "$packages/"
    cmp "$file" "$packages/$name"
done
df -P
sync
unmount "$target"
echo LAB_BUILT
