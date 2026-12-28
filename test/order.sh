. /build/test/common.sh
mkdir -p $R/Apps "$R/Side"; for i in a b c d e; do echo $i > $R/Apps/$i.txt; done; echo > "$R/Apps/f with a really very long name that needs four lines.txt"
lay '[Apps]\r\npos=600,80,332,222,0,0,96\r\n[Side]\r\npos=100,400,332,222,0,0,96\r\n'
xcompmgr & desk; app; sleep 1; shot o0; ord() { tr '\0' ' ' < <(iconv -f UTF-16LE -t UTF-8 $U/AppData/Local/Binlet/Apps.order | tr '\0' '|') | sed 's/\.txt//g'; }
# cells are 80 wide from x=606; row 1 a b c d, row 2 e f
drag 646 140 850 140 mark; ord; ok "a moved between c and d" "ord | grep -q '^b|c|a|d|e|'"
drag 646 232 612 140; ord; ok "e moved to the front" "ord | grep -q '^e|b|c|a|d|'"
drag 646 140 890 250; ord; ok "e dropped in the empty space goes last" "ord | grep -q '^b|c|a|d|f.*|e|'"
ok "files themselves untouched" "[ $(ls $R/Apps | wc -l) = 6 ]"
echo n > $R/Apps/aa.txt; rm $R/Apps/c.txt; sleep 1.5; shot o1; T quit; sleep 1; app; sleep 1; shot o2; ok "order survives a restart, new items last" "cmp -s /tmp/o1.png /tmp/o2.png"
xdotool mousemove 886 140; sleep 1; shot longname
mv $R/Apps/b.txt $R/Apps/B.txt; sleep 1.5; shot caps
xdotool mousemove 700 92 click 3; sleep 1.8; shot sortmenu; press 740 167; ok "sort by name clears it" "[ ! -e $U/AppData/Local/Binlet/Apps.order ]"; shot sorted
mv $R/Side $R/SIDE; sleep 1.5; T list; ok "capitals-only rename of a bin is noticed" "[ $(ls -d $R/S* | wc -l) = 1 ] && T list | grep -qi side"
# lining up: Side's title dragged so its left edge is 5 px off Apps' left edge
xdotool mousemove 150 412 mousedown 1; for p in "200 400" "400 360" "600 330" "654 325" "655 324"; do xdotool mousemove $p sleep .1; done; xdotool mouseup 1; sleep 1; T list; ok "a bin lines up with its neighbor" "T list | grep -qi \"'side' 600,310 \""
xdotool mousemove 650 322 mousedown 1; for p in "700 300" "900 200" "980 100" "989 95" "990 96"; do xdotool mousemove $p sleep .1; done; xdotool mouseup 1; sleep 1; T list | grep -i side; ok "and beside it with a gap" "T list | grep -qi \"'side' 940,80\""
