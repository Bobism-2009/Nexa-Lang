#!/bin/sh
# A variant may hold fields. One list holds every kind, and the fields are
# names only inside that case. An enum that never writes fields is unchanged.
#
# Usage: Tests/enum_cases.sh [path-to-NexaC]   (from the repo root)

set -u
NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexaenum)
trap 'rm -rf "$WORK"' EXIT
FAIL=0

bad() { echo "FAIL $1: $2"; FAIL=$((FAIL + 1)); }
ok() { echo "ok   $1"; }

run_eq() {
    label=$1
    src=$2
    want=$3
    printf '%s\n' "$src" > "$WORK/p.nxa"
    out=$("$NEXAC" "$WORK/p.nxa" -o "$WORK/p" 2>&1)
    if [ $? -ne 0 ]; then
        bad "$label" "$out"
        return
    fi
    bin="$WORK/p"
    [ -f "$bin" ] || bin="$WORK/p.exe"
    got=$(printf '%s' "$("$bin" 2>&1)" | tr -d '\r')
    if [ "$got" = "$want" ]; then
        ok "$label"
    else
        bad "$label" "$got"
    fi
}

expect_has() {
    label=$1
    src=$2
    want=$3
    printf '%s\n' "$src" > "$WORK/bad.nxa"
    out=$("$NEXAC" "$WORK/bad.nxa" --source "$WORK/bad.cpp" 2>&1)
    if [ $? -eq 0 ]; then
        bad "$label" "NexaC accepted it"
        return
    fi
    case $out in
        *"$want"*) ok "$label" ;;
        *) bad "$label" "$out" ;;
    esac
}

run_eq "a plain enum prints its name" \
'#include <std/io>
enum Color { Red; Green; }
fn main(): int {
    let c = Color.Red;
    io.println(c);
    if (c == Color.Green) { return 1; }
    return 0;
}' "Red"

run_eq "the name everywhere text is made; (int) gives the number" \
'#include <std/io>
enum Color { Red; Green; Blue; }
struct P { c: enum Color; }
fn pick(n: int): enum Color { if (n > 0) { return Color.Green; } return Color.Red; }
fn main(): int {
    let c = Color.Blue;
    io.print(c);
    io.println(" ", (int)c, " c=", c);
    io.println(f"[{c:>6}] {c} {(int)c:02}");
    let p = P { c: Color.Green };
    let s = "x" + pick(1) + p.c;
    io.println(s, " ", pick(0));
    return 0;
}' "Blue 2 c=Blue
[  Blue] Blue 02
xGreenGreen Red"

run_eq "lists and maps of enums print their names" \
'#include <std/io>
enum Color { Red; Green; }
fn main(): int {
    let xs = [Color.Red, Color.Green];
    io.println(xs);
    let m: map[string]enum Color = {"a": Color.Green};
    io.println(m);
    io.println("both: ", xs, " ", m);
    return 0;
}' '[Red, Green]
{"a": Green}
both: [Red, Green] {"a": Green}'

# Only the enums a program prints carry a table of names.
printf '%s\n' '#include <std/io>
enum Color { Red; Green; }
enum Size { Small; Big; }
fn main(): int {
    let c = Color.Green;
    let s = Size.Big;
    io.println(c);
    if (s == Size.Big) { return 0; }
    return 1;
}' > "$WORK/names.nxa"
if "$NEXAC" "$WORK/names.nxa" --source "$WORK/names.cpp" >/dev/null 2>&1; then
    n=$(grep -c "__nexa_ename(" "$WORK/names.cpp")
    if [ "$n" = "2" ] && ! grep -q '"Small"' "$WORK/names.cpp"; then ok "only a printed enum has names"
    else bad "only a printed enum has names" "$n uses"; fi
else
    bad "only a printed enum has names" "did not compile"
fi

run_eq "one list holds every kind" \
'#include <std/io>
enum Event {
    Click { x: int; y: int; };
    Key { code: int; };
    Quit;
}
fn show(e: Event) {
    switch (e) {
        case Event.Click:
            io.println(x);
            io.println(y);
            break;
        case Event.Key:
            io.println(code);
            break;
        case Event.Quit:
            io.println(0);
            break;
    }
}
fn main(): int {
    let xs = [Event.Click { x: 3, y: 4 }, Event.Key { code: 9 }, Event.Quit];
    for (e in xs) { show(e); }
    let a = Event.Click { x: 1, y: 2 };
    let b = Event.Click { x: 1 };
    io.println(a == Event.Click { x: 1, y: 2 });
    io.println(a == b);
    io.println(a == Event.Quit);
    show(b);
    return 0;
}' "$(printf '3\n4\n9\n0\ntrue\nfalse\nfalse\n1\n0')"

printf '%s\n' \
'enum Event {
    Click { x: int; };
    Quit;
}
fn show(e: Event): int {
    switch (e) {
        case Event.Click: return x;
        case Event.Quit: return 0;
    }
    return 0;
}' > "$WORK/lib.nxa"
printf '%s\n' \
'#include <std/io>
#include "lib.nxa"
fn main(): int {
    io.println(lib.show(lib.Event.Click { x: 4 }));
    io.println(lib.show(lib.Event.Quit));
    return 0;
}' > "$WORK/app.nxa"
out=$("$NEXAC" "$WORK/app.nxa" -o "$WORK/app" 2>&1)
if [ $? -ne 0 ]; then
    bad "included enum" "$out"
else
    bin="$WORK/app"
    [ -f "$bin" ] || bin="$WORK/app.exe"
    got=$(printf '%s' "$("$bin" 2>&1)" | tr -d '\r')
    if [ "$got" = "$(printf '4\n0')" ]; then
        ok "an included enum is the file's name"
    else
        bad "included enum" "$got"
    fi
fi

expect_has "a variant with fields needs them written" \
'enum Event { Click { x: int; }; }
fn main(): int {
    let e = Event.Click;
    return 0;
}' "Click has fields"

expect_has "an unknown field is refused" \
'enum Event { Click { x: int; }; }
fn main(): int {
    let e = Event.Click { z: 1 };
    return 0;
}' "Unknown field 'z'"

expect_has "a field is only there in its case" \
'#include <std/io>
enum Event { Click { x: int; }; }
fn main(): int {
    let e = Event.Click { x: 1 };
    io.println(e.x);
    return 0;
}' "x is there in case Event.Click"

if [ $FAIL -ne 0 ]; then
    echo "enum_cases: $FAIL failure(s)"
    exit 1
fi
echo "enum_cases ok"
