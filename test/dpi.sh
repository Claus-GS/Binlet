. /build/test/common.sh
wine reg add 'HKCU\Control Panel\Desktop' /v LogPixels /t REG_DWORD /d 144 /f >/dev/null 2>&1; wineserver -k; sleep 1
xcompmgr & for f in Apps Games Work; do mkdir -p $R/$f; for i in 1 2 3 4 5 6 7 8 9 10; do echo > "$R/$f/item $i.txt"; done; done
desk; app; sleep 2; T list; shot dpi; T quit; sleep 1; W=4 app /boot
pid=$(pgrep -f 'bins.exe /boot' | head -1); awk '{print "startup cpu ticks (10ms):", $14+$15}' /proc/$pid/stat; ps -o pid,args | grep -c x; grep RssAnon /proc/$pid/status
s() { cat /proc/$pid/task/*/status | awk '/ctxt_switches/{s+=$2}END{print "switches",s}'; awk '{print "ticks",$14+$15}' /proc/$pid/stat; }
s; sleep 45; s
