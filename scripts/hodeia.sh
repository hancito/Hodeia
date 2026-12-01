#!/bin/sh
# Linux and macOS launcher of hodeia.cmake: scripts/hodeia.sh help
exec cmake -P "$(dirname "$0")/hodeia.cmake" -- "$@"
