#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds wxl-modern-scene.dll from Linux (a 32-bit Windows binary) against the WarcraftXL SDK; ./build.sh --help.
set -euo pipefail

usage() {
    cat <<'TEXT'
./build.sh [--sdk <prefix>] [--config Release|Debug] [--clean] [--test]

  --sdk     the WarcraftXL SDK install prefix (the folder holding lib/cmake/WarcraftXL); default: $CMAKE_PREFIX_PATH,
            ../wxl-sdk or ../sdk when present, else /usr/local and /usr (kept in the cache)
  --config  Release (default) or Debug
  --clean   removes the build folder first
  --test    runs ctest; the tests are Windows programs, run under wine

Toolchain: $CMAKE_TOOLCHAIN_FILE when set (e.g. clang-cl with the MSVC CRT and SDK), otherwise the SDK's
cmake/toolchain/mingw-i686.cmake (clang mingw-w64), from the working copy or the installed package. $LLVM_MINGW_ROOT,
when set, names the llvm-mingw folder whose bin is put first on PATH.
TEXT
}

root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$root/build/x86"
config="Release"
sdk=""
clean=0
test=0
reconfigure=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sdk)       [[ $# -ge 2 ]] || { echo "--sdk needs a folder" >&2; exit 2; }
                     sdk="$(cd "$2" && pwd)"; reconfigure=1; shift 2 ;;
        --config)    [[ $# -ge 2 ]] || { echo "--config needs a value" >&2; exit 2; }
                     config="$2"; reconfigure=1; shift 2 ;;
        --clean)     clean=1; shift ;;
        --test)      test=1; shift ;;
        -h|--help)   usage; exit 0 ;;
        *) echo "unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

if [[ -n "${LLVM_MINGW_ROOT:-}" ]]; then
    [[ -d "$LLVM_MINGW_ROOT/bin" ]] || { echo "LLVM_MINGW_ROOT '$LLVM_MINGW_ROOT' has no bin folder." >&2; exit 1; }
    PATH="$LLVM_MINGW_ROOT/bin:$PATH"
fi

if [[ -z "$sdk" ]]; then
    for name in wxl-sdk sdk; do
        if [[ -f "$root/../$name/CMakeLists.txt" ]]; then
            sdk="$(cd "$root/../$name" && pwd)"
            break
        fi
    done
fi
prefixes=()
[[ -n "$sdk" ]] && prefixes+=("$sdk")
IFS=':' read -ra from_env <<< "${CMAKE_PREFIX_PATH:-}"
for prefix in "${from_env[@]}" /usr/local /usr; do
    [[ -n "$prefix" ]] && prefixes+=("$prefix")
done

toolchain="${CMAKE_TOOLCHAIN_FILE:-}"
if [[ -z "$toolchain" ]]; then
    candidates=()
    [[ -n "$sdk" ]] && candidates+=("$sdk/cmake/toolchain/mingw-i686.cmake")
    for prefix in "${prefixes[@]}"; do
        candidates+=("$prefix/lib/cmake/WarcraftXL/toolchain/mingw-i686.cmake")
    done
    for candidate in "${candidates[@]}"; do
        if [[ -f "$candidate" ]]; then toolchain="$candidate"; break; fi
    done
    [[ -n "$toolchain" ]] || { echo "No SDK toolchain found: pass --sdk, set CMAKE_PREFIX_PATH or CMAKE_TOOLCHAIN_FILE." >&2; exit 1; }
fi

prefix_path="$(IFS=';'; echo "${prefixes[*]}")"

if [[ $clean -eq 1 ]]; then
    rm -rf "${build_dir:?}"
fi
if [[ $clean -eq 1 || $reconfigure -eq 1 || ! -f "$build_dir/CMakeCache.txt" ]]; then
    cmake -S "$root" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE="$config" \
        -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
        ${prefix_path:+-DCMAKE_PREFIX_PATH="$prefix_path"}
fi
cmake --build "$build_dir" --parallel

if [[ $test -eq 1 ]]; then
    # One wine server for every test, instead of one started and stopped per test; it leaves 30 s after the last.
    if command -v wineserver >/dev/null; then
        (wineserver -p30 >/dev/null 2>&1 &)
    fi
    ctest --test-dir "$build_dir" --output-on-failure
fi
