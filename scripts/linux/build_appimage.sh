#!/bin/bash
# The Linux package, one file: dist/The3rdBirthday-<version>-x86_64.AppImage.
#   sudo bash scripts/linux/build_appimage.sh <the folder from make_buildroot.sh>
# It holds NO game code or data: the runtime, the start window, the libraries they need and the kit
# that builds game.so from the player's own disc image (see scripts/package.ps1 for Windows).
set -euo pipefail
R="$(realpath "${1:?usage: make the build folder first (make_buildroot.sh), then name it here}")"
REPO="$(realpath "$(dirname "$0")/../..")"
. "$REPO/scripts/linux/chroot.sh"
V="$(tr -d '[:space:]' < "$REPO/VERSION")"
mkdir -p "$R/out"
in_root() { BIND="$REPO:repo $R/out:out" enter "$R/root" "$@"; }
# the program and the kit don't depend on each other
in_root bash /repo/scripts/linux/build_runtime.sh > "$R/out/runtime.log" 2>&1 & a=$!
in_root bash /repo/scripts/linux/make_kit.sh /out/kit > "$R/out/kit.log" 2>&1 & b=$!
wait $a || { tail -40 "$R/out/runtime.log"; exit 1; }
wait $b || { tail -40 "$R/out/kit.log"; exit 1; }
in_root env V="$V" bash -euo pipefail -c '
A=/out/AppDir; S=$A/usr/share/t3b; rm -rf $A; mkdir -p $A/usr/{bin,lib} $S/assets $S/licenses
for f in t3b-game the-3rd-birthday; do cp /out/bin/$f $A/usr/bin/; strip $A/usr/bin/$f; done
cp -L /opt/t3b/lib/libSDL3.so.0 $A/usr/lib/; strip --strip-unneeded $A/usr/lib/libSDL3.so.0
cp /usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf $S/ui.ttf; cp /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf $S/latin.ttf
cp -r /repo/runtime/font $S/; cp -r /repo/runtime/assets/vfpu $S/assets/; cp -r /repo/unlocks /repo/mods $S/; cp -r /out/kit $S/
cp /repo/docs/CHANGELOG.md $S/
cp /repo/runtime/LICENSE $S/licenses/THIS_PROJECT_GPL2.txt
cp /src/SDL3-*/LICENSE.txt $S/licenses/SDL3.txt; cp /src/ffmpeg-*/COPYING.LGPLv2.1 $S/licenses/FFmpeg_LGPL2.1.txt
for p in libfreetype6 libpng16-16 zlib1g libbrotli1 fonts-droid-fallback fonts-dejavu-core; do cp -L /usr/share/doc/$p/copyright $S/licenses/$p.txt; done
cat > $S/licenses/README.txt <<E
This project: GPL-2.0-or-later. Its source, with the scripts that build this file (scripts/linux):
https://github.com/SylphiaWindy/the-3rd-birthday-recomp
SDL 3 (zlib licence, https://libsdl.org). FFmpeg, only its H.264 decoder, unchanged, linked in
(LGPL 2.1 or later, https://ffmpeg.org; the version and options are in scripts/linux/make_buildroot.sh).
FreeType, libpng, zlib, brotli and the fonts (Droid Sans Fallback, Apache 2.0; DejaVu Sans, Bitstream Vera licence): from Ubuntu 22.04.
The compiler and Python that build the game on your PC: kit/licenses.
E
cat > $A/the-3rd-birthday.desktop <<E
[Desktop Entry]
Type=Application
Name=The 3rd Birthday
Name[zh_CN]=第三次生日
Comment=PC port (needs your own disc image)
Comment[zh_CN]=PC 移植版（需要你自己的光盘镜像）
Exec=the-3rd-birthday
Icon=the-3rd-birthday
Categories=Game;
StartupWMClass=the-3rd-birthday
X-AppImage-Version=$V
E
python3.11 /repo/scripts/linux/icon.py $A/the-3rd-birthday.png
ln -s the-3rd-birthday.png $A/.DirIcon; ln -s usr/bin/the-3rd-birthday $A/AppRun
# nothing of the game may slip in
if find $A | grep -iE "/(image\.bin|game\.so|launch\.cfg|init\.trace|memstick|.*\.iso|EBOOT\..*)$"; then echo "game files in the package"; exit 1; fi
chown -R 0:0 $A; chmod -R u+rwX,go+rX,go-w $A
rm -f /out/fs; mksquashfs $A /out/fs -quiet -noappend -comp zstd -Xcompression-level 19 -b 256K -no-progress
'
mkdir -p "$REPO/dist"; O="$REPO/dist/The3rdBirthday-$V-x86_64.AppImage"
cat "$R/dl/runtime-x86_64" "$R/out/fs" > "$R/out/The3rdBirthday.AppImage"; rm "$R/out/fs"; chmod +x "$R/out/The3rdBirthday.AppImage"
cp "$R/out/The3rdBirthday.AppImage" "$O"
ls -l "$O"
