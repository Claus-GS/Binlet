. /build/test/common.sh
# With a compositor, as on Windows: a bin under an open one must not show through it.
[ -f /build/test/old.exe ] && cp /build/test/old.exe pk/bins.exe
mkdir -p $R/Top $R/WWWWWWWWWWWWWWWW $R/Side; echo 1 > $R/Top/a.txt
printf '\xff\xfe' > $R/layout.ini; printf '[Top]\r\npos=600,80,412,222,1,0,96\r\n[WWWWWWWWWWWWWWWW]\r\npos=600,200,412,222,1,0,96\r\n[Side]\r\npos=900,250,332,222,1,0,96\r\n' | iconv -t UTF-16LE >> $R/layout.ini
desk; app; picom --backend xrender --config /dev/null >/dev/null 2>&1 & sleep 7
same() { [ "$(convert /tmp/$1.png -crop $3 +repage -depth 8 rgb:- | md5sum)" = "$(convert /tmp/$2.png -crop $3 +repage -depth 8 rgb:- | md5sum)" ]; }
colors() { convert /tmp/$1.png -crop $2 +repage -format %k info:; }
xdotool mousemove 300 600; sleep .6; shot shut; echo "colors under, shut: $(colors shut 200x20+710+203)"
xdotool mousemove 700 90; sleep 1; shot open; echo "colors under, open: $(colors open 200x20+710+203)"
ok "the title under it was there" "[ $(colors shut 200x20+710+203) -gt 1 ]"; ok "nothing shows through the open bin" "[ $(colors open 200x20+710+203) = 1 ]"
ok "a part sticking out stays" "same shut open 200x20+1020+253"
xdotool mousemove 300 600; sleep 1; shot again; ok "all back after it closes" "same shut again 1280x700+0+0"
xdotool mousemove 700 90; sleep .8; xdotool click --repeat 2 --delay 60 1; sleep .6; xdotool mousemove 300 600; sleep .8; shot pin; ok "nor when pinned open" "[ $(colors pin 200x20+710+203) = 1 ]"
drag 650 90 250 90; xdotool mousemove 300 600; sleep .8; shot moved; ok "back after dragging the open one away" "same shut moved 200x20+710+203"
drag 650 210 250 210; xdotool mousemove 300 600; sleep .8; shot over; T list
