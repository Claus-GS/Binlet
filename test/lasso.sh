. /build/test/common.sh
mkdir -p $R/Apps; desk; app; wine 'C:\pk\t.exe' app >/dev/null 2>&1 & sleep 2
is() { ok "$1" "[ \"\$(T menu)\" = $2 ]"; }
drag 200 200 560 480; shot offer; is "drag on empty desktop offers a group" menu
click 150 650 1 .8; is "clicking another app closes the offer" none
drag 200 200 560 480; click 700 700 1 .8; is "clicking the desktop closes the offer" none
drag 30 200 400 480; is "dragging an icon does not" none
drag 200 200 240 220; is "a tiny drag does not" none
drag 200 200 560 480; xdotool mousemove 600 491 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 1.2; shot name; is "name box opens" box
click 150 650 1 1; is "clicking another app closes the name box" none; sleep 2.5; ok "and makes nothing" "[ \$(ls $R | wc -l) = 2 ]"
drag 560 480 200 200; xdotool mousemove 240 211 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 1.2; foc; xdotool type Drawn; xdotool key Return; sleep 4
T list; ok "group appears where it was drawn" "T list | grep -q \"'Drawn' 200,200 360x280\""
xdotool mousemove 1000 36 click 3; sleep 1.5; is "right-click menu opens" menu; click 150 650 1 .8; is "right-click menu closes on click elsewhere" none
T tray; sleep 1.5; is "icon menu opens" menu; click 150 650 3 .8; is "icon menu closes on right-click elsewhere" none

xdotool mousemove 1000 36 click 3; sleep 1.5; xdotool mousemove 1040 143 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep 1.2; shot remove; is "remove box opens" box; click 150 650 1 .8; is "remove box closes on click elsewhere" none
ok "nothing removed" "[ -d $R/Apps ]"; sleep 2.5; ok "no helper left behind" "[ $(pgrep -fc 'pk.bins.exe') = 1 ]"
