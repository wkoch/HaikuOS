#!/bin/bash
# Only for a disposable VM launched by tools/verify.py.
set -eu
cd /probook
exec >status.txt 2>&1
trap 'sync; shutdown' EXIT
df -P | awk '$NF=="/boot" {print "boot", $1}'
test -x /system/apps/ProBook
test -x /system/bin/probook-report
test -x /system/bin/probook-input
test -x /system/apps/SoundRecorder
report=$(probook-report)
cp "$report" report.txt
grep -q "^bluetooth_server " report.txt
grep -q "^audio_input " report.txt
grep -q '^probook_tools-' report.txt
if [[ -f /system/add-ons/kernel/drivers/input/i2c_hid ]]; then
    echo "variant i2c"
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
    test ! -e /system/apps/Teclado
    test ! -e /system/add-ons/input_server/devices/probook_keyboard
fi
probook-abnt2
IFS= read -r -t 30 physical
echo "abnt2 $physical"
[[ $physical == 'açãoé-=' ]]
echo PROBOOK_SMOKE_OK
