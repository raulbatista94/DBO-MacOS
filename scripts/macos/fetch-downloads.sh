#!/bin/bash
# Downloads everything the client guide needs into $DOWNLOADS_DIR (default: the folder next to OpenDBO-Core,
# e.g. ~/Projects/DBO/downloads), resuming partial downloads:
#   - Base Client (OpenDBO-Assets release "base", 3 RAR parts, ~2.8 GB)
#   - OpenDBO-Assets repository, shallow (the newer pack/font files, ~3 GB; the full history is ~11 GB)
#   - OpenDBO-3rdParty v1.0.0: GFx SDK 3.3, DirectX SDK June 2010, vcredist_x64, VS 2019 bootstrapper
#     (Xtreme ToolkitPro is skipped: only the editor tools use it)
# and extracts the GFx SDK to $DOWNLOADS_DIR/gfx for the Windows build (scripts/windows/build-client.ps1).
set -euo pipefail
source "$(dirname "$0")/common.sh"

require curl git unar

mkdir -p "$DOWNLOADS_DIR"
cd "$DOWNLOADS_DIR"

assets_release=https://github.com/OpenDBO/OpenDBO-Assets/releases/download/base
third_party_release=https://github.com/OpenDBO/OpenDBO-3rdParty/releases/download/v1.0.0
for url in \
    "$assets_release/OpenDBO.Client.part01.rar" \
    "$assets_release/OpenDBO.Client.part02.rar" \
    "$assets_release/OpenDBO.Client.part03.rar" \
    "$third_party_release/GFx.SDK.3.3.rar" \
    "$third_party_release/DXSDK_Jun10.exe" \
    "$third_party_release/vcredist_x64.exe" \
    "$third_party_release/vs_community_2019.exe"; do
    log "$(basename "$url")"
    curl -L --fail --retry 5 -C - -o "$(basename "$url")" "$url"
done

if [ -d OpenDBO-Assets/.git ]; then
    log "Updating OpenDBO-Assets"
    git -C OpenDBO-Assets pull --ff-only --depth 1
else
    log "Cloning OpenDBO-Assets (shallow)"
    git clone --depth 1 https://github.com/OpenDBO/OpenDBO-Assets.git
fi

if [ ! -d "gfx/GFx SDK 3.3/Include" ]; then
    log "Extracting the GFx SDK into $DOWNLOADS_DIR/gfx"
    rm -rf gfx
    unar -q -f -o gfx GFx.SDK.3.3.rar
fi

log "Downloads ready in $DOWNLOADS_DIR"
