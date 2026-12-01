#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Retry transient transport errors without changing the pinned dependency.
# A partial git init/fetch is resumable; an existing wrong HEAD fails closed.
set -eu
directory=${1:?Pass source directory}
url=${2:?Pass repository URL}
revision=${3:?Pass pinned revision}
if [ ! -d "$directory/.git" ]; then
    git init "$directory"
fi
if head=$(git -C "$directory" rev-parse --verify HEAD 2>/dev/null); then
    if [ "$head" != "$revision" ]; then
        printf 'Unexpected dependency revision in %s: %s\n' "$directory" "$head" >&2
        exit 1
    fi
    exit 0
fi
attempt=1
while :; do
    if git -C "$directory" fetch --depth 1 "$url" "$revision"; then
        fetched=$(git -C "$directory" rev-parse --verify FETCH_HEAD)
        [ "$fetched" = "$revision" ] || { echo "Fetched unexpected revision" >&2; exit 1; }
        git -C "$directory" checkout --detach "$revision"
        exit 0
    fi
    if [ "$attempt" -ge 4 ]; then
        printf 'Dependency retrieval failed after %s attempts: %s\n' "$attempt" "$url" >&2
        exit 1
    fi
    printf 'Dependency fetch attempt %s failed; retrying.\n' "$attempt" >&2
    sleep "$((attempt * 5))"
    attempt=$((attempt + 1))
done
