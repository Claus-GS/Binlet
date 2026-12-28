. /build/test/common.sh
mkdir -p $R/Apps $R/Gone; echo a > $R/Apps/a.txt; desk; app /boot; pid=$(pgrep -f 'bins.exe /boot' | head -1); cpu() { awk '{print $14+$15}' /proc/$pid/stat; }; sw() { cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print s}'; }
rm -rf $R/Gone; sleep 2; ok "bin deleted outside: dropped" "! T list | grep -q Gone"; a=$(cpu) b=$(sw); sleep 10; echo "ticks $a $(cpu) switches $b $(sw)"; ok "and no busy loop" "[ $(( $(cpu) - a )) -lt 3 ] && [ $(( $(sw) - b )) -lt 5 ]"
for i in $(seq 60); do echo > $R/Apps/n$i.txt; sleep .05; done & sleep 2.4; shot busy; wait %4 2>/dev/null; sleep 1
mkdir $R/x{1..70}; sleep 2; echo "bins: $(T list | grep -c BinsBox)"; ok "60 bins at most" "[ $(T list | grep -c BinsBox) = 60 ]"; ( P ) & sleep 2.5; shot most; ok "says so instead of making one more" box; foc; xdotool key Return; sleep 1
rm -rf $R/x*; sleep 2; mv $R $U/Moved; sleep 3; a=$(cpu); sleep 5; ok "whole folder gone: alive and quiet" "T list | grep -q BinsHost && [ $(( $(cpu) - a )) -lt 3 ]"
