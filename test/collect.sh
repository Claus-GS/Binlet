. /build/test/common.sh
cp /build/test/bins-sel.exe pk/bins.exe; printf '\xff\xfe' > $R/layout.ini
for i in 1 2 3; do echo $i > "$D/icon $i.txt"; done; echo x > $U/outside.txt; mkdir $R/Apps
printf '[sel]\r\n1=C:\\users\\tester\\Desktop\\icon 1.txt\r\n2=C:\\users\\tester\\Desktop\\icon 2.txt\r\n3=C:\\users\\tester\\outside.txt\r\n4=C:\\users\\tester\\Desktop\\nope.txt\r\n5=C:\\\r\n' > pk/sel.ini
desk; app
drag 200 200 560 480; shot offer; press 620 491; ok "name box opens" box; foc; xdotool type Mine; xdotool key Return; sleep 3.5; shot told
ok "first time: explains before moving" "box && [ -f '$D/icon 1.txt' -a ! -e $R/Mine ]"; foc; xdotool key Escape; sleep 1; ok "cancel moves nothing" "[ -f '$D/icon 1.txt' -a ! -e $R/Mine ]"
drag 200 200 560 480; press 620 491; foc; xdotool type Mine; xdotool key Return; sleep 3.5; foc; xdotool key Return; sleep 4; ls -R $R; T list; shot mine
ok "both icons are in, the rest untouched" "[ -f '$R/Mine/icon 1.txt' -a -f '$R/Mine/icon 2.txt' -a -f '$D/icon 3.txt' -a -f $U/outside.txt ]"; ok "bin is where it was drawn" "T list | grep -q \"'Mine' 200,200 360x280\""
P /undo; ok "undo returns them" "[ -f '$D/icon 1.txt' -a -f '$D/icon 2.txt' ]"
drag 700 300 1000 500; press 1060 511; foc; xdotool type Two; xdotool key Return; sleep 4; ok "does not explain twice" "! box && [ -f '$R/Two/icon 1.txt' ]"
rm pk/sel.ini; drag 600 600 760 720; shot plain; press 820 731; foc; xdotool type Bare; xdotool key Return; sleep 3; ok "no icons: plain empty bin" "[ -d $R/Bare ] && [ -z \"\$(ls $R/Bare)\" ]"
