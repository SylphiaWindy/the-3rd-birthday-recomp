#!/bin/bash
# Build environment for the Linux version: an Ubuntu 22.04 folder (its glibc 2.35 is old enough for
# SteamOS 3 and the distributions of the last years) with the compiler and the libraries we link.
#   sudo bash scripts/linux/make_buildroot.sh <folder>
# Afterwards: sudo bash scripts/linux/build_appimage.sh <folder>
# Everything comes from Ubuntu, libsdl.org's GitHub and ffmpeg.org; the versions are fixed here.
set -euo pipefail
R="$(realpath -m "${1:?usage: make_buildroot.sh <folder>}")"
SDL=3.4.22 FFMPEG=9.0.3
BASE=http://cdimage.ubuntu.com/ubuntu-base/releases/22.04/release
IMG=ubuntu-base-22.04.5-base-amd64.tar.gz
mkdir -p "$R/dl" "$R/root"
get() { [ -s "$R/dl/$1" ] || { curl -fL --retry 3 -sS -o "$R/dl/$1.part" "$2" && mv "$R/dl/$1.part" "$R/dl/$1"; }; }
get "$IMG" "$BASE/$IMG" &
get SHA256SUMS "$BASE/SHA256SUMS" &
get SDL3-$SDL.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL3-$SDL.tar.gz" &
get ffmpeg-$FFMPEG.tar.xz "https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.xz" &
get runtime-x86_64 "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64" &
wait
( cd "$R/dl" && grep " \*\?$IMG\$" SHA256SUMS | sha256sum -c - )
[ -x "$R/root/usr/bin/apt-get" ] || tar -xpf "$R/dl/$IMG" -C "$R/root"
cp -L /etc/resolv.conf "$R/root/etc/resolv.conf"
. "$(dirname "$0")/chroot.sh"
enter "$R/root" bash -euc '
export DEBIAN_FRONTEND=noninteractive
echo "APT::Install-Recommends \"0\";" > /etc/apt/apt.conf.d/99small
apt-get update -qq
apt-get install -y -qq build-essential cmake ninja-build nasm pkg-config patchelf file xz-utils squashfs-tools ca-certificates \
  python3.11 python3.11-minimal libfreetype-dev libpng-dev zlib1g-dev libvulkan-dev libxxhash-dev fonts-droid-fallback fonts-dejavu-core \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
  libwayland-dev libdecor-0-dev libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev \
  libasound2-dev libpulse-dev libpipewire-0.3-dev libjack-jackd2-dev libsndio-dev libdbus-1-dev libibus-1.0-dev libudev-dev \
  libusb-1.0-0-dev liburing-dev xvfb xauth mesa-vulkan-drivers vulkan-tools curl procps >/dev/null
'
rm -rf "$R/root/src"; mkdir -p "$R/root/src"
tar -xf "$R/dl/SDL3-$SDL.tar.gz" -C "$R/root/src" & tar -xf "$R/dl/ffmpeg-$FFMPEG.tar.xz" -C "$R/root/src" & wait
enter "$R/root" bash -euc '
( cd /src/SDL3-* && cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/t3b -DCMAKE_INSTALL_LIBDIR=lib \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF >/src/sdl.log 2>&1 && ninja -C b install >>/src/sdl.log 2>&1 ) &
a=$!
# only what the movies need: H.264, software
( cd /src/ffmpeg-* && ./configure --prefix=/opt/t3b --libdir=/opt/t3b/lib --disable-everything --disable-programs --disable-doc --disable-network \
    --disable-autodetect --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale --disable-swresample \
    --enable-decoder=h264 --enable-parser=h264 --enable-static --disable-shared --enable-pic >/src/ffmpeg.log 2>&1 \
    && make -j"$(nproc)" install >>/src/ffmpeg.log 2>&1 ) &
b=$!
wait $a; wait $b
ls /opt/t3b/lib'
echo "ready: $R"
