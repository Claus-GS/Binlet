. /build/test/common.sh
mkdir -p $R/Apps; echo a > $R/Apps/a.txt; desk; app /boot; xdotool mousemove 100 100; sleep 3; T proc
pid=$(pgrep -f 'bins.exe /boot' | head -1); s() { cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print s}'; awk '{print $14+$15}' /proc/$pid/stat; }
ok "running" "T list | grep -q BinsHost"; s; a=$(s); sleep 45; ok "45 s idle: no wake-ups, no CPU" "[ '$(echo $a)' = '$(echo $(s))' ]"
