#!/bin/bash
# Only for a disposable VM launched by tools/verify.py.
set -eu
cd /probook
exec >status.txt 2>&1
trap 'sync; shutdown' EXIT
df -P | awk '$NF=="/boot" {print "boot", $1}'
test ! -e /dev/misc/probook_edu
test ! -e /system/add-ons/kernel/drivers/bin/probook_edu
test -x /system/apps/ProBook
test -x /system/bin/probook-report
test -x /system/bin/probook-input
test -x /system/apps/SoundRecorder
report=$(probook-report)
cp "$report" report.txt
grep -E "^efficiency elapsed_s=[0-9.]+ cpu_pct=[0-9.]+ used_mib=[0-9.]+" report.txt
# Remember the initial CLI report so the panel test ignores it.
baseline="$report"
grep -qx 'gpu_gl_pixel ok' report.txt
grep -q '^gpu_renderer .' report.txt
echo 'gl pixel OK'
grep -q "^bluetooth_server " report.txt
grep -q "^audio_input " report.txt
grep -q '^probook_tools-' report.txt
if [[ -f /system/add-ons/kernel/drivers/input/i2c_hid ]]; then
    echo "variant i2c"
    grep -q '^gpu_pci 1234:1111 .*mem=1 ' report.txt
    grep -q '^gpu_boot .* in_bar0=1$' report.txt
    grep -q '^probook_gpu-' report.txt
    if grep -q '^probook_browser-' report.txt; then exit 1; fi
    grep -q '^probook_reader-' report.txt
    test -f /system/apps/Firefox/browser/extensions/leitura@probook.local.xpi
    test -x /system/apps/QuickLaunch
    for attempt in 1 2 3 4 5 6 7 8 9 10; do
        test -s /boot/home/config/settings/shortcuts_settings && break
        sleep 1
    done
    test -s /boot/home/config/settings/shortcuts_settings
    echo 'launcher shortcut OK'
    test -e /boot/home/config/settings/probook_sessao
    grep -q youtube /system/apps/Firefox/distribution/policies.json
    grep -qx 'energia frio' report.txt
    grep -q '^amd_pstates ' report.txt
    echo 'session setup OK'
    grep -q '^firefox-' report.txt
    test ! -e /system/bin/firefox-eco
    echo 'gpu aperture OK'
    size=16384
    if grep -q '^boot /dev/disk/nvme/' status.txt; then size=32768; fi
    grep -qx "gpu_memory capacity_kib=$size visible_kib=$size" report.txt
    echo "gpu memory $size OK"
    grep -Eq '^gpu_staging pages=34 runs=([1-9]|[12][0-9]|3[0-5]) commands=2048 copy=67584 submitted=0$' report.txt
    echo 'gpu staging OK'
    grep -qx 'gpu_layout source=virtual window_mib=16 relocated=0' report.txt
    full=$(probook-gpu --full-hd)
    echo "$full"
    grep -qx 'gpu_table contiguous=32768 identity_pages=4060 installed=0' <<< "$full"
    grep -Eq '^gpu_fullhd pages=4052 runs=[1-9][0-9]{0,3} commands=2048 copy=8296448 submitted=0$' <<< "$full"
    echo 'gpu fullhd OK'
    test -f /system/data/licenses/libdrm
    rc=0
    render=$(probook-sdma --copy) || rc=$?
    [[ $rc == 77 && $render == 'sdma_render unavailable submitted=0' ]]
    echo 'gpu render absent OK'
    test -s /system/data/licenses/AMD-Renoir
    grep -qx 'gpu_firmware sdma=00000028 bytes=17152 vcn=08118012 bytes=406976 uploaded=0' report.txt
    echo 'gpu firmware OK'
    if ! grep -a -q AMDI0010-rx /system/add-ons/kernel/busses/i2c/pch_i2c; then
        echo "Controlador I2C experimental ausente"
        exit 1
    fi
    test -x /system/apps/Teclado
    test -f /system/add-ons/input_server/devices/probook_keyboard
    grep -q '^probook_i2c-' report.txt
    grep -q '^probook_teclado-' report.txt
    /system/apps/Teclado
    IFS= read -r -t 30 typed
    [[ $typed == 'Ação' ]]
    echo "keyboard $typed"
else
    echo "variant base"
    test ! -e /system/data/firmware/probook_gpu
    grep -qx 'gpu_pci unavailable' report.txt
    test ! -e /system/bin/firefox-eco
    if grep -a -q AMDI0010-rx /system/add-ons/kernel/busses/i2c/pch_i2c; then exit 1; fi
    test ! -e /system/apps/Teclado
    test ! -e /system/add-ons/input_server/devices/probook_keyboard
fi
probook-abnt2
if cmp -s /boot/home/config/settings/Key_map '/boot/system/data/Keymaps/Brazilian (ABNT2)'; then
    echo 'abnt2 file matches'
else
    echo 'abnt2 file differs'
fi
IFS= read -r -t 30 physical
echo "abnt2 $physical"
[[ $physical == 'açãoé-=' ]]
if [[ -f /system/add-ons/kernel/drivers/input/i2c_hid ]] && grep -q '^boot /dev/disk/usb/' status.txt; then
    probook-audio --test >mic.txt
    probook-audio --tone >tone.txt
    cat mic.txt tone.txt
    grep -qx 'audio_input flat' mic.txt
    grep -qx 'audio_output sent' tone.txt
    echo "hda flat sent"
    /system/apps/ProBook &
    # This VM has a fresh Desktop. Match completed reports, never filename order.
    for n in {1..4}; do
        found=false
        for attempt in {1..30}; do
            for file in "$HOME"/Desktop/ProBook-*; do
                [[ -f $file && $file != "$baseline" && ! -f ${file##*/} ]] || continue
                grep -q '^probook_tools-' "$file" || continue
                cp "$file" .
                grep -E '^(panel |snapshot [0-9] panel )' "$file"
                case $n in
                    1) grep -qx 'panel hits=0 primary=0 secondary=0 up=0' "$file" ;;
                    2) grep -qx 'panel hits=9 primary=9 secondary=0 up=9' "$file" ;;
                    3) grep -qx 'panel hits=1 primary=2 secondary=0 up=2' "$file" ;;
                    4)
                        grep -E '^audio_(test|meter|replay) ' "$file"
                        grep -qx 'audio_test flat' "$file"
                        grep -Eq '^audio_meter buffers=[1-9][0-9]* span_ppm=0$' "$file"
                        grep -qx 'audio_replay skipped' "$file"
                        grep -qx 'panel hits=0 primary=0 secondary=0 up=0' "$file"
                        grep -qx 'snapshot 0 panel hits=0 primary=0 secondary=0 up=0' "$file"
                        grep -qx 'snapshot 1 panel hits=9 primary=9 secondary=0 up=9' "$file"
                        grep -qx 'snapshot 2 panel hits=1 primary=2 secondary=0 up=2' "$file"
                        ;;
                esac
                found=true
                break 2
            done
            sleep 1
        done
        [[ $found == true ]]
    done
    echo "panel history OK"
fi
if [[ -f /system/add-ons/kernel/drivers/input/i2c_hid ]] && grep -q '^boot /dev/disk/nvme/' status.txt; then
    probook-audio --listen >replay.txt
    cat replay.txt
    grep -qx 'audio_input signal' replay.txt
    grep -qx 'audio_replay sent' replay.txt
    python3 -u webtest.py
fi
echo PROBOOK_SMOKE_OK
