#!/bin/sh
# HELP: BrickIO Probe: tests a USB audio interface and finds its best settings
# ICON: app

# MustardOS's app setup, where it's there (the screen, the buttons)
if [ -f /opt/muos/script/var/func.sh ]; then
	. /opt/muos/script/var/func.sh
	command -v SETUP_SDL_ENVIRONMENT >/dev/null 2>&1 && SETUP_SDL_ENVIRONMENT
	command -v SET_VAR >/dev/null 2>&1 && SET_VAR "system" "foreground_process" "brickio-probe"
fi
echo app >/tmp/act_go 2>/dev/null

cd "$(dirname "$0")" || exit 1
mkdir -p reports
# the whole run's own output, beside the reports (each run's file is in reports/). The menu's own
# arguments ("$@") are not the probe's: they're only logged
{
	echo "launched $(date) from $(pwd) with: $*"
	echo "SDL_VIDEODRIVER=$SDL_VIDEODRIVER SDL_GAMECONTROLLERCONFIG_FILE=$SDL_GAMECONTROLLERCONFIG_FILE"
} >probe.log 2>&1
chmod +x ./brickio-probe 2>/dev/null
./brickio-probe >>probe.log 2>&1
echo "exited with $?" >>probe.log
