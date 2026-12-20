#!/usr/bin/env bash
# Configures, builds and runs all papper tests.
#
# Usage: tests/run_tests.sh [--sanitize thread|address] [--debug] [extra ctest args]
#
#   --sanitize <name>  Build with -fsanitize=<name> (separate build directory)
#   --debug            Build with CMAKE_BUILD_TYPE=Debug instead of RelWithDebInfo
#   Anything else is forwarded to ctest, e.g. `-R unit` to only run the unit
#   tests, or `-V` for verbose output
#
# Environment:
#   CXX                Compiler to use (only picked up on first configure of a
#                      build directory)
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
sanitize=""
build_type="RelWithDebInfo"
ctest_args=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sanitize)
            sanitize="${2:?--sanitize requires an argument (thread|address)}"
            shift 2
            ;;
        --debug)
            build_type="Debug"
            shift
            ;;
        *)
            ctest_args+=("$1")
            shift
            ;;
    esac
done

build_name="$(echo "${build_type}" | tr '[:upper:]' '[:lower:]')"
if [[ -n "${sanitize}" ]]; then
    build_name="${build_name}-${sanitize}"
fi
build_dir="${script_dir}/build/${build_name}"

generator_args=()
if [[ ! -f "${build_dir}/CMakeCache.txt" ]] && command -v ninja > /dev/null; then
    generator_args=(-G Ninja)
fi

cmake -S "${script_dir}" -B "${build_dir}" "${generator_args[@]+"${generator_args[@]}"}" \
    -DCMAKE_BUILD_TYPE="${build_type}" \
    -DPAPPER_SANITIZE="${sanitize}"
cmake --build "${build_dir}" --parallel

# Integration tests start their own backend threads, so don't run too many in
# parallel or the timing sensitive ones get starved
ctest --test-dir "${build_dir}" --output-on-failure --parallel 4 \
    "${ctest_args[@]+"${ctest_args[@]}"}"
