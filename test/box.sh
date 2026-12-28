#!/bin/bash
# box.sh <script>: runs a test script as user "tester" in a sandbox. Only system
# folders (read-only), the build (read-only) and a private home are visible: no
# /mnt, no other homes, no network.
B=$(cd "$(dirname "$0")/.." && pwd)
H=${BOXHOME:-/var/tmp/binletbox}; mkdir -p "$H" "$H.tmp"; chown tester "$H" "$H.tmp"
exec bwrap --unshare-pid --unshare-net --unshare-ipc --die-with-parent --ro-bind /usr /usr --symlink usr/lib /lib --symlink usr/lib64 /lib64 \
 --symlink usr/bin /bin --symlink usr/sbin /sbin --ro-bind /etc /etc --proc /proc --dev /dev --perms 0755 --dir /home --bind "$H.tmp" /tmp --ro-bind "$B" /build --bind "$H" /home/tester \
 --clearenv --setenv PATH /usr/bin:/bin --setenv HOME /home/tester --setenv WINEPREFIX /home/tester/wp --setenv WINEDEBUG -all --setenv WINEARCH win64 \
 --setenv WINEDLLOVERRIDES "winemenubuilder.exe=d;mscoree=d;mshtml=d" --setenv DISPLAY :9 \
 setpriv --reuid tester --regid tester --clear-groups bash "/build/test/$1"
