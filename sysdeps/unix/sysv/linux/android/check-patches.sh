#!/usr/bin/env bash
# Is everything that Termux and nixpkgs patch into glibc in this tree?
#
#   check-patches.sh TERMUX NIXPKGS [TREE]
#
# TERMUX is gpkg/glibc of termux/glibc-packages, NIXPKGS is
# pkgs/development/libraries/glibc of nixpkgs, each at the version this tree
# is at.  A hunk counts as there if it applies in reverse without fuzz.  The
# ones that are in here in another form are listed in PATCHES.known, with the
# reason.  Anything else that is missing fails, and so does a patch that could
# not be checked, or an entry of the list that no longer differs.
#
# Run it after merging a new glibc: both sets change with the version, and a
# hunk that was only added upstream of us conflicts with nothing.  The files
# Termux copies in whole (build.sh says where) are compared as files.
set -uo pipefail

termux=$(realpath "${1:?usage: check-patches.sh TERMUX NIXPKGS [TREE]}")
nixpkgs=$(realpath "${2:?usage: check-patches.sh TERMUX NIXPKGS [TREE]}")
here=$(cd "$(dirname "$0")" && pwd)
tree=$(realpath "${3:-$here/../../../../..}")
prefix=/data/data/com.termux.nix/files
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

check() {  # check NAME PATCH: one "NAME FILE" line per file with a hunk that is not there
  local out rc
  out=$(cd "$tree" && patch -p1 -R --dry-run -f -F0 < "$2" 2>&1); rc=$?
  if ! grep -q '^@@ ' "$2" || ! grep -qE '^(checking|patching) file' <<<"$out"; then
    echo "$1 (could-not-be-checked)"
  elif [ $rc != 0 ]; then
    awk -v n="$1" '/^(checking|patching) file/ { f = $3 }
                   /Hunk #[0-9]+ FAILED/ { print n, f }
                   /find file|No file to patch/ { print n, "(file-not-found)" }' <<<"$out"
  fi
}

{
  # The prefix placeholders, in today's layout: /etc, /var and /nix are beside /usr.
  for p in "$termux"/*.patch; do
    sed -e "s|@TERMUX_PREFIX@|$prefix/usr|g" -e "s|@TERMUX_PREFIX_CLASSICAL@|$prefix|g" "$p" |
      sed -E "s#($prefix)/usr/(etc|var|nix)\b#\1/\2#g" > "$tmp/patch"
    check "termux/$(basename "$p")" "$tmp/patch"
  done
  for p in "$nixpkgs"/*.patch; do
    case $(basename "$p") in
      # the release branch, which is merged; other systems; the test suite's
      *-master.patch | darwin-* | *musl* | *revert-cet* | fix-libidn2-path-tests.patch | fix-tst-ptrguard-*) continue ;;
    esac
    check "nixpkgs/$(basename "$p")" "$p"
  done
  while read -r file dest; do
    cmp -s "$termux/$file" "$tree/$dest" || echo "termux/$file $dest"
  done <<'FILES'
shmat.c sysdeps/unix/sysv/linux/shmat.c
shmctl.c sysdeps/unix/sysv/linux/shmctl.c
shmdt.c sysdeps/unix/sysv/linux/shmdt.c
shmget.c sysdeps/unix/sysv/linux/shmget.c
mprotect.c sysdeps/unix/sysv/linux/mprotect.c
syscall.c sysdeps/unix/sysv/linux/syscall.c
fakesyscall.h sysdeps/unix/sysv/linux/fakesyscall.h
fakesyscall-base.h sysdeps/unix/sysv/linux/fakesyscall-base.h
fake_epoll_pwait2.c sysdeps/unix/sysv/linux/fake_epoll_pwait2.c
setfsuid.c sysdeps/unix/sysv/linux/setfsuid.c
setfsgid.c sysdeps/unix/sysv/linux/setfsgid.c
android_passwd_group.c nss/android_passwd_group.c
android_passwd_group.h nss/android_passwd_group.h
android_system_user_ids.h nss/android_system_user_ids.h
syslog.c misc/syslog.c
shmem-android.c sysvipc/shmem-android.c
shmem-android.h sysvipc/shmem-android.h
FILES
} | sort -u > "$tmp/found"

grep -vE '^\s*(#|$)' "$here/PATCHES.known" | awk '{ print $1, $2 }' | sort -u > "$tmp/known"
new=$(comm -23 "$tmp/found" "$tmp/known"); gone=$(comm -13 "$tmp/found" "$tmp/known")
echo "$(ls "$termux"/*.patch | wc -l) patches of Termux, $(ls "$nixpkgs"/*.patch | wc -l) of nixpkgs, $(wc -l < "$tmp/found") files differ, $(wc -l < "$tmp/known") known"
[ -z "$new" ] || { echo "NOT in the tree and not in PATCHES.known:"; sed 's/^/  /' <<<"$new"; }
[ -z "$gone" ] || { echo "in PATCHES.known, but no longer different:"; sed 's/^/  /' <<<"$gone"; }
[ -z "$new$gone" ]
