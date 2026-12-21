#!/usr/bin/env bash
#
# Mount or unmount Unreal Engine as read-only for Codex or other tooling.
# Usage:
#   ./Scripts/MountEngine.sh mount
#   ./Scripts/MountEngine.sh unmount
#   ./Scripts/MountEngine.sh status
#
# Configuration (loaded from .env, see .env.example):
#   ENGINE_DIR  Unreal Engine root, e.g. /media/ExternalSSD/UnrealEngine/Linux_Unreal_Engine_5.8.1/
#               (trailing slash allowed; this script mounts <ENGINE_DIR>/Engine)
#   ENGINE_RO   Mount target inside the project (default: $PWD/Engine)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

# Snapshot variables already present in the environment so later loads cannot
# clobber them: precedence is shell env > .env > .env.defaults.
declare -A original_env
while IFS= read -r key; do
    original_env[$key]=1
done < <(compgen -e)

# Load KEY=VALUE pairs from an env file, skipping comments, blank lines, and
# keys already set in the environment (mirrors JustTasks.py env loading).
load_env_file() {
    local file="$1" line key value
    [[ -f "$file" ]] || return 0
    while IFS= read -r line || [[ -n "$line" ]]; do
        [[ -z "$line" || "$line" == \#* ]] && continue
        key="${line%%=*}"
        [[ "$key" == "$line" ]] && continue           # no '=' in line
        [[ -n "${original_env[$key]+x}" ]] && continue
        value="${line#*=}"
        # Strip surrounding quotes.
        if [[ ${#value} -ge 2 && "${value:0:1}" == "${value: -1}" ]]; then
            case "${value:0:1}" in
                '"' | "'") value="${value:1:${#value}-2}" ;;
            esac
        fi
        export "$key=$value"
    done < "$file"
}

load_env_file "$REPO_ROOT/.env.defaults"
load_env_file "$REPO_ROOT/.env"

ENGINE_RO="${ENGINE_RO:-$PWD/Engine}"   # Mount target inside project
# ENGINE_SRC="${ENGINE_DIR%/}/Engine"     # Unreal Engine source (<ENGINE_DIR>/Engine)

usage() {
    echo "Usage: $0 {mount|unmount|status}"
    exit 1
}

if [ "$#" -ne 1 ]; then
    usage
fi

ACTION="$1"

case "$ACTION" in
    mount)
        if mountpoint -q "$ENGINE_RO"; then
            echo "[i] Already mounted at $ENGINE_RO"
            exit 0
        fi

        if [[ -z "${ENGINE_DIR:-}" ]]; then
            echo "ERROR: ENGINE_DIR is not set. Add it to .env (see .env.example)." >&2
            exit 1
        fi

        if [[ ! -d "$ENGINE_DIR" ]]; then
            echo "ERROR: Unreal Engine source not found: $ENGINE_DIR" >&2
            echo "       Check ENGINE_DIR in .env (expected <ENGINE_DIR>/Engine to exist)." >&2
            exit 1
        fi

        mkdir -p "$ENGINE_RO"
        echo "[+] Mounting Unreal Engine read-only..."
        sudo mount --bind "$ENGINE_DIR" "$ENGINE_RO"
        sudo mount -o remount,ro,bind "$ENGINE_RO"
        echo "[✓] Mounted read-only at: $ENGINE_RO"
        ;;

    unmount)
        if ! mountpoint -q "$ENGINE_RO"; then
            echo "[-] Nothing mounted at $ENGINE_RO"
            exit 0
        fi

        echo "[+] Unmounting Unreal Engine..."
        sudo umount "$ENGINE_RO"
        echo "[✓] Unmounted: $ENGINE_RO"
        ;;

    status)
        if mountpoint -q "$ENGINE_RO"; then
            echo "[✓] Mounted at: $ENGINE_RO"
            mount | grep "$ENGINE_RO" | sed 's/^/    /'
        else
            echo "[-] Not mounted"
        fi
        ;;

    *)
        usage
        ;;
esac
