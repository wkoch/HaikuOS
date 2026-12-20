#!/bin/bash
# Only inside the isolated QEMU builder. Port 2 holds a fresh nightly copy.
set -euo pipefail
[[ $1 == --vm && -f /probook/radv-sysroot.sh ]]
cd /probook
if [[ ${2:-} != compile ]]; then
    cp /boot/_packages_/*.hpkg /system/packages/
    cat >"$HOME/config/settings/boot/UserBootscript" <<'BOOT'
#!/bin/bash
sleep 4
mountvolume probook
bash /probook/radv-sysroot.sh --vm compile >/probook/lab.log 2>&1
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
work=$(mktemp -d)
cd "$work"
package extract /probook/libdrm-*.hpkg
ls lib
mkdir firefox ffvpx
(cd firefox && package extract /probook/firefox-161.0-1-x86_64.hpkg apps/Firefox/lib/lib{gkcodecs,mozavcodec,mozavutil}.so)
cp firefox/apps/Firefox/lib/lib*.so ffvpx/
(cd firefox && package extract /probook/libvpx-1.13.1-1-x86_64.hpkg)
cp -L firefox/lib/libvpx.so.8 ffvpx/
cd /boot/system
ls develop/lib | grep -E 'stdc|gcc|root|bsd|posix|crt|.o$'
mkdir -p "$work/develop/lib"
for name in libgcc.a crtbeginS.o crtendS.o crti.o crtn.o crtbegin.o crtend.o; do
    file=$(gcc -print-file-name="$name")
    if [[ -f $file ]]; then cp -L "$file" "$work/develop/lib/"; fi
done
cpp=$(find develop -name vector -type f | head -n 1)
echo "C++ headers $cpp"
[[ $cpp == develop/*/vector ]]
tar -chf /probook/sysroot.tar "${cpp%/vector}" develop/headers develop/lib/*.o develop/lib/libposix_error_mapper.a lib/libgcc_s.so.1 lib/lib{root,bsd,stdc++,gcc_s,be,network}.so -C "$work" ffvpx develop/lib lib/libdrm.so lib/libdrm_amdgpu.so
echo LAB_BUILT
