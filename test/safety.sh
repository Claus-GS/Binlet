. /build/test/common.sh
mkdir -p $R/Apps "$R/Apps/sub" $U/Documents/keep; echo x > $R/Apps/a.txt; echo x > $R/Apps/sub/deep.txt; echo c > canary.txt; echo c > $U/Documents/keep/c.txt; echo d > $D/d.txt; echo r > $R/loose.txt; mkdir pk/bin
 desk
snap() { find . -path ./windows -prune -o -type f -not -path '*/AppData/*' -print -o -type d -empty -print | sort; }
snap > /tmp/s0; t() { timeout 6 wine 'C:\pk\bins.exe' "$@" >/dev/null 2>&1 & pids+=($!); }
# press Enter on any confirmation, so only the path checks protect us
( while :; do foc; xdotool key Return; sleep .4; done ) & K=$!
bad=('' '\' 'C:\' 'C:' 'C:\users' "$UD" "$UD\\Bins" "$UD\\Bins\\" "$UD\\Bins\\." "$UD\\Bins\\.." "$UD\\Bins\\Apps\\.." "$UD\\Bins\\Apps\\sub" "$UD\\Desktop" "$UD\\Documents" "$UD\\Documents\\keep" "$UD\\Bins\\*" "$UD\\Bins\\Apps\\" "$UD\\Bins\\nope" "$UD\\Bins\\loose.txt" 'Apps' '..' 'C:\pk\bin' '\\?\C:\users' "$UD/Bins/Apps" "$UD\\Bins\\Apps\\sub\\deep.txt")
for v in $VERBS; do for b in "${bad[@]}"; do [ "$v" = /todesk -a "$b" = "$UD\\Bins\\Apps\\sub" ] && continue; [ $v = /menu -o $v = /open ] && [ "$b" = "$UD\\Bins\\Apps\\sub" ] && continue; t $v "$b" 48; done; t $v; wait "${pids[@]}"; pids=(); snap > /tmp/s1; ok "$v refuses ${#bad[@]} bad paths, nothing moved" "diff /tmp/s0 /tmp/s1"; done
# same with no USERPROFILE at all
( unset USERPROFILE; timeout 6 wine cmd /c "set USERPROFILE=&& C:\\pk\\bins.exe /remove $UD\\Bins\\Apps" >/dev/null 2>&1 ); snap > /tmp/s1; ok "no profile folder: refuses" "diff /tmp/s0 /tmp/s1"
# control: the same call with a good path does work
timeout 9 wine 'C:\pk\bins.exe' /remove "$UD\\Bins\\Apps" >/dev/null 2>&1; ls -R $D; ok "good path works, contents intact" "[ -f $D/a.txt -a -f $D/sub/deep.txt -a -f $D/d.txt -a ! -e $R/Apps -a -f canary.txt ]"
kill $K
