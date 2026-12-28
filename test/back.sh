. /build/test/common.sh
mkdir -p $R/Apps $R/Games/dir $R/Empty; echo a > $R/Apps/a.txt; echo 2 > $R/Games/a.txt; echo n > $R/Games/dir/n.txt; echo o > $D/a.txt; echo loose > $R/loose.txt
desk; app; wine reg add 'HKCU\Software\Microsoft\Windows\CurrentVersion\Run' /v Binlet /d '"C:\pk\bins.exe" /boot' /f >/dev/null 2>&1
( P /back ) & sleep 3; shot back; ok "asks first" box; foc; xdotool key Escape; sleep 1; ok "cancel changes nothing" "[ -f $R/Apps/a.txt -a -f $R/Games/a.txt ] && T list | grep -q BinsHost"
( P /back ) & sleep 3; foc; xdotool key Return; sleep 5; ls -R $D
ok "all on the desktop, nothing overwritten" "[ \"\$(cat $D/a*.txt | sort | tr -d '\n')\" = 2ao -a -f $D/dir/n.txt ]"
ok "bins gone, other files kept" "[ ! -e $R/Apps -a ! -e $R/Games -a ! -e $R/Empty -a -f $R/loose.txt ]"
ok "app closed" "! T list | grep -q BinsHost"; ok "startup entry gone" "! wine reg query 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' 2>/dev/null | grep -q Binlet"
app /boot; P /undo; sleep 1; ok "undo works after starting again" "[ -f $R/Games/dir/n.txt -a \"\$(cat $R/Games/a.txt)\" = 2 -a \"\$(cat $R/Apps/a.txt)\" = a -a \"\$(ls $D)\" = a.txt ]"
