#!/bin/bash
# Run the native macOS client (build/macos/OpenDBO, see docs/MACOS-NATIVE-PORT.md) on the game data of DboClient/DragonBall.
#
#   scripts/macos/run-native-client.sh                       # normal start
#   scripts/macos/run-native-client.sh --id=admin12 --pass=password    # fills in the login form and presses Start (test aid)
#
# Environment (all optional):
#   OPENDBO_HOME       game data folder (default DboClient/DragonBall)
#   OPENDBO_TRACE=1    window pump, socket events and network lines on stderr
#   OPENDBO_AUTOSHOT=N after N seconds write ScreenShot/autoshot.bmp (the Direct3D back buffer), for checking a run
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
export OPENDBO_HOME="${OPENDBO_HOME:-$repo/DboClient/DragonBall}"
binary="$repo/build/macos/OpenDBO"
[ -x "$binary" ] || { echo "Build it first: scripts/macos/build-dxvk.sh && scripts/macos/build-client.sh OpenDBO" >&2; exit 1; }
if pgrep -f "Client.exe" > /dev/null; then
    echo "The Wine client is running with the same account/data: close it first." >&2
fi
exec "$binary" "$@"
