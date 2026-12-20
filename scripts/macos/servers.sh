#!/bin/bash
# Runs the six servers + MariaDB on macOS with the repository's Docker stack (docs/LINUX-SERVER.md),
# inside a Colima VM. The servers are built for x86-64, so the VM runs them through Rosetta.
#
#   scripts/macos/servers.sh up        # start Colima, build the image if needed, start db + servers (ch0, ch9)
#   scripts/macos/servers.sh start     # like up, but builds the image only when there is none (the Desktop launcher)
#   scripts/macos/servers.sh seed      # import DboServer/Database/scripts/seeds.sql (12 GM accounts)
#   scripts/macos/servers.sh status    # container states
#   scripts/macos/servers.sh logs [service]
#   scripts/macos/servers.sh down      # stop the servers (data is kept in the dbo-db volume)
#   scripts/macos/servers.sh stop-vm   # also stop the Colima VM
#
# Ports published on the Mac's localhost: 20200 auth, 20300 char, 20400 chat, 30000/30009 game.
set -euo pipefail
source "$(dirname "$0")/common.sh"

require colima docker

env_file="$REPO_ROOT/docker/.env"

ensure_env() {
    [ -f "$env_file" ] && return
    log "Creating docker/.env with random database passwords"
    root_password="$(openssl rand -hex 16)"
    user_password="$(openssl rand -hex 16)"
    sed -e "s/^DBO_DB_ROOT_PASSWORD=\$/DBO_DB_ROOT_PASSWORD=$root_password/" \
        -e "s/^DBO_DB_PASSWORD=\$/DBO_DB_PASSWORD=$user_password/" \
        "$REPO_ROOT/docker/env.example" > "$env_file"
}

ensure_vm() {
    if ! colima status --profile "$COLIMA_PROFILE" >/dev/null 2>&1; then
        log "Starting Colima VM '$COLIMA_PROFILE' (Apple Virtualization + Rosetta for amd64 images)"
        colima start --profile "$COLIMA_PROFILE" --arch aarch64 --vm-type vz --vz-rosetta \
            --cpu "${COLIMA_CPU:-6}" --memory "${COLIMA_MEMORY:-10}" --disk "${COLIMA_DISK:-60}"
    fi
    docker context use "colima-$COLIMA_PROFILE" >/dev/null 2>&1
}

compose() {
    docker compose -f "$COMPOSE_FILE" --env-file "$env_file" --profile ch9 "$@"
}

case "${1:-up}" in
    up)
        ensure_env
        ensure_vm
        if [ ! -d "$REPO_ROOT/third_party/pugixml-1.16" ] || [ ! -d "$REPO_ROOT/third_party/recastnavigation-1.6.0" ]; then
            log "Fetching server dependencies into third_party/"
            python3 "$REPO_ROOT/scripts/deps/fetch-deps.py" --all
        fi
        log "Building the server image (first build takes a while under Rosetta)"
        compose build
        log "Starting db, master, query, char, auth, chat, game-ch0, game-ch9"
        compose up -d
        compose ps
        ;;
    start)
        ensure_env
        ensure_vm
        if [ -z "$(docker images -q "${DBO_IMAGE:-opendbo-server}:${DBO_IMAGE_TAG:-dev}" 2>/dev/null)" ]; then
            log "No server image yet: building it (servers.sh up)"
            exec "$0" up
        fi
        log "Starting db, master, query, char, auth, chat, game-ch0, game-ch9 (no rebuild; servers.sh up rebuilds)"
        compose up -d --no-build
        compose ps
        ;;
    seed)
        ensure_vm
        # .env is read by compose, not a shell script (DBO_GAME_CHANNELS=0 1 9): take only the password.
        root_password="$(sed -n 's/^DBO_DB_ROOT_PASSWORD=//p' "$env_file")"
        log "Importing seeds.sql (accounts admin1..admin12, password 'password')"
        compose exec -T -e MYSQL_PWD="$root_password" db mariadb -u root \
            < "$REPO_ROOT/DboServer/Database/scripts/seeds.sql"
        log "Restarting query and chat so they load the new characters"
        compose restart query chat
        # The game servers never reconnect to a restarted query server: without this, entering the
        # game hangs on a black screen after character select.
        log "Restarting the game servers so they reconnect to query"
        compose restart $(compose ps --services | grep '^game-')
        ;;
    status) ensure_vm; compose ps ;;
    logs)   ensure_vm; shift; compose logs -f --tail 200 "$@" ;;
    down)   ensure_vm; compose down ;;
    stop-vm)
        compose down 2>/dev/null || true
        colima stop --profile "$COLIMA_PROFILE"
        ;;
    *) die "usage: $0 up|start|seed|status|logs [service]|down|stop-vm" ;;
esac
