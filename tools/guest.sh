#!/bin/bash
# Only for the disposable, offline VM created by media.py.
set -euo pipefail
[[ $1 == --disposable-vm && -f /probook/guest.sh ]]
if [[ $2 == bootstrap ]]; then
    cp /boot/_packages_/*.hpkg /system/packages/
    cat >"$HOME/config/settings/boot/UserBootscript" <<'BOOT'
#!/bin/bash
sleep 4
mountvolume probook
bash /probook/guest.sh --disposable-vm compile >/probook/build.log 2>&1
sync
shutdown
BOOT
    sync
    shutdown -r
    exit
fi
[[ $2 == compile ]]
cd /probook
uname -svm
# Never install this test driver in either target image.
bash driver.sh --edu
dev=/boot/system/non-packaged/add-ons/kernel/drivers/dev/misc
mkdir -p "$dev"
cp probook_edu.bin "$dev/probook_edu"
sleep 1
result=$(cat /dev/misc/probook_edu)
echo "$result"
[[ $result == 'edu dma table=32768 bytes=4096 partial=64 transfers=20 pixels=ok' ]]
bash build.sh --i2c
# Q35 ports 2 and 3 are private copies of the verified ISO.
df -P
mountvolume -l
for port in 2 3; do
    volume=/dev/disk/scsi/0/$port/0/0
    dir=$(df -P | awk -v dev="$volume" '$1 == dev {print $NF}')
    if [[ -z $dir ]]; then
        dir="/tmp/target$port"
        mkdir "$dir"
        mount -t bfs "$volume" "$dir"
    fi
    [[ $dir == /* && $dir != /boot ]]
    packages="$dir/system/packages"
    test -e "$packages"/haiku-*.hpkg
    cp probook_tools-*.hpkg "$packages/"
    cmp probook_tools-*.hpkg "$packages"/probook_tools-*.hpkg
    if [[ $port == 3 ]]; then
        # Changes are confined to the second disposable ISO copy.
        # Keep just one version of each system library on first boot.
        for pkg in browser/*.hpkg; do
            name=${pkg##*/}
            case ${name%%-*} in
                gcc_syslibs|sqlite|libpng16)
                    rm -f "$packages/${name%%-*}"-*.hpkg ;;
                *) [[ ! -e "$packages/$name" ]] ;;
            esac
            cp "$pkg" "$packages/"
            cmp "$pkg" "$packages/$name"
        done
        cp probook_reader-*.hpkg "$packages/"
        cmp probook_reader-*.hpkg "$packages"/probook_reader-*.hpkg
        cp probook_gpu-*.hpkg "$packages/"
        cmp probook_gpu-*.hpkg "$packages"/probook_gpu-*.hpkg
        cp probook_i2c-*.hpkg "$packages/"
        cmp probook_i2c-*.hpkg "$packages"/probook_i2c-*.hpkg
        cp probook_teclado-*.hpkg "$packages/"
        cmp probook_teclado-*.hpkg "$packages"/probook_teclado-*.hpkg
    fi
    sync
    unmount "$dir"
done
echo PROBOOK_OK
