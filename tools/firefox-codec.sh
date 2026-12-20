#!/bin/bash
set -euo pipefail
target=$1
sdk=$2
vk=$3
mkdir -p "$target"; cd "$target"
common=(--disable-autodetect --disable-everything --disable-doc --disable-programs --disable-network
  --disable-avfilter --disable-avformat --disable-avdevice --disable-swscale --disable-swresample
  --enable-pic --disable-debug --disable-static --enable-shared --enable-vulkan --enable-pthreads
  --enable-decoder=h264,hevc,vp9,vp8,aac,aac_latm,mp3,flac,opus,vorbis,ac3,eac3,alac
  --enable-hwaccel=h264_vulkan,hevc_vulkan,vp9_vulkan --enable-parser=h264,hevc,vp9,aac,mpegaudio
  --extra-cflags="-I$vk" --disable-vulkan-static --pkg-config=false)
if [[ $target == haiku ]]; then
  cc="clang --target=x86_64-unknown-haiku --sysroot=$sdk -B$sdk/boot/system/develop/lib"
  common+=(--enable-cross-compile --target-os=haiku --arch=x86_64 --cc="$cc"
    --ar=llvm-ar --nm=llvm-nm --ranlib=llvm-ranlib --strip=llvm-strip)
fi
../ffmpeg/configure "${common[@]}"
make -j"${RADV_JOBS:-6}" libavcodec/libavcodec.so
