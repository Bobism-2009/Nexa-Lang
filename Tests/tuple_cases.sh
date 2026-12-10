#!/bin/sh
# Tuples: (int, string) is a type, (a, b) a value, let (a, b) = t takes one
# apart, and t.0 reads a part. A program that writes no tuple is unchanged.
#
# Usage: Tests/tuple_cases.sh [path-to-NexaC]   (from the repo root)

set -u
NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexatuple)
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

run_eq "return two values and take them apart" \
'#include <std/io>
fn bounds(xs: []int): (int, int) {
    return (xs[0], xs[len(xs) - 1]);
}
fn split(s: string): (string, string, int) {
    let i = s.index_of("=");
    return (s.substring(0, i), s.substring(i + 1, -1), i);
}
fn main(): int {
    let (lo, hi) = bounds([1, 5, 9]);
    io.println(lo, " ", hi);
    let (k, _, at) = split("name=bo");
    io.println(k, " ", at);
    return 0;
}' "1 9
name 4"

run_eq "t.0 reads a part, and a part can be changed" \
'#include <std/io>
fn main(): int {
    let t = (4, "four");
    io.println(t.0 + 1, " ", t.1);
    let nest = ((1, 2), "n");
    io.println(nest.0.1, nest.1);
    t.0 = 10;
    io.println(t.0);
    let half = .5;
    io.println(half + 1.5);
    return 0;
}' "5 four
2n
10
2"

run_eq "tuples in lists, maps, fields and parameters" \
'#include <std/io>
struct S { span: (int, int); }
fn area(p: (int, int)): int { return p.0 * p.1; }
fn main(): int {
    let pairs: [](string, int) = [("a", 1), ("b", 2)];
    for (q in pairs) { io.println(q.0, "=", q.1); }
    let s = S { span: (3, 4) };
    io.println(area(s.span));
    let m: map[string](int, int) = {"a": (1, 2)};
    io.println(m["a"].1);
    let x: (float, char) = (1, 65);
    io.println(x.0, x.1);
    return 0;
}' "a=1
b=2
12
2
1A"

run_eq "== compares every part" \
'#include <std/io>
fn two(): (int, string) { return (1, "a"); }
fn main(): int {
    if (two() == (1, "a")) { io.println("same"); }
    if (two() != (1, "b")) { io.println("differ"); }
    return 0;
}' "same
differ"

run_eq "a tuple prints its parts" \
'#include <std/io>
enum Color { Red; Blue; }
fn main(): int {
    let t = (1, "a");
    io.println(t);
    io.println("t=", t, "!");
    io.println([(1, Color.Red), (2, Color.Blue)]);
    io.println(((1, 2.5), "x"));
    return 0;
}' '(1, "a")
t=(1, "a")!
[(1, Red), (2, Blue)]
((1, 2.5), "x")'

run_eq "generic functions and closures give tuples" \
'#include <std/io>
fn twice[T](a: T): (T, T) { return (a, a); }
fn empty(): (int, []int) { return (0, []); }
fn main(): int {
    let (x, y) = twice("hi");
    io.println(x, y);
    let f = fn (a: int): (int, int) { return (a, a * 2); };
    let (p, q) = f(4);
    io.println(p + q, " ", (2 + 3) * 2);
    let (n, xs) = empty();
    io.println(n, len(xs));
    return 0;
}' "hihi
12 10
00"

printf '%s\n' 'fn minmax(xs: []int): (int, int) {
    let lo = xs[0];
    let hi = xs[0];
    for (x in xs) { if (x < lo) { lo = x; } if (x > hi) { hi = x; } }
    return (lo, hi);
}' > "$WORK/geo.nxa"
run_eq "a tuple from an included file" \
'#include <std/io>
#include "geo.nxa"
fn main(): int {
    let (lo, hi) = geo.minmax([4, 1, 9]);
    let t: (int, int) = geo.minmax([2]);
    io.println(lo, " ", hi, " ", t);
    return 0;
}' "1 9 (2, 2)"

expect_has "let (...) needs a tuple" \
'fn main(): int { let (a, b) = 5; return a; }' "let (...) takes a tuple apart; this is an int"

expect_has "let (...) names every part" \
'fn main(): int { let (a, b) = (1, 2, 3); return a; }' "let (...) names 2 parts; the tuple has 3"

expect_has "a part of the wrong type is named" \
'fn f(): (int, string) { return (1, 2); }
fn main(): int { return 0; }' "part 2 of the return value is an int, and (int, string) has a string there"

expect_has "a nested part of the wrong type is named" \
'fn main(): int { let x: (int, (string, bool)) = (1, ("a", 3)); return 0; }' "part 2 of part 2 of 'x' is an int"

expect_has "the number of parts must match" \
'fn f(): (int, int, int) { return (1, 2); }
fn main(): int { return 0; }' "the return value has 2 parts, and (int, int, int) has 3"

expect_has "one type in parentheses is not a tuple" \
'fn f(): (int) { return 1; }
fn main(): int { return 0; }' "A tuple has two or more parts"

expect_has "let (_, _) names nothing" \
'fn main(): int { let (_, _) = (1, 2); return 0; }' "every name is _"

expect_has "a name twice in let (...)" \
'fn main(): int { let (a, a) = (1, 2); return 0; }' "'a' is named twice"

# A program with no tuple carries no tuple struct.
printf '%s\n' '#include <std/io>
fn main(): int { let x = (1 + 2) * 3; io.println(x); return 0; }' > "$WORK/none.nxa"
if "$NEXAC" "$WORK/none.nxa" --source "$WORK/none.cpp" >/dev/null 2>&1; then
    if grep -q "__tup" "$WORK/none.cpp"; then bad "no tuple, no tuple struct" "found one"
    else ok "no tuple, no tuple struct"; fi
else
    bad "no tuple, no tuple struct" "did not compile"
fi

if [ $FAIL -ne 0 ]; then
    echo "tuple_cases: $FAIL failure(s)"
    exit 1
fi
echo "tuple_cases ok"
