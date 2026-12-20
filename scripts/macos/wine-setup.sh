#!/bin/bash
# Creates the Wine prefix the client runs in (default ~/.wine-opendbo).
#
#   scripts/macos/wine-setup.sh            # create/update the prefix
#   scripts/macos/wine-setup.sh --dxvk     # keep the bundled DXVK d3d9.dll (needs a Vulkan-capable Wine)
#
# What it does:
#   1. creates a 64-bit prefix and sets the Windows version to Windows 10;
#   2. installs the Visual C++ runtime the v142 client needs (vcredist_x64.exe from OpenDBO-3rdParty);
#   3. makes Client.exe use Wine's own d3d9 instead of the DXVK d3d9.dll shipped in DboClient/DragonBall.
#      DXVK needs Vulkan features MoltenVK does not provide, so on macOS it fails to create a device;
#      Wine's d3d9 (wined3d, on OpenGL) works. The file itself is left alone, so Windows builds keep it.
set -euo pipefail
source "$(dirname "$0")/common.sh"

use_dxvk=0
for arg in "$@"; do
    case "$arg" in
        --dxvk) use_dxvk=1 ;;
        *) die "unknown option: $arg" ;;
    esac
done

require wine wineserver

log "Wine $(wine --version), prefix $WINEPREFIX"
if [ ! -f "$WINEPREFIX/system.reg" ]; then
    log "Creating the prefix (first run takes a minute)"
    wineboot --init
    wineserver --wait
fi

log "Windows version: Windows 10"
wine reg add 'HKCU\Software\Wine' /v Version /d win10 /f >/dev/null

vcredist="$DOWNLOADS_DIR/vcredist_x64.exe"
marker="$WINEPREFIX/.opendbo-vcredist"
if [ -f "$marker" ]; then
    log "Visual C++ runtime already installed"
elif [ -f "$vcredist" ]; then
    log "Installing the Visual C++ runtime ($vcredist)"
    wine "$vcredist" /install /quiet /norestart || wine "$vcredist" /q /norestart
    wineserver --wait
    touch "$marker"
else
    log "WARNING: $vcredist not found; skipping the Visual C++ runtime. Run the downloads first (docs/MACOS-WINE.md)."
fi

# Microsoft's d3dx9_43 and d3dcompiler_43: the client's post-effect shaders use inline `asm` blocks,
# which Wine's built-in D3DX effect compiler rejects (E5030 in dbolog.txt), and native d3dx9 compiles
# through d3dcompiler_43, whose built-in version rejects the fx_2_0 profile (E5033). Either leaves the
# 3D scenes black. winetricks installs both DLLs from Microsoft's DirectX redistributable and sets the
# native overrides.
for dll in d3dx9_43 d3dcompiler_43; do
    if [ "$(wine reg query 'HKCU\Software\Wine\DllOverrides' /v "*$dll" 2>/dev/null | tr -d '\r' | awk -v name="$dll" '$0 ~ name {print $3}')" = native ]; then
        log "Native $dll already installed"
    else
        require winetricks
        log "Installing Microsoft's $dll (winetricks)"
        winetricks -q "$dll"
    fi
done

overrides='HKCU\Software\Wine\AppDefaults\Client.exe\DllOverrides'
if [ "$use_dxvk" = 1 ]; then
    log "Client.exe: using the bundled DXVK d3d9.dll"
    wine reg delete "$overrides" /v d3d9 /f >/dev/null 2>&1 || true
else
    log "Client.exe: using Wine's built-in d3d9 (bundled DXVK disabled)"
    wine reg add "$overrides" /v d3d9 /d builtin /f >/dev/null
fi

wineserver --wait
log "Prefix ready. Next: scripts/macos/install-client-files.sh, then scripts/macos/run-client.sh"
