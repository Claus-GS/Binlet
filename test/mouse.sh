. /build/test/common.sh
mkdir -p $R/Apps $R/Games
for i in 1 2 3 4 5 6 7 8 9 a b c; do echo $i > "$R/Apps/f$i.txt"; done
cp windows/system32/notepad.exe $R/Games/
xcompmgr & sleep .3
desk; app; sleep 2
T list; shot look
# second bin is at x=900,y=64 (24px cascade): move it by title
G=$(T list | grep "'Games'"); echo "$G"; gx=$(echo "$G"|sed -E "s/.*' ([0-9]+),([0-9]+) .*/\1/"); gy=$(echo "$G"|sed -E "s/.*' ([0-9]+),([0-9]+) .*/\2/")
A=$(T list | grep "'Apps'"); ax=$(echo "$A"|sed -E "s/.*' ([0-9]+),([0-9]+) .*/\1/"); ay=$(echo "$A"|sed -E "s/.*' ([0-9]+),([0-9]+) .*/\2/")
# whichever bin sits lower is on top; its title is always reachable
drag $((gx+20)) $((gy+12)) 120 412; T list
ok "move snaps to 8px grid" "T list | grep -q \"'Games' 104,400 \""
drag 434 620 514 700; T list | grep Games
ok "resize from corner" "T list | grep -q \"'Games' 104,400 4[0-9]*x30[0-9]\""
xdotool mousemove 300 412 click --repeat 2 --delay 60 1; sleep 1
ok "double-click title rolls up" "T list | grep -q \"'Games' .*x26 \""
xdotool mousemove 300 412 click --repeat 2 --delay 60 1; sleep 1
ok "and rolls back down" "T list | grep Games | grep -vq 'x26 '"
drag $((ax+45)) $((ay+60)) 300 200 dragging
ok "drag item to desktop" "[ -f $D/f1.txt -a ! -e $R/Apps/f1.txt ]"
drag $((ax+45)) $((ay+60)) 300 500
ok "drag item to other bin" "[ -f $R/Games/f2.txt -a ! -e $R/Apps/f2.txt ]"
shot before; xdotool mousemove $((ax+45)) $((ay+100)) click 5 click 5; sleep .6; shot scrolled
ok "wheel scrolls" "! cmp -s /tmp/before.png /tmp/scrolled.png"
xdotool mousemove 10 790; n=$(ls $R/Apps | wc -l)
# drag released over a foreign window must do nothing
T list > /tmp/l1; T quit; sleep 1; ok "exits on request" "! T list | grep -q BinsHost"
stat -c %Y.%i $U/AppData/Local/Binlet/* > /tmp/c1; W=3 app /boot; T list > /tmp/l2; stat -c %Y.%i $U/AppData/Local/Binlet/* > /tmp/c2; shot restart
ok "layout survives restart" "diff <(sed 's/^[0-9]* //' /tmp/l1|sort) <(sed 's/^[0-9]* //' /tmp/l2|sort)"
ok "restart needs no icon helper" "cmp -s /tmp/c1 /tmp/c2"
cat $R/layout.ini | tr -d '\0'
