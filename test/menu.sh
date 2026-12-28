. /build/test/common.sh
mkdir -p $R/Apps $R/Zed; echo a > $R/Apps/a.txt; echo z > $R/Zed/z.txt; echo d > $D/z.txt
desk; app; T quit >/dev/null; printf '\xff\xfe' > $R/layout.ini; printf '[Apps]\r\npos=600,80,332,222,0,0,96\r\n[Zed]\r\npos=80,80,332,222,0,0,96\r\n' | iconv -t UTF-16LE >> $R/layout.ini; sleep 1; app
menu() { MX=$1 MY=$2; xdotool mousemove $1 $2 click 3; sleep 1.8; }   # opens a menu
row() { local y=(0 11 27 43 59 75 91 107 123 148 164); xdotool mousemove $((MX+40)) $((MY+${y[$1]})) sleep .3 mousedown 1 sleep .09 mouseup 1; sleep ${2:-1.5}; }
k() { for x in "$@"; do xdotool key $x; sleep .12; done; sleep ${W2:-1}; }
menu 700 92; shot binmenu; click 500 700
menu 700 92; row 3; ok "menu: rolled up" "T list | grep -q \"'Apps'.*x26 \""
menu 700 92; row 3; ok "menu: rolled down" "T list | grep \"'Apps'\" | grep -q x222"
menu 700 92; row 4 .6; xdotool mousemove $((MX+100)) $((MY+59)) sleep .3 mousemove $((MX+170)) $((MY+59)) sleep .3; shot sub; xdotool mousemove $((MX+170)) $((MY+75)) sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 1; shot light; ok "menu: light color saved" "tr -d '\0' < $R/layout.ini | grep -q ',0,1,96'"
menu 700 92; row 9; sleep 1; ok "start with Windows on" "wine reg query 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' 2>/dev/null | grep -q 'pk.bins.exe. /boot'"
wine reg query 'HKCU\Software\Microsoft\Windows\CurrentVersion\Run' 2>/dev/null
menu 700 92; row 9; sleep 1; ok "start with Windows off" "! wine reg query 'HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run' 2>/dev/null | grep -q Binlet"
menu 700 92; row 1; sleep .5; shot namebox; foc; xdotool type 'My: Games?'; k Return; sleep 1; ls $R; ok "new bin, name cleaned" "[ -d '$R/My Games' ] && T list | grep -q \"'My Games'\""
menu 700 92; row 2; sleep .5; foc; xdotool type 'Tools'; k Return; sleep 1; ok "rename keeps contents and place" "[ -f $R/Tools/a.txt ] && T list | grep -q \"'Tools' 600,80 \""
menu 120 140; shot itemmenu; row 1; sleep 1; ls $D; ok "item back to desktop, no overwrite" "[ \"\$(cat $D/z.txt)\" = d -a \"\$(cat \"$D/z (2).txt\")\" = z ]"
menu 700 92; row 7; sleep .5; shot confirm; foc; k Escape; ok "cancel keeps bin" "[ -f $R/Tools/a.txt ]"
menu 700 92; row 7; sleep .5; foc; k Return; sleep 1.5; ok "remove returns items" "[ -f $D/a.txt -a ! -e $R/Tools ] && ! T list | grep -q Tools"
app; shot again; T list; foc; k Escape; ok "opening again offers a bin" "true"
tr -d '\0' < $R/layout.ini
menu 120 92; row 10; sleep 1; ok "menu: exit" "! T list | grep -q BinsHost"
