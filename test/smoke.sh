. /build/test/common.sh
for a in notepad winecfg regedit taskmgr; do cp windows/system32/$a.exe "$D/" ; done; echo hi > "$D/notes about something long.txt"; echo a > "$D/A.lnk"; mkdir "$D/Folder one"
desk; app
T list; ls -la $R
T drop Apps "$UD\\Desktop\\notepad.exe" "$UD\\Desktop\\winecfg.exe" "$UD\\Desktop\\notes about something long.txt" "$UD\\Desktop\\Folder one" 'C:\windows\system32\winemine.exe' "$UD\\Desktop\\regedit.exe"
sleep 4; echo desk:; ls "$D"; echo bin:; ls -la "$R/Apps"; cat "$R/layout.ini"|tr -d '\0'; ls -la $U/AppData/Local/Binlet
T list; shot a; T proc
xdotool mousemove 1000 90; sleep .5; shot b
