#!/usr/bin/env bash
#
# Run the system tests in several processes at once, because they spend most of their time
# waiting for timeouts. Each process gets its own temp directory.
#
# Usage: tools/run_system_tests.sh <system_tests_runner> [number of processes] [gtest args...]

set -euo pipefail

runner=$(realpath "$1")
shards=${2:-4}
shift $(($# > 2 ? 2 : $#))

# Plain bash, because the sed of Alpine can't write line by line.
add_prefix() {
    while IFS= read -r line || [ -n "$line" ]; do
        printf '[%s] %s\n' "$1" "$line"
    done
}

tmp_dir=$(mktemp -d)
trap 'rm -rf "$tmp_dir"' EXIT

pids=()
for ((i = 0; i < shards; i++)); do
    mkdir "$tmp_dir/$i"
    TMPDIR="$tmp_dir/$i" GTEST_TOTAL_SHARDS=$shards GTEST_SHARD_INDEX=$i \
        "$runner" "$@" 2>&1 | add_prefix "$i" &
    pids+=($!)
done

failed=()
for ((i = 0; i < shards; i++)); do
    wait "${pids[$i]}" || failed+=("$i")
done

if [ ${#failed[@]} -ne 0 ]; then
    echo "System tests failed in process: ${failed[*]}"
    exit 1
fi
echo "All system tests passed."
