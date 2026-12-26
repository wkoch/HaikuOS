#!/bin/bash
set -euo pipefail
[[ $1 == --vm && -e /probook/lab-check.sh ]]
cd /probook
exec >lab.log 2>&1
trap 'sync; shutdown' EXIT
trap 'echo "Erro na linha $LINENO"' ERR
uname -svm
df -P
ls /system/packages/{haiku,mesa*,amdgpu*,libdrm,vulkan_loader,probook*,firefox}-*.hpkg
cat "$HOME/config/settings/kernel/drivers/amdgpu"
grep -qx 'devices 1636' "$HOME/config/settings/kernel/drivers/amdgpu"
test -f /system/packages/mesa_radeon-26.2.6-2-x86_64.hpkg
test -f /system/lib/libdrm_amdgpu.so
test -f /system/lib/libffi.so.8
probook-efficiency | grep -E "^efficiency elapsed_s=[0-9.]+ cpu_pct=[0-9.]+ used_mib=[0-9.]+"
test -x /system/bin/probook-sdma
test -e /system/add-ons/kernel/drivers/input/i2c_hid
grep -aq AMDI0010-rx /system/add-ons/kernel/busses/i2c/pch_i2c
test -f /system/add-ons/kernel/drivers/bin/amdgpu
test ! -e /system/add-ons/kernel/drivers/bin/probook_gpu
ls /system/data/firmware/amdgpu/renoir*
for part in asd ce dmcub gpu_info me mec mec2 pfp rlc sdma ta vcn; do
    test -s "/system/data/firmware/amdgpu/renoir_$part.bin"
done
test -x /system/apps/Firefox/Firefox
test -e /system/apps/Firefox/browser/extensions/leitura@probook.local.xpi
for i in {1..40}; do
    if grep -q '^LAB_REPORT$' "$HOME"/Desktop/ProBook-Radeon-* 2>/dev/null; then break; fi
    sleep 1
done
cat "$HOME"/Desktop/ProBook-Radeon-*
cat /tmp/probook-video.log
grep -qx 'sdma_render unavailable submitted=0' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'sdma_exit 77' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'gpu_gl_pixel ok' "$HOME"/Desktop/ProBook-Radeon-*
probook-sdma --library | grep -x 'sdma_library ok'
grep -qx 'video_library ok' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'video_caps_exit 77' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'video_caps unavailable' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'video_decode unavailable' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'video_exit 77' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'compose_result unavailable' "$HOME"/Desktop/ProBook-Radeon-*
grep -qx 'compose_exit 77' "$HOME"/Desktop/ProBook-Radeon-*
probook-video --window-check | grep -x 'present_window 960x540 ok'
rc=0
probook-video --present >present.log 2>&1 || rc=$?
test "$rc" = 77
grep -x 'present_result unavailable' present.log
/system/apps/Firefox/probook-surface --ipc-check
for codec in h264 hevc vp9; do
    test -s /system/data/probook/video/"$codec"/packets
    test -s /system/data/probook/video/"$codec"/sizes
    for mode in normal shared ipc; do
        args=("$codec")
        if [[ $mode != normal ]]; then args+=("--$mode"); fi
        rc=0
        /system/apps/Firefox/probook-surface "${args[@]}" >surface.log 2>&1 || rc=$?
        test "$rc" = 77
        grep -x 'surface_result unavailable' surface.log
    done
done
test -f /system/apps/Firefox/lib/libavcodec.so.63
test -f /system/apps/Firefox/lib/libavutil.so.61
test -f /system/lib/libavcodec.so.60
test ! -e /system/lib/libavcodec.so.63
profile=$(mktemp -d)
echo 'user_pref("browser.dom.window.dump.enabled",true);' >"$profile/user.js"
# Keep testing the codec even when a user-facing preference discourages AV1.
echo 'user_pref("media.av1.enabled",true);' >>"$profile/user.js"
MOZ_LOG=FFmpegVideo:5 PROBOOK_VIDEO_TRACE=1 /system/apps/Firefox/Firefox -no-remote -profile "$profile" file:///probook/lab-web.html >firefox.log 2>&1 &
pid=$!
sample_pid=
# stderr is shared with other Firefox processes. Count complete markers
# even when unrelated output lands on the same line.
count_frames() {
    local codec=$1
    grep -oF "probook_ffmpeg $codec software 640x360 yuv420p" firefox.log | wc -l || true
}
for step in {1..40}; do
    frames=$(count_frames h264)
    if [[ -z $sample_pid ]] && (( frames > 0 )); then
        probook-efficiency 8 >playback.metrics &
        sample_pid=$!
    fi
    if grep -q '^probook_web clip=6 ' firefox.log; then break; fi
    sleep 1
done
# Allow the terminal video event, Canvas readback and QEMU screenshot.
sleep 10
if ! kill -0 "$pid"; then
    tail -20 firefox.log
    exit 1
fi
kill "$pid"
wait "$pid" || true
wait "$sample_pid"
frames=$(count_frames h264)
hevc=$(count_frames hevc)
vp9=$(count_frames vp9)
grep '^efficiency ' playback.metrics
for i in {1..6}; do
    grep -E "^probook_web clip=$i total=60 dropped=[0-9]+ gaps=[1-9][0-9]* p95_us=[0-9]+ p99_us=[0-9]+$" firefox.log
done
shared=$(grep -oF "Create a video data from a shmem image=" firefox.log | wc -l || true)
echo "Firefox Gecko shmem=${shared//[[:space:]]/}"
echo "Firefox private FFmpeg software h264=$frames hevc=$hevc vp9=$vp9"
(( frames >= 120 && hevc >= 60 && vp9 >= 60 ))
if grep -q 'probook_ffmpeg .* vulkan ' firefox.log; then exit 1; fi
echo LAB_CHECKED
