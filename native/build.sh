#!/bin/bash
# Run on Haiku x86_64, in the directory assembled by tools/probook.py.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Haiku && $(uname -m) == x86_64 ]]
out=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
version=0.6.0-1
package_dir() {
    local name=$1 summary=$2
    local target="$out/$name-$version-x86_64.hpkg"
    cat >"$work/$name/.PackageInfo" <<INFO
name $name
version $version
architecture x86_64
summary "$summary"
description "$summary. Projeto independente para HP 18Z98LA."
vendor "ProBook Haiku"
packager "ProBook Haiku"
copyrights {
    "ProBook Haiku contributors and Haiku authors"
}
licenses {
    "MIT"
}
provides {
    $name = $version
}
requires {
    haiku
}
INFO
    # packagefs prefers the system package even over a newer pch_i2c.
    if [[ $name == probook_i2c ]]; then
        echo 'flags { system_package }' >>"$work/$name/.PackageInfo"
    fi
    (cd "$work/$name" && package create -q "$target")
    package list "$target"
}
app="$work/probook_tools"
mkdir -p "$app/apps" "$app/bin" "$app/data/deskbar/menu/Applications"
g++ -std=c++17 -Wall -Wextra -O2 ProBook.cpp -lbe -o "$app/apps/ProBook"
g++ -std=c++17 -Wall -Wextra -O2 InputStats.cpp -o "$app/bin/probook-input"
g++ -std=c++17 -Wall -Wextra -O2 AudioProbe.cpp -lmedia -lbe -o "$app/bin/probook-audio"
cp probook-report probook-abnt2 "$app/bin/"
chmod 755 "$app/bin/probook-report" "$app/bin/probook-abnt2"
ln -s ../../../../apps/ProBook "$app/data/deskbar/menu/Applications/ProBook"
package_dir probook_tools "Painel e diagnóstico do ProBook x360"
if [[ ${1:-} == --i2c ]]; then
    bash driver.sh
    drv="$work/probook_i2c"
    mkdir -p "$drv/add-ons/kernel/drivers/input" "$drv/documentation/probook_i2c"
    cp i2c_hid.bin "$drv/add-ons/kernel/drivers/input/i2c_hid"
    mkdir -p "$drv/add-ons/kernel/busses/i2c"
    cp pch_i2c.bin "$drv/add-ons/kernel/busses/i2c/pch_i2c"
    cp NOTICE "$drv/documentation/probook_i2c/"
    package_dir probook_i2c "Driver HID sobre I2C experimental para o ProBook"
fi

keyboard="$work/probook_teclado"
mkdir -p "$keyboard/apps" "$keyboard/add-ons/input_server/devices" \
    "$keyboard/data/deskbar/menu/Applications"
g++ -std=c++17 -Wall -Wextra -O2 -DLAUNCHER Teclado.cpp -lbe -o "$keyboard/apps/Teclado"
g++ -std=c++17 -Wall -Wextra -O2 -fPIC -shared Teclado.cpp -lbe \
    -o "$keyboard/add-ons/input_server/devices/probook_keyboard"
ln -s ../../../../apps/Teclado "$keyboard/data/deskbar/menu/Applications/Teclado"
package_dir probook_teclado "Teclado virtual em português para o modo tablet"
