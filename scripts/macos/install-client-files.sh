#!/bin/bash
# Fills DboClient/DragonBall with the game files (step 8 of the client guide in README.md):
#   1. extracts the Base Client release (OpenDBO.Client.part01.rar .. part03.rar),
#   2. lays the newer files of the OpenDBO-Assets repository (shallow clone) over it,
#   3. makes sure ConfigOptions.xml points at this machine (localhost / 127.0.0.1),
#   4. adds this repository's own items (scripts/tables/add-*.py) back into the client packs, which steps 1 and 2
#      replace with the released ones.
#
# Rules, so the script can be re-run after Client.exe was built:
#   - files tracked in git (d3d9.dll, devmaster.xml) are never overwritten;
#   - the Base Client's own Client.exe (a 32-bit build from 2020, older than this repository) is kept as
#     Client_base_x86.exe, never as Client.exe: build the current client (scripts/windows/build-client.ps1);
#   - a 32-bit DLL never replaces an x64 one (the x64 build puts x64 DLLs such as fmod.dll in the folder,
#     while the Base Client and OpenDBO-Assets ship 32-bit ones).
#
#   scripts/macos/install-client-files.sh [--force]    # --force re-extracts the Base Client
set -euo pipefail
source "$(dirname "$0")/common.sh"

force=0
[ "${1:-}" = "--force" ] && force=1

require unar rsync file

archive="$DOWNLOADS_DIR/OpenDBO.Client.part01.rar"
assets_repo="$DOWNLOADS_DIR/OpenDBO-Assets"
staging="$DOWNLOADS_DIR/client-extract"
marker="$CLIENT_DIR/.opendbo-base-installed"

is_x64() { file -b "$1" 2>/dev/null | grep -q 'PE32+'; }

# Copies the binaries (*.exe, *.dll) of $1 into the client folder, applying the rules above.
copy_binaries() {
    local source_root="$1"
    local binary name destination
    while IFS= read -r -d '' binary; do
        name="$(basename "$binary")"
        case "$name" in
            d3d9.dll) continue ;;
            Client.exe) destination="$CLIENT_DIR/Client_base_x86.exe" ;;
            *) destination="$CLIENT_DIR/$name" ;;
        esac
        if [ -f "$destination" ] && is_x64 "$destination" && ! is_x64 "$binary"; then
            log "  keeping x64 $name (not replaced by the 32-bit one)"
            continue
        fi
        cp -p "$binary" "$destination"
    done < <(find "$source_root" -maxdepth 1 -type f \( -iname '*.exe' -o -iname '*.dll' \) -print0)
}

# Copies everything else (pack/, font/, movie/, ...) without touching binaries or tracked files.
copy_data() {
    rsync -a --exclude '/*.exe' --exclude '/*.dll' --exclude .git --exclude .gitignore \
        --exclude README.md --exclude devmaster.xml --exclude /ConfigOptions.xml "$1/" "$CLIENT_DIR/"
    # ConfigOptions.xml is tracked in git: only take the archive's copy when the folder has none.
    if [ -f "$1/ConfigOptions.xml" ] && [ ! -f "$CLIENT_DIR/ConfigOptions.xml" ]; then
        cp -p "$1/ConfigOptions.xml" "$CLIENT_DIR/ConfigOptions.xml"
    fi
}

if [ "$force" = 1 ] || [ ! -f "$marker" ]; then
    [ -f "$archive" ] || die "$archive not found. Download the Base Client first (docs/MACOS-WINE.md)."
    if [ "$force" = 1 ] || ! find "$staging" -maxdepth 2 -name pack -type d 2>/dev/null | grep -q .; then
        rm -rf "$staging"
        mkdir -p "$staging"
        log "Extracting the Base Client into $staging (about 8 GB)"
        # unar follows the .part02/.part03 volumes by itself (Homebrew's 7zz has no RAR support).
        unar -q -f -o "$staging" "$archive"
    fi

    # The game folder is the one holding pack/ (OpenDBO.Client/ in the current release).
    source_dir="$(dirname "$(find "$staging" -maxdepth 3 -type d -name pack | head -n 1)")"
    [ -d "$source_dir/pack" ] || die "no game folder (with pack/) in the archive; see $staging"

    log "Copying the Base Client from $source_dir into $CLIENT_DIR"
    copy_data "$source_dir"
    copy_binaries "$source_dir"
    rm -rf "$staging"
    touch "$marker"
else
    log "Base Client already installed (use --force to redo it)"
fi

if [ -d "$assets_repo/pack" ]; then
    log "Applying the newer files from OpenDBO-Assets"
    copy_data "$assets_repo"
    copy_binaries "$assets_repo"
else
    log "WARNING: $assets_repo not found; the client keeps the Base Client files only."
fi

# The packs copied above are the released ones: put the items from scripts/tables back in (each script skips
# what is already there).
if [ -d "$CLIENT_DIR/pack" ]; then
    require python3 zstd
    for table_script in "$REPO_ROOT"/scripts/tables/add-*.py; do
        log "Adding the items of $(basename "$table_script") to the client packs"
        python3 "$table_script" --client-only --client-pack "$CLIENT_DIR/pack"
    done
fi

config="$CLIENT_DIR/ConfigOptions.xml"
if [ -f "$config" ] && grep -q -E 'ip="[^"]*"' "$config" \
        && grep -o -E 'ip="[^"]*"' "$config" | grep -q -v -E 'ip="(127\.0\.0\.1|localhost)"'; then
    log "Pointing ConfigOptions.xml at this machine (127.0.0.1)"
    sed -i '' -E 's/ip="[^"]*"/ip="127.0.0.1"/g' "$config"
fi

if [ -f "$CLIENT_DIR/Client.exe" ]; then
    log "Client.exe ($(file -b "$CLIENT_DIR/Client.exe" | cut -d, -f1)). Start it with scripts/macos/run-client.sh"
else
    log "Client files ready. Client.exe is still missing: build it in the Windows VM (scripts/windows/build-client.ps1)."
fi
