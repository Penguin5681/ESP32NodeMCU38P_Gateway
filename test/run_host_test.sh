#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
g++ -std=c++17 -Wall -Wextra -Werror -I"$ROOT/include" \
  "$ROOT/src/forest_protocol.cpp" "$ROOT/test/protocol_host_test.cpp" \
  -o /tmp/forestnode_gateway_protocol_test
/tmp/forestnode_gateway_protocol_test
