#!/bin/bash
# Inside the build folder (build_appimage.sh enters it): /repo = the sources, /out = the result.
# Builds the game's runtime (no game code) and the start window; only what changed is compiled.
set -euo pipefail
RT=/repo/runtime; B=/out/obj; P=/opt/t3b
mkdir -p "$B" /out/bin
VERSION="$(tr -d '[:space:]' < /repo/VERSION)"
python3.11 /repo/tools/toml_addrs.py --table /repo/versions "$B/game_addrs.h.new"
cmp -s "$B/game_addrs.h.new" "$B/game_addrs.h" 2>/dev/null || mv "$B/game_addrs.h.new" "$B/game_addrs.h"
WARN="-Wno-unused-result -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types"
INC="-I$RT/src/linux/include -I$RT/src/rt -I$B -I$P/include -I/usr/include/freetype2"
CF="-std=gnu11 -O2 -g -fno-math-errno -fno-strict-aliasing -fwrapv -U_FORTIFY_SOURCE -fvisibility=hidden $WARN -DSR_SDL3VK -DSR_VERSION='\"$VERSION\"' $INC -include $RT/src/linux/sr_linux.h"
SRCS=(recomp vfpu_interp hle hle_ext sched iso mpeg pgf gui audio h264_mf savedata driver ctrl_server atrac_hle
      sas_hle twinstick mods cheats update report lang ge gpu_sdl3vk/sdl3vk gpu_sdl3vk/ge_gpu gpu_sdl3vk/texpack_ppsspp)
A="$RT/third_party/at3_standalone"
M="$B/Makefile.new"; GAME=(); : > "$M"
rule() {   # <name> <source> <compiler and flags>
    printf '%s/%s.o: %s %s/Makefile\n\t%s -MMD -c %s -o $@\n' "$B" "$1" "$2" "$B" "$3" "$2" >> "$M"
}
echo "all: /out/bin/t3b-game /out/bin/the-3rd-birthday" >> "$M"
for s in "${SRCS[@]}"; do b="$(basename "$s")"; rule "$b" "$RT/src/rt/$s.c" "gcc $CF"; GAME+=("$B/$b.o"); done
for s in compat text_ft osk_linux; do rule "$s" "$RT/src/linux/$s.c" "gcc $CF -DSR_LINUX_IMPL"; GAME+=("$B/$s.o"); done
rule launcher_sdl "$RT/src/linux/launcher_sdl.c" "gcc $CF"
for s in atrac atrac3 atrac3plus atrac3plusdec atrac3plusdsp get_bits compat fft mem; do
    rule "at3_$s" "$A/$s.cpp" "g++ -O2 -w -I$A -I$RT/third_party/at3_shim"; GAME+=("$B/at3_$s.o"); done
rule at3_bridge "$RT/src/rt/at3_bridge.cpp" "g++ -O2 -w -I$A -I$RT/src/rt"; GAME+=("$B/at3_bridge.o")
for s in xbrz xbrz_c; do rule "$s" "$RT/third_party/xbrz/$s.cpp" "g++ -O2 -std=c++17 -w"; GAME+=("$B/$s.o"); done
# everything that isn't on every system goes in; the graphics driver brings its own C++ library
LINK="-static-libgcc -static-libstdc++ -Wl,--as-needed -Wl,-rpath,'\$\$ORIGIN/../lib' -L$P/lib -lSDL3 -l:libfreetype.a -l:libpng16.a -l:libz.a -l:libbrotlidec.a -l:libbrotlicommon.a -ldl -lpthread -lm"
START="$B/launcher_sdl.o $B/compat.o $B/text_ft.o $B/lang.o"
printf '/out/bin/t3b-game: %s\n\tg++ -rdynamic -o $@ %s -l:libavcodec.a -l:libavutil.a -lvulkan %s\n' "${GAME[*]}" "${GAME[*]}" "$LINK" >> "$M"
printf '/out/bin/the-3rd-birthday: %s\n\tg++ -o $@ %s %s\n' "$START" "$START" "$LINK" >> "$M"
echo "-include $B/*.d" >> "$M"
cmp -s "$M" "$B/Makefile" && rm "$M" || mv "$M" "$B/Makefile"
make -s -k -j"$(nproc)" -f "$B/Makefile"
ls -l /out/bin
