. /build/test/common.sh
mkdir -p $R/Apps $R/Low $R/Open; for i in 1 2 3; do echo $i > $R/Apps/f$i.txt; done
printf '\xff\xfe' > $R/layout.ini; printf '[Apps]\r\npos=600,80,332,222,1,0,96\r\n[Low]\r\npos=80,760,332,222,1,0,96\r\n[Open]\r\npos=600,120,332,222,0,0,96\r\n' | iconv -t UTF-16LE >> $R/layout.ini
desk; app; h=$(md5sum < $R/layout.ini); g() { T list | grep "'$1'"; }; z() { T list | grep BinsBox | head -1 | grep -q "'$1'"; }

ok "starts rolled up" "g Apps | grep -q 332x26"
xdotool mousemove 700 90; sleep .8; ok "opens on hover" "g Apps | grep -q '600,80 332x222'"; ok "over the other bins" "z Apps"; shot peek
xdotool mousemove 650 150; sleep .8; ok "stays open while inside" "g Apps | grep -q 332x222"
xdotool mousemove 300 300; sleep .8; ok "closes when the mouse leaves" "g Apps | grep -q '600,80 332x26'"
xdotool mousemove 700 90 sleep .03 mousemove 300 300; sleep .6; ok "passing over does nothing" "g Apps | grep -q 332x26"
xdotool mousemove 100 770; sleep .8; g Low; ok "at the screen edge it opens inside the screen" "g Low | grep -q '80,578 332x222'"; ok "a bin lower in the stack comes above the others" "z Low"
click 100 590; xdotool mousemove 500 300; sleep .8; ok "and returns to its place, also after a click" "g Low | grep -q '80,760 332x26'"; ok "layout file untouched" "[ \"\$(md5sum < $R/layout.ini)\" = '$h' ]"
xdotool mousemove 700 90; sleep .8; drag 645 110 300 300; ok "drag an icon out of a peeked bin" "[ -f $D/f1.txt ]"; sleep .6; ok "then it closes" "g Apps | grep -q 332x26"
xdotool mousemove 700 90; sleep .8; xdotool click --repeat 2 --delay 60 1; sleep .5; xdotool mousemove 300 300; sleep .8; ok "double-click pins it open" "g Apps | grep -q 332x222"
xdotool mousemove 700 90; sleep .3; xdotool click --repeat 2 --delay 60 1; sleep .3; xdotool mousemove 705 91; sleep .6; ok "rolling up does not reopen at once" "g Apps | grep -q 332x26"
xdotool mousemove 300 300; sleep .6; xdotool mousemove 700 90; sleep .8; ok "but does on the next hover" "g Apps | grep -q 332x222"
xdotool mousemove 300 700; sleep .8; xdotool mousemove 700 200; sleep .6; ok "open bins ignore hover" "g Open | grep -q 332x222"
wine 'C:\pk\t.exe' app >/dev/null 2>&1 & sleep 1.5; xdotool mousemove 100 770; sleep .8; T list | head -3; shot under
xdotool mousemove 500 500; sleep 1; pid=$(pgrep -f 'pk.bins.exe' | head -1); s() { cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print s}'; }; a=$(s); sleep 20; ok "no wake-ups once idle" "[ $a = $(s) ]"
