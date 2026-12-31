#!/bin/sh
# Cover for --export-own (a library exports its own files' functions, not those of
# installed packages) and for libraries and --link builds with a precompiled header.
#
# What is asserted is what the library exports and that it still works, so the
# cases build a plugin from a package, load it from a program and call it.
#
# Usage: Tests/export_own_cases.sh [path-to-NexaC]     (run from the repo root)

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM
cd "$WORK" || exit 1

fails=0
pass() { echo "ok $1"; }
fail() {
    echo "FAIL $1: $2"
    [ $# -ge 3 ] && echo "  got: $3"
    fails=$((fails + 1))
}

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) LIBFLAG=--dll; EXT=dll; EXE=.exe; PIC= ;;
    Darwin)               LIBFLAG=--shared; EXT=dylib; EXE=; PIC=-fPIC ;;
    *)                    LIBFLAG=--shared; EXT=so; EXE=; PIC=-fPIC ;;
esac

mkdir -p .nexa/packages/kit
cat > .nexa/packages/kit/kit.nxa <<'NXA'
fn kit_twice(n: int): int { return n * 2; }
fn kit_hello(who: string): string { return "hello " + who; }
fn kit_unused(a: float, b: string): bool { return a > 1.0 && b.len() > 2; }
NXA
cat > helper.nxa <<'NXA'
fn helper_add(a: int, b: int): int { return a + b; }
NXA
cat > plugin.nxa <<'NXA'
#include <std/file>
#include <kit/kit>
#include "helper.nxa"
fn plugin_run(n: int) {
    let s = kit_hello("nexa");
    file.write("said.txt", s + " " + helper_add(kit_twice(n), s.len()));
}
NXA
# loader <library> <function>: a program that calls it with 5.
loader() {
    cat <<NXA
#include <std/dll>
fn main() {
    let lib = dll.load("./$1.$EXT");
    dll.call(lib, "$2", 5);
}
NXA
}
loader own plugin_run > host.nxa

# has <file> <name>: is the name in the library's text? An export's name always is.
has() { LC_ALL=C grep -q "$2" "$1"; }

"$NEXAC" plugin.nxa $LIBFLAG -p -o all.$EXT > all.log 2>&1 || fail build_all "did not build" "$(cat all.log)"
"$NEXAC" plugin.nxa $LIBFLAG --export-own -p -o own.$EXT > own.log 2>&1 || fail build_own "did not build" "$(cat own.log)"

if has all.$EXT kit_unused; then pass "without it every function is exported"
else fail plain "a package's function is not exported any more"; fi
if has own.$EXT plugin_run && has own.$EXT helper_add; then pass "own files are exported, included ones too"
else fail own "plugin_run or helper_add is missing"; fi
if has own.$EXT kit_unused || has own.$EXT kit_twice; then fail package "a package's function is exported"
else pass "a package's functions are not"; fi

"$NEXAC" host.nxa -o host$EXE > host.log 2>&1 || fail host "did not build" "$(cat host.log)"
./host$EXE > run.log 2>&1
out=$(cat said.txt 2>/dev/null)
if [ "$out" = "hello nexa 20" ]; then pass "the plugin runs, package functions inside it work"
else fail run "expected: hello nexa 20" "$out"; fi

if out=$("$NEXAC" host.nxa --export-own -o no$EXE 2>&1); then fail exe "accepted for a program" "$out"
else pass "refused for a program"; fi

# --link with a library: the precompiled header must not swallow the linked file,
# and a build without one has to come out the same.
cat > cpart.cpp <<'CPP'
extern "C" int c_part(int n) { return n + 100; }
CPP
CXX=$(command -v clang++ || command -v g++ || true)
if [ -n "$CXX" ]; then
    "$CXX" $PIC -c cpart.cpp -o cpart.o 2> cc.log || fail cpart "did not compile" "$(cat cc.log)"
    cat > linked.nxa <<'NXA'
#include <std/file>
extern fn c_part(n: int): int;
fn linked_run(n: int) { file.write("linked.txt", "" + c_part(n)); }
NXA
    loader linked linked_run > host2.nxa
    "$NEXAC" host2.nxa -o host2$EXE > host2.log 2>&1 || fail host2 "did not build" "$(cat host2.log)"
    for no in "" 1; do
        rm -f linked.$EXT linked.txt
        env ${no:+NEXA_NO_PCH=1} "$NEXAC" linked.nxa $LIBFLAG --link cpart.o -p -o linked.$EXT > linked.log 2>&1 ||
            fail link "did not build" "$(cat linked.log)"
        ./host2$EXE > run.log 2>&1
        out=$(cat linked.txt 2>/dev/null)
        if [ "$out" = "105" ]; then pass "a library with --link works${no:+ without a precompiled header}"
        else fail linked "expected 105" "$out"; fi
    done
else
    echo "skip --link cases: no C++ compiler on PATH"
fi

[ $fails -eq 0 ] && echo "export_own_cases: all passed" && exit 0
echo "export_own_cases: $fails failed"
exit 1
