#!/bin/bash
# Runs the suites side by side, each in its own copy of a clean Wine profile.
cd "$(dirname "$0")"
for s in ${@:-mouse menu lasso hover through order collect undo back hide screens gone tray open life safety1 safety2 safety3}; do ( [ -d /var/tmp/pb-$s ] && rm -rf /var/tmp/pb-$s /var/tmp/pb-$s.tmp; cp -a /var/tmp/binletbox /var/tmp/pb-$s; BOXHOME=/var/tmp/pb-$s timeout 170 ./box.sh $s.sh > /tmp/out-$s 2>&1; echo "exit $?" >> /tmp/out-$s ) & done; wait
for s in ${@:-mouse menu lasso hover through order collect undo back hide screens gone tray open life safety1 safety2 safety3}; do echo "=== $s"; cat /tmp/out-$s; done
