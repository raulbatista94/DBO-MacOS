#!/bin/bash
# Starts DboClient/DragonBall/Client.exe under Wine, from the client folder (the client loads its
# files relative to the working directory). Extra arguments are passed to Client.exe.
#
#   scripts/macos/run-client.sh
#   WINEDEBUG=+d3d,+seh scripts/macos/run-client.sh    # with Wine logs, for debugging
set -euo pipefail
source "$(dirname "$0")/common.sh"

require wine
[ -f "$WINEPREFIX/system.reg" ] || die "no Wine prefix at $WINEPREFIX. Run scripts/macos/wine-setup.sh first."
[ -f "$CLIENT_DIR/Client.exe" ] || die "$CLIENT_DIR/Client.exe not found. Build it in the Windows VM (scripts/windows/build-client.ps1)."
[ -d "$CLIENT_DIR/pack" ] || die "no game files in $CLIENT_DIR. Run scripts/macos/install-client-files.sh first."

cd "$CLIENT_DIR"
log "Starting Client.exe (prefix $WINEPREFIX)"
exec wine Client.exe "$@"
