# enter <root> <command...>: run it inside the build folder, in its own mount namespace (nothing
# stays mounted afterwards). BIND="<outside>:<inside> ..." adds folders.
enter() {
  local root="$1"; shift
  unshare -m bash -euc '
    root="$1"; shift
    mount --make-rprivate /
    mkdir -p "$root"/{proc,sys,dev,tmp,run}
    mount -t proc proc "$root/proc"; mount --rbind /sys "$root/sys"; mount --rbind /dev "$root/dev"
    for b in ${BIND:-}; do mkdir -p "$root/${b#*:}"; mount --bind "${b%%:*}" "$root/${b#*:}"; done
    exec chroot "$root" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root LANG=C.UTF-8 TERM=dumb ${ENTER_ENV:-} "$@"
  ' enter "$root" "$@"
}
