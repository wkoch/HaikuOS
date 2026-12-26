#!/bin/bash
# Run on Haiku x86_64, in the directory assembled by tools/probook.py.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Haiku && $(uname -m) == x86_64 ]]
out=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
version=0.29.0-1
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
    if [[ $name == probook_gpu ]]; then
        sed -i '/^licenses {/a\    "AMD-Renoir"\n    "libdrm"' "$work/$name/.PackageInfo"
        sed -i '/^copyrights {/a\    "2024 Advanced Micro Devices, Inc."' "$work/$name/.PackageInfo"
    fi
    if [[ $name == probook_reader ]]; then
        sed -i '/^requires {/a\    firefox' "$work/$name/.PackageInfo"
    fi
    # packagefs prefers the system package even over a newer pch_i2c.
    if [[ $name == probook_i2c ]]; then
        echo 'flags { system_package }' >>"$work/$name/.PackageInfo"
    fi
    (cd "$work/$name" && package create -q "$target")
    package list "$target"
}
package_input() {
    drv="$work/probook_i2c"
    mkdir -p "$drv/add-ons/kernel/drivers/input" "$drv/documentation/probook_i2c"
    cp i2c_hid.bin "$drv/add-ons/kernel/drivers/input/i2c_hid"
    mkdir -p "$drv/add-ons/kernel/busses/i2c"
    cp pch_i2c.bin "$drv/add-ons/kernel/busses/i2c/pch_i2c"
    cp NOTICE "$drv/documentation/probook_i2c/"
    package_dir probook_i2c "Driver HID sobre I2C experimental para o ProBook"
}
if [[ ${1:-} == --lab-input ]]; then
    bash driver.sh --lab-input
    package_input
    exit
fi
app="$work/probook_tools"
mkdir -p "$app/apps" "$app/bin" "$app/data/deskbar/menu/Applications"
g++ -std=c++17 -Wall -Wextra -O2 ProBook.cpp -lbe -o "$app/apps/ProBook"
g++ -std=c++17 -Wall -Wextra -O2 Efficiency.cpp -o "$app/bin/probook-efficiency"
g++ -std=c++17 -Wall -Wextra -O2 InputStats.cpp -o "$app/bin/probook-input"
g++ -std=c++17 -Wall -Wextra -O2 AudioProbe.cpp -lmedia -lbe -o "$app/bin/probook-audio"
g++ -std=c++17 -Wall -Wextra -O2 GpuProbe.cpp -lGL -lbe -lgame -o "$app/bin/probook-gpu"
cp probook-report probook-abnt2 "$app/bin/"
chmod 755 "$app/bin/probook-report" "$app/bin/probook-abnt2"
ln -s ../../../../apps/ProBook "$app/data/deskbar/menu/Applications/ProBook"
g++ -std=c++17 -Wall -Wextra -O2 -Wno-multichar Sessao.cpp -lbe -o "$app/bin/probook-sessao"
# Keyboard, touchpad, power mode and shortcuts, once the desktop starts.
mkdir -p "$app/data/user_launch"
cat >"$app/data/user_launch/probook" <<'LAUNCH'
target desktop {
	job x-vnd.ProBook-sessao {
		launch /system/bin/probook-sessao
		requires x-vnd.Be-TSKB
	}
}
LAUNCH
package_dir probook_tools "Painel e diagnóstico do ProBook x360"
if [[ ${1:-} == --i2c ]]; then
    bash driver.sh
    gpu="$work/probook_gpu"
    mkdir -p "$gpu/add-ons/kernel/drivers/bin" "$gpu/add-ons/kernel/drivers/dev/misc"
    mkdir -p "$gpu/data/firmware/probook_gpu" "$gpu/data/licenses"
    cp firmware/renoir_{sdma,vcn}.bin "$gpu/data/firmware/probook_gpu/"
    cp firmware/LICENSE.amdgpu "$gpu/data/licenses/AMD-Renoir"
    chmod 644 "$gpu"/data/firmware/probook_gpu/*.bin "$gpu/data/licenses/AMD-Renoir"
    mkdir -p "$gpu/bin"
    cp LICENSE.libdrm "$gpu/data/licenses/libdrm"
    g++ -std=c++17 -O2 -Wall -Wextra -Werror DrmProbe.cpp -o "$gpu/bin/probook-sdma"
    cp probook_gpu.bin "$gpu/add-ons/kernel/drivers/bin/probook_gpu"
    ln -s ../../bin/probook_gpu "$gpu/add-ons/kernel/drivers/dev/misc/probook_gpu"
    fox="$work/probook_reader/apps/Firefox"
    mkdir -p "$fox/browser/extensions" "$fox/browser/defaults/preferences"
    cp leitura.xpi "$fox/browser/extensions/leitura@probook.local.xpi"
    # Allow bundled extensions only in the application scope (4).
    # Preserve automatic disabling in profile, user and system scopes.
    echo 'pref("extensions.autoDisableScopes", 11);' > "$fox/browser/defaults/preferences/probook.js"
    # AV1 costs the most CPU, and so heat, to decode without the GPU.
    echo 'pref("media.av1.enabled", false);' >> "$fox/browser/defaults/preferences/probook.js"
    mkdir -p "$fox/distribution"
    cat >"$fox/distribution/policies.json" <<'POLICIES'
{"policies": {"Permissions": {"Autoplay": {"Allow": ["https://www.youtube.com"]}}}}
POLICIES
    package_dir probook_reader "Leitura automática do Firefox para o ProBook"
    package_dir probook_gpu "Sonda PCI de vídeo do ProBook"
    package_input
fi

keyboard="$work/probook_teclado"
mkdir -p "$keyboard/apps" "$keyboard/add-ons/input_server/devices" \
    "$keyboard/data/deskbar/menu/Applications"
g++ -std=c++17 -Wall -Wextra -O2 -DLAUNCHER Teclado.cpp -lbe -o "$keyboard/apps/Teclado"
g++ -std=c++17 -Wall -Wextra -O2 -fPIC -shared Teclado.cpp -lbe \
    -o "$keyboard/add-ons/input_server/devices/probook_keyboard"
ln -s ../../../../apps/Teclado "$keyboard/data/deskbar/menu/Applications/Teclado"
package_dir probook_teclado "Teclado virtual em português para o modo tablet"
