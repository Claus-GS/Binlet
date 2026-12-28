#!/bin/sh
# Builds the copy that the "collect" suite uses: it reads the desktop selection from a file.
cd "$(dirname "$0")/../src" && sed "s/^\(  -ffreestanding\)/  ${1:--DTEST_SELECTION} \1/" build.sh > .t.sh && sh .t.sh ../test/${2:-bins-sel.exe}; rm -f .t.sh
