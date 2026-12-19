#!/usr/bin/env bash
# End-to-end protocol test: mock 1.8.9 server + headless MineCraft-CPP client
# Usage: tests/run_tests.sh [path-to-binary] [port]
set -u
cd "$(dirname "$0")/.."
BIN="${1:-build/minecraft-cpp}"
PORT="${2:-25599}"

if [ ! -x "$BIN" ]; then
    echo "binary not found: $BIN (build first: cmake --build build)"
    exit 2
fi

rm -f /tmp/mcpp_test.log /tmp/mcpp_mock.log
python3 tests/mock_server.py --port "$PORT" --name Steve >/tmp/mcpp_mock.log 2>&1 &
MOCK_PID=$!
sleep 0.8

"$BIN" --server "127.0.0.1:$PORT" --name Steve --headless 9 \
    --auto-chat "hello world" --auto-dig 5,4,5 --auto-place 6,4,5 \
    > /tmp/mcpp_test.log 2>&1
CLIENT_RC=$?

# wait for the mock server to finish its assertions (max ~20s)
for _ in $(seq 1 40); do
    kill -0 "$MOCK_PID" 2>/dev/null || break
    sleep 0.5
done
kill "$MOCK_PID" 2>/dev/null
wait "$MOCK_PID" 2>/dev/null

echo "---- client log tail ----"
tail -20 /tmp/mcpp_test.log || true
echo "---- mock log ----"
cat /tmp/mcpp_mock.log || true

FAIL=0
grep -q "HEADLESS-TEST-OK" /tmp/mcpp_test.log || { echo "MISSING: HEADLESS-TEST-OK"; FAIL=1; }
grep -q "MOCK-TEST-OK" /tmp/mcpp_mock.log || { echo "MISSING: MOCK-TEST-OK"; FAIL=1; }
[ "$CLIENT_RC" -eq 0 ] || { echo "client exit code: $CLIENT_RC"; FAIL=1; }
if [ "$FAIL" -eq 0 ]; then
    echo "ALL-TESTS-OK"
    exit 0
fi
echo "ALL-TESTS-FAIL"
exit 1
