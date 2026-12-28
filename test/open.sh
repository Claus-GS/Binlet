. /build/test/common.sh
mkdir -p $R/Apps; cp windows/system32/winemine.exe $R/Apps/
desk; app
xdotool mousemove 970 80 click --repeat 2 --delay 60 1; sleep 3
ok "double-click opens the program" "pgrep -f winemine >/dev/null"
ok "helpers are gone after use" "[ $(pgrep -fc 'pk.bins.exe') = 1 ]"; shot open
