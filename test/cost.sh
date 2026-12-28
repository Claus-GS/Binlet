. /build/test/common.sh
mkdir -p $R/Apps; desk; app /boot; sleep 1
pid=$(pgrep -f 'bins.exe /boot' | head -1)
s() { echo "$1: switches $(cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print s}') ticks $(awk '{print $14+$15}' /proc/$pid/stat)"; }
mv_() { for i in $(seq 400); do xdotool mousemove $((100+i)) $((100+i%300)); done; }
xdotool mousemove 100 100; sleep 1; s start; sleep 40; s "after 40s idle"
mv_; s "after 400 mouse moves over the desktop"
xdotool mousemove 100 100 mousedown 1; sleep .3; s "button down"; mv_; s "after 400 moves while dragging a box"; xdotool mouseup 1; sleep 1; s "button up, menu offered"
