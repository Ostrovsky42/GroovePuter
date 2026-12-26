#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -I. tests/test_0975_routes.cpp -o build/test_0975_routes
build/test_0975_routes
