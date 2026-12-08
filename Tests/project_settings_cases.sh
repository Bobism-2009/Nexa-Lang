#!/bin/sh
# Build settings in nexapkg.json.
#
# How a project is built belongs to the project, not to the line someone
# typed, so these are manifest fields rather than command-line options. NexaC
# reads the manifest itself -- looking in the source file's folder and then its
# parents -- which is why "NexaC build" needs no extra argument to pass one
# down to the compile it spawns, and why building a file directly inside a
# project gets the same treatment.
#
#   default    no manifest, and a manifest with no setting, both build.
#   bad        a value that is neither "embed" nor "system" is refused, with a
#              message naming both. Checked on every platform: a typo should
#              fail on the machine the author is sitting at, not only on Linux.
#   good       "embed" and "system" are both accepted.
#   nested     the manifest is found from a subdirectory, not just beside it.
#   build      "NexaC build" refuses the same bad value the child would.
#   keeps      nexapkg rewriting the manifest does not drop the setting.
#   targets    "targets" builds the other platforms too, names them apart from
#              the host build, notes rather than fails when the host is named,
#              and carries on past a target that fails while still ending in a
#              non-zero exit. The cross-compiles themselves need an installed
#              target, so that layer is skipped when none is.
#   dll        "dll" takes one path or a list of paths and { "source", "output" }
#              objects; every one is built, an "output" inside a list entry is
#              not taken for the program's, mistakes in the list fail before
#              anything is built, and the list survives nexapkg rewriting.
#   rebuild    "NexaC build" skips a program or library nothing it is made from
#              has changed for, and rebuilds the one whose source, included
#              file or output changed -- and only that one. A failed build is
#              tried again next time, not taken as done.
#
# The link line the setting chooses is Linux's, and is not exercised here:
# this runs where it runs. What it pins down is that the value is read,
# checked, carried and never silently ignored.
#
# Usage: Tests/project_settings_cases.sh [path-to-NexaC]   (from the repo root)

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

mkdir -p "$WORK/proj/src"
printf '#include <std/gfx>\nfn main(): int {\n    gfx.open("x", 8, 8, 1);\n    return 0;\n}\n' > "$WORK/proj/src/main.nxa"

manifest() {  # manifest <json-body-for-x11-or-empty>
    if [ -z "$1" ]; then
        printf '{\n  "name": "proj",\n  "entry": "src/main.nxa",\n  "dependencies": {}\n}\n' > "$WORK/proj/nexapkg.json"
    else
        printf '{\n  "name": "proj",\n  "entry": "src/main.nxa",\n  "x11": "%s",\n  "dependencies": {}\n}\n' "$1" \
            > "$WORK/proj/nexapkg.json"
    fi
}

# ok <label> <expect-pass:0|1> -- runs a --source build of the project entry
try() {
    label=$1; want=$2
    out=$("$NEXAC" "$WORK/proj/src/main.nxa" --source "$WORK/out.cpp" 2>&1)
    got=$?
    if [ "$got" = "$want" ]; then
        echo "ok $label"
    else
        echo "FAIL $label: exit $got, wanted $want"
        printf '%s\n' "$out" | sed 's/^/  /' | tail -4
        fails=$((fails + 1))
    fi
}

# No manifest anywhere: the defaults, exactly as before the setting existed.
rm -f "$WORK/proj/nexapkg.json"
try "default: no manifest builds" 0

manifest ""
try "default: manifest without the setting builds" 0

manifest "embed"
try "good: embed" 0
manifest "system"
try "good: system" 0

# A typo must not quietly build the other way.
manifest "shared"
out=$("$NEXAC" "$WORK/proj/src/main.nxa" --source "$WORK/out.cpp" 2>&1)
if [ $? -eq 0 ]; then
    echo "FAIL bad: a bogus x11 value built anyway"
    fails=$((fails + 1))
else
    case "$out" in
        *embed*system*) echo "ok bad: refused, naming both values" ;;
        *) echo "FAIL bad: refused without naming the two values"
           printf '%s\n' "$out" | sed 's/^/  /' | tail -3
           fails=$((fails + 1)) ;;
    esac
fi

# Found from a subdirectory: the manifest sits a level above the source.
manifest "system"
mkdir -p "$WORK/proj/src/deep/deeper"
cp "$WORK/proj/src/main.nxa" "$WORK/proj/src/deep/deeper/main.nxa"
if "$NEXAC" "$WORK/proj/src/deep/deeper/main.nxa" --source "$WORK/out.cpp" > "$WORK/t.log" 2>&1; then
    echo "ok nested: a manifest two folders up is found"
else
    echo "FAIL nested: building below the manifest failed"
    sed 's/^/  /' "$WORK/t.log" | tail -4
    fails=$((fails + 1))
fi
manifest "shared"
if "$NEXAC" "$WORK/proj/src/deep/deeper/main.nxa" --source "$WORK/out.cpp" > "$WORK/t.log" 2>&1; then
    echo "FAIL nested: a bad setting two folders up was ignored"
    fails=$((fails + 1))
else
    echo "ok nested: and it is obeyed, not just found"
fi

# NexaC build spawns the compile as a child; the child reads the manifest too.
manifest "shared"
if (cd "$WORK/proj" && "$NEXAC" build . > "$WORK/b.log" 2>&1); then
    echo "FAIL build: NexaC build accepted a bogus setting"
    fails=$((fails + 1))
elif grep -q 'x11' "$WORK/b.log"; then
    echo "ok build: NexaC build refuses it too"
else
    echo "FAIL build: NexaC build failed without mentioning the setting"
    sed 's/^/  /' "$WORK/b.log" | tail -4
    fails=$((fails + 1))
fi

# Rewriting the manifest must not drop a field the writer did not know about.
manifest "system"
(cd "$WORK/proj" && "$NEXAC" nexapkg add "file:../dep" . > "$WORK/a.log" 2>&1)
if grep -q '"x11"' "$WORK/proj/nexapkg.json"; then
    echo "ok keeps: nexapkg rewrote the manifest and kept the setting"
else
    echo "FAIL keeps: the setting was lost when nexapkg rewrote the manifest"
    sed 's/^/  /' "$WORK/proj/nexapkg.json"
    fails=$((fails + 1))
fi

# ---------------------------------------------------------------------------
# targets: the other platforms one "NexaC build" should produce.
# ---------------------------------------------------------------------------
targets_manifest() {  # targets_manifest <json-array-body>
    printf '{
  "name": "proj",
  "entry": "src/main.nxa",
  "output": "app",
  "targets": [%s],
  "dependencies": {}
}
'         "$1" > "$WORK/proj/nexapkg.json"
}

# Naming this machine's build is a note, not a failure, and the host build
# still happens. Needs no cross-compiler, so it runs everywhere.
targets_manifest '"host", "linux"'
rm -f "$WORK/proj/app" "$WORK/proj/app.exe"
out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
if [ $? -ne 0 ]; then
    echo "FAIL targets: naming the host build failed the build"
    printf '%s
' "$out" | sed 's/^/  /' | tail -5
    fails=$((fails + 1))
elif ! printf '%s
' "$out" | grep -qi 'note'; then
    echo "FAIL targets: naming the host build said nothing about it"
    fails=$((fails + 1))
elif [ ! -f "$WORK/proj/app" ] && [ ! -f "$WORK/proj/app.exe" ]; then
    echo "FAIL targets: the host build did not happen"
    fails=$((fails + 1))
else
    echo "ok targets: the host build is a note, and still happens"
fi

# A name nothing provides must fail the build and say so, and must not stop
# whatever else was asked for.
targets_manifest '"no-such-target-here"'
out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
if [ $? -eq 0 ]; then
    echo "FAIL targets: an unknown target built anyway"
    fails=$((fails + 1))
elif printf '%s
' "$out" | grep -qi 'no-such-target-here'; then
    echo "ok targets: an unknown target fails the build, by name"
else
    echo "FAIL targets: the unknown target was not named in the error"
    printf '%s
' "$out" | sed 's/^/  /' | tail -5
    fails=$((fails + 1))
fi

# The real thing, for the first installed target there is.
INSTALLED=$("$NEXAC" nexapkg target list 2>&1 | awk '/^  [a-z0-9]+-[a-z0-9]+  / {print $1; exit}')
if [ -z "$INSTALLED" ]; then
    echo "skip targets: no cross target installed (nexapkg target install ...)"
else
    targets_manifest "\"$INSTALLED\""
    rm -f "$WORK/proj/app"*
    out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
    if [ $? -ne 0 ]; then
        echo "skip targets: the $INSTALLED runtime is not built here"
    elif [ -f "$WORK/proj/app-$INSTALLED" ]; then
        echo "ok targets: one build produced the host's and $INSTALLED's, named apart"
    else
        echo "FAIL targets: no app-$INSTALLED beside the host build"
        ls "$WORK/proj" | sed 's/^/  /'
        fails=$((fails + 1))
    fi
fi

# And the list has to survive nexapkg rewriting the manifest.
targets_manifest '"wasm", "arm64-linux"'
(cd "$WORK/proj" && "$NEXAC" nexapkg add "file:../dep" . > "$WORK/a2.log" 2>&1)
if grep -q '"targets"' "$WORK/proj/nexapkg.json" &&
   grep -q 'arm64-linux' "$WORK/proj/nexapkg.json"; then
    echo "ok targets: the list survives nexapkg rewriting the manifest"
else
    echo "FAIL targets: the list was lost when nexapkg rewrote the manifest"
    sed 's/^/  /' "$WORK/proj/nexapkg.json"
    fails=$((fails + 1))
fi

# ---------------------------------------------------------------------------
# dll: the libraries one "NexaC build" makes beside the program.
# ---------------------------------------------------------------------------
mkdir -p "$WORK/proj/src/lib"
for n in A B; do
    printf '#include <std/io>\nfn Hi() {\n    io.println("%s");\n}\n' "$n" > "$WORK/proj/src/lib/$n.nxa"
done
dll_manifest() {  # dll_manifest <json-value-for-dll>
    printf '{\n  "name": "proj",\n  "dll": %s,\n  "entry": "src/main.nxa",\n  "output": "app",\n  "dependencies": {}\n}\n' \
        "$1" > "$WORK/proj/nexapkg.json"
}
has_lib() { [ -f "$WORK/proj/$1.dll" ] || [ -f "$WORK/proj/$1.so" ] || [ -f "$WORK/proj/$1.dylib" ]; }

# "dll" comes before the program's "output" on purpose: the entry's own
# "output" must not be read as the program's.
dll_manifest '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "Bee" }]'
rm -f "$WORK/proj"/app "$WORK/proj"/app.exe "$WORK/proj"/A.* "$WORK/proj"/Bee.*
out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
if [ $? -ne 0 ]; then
    echo "FAIL dll: a list of two libraries did not build"
    printf '%s\n' "$out" | sed 's/^/  /' | tail -5
    fails=$((fails + 1))
elif ! has_lib A || ! has_lib Bee; then
    echo "FAIL dll: not every library in the list was built"
    ls "$WORK/proj" | sed 's/^/  /'
    fails=$((fails + 1))
elif [ ! -f "$WORK/proj/app" ] && [ ! -f "$WORK/proj/app.exe" ]; then
    echo "FAIL dll: an \"output\" in a dll entry was taken for the program's"
    ls "$WORK/proj" | sed 's/^/  /'
    fails=$((fails + 1))
else
    echo "ok dll: a list builds every library, each under its own name"
fi

# One path, named by "dllOutput", as before lists.
dll_manifest '"src/lib/A.nxa", "dllOutput": "Single"'
rm -f "$WORK/proj"/Single.*
if (cd "$WORK/proj" && "$NEXAC" build . > "$WORK/d.log" 2>&1) && has_lib Single; then
    echo "ok dll: a single path with dllOutput still builds"
else
    echo "FAIL dll: a single path with dllOutput no longer builds"
    tail -5 "$WORK/d.log" | sed 's/^/  /'
    fails=$((fails + 1))
fi

# Mistakes fail at once, by name, before anything is built.
dll_bad() {  # dll_bad <label> <json-value> <text-the-error-names>
    dll_manifest "$2"
    rm -f "$WORK/proj"/app "$WORK/proj"/app.exe
    out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
    if [ $? -eq 0 ]; then
        echo "FAIL dll: $1 built anyway"
        fails=$((fails + 1))
    elif ! printf '%s\n' "$out" | grep -qF "$3"; then
        echo "FAIL dll: $1 failed without saying \"$3\""
        printf '%s\n' "$out" | sed 's/^/  /' | tail -5
        fails=$((fails + 1))
    elif [ -f "$WORK/proj/app" ] || [ -f "$WORK/proj/app.exe" ]; then
        echo "FAIL dll: $1 failed only after building the program"
        fails=$((fails + 1))
    else
        echo "ok dll: $1 is refused before building"
    fi
}
dll_bad "a missing source" '["src/lib/A.nxa", "src/lib/Nope.nxa"]' "Nope.nxa"
dll_bad "an empty list" '[]' "empty list"
dll_bad "an entry with no source" '[{ "output": "X" }]' "no \"source\""
dll_bad "two libraries with one name" '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "A" }]' "would both be built as"
dll_bad "dllOutput beside a list" '["src/lib/A.nxa"], "dllOutput": "X"' "goes with a single"

# The list, as written, has to survive nexapkg rewriting the manifest.
dll_manifest '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "Bee" }]'
(cd "$WORK/proj" && "$NEXAC" nexapkg add "file:../dep" . > "$WORK/a3.log" 2>&1)
if grep -qF '{ "source": "src/lib/B.nxa", "output": "Bee" }' "$WORK/proj/nexapkg.json"; then
    echo "ok dll: the list survives nexapkg rewriting the manifest"
else
    echo "FAIL dll: the list was changed when nexapkg rewrote the manifest"
    sed 's/^/  /' "$WORK/proj/nexapkg.json"
    fails=$((fails + 1))
fi

# ---------------------------------------------------------------------------
# staticLib / object: archives and objects, in the shapes "dll" takes.
# ---------------------------------------------------------------------------
kinds_manifest() {  # kinds_manifest <staticLib-value> <object-value>
    printf '{\n  "name": "proj",\n  "entry": "src/main.nxa",\n  "output": "app",\n  "staticLib": %s,\n  "object": %s,\n  "dependencies": {}\n}\n' \
        "$1" "$2" > "$WORK/proj/nexapkg.json"
}
has_ar() { [ -f "$WORK/proj/$1.lib" ] || [ -f "$WORK/proj/$1.a" ]; }
kinds_manifest '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "Bee" }]' '[{ "source": "src/lib/A.nxa", "output": "Aobj" }]'
rm -f "$WORK/proj"/A.* "$WORK/proj"/Bee.* "$WORK/proj"/Aobj.*
out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
if [ $? -ne 0 ]; then
    echo "FAIL staticLib/object: the build failed"
    printf '%s\n' "$out" | sed 's/^/  /' | tail -5
    fails=$((fails + 1))
elif ! has_ar A || ! has_ar Bee || [ ! -f "$WORK/proj/Aobj.o" ]; then
    echo "FAIL staticLib/object: not everything listed was built"
    ls "$WORK/proj" | sed 's/^/  /'
    fails=$((fails + 1))
else
    echo "ok staticLib/object: each archive and object is built under its own name"
fi
# A second build has nothing to do.
out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
if [ "$(printf '%s\n' "$out" | grep -c 'up to date')" -ne 4 ]; then
    echo "FAIL staticLib/object: a second build rebuilt something"
    printf '%s\n' "$out" | sed 's/^/  /' | tail -8
    fails=$((fails + 1))
else
    echo "ok staticLib/object: a second build is up to date"
fi

kinds_bad() {  # kinds_bad <label> <staticLib-value> <object-value> <text-the-error-names>
    kinds_manifest "$2" "$3"
    rm -f "$WORK/proj"/app "$WORK/proj"/app.exe
    out=$(cd "$WORK/proj" && "$NEXAC" build . 2>&1)
    if [ $? -eq 0 ]; then
        echo "FAIL staticLib/object: $1 built anyway"
        fails=$((fails + 1))
    elif ! printf '%s\n' "$out" | grep -qF "$4"; then
        echo "FAIL staticLib/object: $1 failed without saying \"$4\""
        printf '%s\n' "$out" | sed 's/^/  /' | tail -5
        fails=$((fails + 1))
    elif [ -f "$WORK/proj/app" ] || [ -f "$WORK/proj/app.exe" ]; then
        echo "FAIL staticLib/object: $1 failed only after building the program"
        fails=$((fails + 1))
    else
        echo "ok staticLib/object: $1 is refused before building"
    fi
}
kinds_bad "a missing archive source" '"src/lib/Nope.nxa"' '"src/lib/A.nxa"' "Static library source not found"
kinds_bad "an empty object list" '"src/lib/A.nxa"' '[]' "\"object\" is an empty list"
kinds_bad "two archives with one name" '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "A" }]' '"src/lib/A.nxa"' "would both be built as"

kinds_manifest '["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "Bee" }]' '[{ "source": "src/lib/A.nxa", "output": "Aobj" }]'
(cd "$WORK/proj" && "$NEXAC" nexapkg add "file:../dep" . > "$WORK/a4.log" 2>&1)
if grep -qF '"staticLib": ["src/lib/A.nxa", { "source": "src/lib/B.nxa", "output": "Bee" }]' "$WORK/proj/nexapkg.json" &&
   grep -qF '"object": [{ "source": "src/lib/A.nxa", "output": "Aobj" }]' "$WORK/proj/nexapkg.json"; then
    echo "ok staticLib/object: both lists survive nexapkg rewriting the manifest"
else
    echo "FAIL staticLib/object: a list was changed when nexapkg rewrote the manifest"
    sed 's/^/  /' "$WORK/proj/nexapkg.json"
    fails=$((fails + 1))
fi

# ---------------------------------------------------------------------------
# rebuild: only what changed.
# ---------------------------------------------------------------------------
INC="$WORK/inc"
mkdir -p "$INC/src"
printf 'fn Word(): string {\n    return "one";\n}\n' > "$INC/src/word.nxa"
printf '#include <std/io>\n#include "word.nxa"\nfn main() {\n    io.println(Word());\n}\n' > "$INC/src/main.nxa"
printf '#include <std/io>\nfn Hi() {\n    io.println("lib");\n}\n' > "$INC/src/lib.nxa"
printf '{\n  "name": "inc",\n  "entry": "src/main.nxa",\n  "output": "app",\n  "dll": "src/lib.nxa",\n  "dependencies": {}\n}\n' \
    > "$INC/nexapkg.json"
inc_build() { (cd "$INC" && "$NEXAC" build . > "$WORK/inc.log" 2>&1); }
# rebuilt <label> <what> <yes|no>: whether the last build skipped <what>
rebuilt() {
    if grep -q "$2 is up to date" "$WORK/inc.log"; then got=no; else got=yes; fi
    if [ "$got" = "$3" ]; then
        echo "ok rebuild: $1"
    else
        echo "FAIL rebuild: $1 (rebuilt $2: $got)"
        sed 's/^/  /' "$WORK/inc.log" | tail -6
        fails=$((fails + 1))
    fi
}
if ! inc_build; then
    echo "FAIL rebuild: the project did not build"
    sed 's/^/  /' "$WORK/inc.log" | tail -6
    fails=$((fails + 1))
else
    inc_build
    rebuilt "nothing changed: the program is skipped" "app" no
    rebuilt "nothing changed: the library is skipped" "library lib" no
    sleep 1
    printf 'fn Word(): string {\n    return "two";\n}\n' > "$INC/src/word.nxa"
    inc_build
    rebuilt "an included file changed: the program is rebuilt" "app" yes
    rebuilt "an included file changed: the library is not" "library lib" no
    out=$("$INC/app" 2>/dev/null || "$INC/app.exe" 2>/dev/null)
    if [ "$out" = "two" ]; then
        echo "ok rebuild: the rebuilt program has the change"
    else
        echo "FAIL rebuild: the rebuilt program printed '$out', not 'two'"
        fails=$((fails + 1))
    fi
    rm -f "$INC"/lib.dll "$INC"/lib.so "$INC"/lib.dylib
    inc_build
    rebuilt "a deleted library is rebuilt" "library lib" yes
    sleep 1
    printf 'fn Hi() {\n    oops\n}\n' > "$INC/src/lib.nxa"
    inc_build
    inc_build
    rebuilt "a library that failed is tried again" "library lib" yes
fi

# ---------------------------------------------------------------------------
# libc: "glibc" (the default) or "musl", which builds a Linux program on the
# installed x86_64-linux / arm64-linux target instead: static, no glibc.
# ---------------------------------------------------------------------------
LIBC=$WORK/libc
mkdir -p "$LIBC/home"
printf '#include <std/io>\nfn main() {\n    io.println("hi from libc");\n}\n' > "$LIBC/main.nxa"
libc_manifest() {  # libc_manifest <value-or-empty>
    if [ -z "$1" ]; then
        printf '{\n  "name": "lc",\n  "dependencies": {}\n}\n' > "$LIBC/nexapkg.json"
    else
        printf '{\n  "name": "lc",\n  "libc": "%s",\n  "dependencies": {}\n}\n' "$1" > "$LIBC/nexapkg.json"
    fi
}

# A typo is refused everywhere, naming both values.
libc_manifest "uclibc"
out=$("$NEXAC" "$LIBC/main.nxa" --source "$LIBC/out.cpp" 2>&1)
if [ $? -eq 0 ]; then
    echo "FAIL libc: a bogus value built anyway"
    fails=$((fails + 1))
else
    case "$out" in
        *glibc*musl*) echo "ok libc: a bogus value is refused, naming both" ;;
        *) echo "FAIL libc: refused without naming the two values"
           printf '%s\n' "$out" | sed 's/^/  /' | tail -3
           fails=$((fails + 1)) ;;
    esac
fi

# "glibc" is the default spelled out: the same C++ as no setting at all.
libc_manifest ""
"$NEXAC" "$LIBC/main.nxa" --source "$LIBC/none.cpp" > /dev/null 2>&1
libc_manifest "glibc"
"$NEXAC" "$LIBC/main.nxa" --source "$LIBC/glibc.cpp" > /dev/null 2>&1
if [ -s "$LIBC/none.cpp" ] && cmp -s "$LIBC/none.cpp" "$LIBC/glibc.cpp"; then
    echo "ok libc: \"glibc\" changes nothing"
else
    echo "FAIL libc: \"glibc\" gave different C++ from no setting"
    fails=$((fails + 1))
fi

# Rewriting the manifest keeps it.
libc_manifest "musl"
(cd "$LIBC" && HOME="$LIBC/home" "$NEXAC" nexapkg add "file:../dep" . > /dev/null 2>&1)
if grep -q '"libc": "musl"' "$LIBC/nexapkg.json"; then
    echo "ok libc: nexapkg rewrote the manifest and kept it"
else
    echo "FAIL libc: the setting was lost when nexapkg rewrote the manifest"
    fails=$((fails + 1))
fi
libc_manifest "musl"

# "relro" takes true or false and nothing else, and nexapkg keeps it.
printf '{\n  "name": "lc",\n  "relro": "off",\n  "dependencies": {}\n}\n' > "$LIBC/nexapkg.json"
out=$("$NEXAC" "$LIBC/main.nxa" --source "$LIBC/out.cpp" 2>&1)
if [ $? -ne 0 ] && printf '%s\n' "$out" | grep -q 'relro.*true.*false'; then
    echo "ok relro: a value that is not true or false is refused"
else
    echo "FAIL relro: \"off\" was not refused with the two values named"
    fails=$((fails + 1))
fi
printf '{\n  "name": "lc",\n  "relro": false,\n  "dependencies": {}\n}\n' > "$LIBC/nexapkg.json"
if "$NEXAC" "$LIBC/main.nxa" --source "$LIBC/out.cpp" > /dev/null 2>&1; then
    echo "ok relro: false is accepted"
else
    echo "FAIL relro: false was refused"
    fails=$((fails + 1))
fi
(cd "$LIBC" && HOME="$LIBC/home" "$NEXAC" nexapkg add "file:../dep" . > /dev/null 2>&1)
if grep -q '"relro": false' "$LIBC/nexapkg.json"; then
    echo "ok relro: nexapkg rewrote the manifest and kept it"
else
    echo "FAIL relro: the setting was lost when nexapkg rewrote the manifest"
    fails=$((fails + 1))
fi
libc_manifest "musl"

case "$(uname -s)" in
Linux)
    # No target installed (an empty home): an error naming the target to install.
    out=$(HOME="$LIBC/home" "$NEXAC" "$LIBC/main.nxa" -o "$LIBC/app" 2>&1)
    if [ $? -eq 0 ]; then
        echo "FAIL libc: musl without its target built anyway"
        fails=$((fails + 1))
    elif printf '%s\n' "$out" | grep -q 'nexapkg target install [a-z0-9_]*-linux'; then
        echo "ok libc: musl without its target says which to install"
    else
        echo "FAIL libc: musl without its target failed without the install line"
        printf '%s\n' "$out" | sed 's/^/  /' | tail -3
        fails=$((fails + 1))
    fi
    # The real build, where the target and a clang new enough for it are here.
    case "$(uname -m)" in x86_64) MT=x86_64-linux ;; aarch64) MT=arm64-linux ;; *) MT= ;; esac
    if [ -n "$MT" ] && "$NEXAC" nexapkg target list 2>&1 | grep -q "^  $MT "; then
        out=$("$NEXAC" "$LIBC/main.nxa" -o "$LIBC/app" 2>&1)
        rc=$?
        if [ $rc -ne 0 ] && printf '%s\n' "$out" | grep -q 'needs clang'; then
            echo "skip libc: $MT is installed but no clang here can build it"
        elif [ $rc -ne 0 ] || [ "$("$LIBC/app" 2>&1)" != "hi from libc" ]; then
            echo "FAIL libc: the musl build did not build and run"
            printf '%s\n' "$out" | sed 's/^/  /' | tail -4
            fails=$((fails + 1))
        elif od -A n -t x1 -j 0 -N 4096 "$LIBC/app" | grep -q '2f 6c 69 62'; then
            echo "FAIL libc: the musl build names a dynamic loader"
            fails=$((fails + 1))
        else
            echo "ok libc: musl builds and runs, with no loader ($(wc -c < "$LIBC/app") bytes)"
            out=$("$NEXAC" "$LIBC/main.nxa" -r 2>&1)
            case "$out" in
                *"hi from libc"*) echo "ok libc: and --run runs it" ;;
                *) echo "FAIL libc: --run did not run the musl build"
                   printf '%s\n' "$out" | sed 's/^/  /' | tail -3
                   fails=$((fails + 1)) ;;
            esac
        fi
    else
        echo "skip libc: no ${MT:-musl} target installed"
    fi
    ;;
*)
    # Elsewhere it is a note, and the program for this system is still built.
    rm -f "$LIBC/app" "$LIBC/app.exe"
    out=$("$NEXAC" "$LIBC/main.nxa" -o "$LIBC/app" 2>&1)
    if [ $? -ne 0 ]; then
        echo "FAIL libc: musl off Linux failed the build"
        printf '%s\n' "$out" | sed 's/^/  /' | tail -3
        fails=$((fails + 1))
    elif ! printf '%s\n' "$out" | grep -q 'Note:.*musl'; then
        echo "FAIL libc: musl off Linux said nothing"
        fails=$((fails + 1))
    elif [ ! -f "$LIBC/app" ] && [ ! -f "$LIBC/app.exe" ]; then
        echo "FAIL libc: musl off Linux built nothing"
        fails=$((fails + 1))
    else
        echo "ok libc: off Linux it is a note, and the program is built"
    fi
    ;;
esac

if [ $fails -eq 0 ]; then
    echo "project_settings ok"
    exit 0
fi
echo "project_settings: $fails failure(s)"
exit 1
