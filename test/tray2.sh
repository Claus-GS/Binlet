. /build/test/common.sh
mkdir -p $R/Apps
wine explorer /desktop=shell,1280x800 >/dev/null 2>&1 & sleep 2
wine explorer /desktop=shell,1280x800 'C:\pk\bins.exe' >/dev/null 2>&1 & sleep 16; shot tray
