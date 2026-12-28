. /build/test/common.sh
mkdir -p $R/Apps; desk; app; sleep 1; echo "log:"; cat pk/tray.log; ok "icon registered with the taskbar" "[ -s pk/tray.log ]"
ok "icon helper has exited" "[ $(pgrep -fc 'pk.bins.exe') = 1 ]"
T proc | grep -io shell32; ok "shell not loaded in the resident" "! T proc | grep -qi shell32"
T tray; sleep 1.5; shot menu
# menu bottom-left is at the cursor: Exit is the lowest row, New bin the highest
xdotool mousemove 640 443 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 1.2; shot new; foc; xdotool type Tray; xdotool key Return; sleep 4
ok "New bin from the icon" "[ -d $R/Tray ] && T list | grep -q \"'Tray'\""
T tray; sleep 1.5; xdotool mousemove 640 589 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 2; ok "Exit from the icon" "! T list | grep -q BinsHost"
cat pk/tray.log
