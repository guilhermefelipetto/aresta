#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

config=Debug
extra=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        # O caminho fica no cache do CMake, então basta passar uma vez.
        --glip) extra+=("-DARESTA_GLIP=$(realpath "$2")"); shift 2 ;;
        --sem-glip) extra+=("-DARESTA_GLIP="); shift ;;
        *) config="$1"; shift ;;
    esac
done

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE="$config" "${extra[@]}"
cmake --build build

ln -sf build/bin/aresta aresta
