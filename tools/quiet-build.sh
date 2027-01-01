#!/usr/bin/env bash
log=$(mktemp) || exit 1
trap 'rm -f -- "$log"' EXIT
NX_BUILD_STREAM=1 bash "$@" >"$log" 2>&1 && exit 0
status=$?
detail=$(grep -iaE 'error|fatal|failed' "$log" | tail -1 | cut -c1-180)
[[ -n $detail ]] || detail=$(tail -1 "$log" | cut -c1-180)
printf 'ERROR %s (%d) %s\n' "$1" "$status" "$detail" >&2
exit "$status"
