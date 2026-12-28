id -un; ls /mnt 2>&1; touch /etc/x 2>&1; touch /build/x 2>&1
Xvfb :9 -screen 0 1280x800x24 >/dev/null 2>&1 & sleep 1
wineboot -i >/dev/null 2>&1; wineserver -w
rm -f "$WINEPREFIX"/dosdevices/z: ; ls -l "$WINEPREFIX/dosdevices"; ls -la "$WINEPREFIX/drive_c/users/tester"
