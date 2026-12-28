#!/bin/sh
# Makes Binlet.msix from the built exe. Needs makemsix (github.com/microsoft/msix-packaging, ./makelinux.sh --pack).
# The Store signs the package itself, so it is not signed here.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d); mkdir "$T/Assets"
cp ../src/binlet.exe "$T/Binlet.exe"; cp AppxManifest.xml "$T/"
cp assets/Square44x44Logo.png assets/Square150x150Logo.png assets/StoreLogo.png "$T/Assets/"
rm -f Binlet.msix; ${MAKEMSIX:-makemsix} pack -d "$T" -p "$PWD/Binlet.msix"
rm -r "$T"
