. /build/test/common.sh
mkdir -p $R/Apps $R/Games; lay '[Apps]\r\npos=600,80,332,222,0,0,96\r\n[Games]\r\npos=80,80,332,222,0,1,96\r\n'
echo mine > $D/a.txt; echo b > $D/b.txt; echo h > $D/h.txt; wine attrib +h "$UD\\Desktop\\h.txt" >/dev/null 2>&1; echo g > $R/Games/g.txt; echo k > $R/Games/k.txt; mkdir $R/Games/dir; echo deep > $R/Games/dir/deep.txt
desk; app; tree() { (cd $U; find Desktop Bins -type f ! -name layout.ini -exec md5sum {} + ; find Desktop Bins -type d) | sort -k2; }; tree > /tmp/t0
T drop Apps "$UD\\Desktop\\a.txt" "$UD\\Desktop\\b.txt"; sleep 2.5; ok "two icons dropped in" "[ -f $R/Apps/a.txt -a -f $R/Apps/b.txt -a ! -e $D/a.txt ]"
P /undo; ok "undo puts both back" "diff /tmp/t0 <(tree)"
P /undo; ok "a second undo does nothing" "diff /tmp/t0 <(tree)"
T drop Apps "$UD\\Desktop\\a.txt"; sleep 2; echo other > $D/a.txt; P /undo; ls $D; ok "undo never overwrites" "[ \"\$(cat $D/a.txt)\" = other -a \"\$(cat \"$D/a (2).txt\")\" = mine ]"; rm "$D/a (2).txt"; echo mine > $D/a.txt
T drop Apps "$UD\\Desktop\\h.txt" & sleep 3; shot hidden; ok "a hidden file is refused, with a message" "box && [ -f $D/h.txt -a ! -e $R/Apps/h.txt ]"; foc; xdotool key Return; sleep 1
T drop Apps "$UD\\Desktop\\a.txt"; sleep 2; T drop Apps 'C:\windows\system32\notepad.exe'; sleep 2; ls $R/Apps; ok "after a shortcut, undo is not offered for the older move" "[ -e $R/Apps/notepad.lnk -a ! -e $U/AppData/Local/Binlet/undo.txt ]"; rm $R/Apps/notepad.lnk; mv $R/Apps/a.txt $D/; sleep 1
( P /remove "$UD\\Bins\\Games" ) & sleep 2.5; foc; xdotool key Return; sleep 3; ok "bin removed" "[ ! -e $R/Games -a -f $D/dir/deep.txt ]"
P /undo; sleep 1.5; ok "undo brings the bin and its files back" "diff /tmp/t0 <(tree)"; T list; ok "in the same place and color" "T list | grep -q \"'Games' 80,80 332x222\" && ini | grep -q 'pos=80,80,332,222,0,1,96'"
T drop Apps "$UD\\Desktop\\a.txt" "$UD\\Desktop\\b.txt"; sleep 2.5; T hold "$UD\\Bins\\Apps\\a.txt" 6 & sleep 1.5; ( P /undo ) & sleep 2.5; shot busy; ok "a file in use: says so, the rest comes back" "box && [ -f $D/b.txt -a -f $R/Apps/a.txt ]"; foc; xdotool key Return; sleep 4
P /undo; ok "and undo can be tried again" "diff /tmp/t0 <(tree)"
cp pk/bins.exe $D/; T quit; sleep 1; wine "$UD\\Desktop\\bins.exe" >/dev/null 2>&1 & sleep 3; T drop Apps "$UD\\Desktop\\bins.exe" & sleep 3; ok "the running app won't move itself" "box && [ -f $D/bins.exe ]"; foc; xdotool key Return; sleep 1; T quit; sleep 2; rm $D/bins.exe; app
chmod a-w $R; ( P /remove "$UD\\Bins\\Games" ) & sleep 2.5; foc; xdotool key Return; sleep 3; shot stuck; T menu; ls -ld $R $R/Games $D/g.txt; ok "a folder that can not be removed is kept, and says so" "box && [ -d $R/Games -a -f $D/g.txt ]"; foc; xdotool key Return; sleep 4; chmod u+w $R; P /undo; sleep 1; ok "undo after that restores all" "diff /tmp/t0 <(tree)"
# a tampered log can reach nothing outside
echo keep > canary.txt; mkdir -p $U/Documents; echo keep > $U/Documents/c.txt
u() { printf "$1" | iconv -t UTF-16LE > $U/AppData/Local/Binlet/undo.txt; timeout 20 wine 'C:\pk\bins.exe' /undo >/dev/null 2>&1 & sleep 3; foc; xdotool key Return; sleep 1.5; }
tree > /tmp/t1
u 'M\tC:\\users\\tester\\Desktop\\x.txt\tC:\\canary.txt\n'; u 'M\tC:\\canary2.txt\tC:\\users\\tester\\Desktop\\a.txt\n'; u 'M\t\tC:\\\n'; u 'M\tC:\\users\\tester\\Desktop\\x\tC:\\users\\tester\\Documents\n'; u 'B\t..\\Evil\t1,1,1,1\nB\tC:\\Evil\t1\nB\t..\t1\nB\t\t1\n'; u 'M'; u ''
ok "a tampered undo file moves nothing" "diff /tmp/t1 <(tree) && [ -f canary.txt -a -f $U/Documents/c.txt -a ! -e $U/Evil -a ! -e Evil ]"
rm $D/a.txt
