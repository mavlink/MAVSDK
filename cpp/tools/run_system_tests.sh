#!/usr/bin/env bash
#
# Run the system tests in several processes at once.
#
# The tests spend most of their time waiting for timeouts, but they can't just run next to
# each other because they use fixed UDP and TCP ports. So each process gets its own network
# namespace, with nothing but a loopback interface, and its own temp directory.
#
# This is Linux only and needs root, or in a container the capabilities SYS_ADMIN and
# NET_ADMIN.
#
# Usage: tools/run_system_tests.sh <system_tests_runner> [number of processes] [gtest args...]

set -euo pipefail

runner=$(realpath "$1")
shards=${2:-4}
shift $(($# > 2 ? 2 : $#))

run_shard() {
    # A new network namespace starts with the loopback interface down. Use Python to bring
    # it up, because the ip command is not installed everywhere.
    unshare -n python3 -c '
import fcntl, os, socket, struct, sys
SIOCSIFFLAGS = 0x8914
IFF_UP = 0x1
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
    fcntl.ioctl(s, SIOCSIFFLAGS, struct.pack("16sh22x", b"lo", IFF_UP))
os.execv(sys.argv[1], sys.argv[1:])
' "$runner" "$@"
}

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
        run_shard "$@" 2>&1 | add_prefix "$i" &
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
