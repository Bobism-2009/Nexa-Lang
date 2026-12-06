#!/bin/sh
# dll.load as a value, and library functions that take strings.
#
#   assign   a handle declared at the top of a file, set later with
#            h = dll.load(...), is usable in another function -- the pattern a
#            program that loads a library once, on first use, needs.
#   path     the path can be any string expression, not only a literal.
#   inner    a library function that takes a string can be called from another
#            function in the same library (it is exported taking a const char*).
#   slice    a program whose dll.load is only ever a let's initializer carries
#            no __nexa_dll_load: its C++ is what it was before.
#
# Usage: Tests/dll_load_expr_cases.sh [path-to-NexaC]   (from the repo root)

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM
fails=0

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) LIBFLAG=--dll; EXT=dll ;;
    Darwin) LIBFLAG=--shared; EXT=dylib ;;
    *) LIBFLAG=--shared; EXT=so ;;
esac

# Show takes a string and Hi calls it from inside the library: there every
# string parameter is the const char* dll.call passes, and the call has to
# pass one too.
printf '#include <std/io>\nfn Show(line: string) {\n    io.println(line);\n}\nfn Hi() {\n    let Who: string = "the library";\n    Show("hi from " + Who);\n}\n' > "$WORK/lib.nxa"
cat > "$WORK/main.nxa" <<'EOF'
#include <std/io>
#include <std/dll>

let Loaded: bool = false;
let Lib: int = 0;

fn LoadOnce(name: string) {
    if (Loaded == false) {
        Lib = dll.load("./" + name);
        Loaded = true;
    }
}

fn main() {
    LoadOnce("lib.@EXT@");
    LoadOnce("lib.@EXT@");
    dll.call(Lib, "Hi");
}
EOF
sed -i.bak "s/@EXT@/$EXT/g" "$WORK/main.nxa" && rm -f "$WORK/main.nxa.bak"

if ! (cd "$WORK" && "$NEXAC" lib.nxa $LIBFLAG --preserve-names -o lib > lib.log 2>&1); then
    echo "FAIL: the library did not build"
    tail -5 "$WORK/lib.log" | sed 's/^/  /'
    exit 1
fi
if ! (cd "$WORK" && "$NEXAC" main.nxa -o main > main.log 2>&1); then
    echo "FAIL assign: h = dll.load(...) did not build"
    tail -5 "$WORK/main.log" | sed 's/^/  /'
    fails=$((fails + 1))
else
    out=$(cd "$WORK" && ./main 2>&1)
    if [ "$out" = "hi from the library" ]; then
        echo "ok assign: a handle set by h = dll.load(...) works in another function"
        echo "ok path: the path was built at run time"
        echo "ok inner: the library passed a string to its own function"
    else
        echo "FAIL assign: the program printed '$out'"
        fails=$((fails + 1))
    fi
fi

printf '#include <std/dll>\nfn main() {\n    let h = dll.load("x.%s");\n    dll.call(h, "Hi");\n}\n' "$EXT" > "$WORK/plain.nxa"
"$NEXAC" "$WORK/plain.nxa" --source "$WORK/plain.cpp" > /dev/null 2>&1
if [ ! -s "$WORK/plain.cpp" ]; then
    echo "FAIL slice: no C++ was written for the let-only program"
    fails=$((fails + 1))
elif grep -q "__nexa_dll_load" "$WORK/plain.cpp"; then
    echo "FAIL slice: a let-only dll.load program carries __nexa_dll_load"
    fails=$((fails + 1))
else
    echo "ok slice: a let-only dll.load program carries no __nexa_dll_load"
fi

if [ $fails -eq 0 ]; then
    echo "dll_load_expr ok"
    exit 0
fi
echo "dll_load_expr: $fails failure(s)"
exit 1
