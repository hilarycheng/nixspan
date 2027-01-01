#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../quiet-build.sh" "$0" "$@"
fi
# Build the two Native test modules in an isolated shared pool tree.
set -euo pipefail
cd "$(dirname "$0")/../.."
lab=${1:?expected shared pool build path}
[[ $lab =~ ^build/shared\.[a-zA-Z0-9]+$ && -d $lab/bin && ! -L $lab && ! -L $lab/bin ]]
for test in net-resolve net-tcp; do
    NIXSPAN_TOOL_MODULES=1 tools/cross/nixspan-cc -Os -Wall -Werror \
        "tests/$test.c" -o "$lab/bin/$test.exe"
done
