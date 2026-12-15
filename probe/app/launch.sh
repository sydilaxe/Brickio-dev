#!/bin/sh
# BrickIO Probe on NextUI: Tools/tg5040/BrickIO Probe.pak/launch.sh (NextUI runs a pak's launch.sh,
# as root, with its menu closed). The same as mux_launch.sh without MustardOS's app setup.
cd "$(dirname "$0")" || exit 1
mkdir -p reports
# the stock firmware's libraries (its SDL2), as NextUI's own tools have them
export LD_LIBRARY_PATH="/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
{
	echo "launched $(date) from $(pwd) on NextUI (DEVICE=$DEVICE) with: $*"
	echo "SDL_VIDEODRIVER=$SDL_VIDEODRIVER SDL_GAMECONTROLLERCONFIG_FILE=$SDL_GAMECONTROLLERCONFIG_FILE"
} >probe.log 2>&1
chmod +x ./brickio-probe 2>/dev/null
./brickio-probe >>probe.log 2>&1
echo "exited with $?" >>probe.log
