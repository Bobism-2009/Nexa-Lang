#!/bin/sh
# gfx.threads(on) / gfx3d.threads(on): the pixel loops shared across the cores.
#
#   emit   Which programs carry the pool and the patched loops. A program that
#          never calls either has none of it; one that does has every loop it
#          draws with handed to __nexa_par_rows -- each patch is an anchor in
#          the runtime's text, and one that stops matching leaves its loop
#          serial without a word, so each is counted here. Transpile only.
#
#   pool   The pool itself, lifted out of include/ParRows.hpp and compiled
#          against a test of its own: every row of every job runs exactly
#          once, across more jobs than the ticket's 12-bit number has values,
#          of every size from one row up, and turning it off and on again.
#          Skipped when this machine has no C++ compiler.
#
# The pictures are the same with threads on and off -- each row is drawn by
# the same code, only on another core -- which a window shows and this does
# not; see SYNTAX/Modules.txt.
#
# Usage: Tests/gfx_threads_cases.sh [path-to-NexaC]     (run from the repo root)

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")
SUITE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$SUITE")

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM
PASS=0
FAIL=0
ok() { echo "ok $1"; PASS=$((PASS + 1)); }
bad() { echo "FAIL $1: $2"; FAIL=$((FAIL + 1)); }

# --- emit --------------------------------------------------------------------

# count_case <label> <program> <symbol> <count>
count_case() {
    printf '%s\n' "$2" > "$WORK/c.nxa"
    if ! "$NEXAC" "$WORK/c.nxa" --source "$WORK/c.cpp" > "$WORK/c.log" 2>&1; then
        bad "$1" "NexaC refused it: $(tail -3 "$WORK/c.log")"
        return
    fi
    n=$(grep -cF "$3" "$WORK/c.cpp")
    if [ "$n" -eq "$4" ]; then ok "$1"; else bad "$1" "$3 appears $n times, want $4"; fi
}

DRAW='#include <std/gfx>
fn main() {
    gfx.open("t", 64, 64, 1);
    let img = gfx.upload(2, 2, [0, 255, 65280, 16711680]);
    gfx.clear(0, 0, 0);
    gfx.fill(1, 1, 8, 8, 255, 0, 0);
    gfx.fill_circle(30, 30, 9, 0, 255, 0);
    gfx.fill_poly([1, 40, 20], [1, 5, 50], 0, 0, 255);
    gfx.blit(0, 0, img, 30, 30);
    gfx.blit_rot(30, 30, img, 30.0, 20, 20);
    gfx.present();
}'
count_case "gfx without threads" "$DRAW" "__nexa_par_" 0
THREADED=$(printf '%s\n' "$DRAW" | sed 's/    gfx.clear(0, 0, 0);/    gfx.threads(1);\n    gfx.clear(0, 0, 0);/')
# clear, fill, fill_ellipse, fill_poly_pts, blit twice, blit_rot -- and the
# pool's own definition.
count_case "gfx threads: every loop" "$THREADED" "__nexa_par_rows(" 8
count_case "gfx threads: on" "$THREADED" "__nexa_par_threads(1)" 1
count_case "gfx threads: asked" '#include <std/gfx>
#include <std/io>
fn main() {
    io.println(gfx.threads());
}' "__nexa_par_threads(-1)" 1

CUBE='#include <std/gfx3d>
fn main() {
    if (gfx3d.open("c", 64, 64) != 1) { return; }
    gfx3d.clear(0, 0, 0);
    gfx3d.cube(0.0, 0.0, 0.0, 1.0, 200, 80, 40);
    gfx3d.present();
}'
count_case "gfx3d without threads" "$CUBE" "__nexa_par_" 0
THREADED3=$(printf '%s\n' "$CUBE" | sed 's/    gfx3d.clear(0, 0, 0);/    gfx3d.threads(1);\n    gfx3d.clear(0, 0, 0);/')
# Lighting a mesh's corners and building mipmaps, and the pool's own.
count_case "gfx3d threads: every loop" "$THREADED3" "__nexa_par_rows(" 3
count_case "gfx3d threads: no gfx rasterizers" "$THREADED3" "__nexa_gfx_fill(" 0

# --- pool --------------------------------------------------------------------

CXX=""
for c in "${CXX_FOR_TESTS:-}" clang++ g++ c++; do
    [ -n "$c" ] && command -v "$c" > /dev/null 2>&1 && { CXX=$c; break; }
done
if [ -z "$CXX" ]; then
    echo "skip pool: no C++ compiler"
else
    awk '/R"NEXA_PAR\(/ { on = 1; next } /\)NEXA_PAR"/ { on = 0 } on' "$ROOT/include/ParRows.hpp" > "$WORK/pool.inc"
    cat > "$WORK/pool.cpp" <<'EOF'
#include <cstdio>
#include <vector>
#include "pool.inc"

static std::vector<int> hits;

static int job(long long rows, long long work) {
    for (long long i = 0; i < rows; i++) hits[(size_t)i] = 0;
    __nexa_par_rows(0, rows, work, [&](long long a, long long b) {
        for (long long y = a; y < b; y++) hits[(size_t)y]++;
    });
    for (long long i = 0; i < rows; i++) if (hits[(size_t)i] != 1) return 0;
    return 1;
}

int main() {
    hits.assign(5000, 0);
    if (__nexa_par_threads(-1) != 1) { std::printf("not off at the start\n"); return 1; }
    const int n = __nexa_par_threads(1);
    if (n < 1) { std::printf("on gave %d\n", n); return 1; }
    if (__nexa_par_threads(-1) != n) { std::printf("asked gave another count\n"); return 1; }
    // More jobs than the ticket numbers them, so its number wraps.
    for (int k = 0; k < 9000; k++) {
        const long long rows = 1 + (k * 37) % 4999;
        if (!job(rows, k % 3 == 0 ? 1000 : 1 << 20)) { std::printf("job %d: a row ran other than once\n", k); return 1; }
    }
    if (__nexa_par_threads(0) != 1) { std::printf("off did not answer 1\n"); return 1; }
    if (!job(4000, 1 << 20)) { std::printf("off: a row ran other than once\n"); return 1; }
    if (__nexa_par_threads(1) != n) { std::printf("on again gave another count\n"); return 1; }
    for (int k = 0; k < 500; k++) if (!job(3000, 1 << 20)) { std::printf("on again: a row ran other than once\n"); return 1; }
    std::printf("ok %d\n", n);
    return 0;
}
EOF
    LIBS=""
    case "$(uname -s 2>/dev/null)" in MINGW*|MSYS*|CYGWIN*) ;; *) LIBS="-pthread" ;; esac
    if "$CXX" -std=c++17 -O2 -w -I"$WORK" "$WORK/pool.cpp" -o "$WORK/pool" $LIBS > "$WORK/pool.log" 2>&1; then
        out=$("$WORK/pool" 2>&1)
        case "$out" in ok*) ok "pool ($out threads)";; *) bad pool "$out";; esac
    else
        bad pool "does not compile: $(head -5 "$WORK/pool.log")"
    fi
fi

echo
echo "$PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
