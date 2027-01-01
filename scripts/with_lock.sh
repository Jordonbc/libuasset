#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Runs a command under an exclusive lock on the Blood store guard file.

lock="${BLOOD_LOCK_FILE:-.blood.lock}"

if command -v flock >/dev/null 2>&1; then
    exec 9>"$lock"
    flock -x 9
    exec "$@"
fi

lock_dir="${lock}.d"
while ! mkdir "$lock_dir" 2>/dev/null; do
    sleep 0.05
done
trap 'rmdir "$lock_dir" 2>/dev/null || true' EXIT HUP INT TERM

"$@"
status=$?
exit "$status"
