# Shared settings for the scripts in scripts/macos/. Sourced, not run.
# Every value can be overridden from the environment.

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CLIENT_DIR="$REPO_ROOT/DboClient/DragonBall"

# Wine prefix used only for OpenDBO, so it never touches ~/.wine.
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-opendbo}"
# Silence Wine's fixme spam; set WINEDEBUG yourself when debugging.
export WINEDEBUG="${WINEDEBUG:--all}"

# Where fetch.sh puts the release archives (see docs/MACOS-WINE.md).
DOWNLOADS_DIR="${DOWNLOADS_DIR:-$(cd "$REPO_ROOT/.." && pwd)/downloads}"

# Colima profile and Docker image platform for the servers.
COLIMA_PROFILE="${COLIMA_PROFILE:-opendbo}"
export DOCKER_DEFAULT_PLATFORM="${DOCKER_DEFAULT_PLATFORM:-linux/amd64}"
COMPOSE_FILE="$REPO_ROOT/docker/compose.yaml"

log() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die() { printf '\033[1;31merror:\033[0m %s\n' "$*" >&2; exit 1; }

require() {
    for tool in "$@"; do
        command -v "$tool" >/dev/null 2>&1 || die "'$tool' not found. Install it with Homebrew (brew install $tool)"
    done
}
