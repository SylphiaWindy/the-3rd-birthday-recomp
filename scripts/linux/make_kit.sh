#!/bin/bash
# Inside the build folder: make_kit.sh <out-dir>. The Linux twin of scripts/make_kit.sh: what a
# player's PC needs to build game.so from their own disc image (tools/prepare.py, run by the start
# window), without a compiler or Python of its own. Needs glibc 2.35 or newer there.
# gcc/ (gcc, cc1, as, ld), python/ (3.11, trimmed), tools/, rt/, versions/, licenses/. No game code.
set -euo pipefail
OUT="${1:?usage: make_kit.sh <out-dir>}"
cd /repo
T=x86_64-linux-gnu; GV="$(gcc -dumpversion | cut -d. -f1)"; GL="lib/gcc/$T/$GV"
rm -rf "$OUT"; mkdir -p "$OUT"

libs() {   # the libraries of a program, except glibc's (the system's own are used)
  ldd "$1" | awk '$3 ~ /^\// {print $3}' | grep -vE '/(libc|libm|libdl|libpthread|librt|libutil|ld-linux[^/]*)\.so' || true
}
take() {   # <file> <to> <lib dir> <rpath>
  cp -L "$1" "$2"; local l; for l in $(libs "$1"); do cp -Ln "$l" "$3/"; done
  strip --strip-unneeded "$2" 2>/dev/null || true
  patchelf --set-rpath "$4" "$2"
}
# --- compiler (the same layout as in /usr: gcc finds its parts next to itself) ---
G="$OUT/gcc"; mkdir -p "$G/bin" "$G/$GL" "$G/include"
take "$(command -v gcc)" "$G/bin/gcc" "$G/lib" '$ORIGIN/../lib'
take "$(command -v as)" "$G/bin/as" "$G/lib" '$ORIGIN/../lib'
take "$(command -v ld.bfd)" "$G/bin/ld" "$G/lib" '$ORIGIN/../lib'
for f in cc1 collect2; do take "/usr/$GL/$f" "$G/$GL/$f" "$G/lib" '$ORIGIN/../../..'; done
cp "/usr/$GL/libgcc.a" "$G/$GL/"; cp -r "/usr/$GL/include" "$G/$GL/"
rm -f "$G/$GL"/include/*intrin.h "$G/$GL"/include/{arm_acle,cet,cpuid,mm_malloc}.h
# headers the generated code, game_glue.c and code mods use, with everything those include
printf '#include <%s>\n' assert.h ctype.h errno.h float.h inttypes.h limits.h malloc.h math.h setjmp.h stdarg.h \
    stdbool.h stddef.h stdint.h stdio.h stdlib.h string.h time.h > /tmp/h.c
gcc -M /tmp/h.c | tr ' \\' '\n\n' | grep '^/usr/include/' | sort -u | while read -r h; do
  r="${h#/usr/include/}"; r="${r#"$T"/}"; mkdir -p "$G/include/$(dirname "$r")"; cp -L "$h" "$G/include/$r"; done
for l in "$G"/lib/*.so*; do patchelf --set-rpath '$ORIGIN' "$l"; strip --strip-unneeded "$l"; done

# --- Python ---
P="$OUT/python"; mkdir -p "$P/bin" "$P/lib/python3.11"
take /usr/bin/python3.11 "$P/bin/python3" "$P/lib" '$ORIGIN/../lib'
( cd /usr/lib/python3.11 && tar cf - --exclude=test --exclude=idlelib --exclude=tkinter --exclude=turtledemo --exclude=ensurepip \
    --exclude=pydoc_data --exclude='config-*' --exclude=__pycache__ --exclude=lib2to3 --exclude=unittest --exclude=sqlite3 \
    --exclude=curses --exclude=xmlrpc --exclude=email --exclude=http --exclude=asyncio --exclude=multiprocessing \
    --exclude=distutils --exclude=venv --exclude=wsgiref --exclude=EXTERNALLY-MANAGED --exclude=dist-packages \
    --exclude=sitecustomize.py --exclude='lib-dynload' . ) | ( cd "$P/lib/python3.11" && tar xhf - 2>/dev/null )
rm -f "$P/lib/python3.11/sitecustomize.py"
mkdir -p "$P/lib/python3.11/lib-dynload"     # nearly all of it is inside Debian's python3.11 itself
for f in /usr/lib/python3.11/lib-dynload/*.so; do
  case "$(basename "$f")" in _json*)
    take "$f" "$P/lib/python3.11/lib-dynload/$(basename "$f")" "$P/lib" '$ORIGIN/../..';; esac; done
for l in "$P"/lib/*.so*; do [ -f "$l" ] && patchelf --set-rpath '$ORIGIN' "$l"; done

# --- tools, headers, descriptions of the releases ---
mkdir -p "$OUT"/{tools,rt,versions,licenses}
cp runtime/tools/{prxload,imports,analyze,codegen}.py tools/{split_recomp,toml_addrs,mods_gen,write_launch_cfg,prepare,iso_info}.py "$OUT/tools/"
ED=runtime/third_party/eboot_decrypt; O="$(mktemp -d)"
for c in AES SHA1 bn ec kirk_engine amctrl; do gcc -O2 -w -c $ED/libkirk/$c.c -o "$O/$c.o"; done
g++ -std=c++17 -O2 -w -D_fseeki64=fseeko -D_stricmp=strcasecmp -include strings.h -I$ED/shim -I$ED \
    $ED/eboot_decrypt.cpp $ED/PrxDecrypter.cpp "$O"/*.o -static -s -o "$OUT/tools/eboot_decrypt"
rm -rf "$O"
cp runtime/src/rt/recomp.h runtime/src/rt/game_glue.c runtime/src/linux/game_pre.h "$OUT/rt/"
cp versions/*.toml "$OUT/versions/"
cp runtime/LICENSE "$OUT/licenses/THIS_PROJECT_GPL2.txt"
for p in gcc-$GV binutils python3.11 libc6-dev linux-libc-dev $(
    for l in "$G"/lib/*.so* "$P"/lib/*.so*; do [ -f "$l" ] && { dpkg -S "$(basename "$l")" 2>/dev/null || true; } | head -1 | cut -d: -f1; done | sort -u); do
  d="/usr/share/doc/$p/copyright"; [ -e "$d" ] && cp -L "$d" "$OUT/licenses/$p.txt"; done
cp -L /usr/share/common-licenses/{GPL-2,GPL-3,LGPL-2.1,LGPL-3} "$OUT/licenses/"
cat > "$OUT/licenses/README.txt" <<'E'
gcc/ and python/ are Ubuntu 22.04's packages (gcc, binutils, glibc's headers, python3.11 and the
libraries they use), unchanged except for the library search path; each package's licence is here,
the sources are at https://packages.ubuntu.com/jammy/. eboot_decrypt: GPL-3.0-or-later (contains
PPSSPP's PrxDecrypter and libkirk, https://github.com/hrydgard/ppsspp).
This project: GPL-2.0-or-later (THIS_PROJECT_GPL2.txt).
E
# kit id: changes when the translation tools, headers or the description of a release change
cat "$OUT"/tools/*.py "$OUT"/rt/* "$OUT"/versions/* | sha1sum | cut -c1-16 > "$OUT/kit_id.txt"
du -sh "$OUT" "$G" "$P"
