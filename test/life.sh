. /build/test/common.sh
mkdir -p $R/Apps; echo a > $R/Apps/a.txt
desk; app /boot; ok "bin shown" "T list | grep -q \"'Apps'.*vis=1 owner=1\""
echo b > $R/Apps/b.txt; mkdir $R/Work; sleep 2
ok "new folder becomes a bin" "T list | grep -q \"'Work'\""
rmdir $R/Work; sleep 1.5; ok "deleted folder drops its bin" "! T list | grep -q \"'Work'\""
pkill -f 't.exe desk'; sleep 1.5; T list; ok "desktop crash: app still alive" "T list | grep -q BinsHost"
desk back; sleep 1; T list; ok "bins return with the new desktop" "T list | grep -q \"'Apps'.*vis=1 owner=1\""
app /boot; ok "single instance" "[ $(T list | grep -c BinsHost) = 1 ]"
T list | grep -v Host > /tmp/z; ok "bin is above the desktop only" "tail -1 /tmp/z | grep -q Progman"
sleep 3; T proc
pid=$(pgrep -f 'bins.exe /boot' | head -1); echo "pid $pid"; ps -eo pid,args | grep Bins | grep -v grep
s() { cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print s}'; awk '{print $14+$15}' /proc/$pid/stat; }
s; sleep 40; echo after 40s; s
ls /proc/$pid/task | wc -l; grep -E 'RssAnon|VmRSS' /proc/$pid/status
