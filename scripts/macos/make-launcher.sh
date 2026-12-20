#!/bin/bash
# Makes two double-click launchers:
#   - "OpenDBO.app" starts the client (Finder, Dock, Launchpad, Spotlight);
#   - "OpenDBO Server.command" starts the servers (scripts/macos/servers.sh start) in a Terminal window and waits
#     until the game servers are ready. The servers keep running after the window is closed; stop them with
#     scripts/macos/servers.sh down.
#
# The app is a small wrapper around scripts/macos/run-client.sh in this checkout:
#   - it adds Homebrew to PATH, which apps started from Finder do not get;
#   - it warns when the game servers are not running (start them with scripts/macos/servers.sh up);
#   - it writes the client's output to ~/Library/Logs/OpenDBO-client.log and shows an alert if the client fails to start.
# If this checkout moves, run the script again.
#
#   scripts/macos/make-launcher.sh                 # creates them in ~/Applications
#   scripts/macos/make-launcher.sh ~/Desktop       # or in another folder
set -euo pipefail
source "$(dirname "$0")/common.sh"

destination_dir="${1:-$HOME/Applications}"
app="$destination_dir/OpenDBO.app"
homebrew_bin="$(dirname "$(command -v wine || echo /opt/homebrew/bin/wine)")"

rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"

cat > "$app/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>OpenDBO</string>
    <key>CFBundleDisplayName</key><string>OpenDBO</string>
    <key>CFBundleIdentifier</key><string>local.opendbo.client</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleExecutable</key><string>OpenDBO</string>
    <key>CFBundleIconFile</key><string>OpenDBO</string>
    <key>LSUIElement</key><true/>
</dict>
</plist>
EOF

cat > "$app/Contents/MacOS/OpenDBO" <<EOF
#!/bin/bash
export PATH="$homebrew_bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
repo="$REPO_ROOT"
log="\$HOME/Library/Logs/OpenDBO-client.log"

alert() {
    osascript -e "display alert \"OpenDBO\" message \"\$1\" as critical" >/dev/null 2>&1
}

if [ ! -x "\$repo/scripts/macos/run-client.sh" ]; then
    alert "The OpenDBO checkout is no longer at \$repo. Run scripts/macos/make-launcher.sh again from its new place."
    exit 1
fi

# the game servers publish the auth server on port 20200 (ConfigOptions.xml)
if ! nc -z -G 2 127.0.0.1 20200 >/dev/null 2>&1; then
    answer=\$(osascript -e 'button returned of (display alert "OpenDBO" message "The game servers are not running, so you will not be able to log in. Start them in Terminal with: scripts/macos/servers.sh up" buttons {"Cancel", "Start the client anyway"} default button 1)' 2>/dev/null)
    [ "\$answer" = "Start the client anyway" ] || exit 0
fi

started=\$(date +%s)
"\$repo/scripts/macos/run-client.sh" > "\$log" 2>&1
status=\$?
# a client that ends within a few seconds did not start
if [ \$status -ne 0 ] && [ \$(( \$(date +%s) - started )) -lt 15 ]; then
    alert "The client did not start. The details are in \$log."
fi
exit 0
EOF
chmod +x "$app/Contents/MacOS/OpenDBO"

# the icon: the client's own (OpenDBOClient.ico, 32 px), scaled into an .icns
icon="$CLIENT_DIR/OpenDBOClient.ico"
if [ -f "$icon" ]; then
    icon_dir="$(mktemp -d)"
    mkdir "$icon_dir/OpenDBO.iconset"
    sips -s format png "$icon" --out "$icon_dir/icon.png" >/dev/null
    for size in 16 32 128 256 512; do
        sips -z $size $size "$icon_dir/icon.png" --out "$icon_dir/OpenDBO.iconset/icon_${size}x${size}.png" >/dev/null
    done
    iconutil -c icns "$icon_dir/OpenDBO.iconset" -o "$app/Contents/Resources/OpenDBO.icns" \
        || log "WARNING: could not make the icon; the app keeps the default one"
    rm -rf "$icon_dir"
fi

touch "$app"
log "Created $app"

server_launcher="$destination_dir/OpenDBO Server.command"
cat > "$server_launcher" <<EOF
#!/bin/bash
# Starts the OpenDBO servers (made by scripts/macos/make-launcher.sh).
export PATH="$homebrew_bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
repo="$REPO_ROOT"
cd "\$repo" || { echo "The OpenDBO checkout is no longer at \$repo: run scripts/macos/make-launcher.sh again."; read -r -p "Press Enter to close."; exit 1; }

if ! scripts/macos/servers.sh start; then
    echo
    read -r -p "The servers did not start (see above). Press Enter to close."
    exit 1
fi

echo
echo "Waiting for the game servers to load the world (a minute or two)..."
for attempt in \$(seq 1 120); do
    healthy=0
    for service in game-ch0 game-ch9; do
        container=\$(docker compose -f docker/compose.yaml --env-file docker/.env --profile ch9 ps -q "\$service" 2>/dev/null)
        [ -n "\$container" ] && [ "\$(docker inspect -f '{{.State.Health.Status}}' "\$container" 2>/dev/null)" = healthy ] && healthy=\$((healthy + 1))
    done
    [ "\$healthy" -eq 2 ] && break
    sleep 5
done

echo
if [ "\$healthy" -eq 2 ]; then
    echo "The servers are running. Start the game with OpenDBO.app."
else
    echo "The game servers are not ready yet. Check them with: scripts/macos/servers.sh status"
fi
echo "You can close this window: the servers keep running. Stop them with: scripts/macos/servers.sh down"
EOF
chmod +x "$server_launcher"
log "Created $server_launcher"
log "Double-click OpenDBO Server.command to start the servers and OpenDBO.app to start the client. Its output goes to ~/Library/Logs/OpenDBO-client.log."
