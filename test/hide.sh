. /build/test/common.sh
mkdir -p "$R/Fish & Chips" $R/Zed; cp windows/system32/winemine.exe "$R/Fish & Chips/"; echo > "$R/Zed/note.txt"; lay "[Zed]\r\npos=600,80,332,222,0,0,96\r\n[Fish & Chips]\r\npos=80,80,332,222,0,0,96\r\n"
desk; app; vis() { T list | grep BinsBox | grep -c vis=1; }
# tray menu, bottom-left at 600,600. Rows from the top
row() { local y=(0 443 459 475 491 507 532 548 573 589); press 640 ${y[$1]} ${2:-1.2}; }
T tray; sleep 1.5; shot tray; row 3; ok "hide all" "[ $(vis) = 0 ]"
T tray; sleep 1.5; shot tray2; row 3; ok "show all" "[ $(vis) = 2 ]"
T tray; sleep 1.5; row 3; pkill -f 't.exe desk'; sleep 1; desk back; ok "stays hidden when the desktop restarts" "[ $(vis) = 0 ]"
T quit; sleep 1; app; ok "always shown at the next start" "[ $(vis) = 2 ]"
T tray; sleep 1.5; xdotool mousemove 640 459; sleep 1; shot sub; foc; xdotool key Escape Escape Escape; click 500 20; sleep 1
xdotool mousemove 120 150 sleep .4 mousedown 1 sleep .09 mouseup 1; sleep 2; ok "one click does nothing by default" "! pgrep -f winemine >/dev/null"
T tray; sleep 1.5; row 6; ini | grep one; ok "one-click setting saved" "ini | grep -q oneclick=1"
xdotool mousemove 120 150 sleep .4 mousedown 1 sleep .09 mouseup 1; sleep 3; shot oneclick; T list; sleep 3; ok "then one click opens" "pgrep -f winemine >/dev/null"; pkill -f winemine; sleep 1
xdotool mousemove 120 150 click --repeat 2 --delay 60 1; sleep 3; n=$(pgrep -fc 'winemine'); echo "running $n"
wine reg add 'HKCU\Software\Microsoft\Windows\CurrentVersion\Run' /v Binlet /d '"C:\pk\bins.exe" /boot' /f >/dev/null 2>&1; wine reg add 'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run' /v Binlet /t REG_BINARY /d 030000000000000000000000 /f >/dev/null 2>&1
T tray; sleep 1.5; shot off; row 7; ok "ticking it again clears Task Manager's block" "! wine reg query 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run' 2>/dev/null | grep -q Binlet"
T tray; sleep 1.5; shot on
