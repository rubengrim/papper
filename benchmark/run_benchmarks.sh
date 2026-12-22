#!/usr/bin/env bash
# Builds the benchmarks in Release and runs latency and throughput benchmarks
# for papper, Quill, spdlog and fmtlog.
#
# Usage: benchmark/run_benchmarks.sh [--compiler <name|path>] [extra benchmark args]
#   --compiler <name> builds with that compiler, e.g. g++-16 or clang++ (separate
#     build directory per compiler). Without it CMake picks, honoring CXX on the
#     first configure
#   THREADS="1 4" sets the thread counts to run with (default "1 4")
#   AFFINITY=none|same|split pins the backend and benchmark threads to CPUs in
#     the same or in different CPU clusters (default none). Only papper and
#     Quill pin their backend thread
#   Extra args are passed to every benchmark, e.g. --burst-size 1
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
compiler=""
bench_args=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --compiler)
            compiler="${2:?--compiler requires an argument (e.g. g++-16|clang++)}"
            shift 2
            ;;
        *)
            bench_args+=("$1")
            shift
            ;;
    esac
done

build_dir="${script_dir}/build"
compiler_args=()
if [[ -n "${compiler}" ]]; then
    compiler_args=(-DCMAKE_CXX_COMPILER="${compiler}")
    build_dir="${build_dir}/$(basename "${compiler}")"
fi
log_dir="${build_dir}/logs"
# libraries=(papper quill spdlog fmtlog)
libraries=(papper quill fmtlog)

cmake -S "${script_dir}" -B "${build_dir}" -DCMAKE_BUILD_TYPE=Release \
    "${compiler_args[@]+"${compiler_args[@]}"}"
cmake --build "${build_dir}" --parallel
mkdir -p "${log_dir}"

for mode in latency throughput; do
    echo
    for threads in ${THREADS:-1 4}; do
        for library in "${libraries[@]}"; do
            "${build_dir}/bench_${library}" "${mode}" \
                --threads "${threads}" \
                --log-file "${log_dir}/${library}.log" \
                --affinity "${AFFINITY:-none}" \
                "${bench_args[@]+"${bench_args[@]}"}"
        done
    done
done

rm -f "${log_dir}"/*.log
