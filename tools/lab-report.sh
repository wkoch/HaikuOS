#!/bin/bash
# First-boot lab observation. No account, URL, network or external drive data.
(
    sleep 8
    umask 077
    output=$(mktemp /tmp/ProBook-Radeon-XXXXXX) || exit 1
    {
        uname -svm
        probook-efficiency || echo "efficiency unavailable"
        if [[ -e "$HOME/config/settings/kernel/drivers/amdgpu_boot_guard" ]]; then
            echo 'boot_guard present'
        fi
        probook-gpu | grep -E '^gpu_(display|renderer|gl_pixel) '
        /system/bin/probook-sdma --library
        /system/bin/probook-sdma --copy
        echo "sdma_exit $?"
        /system/bin/probook-video --library 2> /tmp/probook-video.log
        /system/bin/probook-video --caps 2>> /tmp/probook-video.log
        echo "video_caps_exit $?"
        /system/bin/probook-video --decode 2>> /tmp/probook-video.log
        echo "video_exit $?"
        /system/bin/probook-video --compose 2>> /tmp/probook-video.log
        echo "compose_exit $?"
        for file in /system/packages/{amdgpu_linux,probook_radeon,mesa_radeon,libdrm,firefox}-*.hpkg; do
            [[ -f $file ]] && echo "${file##*/}"
        done
        echo LAB_REPORT
    } >"$output"
    mv "$output" "$HOME/Desktop/${output##*/}"
) &
