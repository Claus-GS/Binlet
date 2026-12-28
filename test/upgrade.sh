. /build/test/common.sh
# What 0.5 left on a real PC: two bins, one rolled up, an old-style layout file, its own icon cache
mkdir -p $R/Play $R/Work $U/AppData/Local/Bins; for i in 1 2 3; do echo g$i > "$R/Play/g $i.lnk"; echo f$i > $R/Work/f$i.url; done; echo old > $U/AppData/Local/Bins/Play.icons
printf '\xff\xfe' > $R/layout.ini; printf '[Play]\r\npos=648,160,440,222,1,0,96\r\n[Work]\r\npos=648,216,439,346,0,2,96\r\n' | iconv -t UTF-16LE >> $R/layout.ini
sum() { (cd $U; find Bins Desktop -type f ! -name layout.ini -exec md5sum {} +; find Bins -type d) | sort -k2; }; sum > /tmp/s0
desk; app; T list; ini
ok "same bins, same places, still rolled up" "T list | grep -q \"'Play' 648,160 440x26\" && T list | grep -q \"'Work' 648,216 439x346\""
ok "not one file touched" "diff /tmp/s0 <(sum)"; ok "color kept" "ini | grep -q 'pos=648,216,439,346,0,2,96'"
T quit; sleep 1; ok "nor after closing" "diff /tmp/s0 <(sum)"
