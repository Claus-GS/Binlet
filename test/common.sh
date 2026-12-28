cd "$WINEPREFIX/drive_c"; U=users/tester; D=$U/Desktop; R=$U/Bins
[ -e "$WINEPREFIX/dosdevices/z:" ] && { echo "Z: present, refusing"; exit 9; }
[ "$(id -u)" = 0 ] && exit 9
Xvfb :9 -screen 0 1280x800x24 >/dev/null 2>&1 & sleep .7
mkdir -p pk $R; cp /build/src/binlet.exe pk/bins.exe; printf "\xff\xfe" > $R/layout.ini; printf "[*]\r\ntold=1\r\n" | iconv -t UTF-16LE >> $R/layout.ini
 cp /build/test/t.exe pk/
T() { wine 'C:\pk\t.exe' "$@" 2>/dev/null | tr -d '\r'; }
P() { wine 'C:\pk\bins.exe' "$@" 2>/dev/null; }
app() { wine 'C:\pk\bins.exe' "$@" >/dev/null 2>&1 & sleep ${W:-2.5}; }
desk() { wine 'C:\pk\t.exe' desk "$@" >/dev/null 2>&1 & sleep 2.5; }
shot() { import -window root "/tmp/$1.png"; }
click() { xdotool mousemove $1 $2 sleep .15 mousedown ${3:-1} sleep .09 mouseup ${3:-1}; sleep ${4:-.6}; }
drag() { xdotool mousemove $1 $2 sleep .1 mousedown 1 sleep .1 mousemove $((($1+$3)/2)) $((($2+$4)/2)) sleep .1 mousemove $3 $4 sleep .2; [ "$5" ] && shot $5; xdotool mouseup 1; sleep 1.2; }
ok() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; fi; }
UD='C:\users\tester'
foc() { for w in $(xdotool search --onlyvisible --name "^(New|Rename|Binlet)" 2>/dev/null); do xdotool windowfocus $w 2>/dev/null; done; sleep .2; }
lay() { printf '\xff\xfe' > $R/layout.ini; printf "[*]\r\ntold=1\r\n$1" | iconv -t UTF-16LE >> $R/layout.ini; }
ini() { tr -d '\0' < $R/layout.ini; }
press() { xdotool mousemove $1 $2 sleep .3 mousedown 1 sleep .09 mouseup 1; sleep ${3:-1.2}; }
box() { [ "$(T menu)" = box ]; }
