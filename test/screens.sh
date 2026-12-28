. /build/test/common.sh
mkdir -p $R/Apps; echo a > $R/Apps/a.txt; desk; app; drag 1000 36 700 236; T list; ini; k=$(ini | grep -o 'at[0-9A-F]*=' | head -1); echo "key $k"
ok "place saved for this arrangement" "[ -n '$k' ]"; T quit; sleep 1
lay "[Apps]\r\npos=40,40,332,222,0,1,96\r\n${k}600,300,332,222,96\r\natDEADBEEF=5,5,332,222,96\r\n"; app; T list; ok "its own place wins, color is shared" "T list | grep -q \"'Apps' 600,300\""; shot tint
T quit; sleep 1; lay "[Apps]\r\npos=40,40,332,222,0,1,96\r\natDEADBEEF=5,5,332,222,96\r\n"; app; ok "unknown arrangement: the latest place" "T list | grep -q \"'Apps' 40,40\""
T quit; sleep 1; app; shot contrast
