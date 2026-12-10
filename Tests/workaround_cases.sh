#!/bin/sh
# Ordinary programs that needed a way around NexaC, or that it got wrong, before
# 0.1.18: a closure that outlives its function, 1e3 / 0b101 / 1_000_000, an enum in
# an f-string, xs.count(f), a call that gives nothing used as a value, xs + ys and
# xs += ys, for (i, x in xs), Some(v) => and one-statement match arms, throw as a
# value-match arm, Box[int] { ... }, a struct holding a list of itself, and an
# overloaded function taken as a value where its type is written.
#
# Usage: Tests/workaround_cases.sh [path-to-NexaC]   (from the repo root)

set -u
NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexawa)
trap 'rm -rf "$WORK"' EXIT
FAIL=0

bad() { echo "FAIL $1: $2"; FAIL=$((FAIL + 1)); }
ok() { echo "ok   $1"; }

# run_prog label want < program
run_prog() {
    label=$1
    want=$2
    cat > "$WORK/p.nxa"
    rm -f "$WORK/p" "$WORK/p.exe"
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
        bad "$label" "expected [$want] got [$got]"
    fi
}

# err_prog label text < program: NexaC refuses it, saying text (not a C++ error)
err_prog() {
    label=$1
    want=$2
    cat > "$WORK/e.nxa"
    out=$("$NEXAC" "$WORK/e.nxa" -o "$WORK/e" 2>&1)
    if [ $? -eq 0 ]; then
        bad "$label" "compiled, expected an error saying [$want]"
    elif printf '%s' "$out" | grep -q 'error:.*\.cpp\|\.cpp:[0-9]'; then
        bad "$label" "a C++ error reached the user: $out"
    elif printf '%s' "$out" | grep -qF -- "$want"; then
        ok "$label"
    else
        bad "$label" "expected [$want] in [$out]"
    fi
}

run_prog 'a returned closure keeps its own copy of what it uses' '15
10
25
3
10
12' <<'EOF'
#include <std/io>
fn adder(k: int): fn(int): int { return fn (x: int): int { return x + k; }; }
fn mul(k: int): fn(int): int { let f = fn (x: int): int { return x * k; }; return f; }
fn counter(): fn(): int { let n = 0; return fn (): int { n += 1; return n; }; }
fn make(): []fn(int): int {
    let fs: []fn(int): int = [];
    for (i in 0..3) { fs.push(fn (x: int): int { return x + i; }); }
    return fs;
}
fn main() {
    let a = adder(10);
    let d = mul(2);
    let t = mul(5);
    io.println(a(5));
    io.println(d(5));
    io.println(t(5));
    let c = counter();
    c(); c();
    io.println(c());
    let fs = make();
    io.println(fs[0](10));
    io.println(fs[2](10));
}
EOF

run_prog 'a closure kept in a global or in self outlives its function too' '7
42' <<'EOF'
#include <std/io>
let hook: fn(): int;
struct Box {
    get: fn(): int;
    fn set(v: int) { self.get = fn (): int { return v; }; }
}
fn install(n: int) { let m = n + 2; hook = fn (): int { return m; }; }
fn main() {
    install(5);
    io.println(hook());
    let b = Box {};
    b.set(42);
    io.println(b.get());
}
EOF

run_prog 'a closure that stays in its function still shares its locals' '3
6' <<'EOF'
#include <std/io>
fn main() {
    let total = 0;
    let add = fn (x: int) { total += x; };
    add(1); add(2);
    io.println(total);
    let xs = [1, 2, 3];
    let sum = 0;
    for (x in xs) { let f = fn () { sum += x; }; f(); }
    io.println(sum);
}
EOF

run_prog 'exponents, binary literals and digit separators' '1000
0.025
1500
5
255
1000000
0.0001
3000000000' <<'EOF'
#include <std/io>
fn main() {
    let a = 1e3;
    let b = 2.5e-2;
    let c = 1.5E+3;
    io.println(a);
    io.println(b);
    io.println(c);
    io.println(0b101);
    io.println(0b1111_1111);
    io.println(1_000_000);
    io.println(.1e-3);
    let big: long = 3_000_000_000;
    io.println(big);
}
EOF

err_prog 'a binary literal takes only 0 and 1' "takes only the digits 0 and 1" <<'EOF'
#include <std/io>
fn main() { io.println(0b102); }
EOF

run_prog 'an enum joins text as the name io.println prints' 'Green
Green is Green
c=Red' <<'EOF'
#include <std/io>
enum Color { Red; Green; }
fn main() {
    let c = Color.Green;
    io.println(c);
    io.println(f"{c} is " + c);
    io.println("c=" + Color.Red);
}
EOF

run_prog 'count with a function literal or a function value' '2
1
2' <<'EOF'
#include <std/io>
fn even(x: int): bool { return x % 2 == 0; }
fn main() {
    let xs = [1, 2, 4];
    io.println(xs.count(fn (x) { return x % 2 == 0; }));
    let ws = ["a", "bb"];
    io.println(ws.count(fn (w) { return len(w) > 1; }));
    io.println(xs.count(even));
}
EOF

err_prog 'reverse gives nothing back' "changes xs in place and gives nothing back" <<'EOF'
#include <std/io>
fn main() { let xs = [1, 2]; io.println(xs.reverse()[0]); }
EOF

err_prog 'sort used as a value' "changes xs in place and gives nothing back" <<'EOF'
#include <std/io>
fn main() { let xs = [3, 1]; let ys = xs.sort(); }
EOF

err_prog 'a fn with no return value used as a value' "'f' gives nothing back" <<'EOF'
#include <std/io>
fn f() { io.println(1); }
fn main() { let x = f(); io.println(x); }
EOF

run_prog 'xs + ys and xs += ys join lists' '[1, 2, 3]
[1, 9, 1, 9]
["x", "y"]
a-b-c' <<'EOF'
#include <std/io>
struct Bag { items: []string; }
fn main() {
    let a = [1];
    let b = a + [2, 3];
    io.println(b);
    a += [9];
    a += a;
    io.println(a);
    let g = Bag {};
    g.items += ["x", "y"];
    io.println(g.items);
    let parts = ["a", "b"];
    parts += ["c"];
    io.println(parts.join("-"));
}
EOF

err_prog 'a list += an element' "use .push(" <<'EOF'
#include <std/io>
fn main() { let a = [1]; a += 5; }
EOF

err_prog 'lists of two kinds do not join' "these are []int and []string" <<'EOF'
#include <std/io>
fn main() { let a = [1]; let b = a + ["x"]; }
EOF

run_prog 'for (i, x in xs) gives the index and the element' '0:a
1:b
1
1
12
2
0true' <<'EOF'
#include <std/io>
struct P { x: int; }
fn main() {
    let xs = ["a", "b"];
    for (i, x in xs) { io.println(f"{i}:{x}"); }
    for (i, c in "hey") { if (c == 'e') { io.println(i); } }
    let ps = [P { x: 1 }, P { x: 2 }];
    for (i, p in ps) { p.x += i * 10; io.println(p.x); }
    io.println(ps[1].x);
    let bs = [true];
    for (i, b in bs) { io.println(f"{i}{b}"); }
}
EOF

err_prog 'for (a, b in ...) over a number' "a list or a string (index, element)" <<'EOF'
#include <std/io>
fn main() { let n = 3; for (a, b in n) { } }
EOF

run_prog 'Some(v), Ok(v) and Err(e) arms, and one-statement arms' '3
-1
2
odd
add
neg
5' <<'EOF'
#include <std/io>
enum Op { Add; Sub; Neg; }
fn find(k: int): Option[int] { if (k > 0) { return Some(k); } return None; }
fn half(n: int): Result[int] { if (n % 2 == 1) { return err("odd"); } return ok(n / 2); }
fn main() {
    match (find(3)) { Some(v) => io.println(v), None => io.println("none") }
    let s = match (find(0)) { Some(v) => v * 2, None => -1 };
    io.println(s);
    match (half(4)) { Ok(v) => io.println(v), Err(e) => io.println(e) }
    match (half(3)) { Ok(v) => io.println(v), Err(e) => io.println(e) }
    for (o in [Op.Add, Op.Neg]) {
        match (o) {
            Op.Add => io.println("add"),
            Op.Sub => io.println("sub");
            Op.Neg => { io.println("neg"); }
        }
    }
    let r: Result[int] = ok(5);
    match (r) { Ok(v) => io.println(v), Err(e) => throw e }
}
EOF

err_prog 'Some(a, b) names one value' "takes one name" <<'EOF'
#include <std/io>
fn main() { match (Some(1)) { Some(a, b) => io.println(1), None => io.println(2) } }
EOF

run_prog 'throw as a value-match arm' '3
caught none
two
caught bad 7
map 2' <<'EOF'
#include <std/io>
fn get(o: Option[int]): int {
    return match (o) { Some(v) => v, None => throw "none" };
}
fn label(n: int): string {
    return match (n) { 1 => "one", 2 => "two", _ => throw "bad " + n };
}
fn main() {
    try { io.println(get(Some(3))); io.println(get(None)); } catch (e) { io.println("caught " + e); }
    try { io.println(label(2)); io.println(label(7)); } catch (e) { io.println("caught " + e); }
    let xs = [1, 2];
    try { let s = xs.map(fn (x) { return match (x) { 1 => 10, _ => throw "map " + x }; }); io.println(s); } catch (e) { io.println(e); }
}
EOF

run_prog 'throw as a value-match arm, with C++ exceptions' '4
3
caught none' <<'EOF'
#include <std/io>
#include <string>
fn get(o: Option[int]): int {
    return match (o) { Some(v) => v, None => throw "none" };
}
fn main() {
    io.println(std::stoi("4"));
    try { io.println(get(Some(3))); io.println(get(None)); } catch (e) { io.println("caught " + e); }
}
EOF

err_prog 'a throw arm throws text' "throw takes a string" <<'EOF'
#include <std/io>
fn main() { let n = 2; let s = match (n) { 1 => 1, _ => throw 5 }; }
EOF

run_prog 'Box[int] { ... } names the type of a generic struct literal' '0
3
4' <<'EOF'
#include <std/io>
struct Box[T] { v: T; }
struct Stack[T] {
    items: []T;
    fn push(v: T) { self.items.push(v); }
    fn top(): T { return self.items[len(self.items) - 1]; }
}
fn main() {
    let e = Box[int] {};
    io.println(e.v);
    let b = Box[int] { v: 3 };
    io.println(b.v);
    let s = Stack[int] { items: [] };
    s.push(4);
    io.println(s.top());
}
EOF

run_prog 'a struct holding a list of itself is a tree' '16
16
true
2' <<'EOF'
#include <std/io>
struct Node {
    val: int;
    kids: []Node;
    fn total(): int { let t = self.val; for (k in self.kids) { t += k.total(); } return t; }
    fn add(k: Node) { self.kids.push(k); }
}
fn sum(n: Node): int { let t = n.val; for (k in n.kids) { t += sum(k); } return t; }
fn main() {
    let n = Node { val: 1, kids: [Node { val: 2, kids: [] }, Node { val: 3, kids: [] }] };
    n.kids[0].add(Node { val: 10 });
    io.println(sum(n));
    io.println(n.total());
    io.println(n == n);
    let m: map[string]Node = {};
    m["a"] = n;
    io.println(len(m["a"].kids));
}
EOF

run_prog 'an overloaded function as a value, its type written where it goes' '3
3.5
6
10' <<'EOF'
#include <std/io>
fn add1(x: int): int { return x + 1; }
fn add1(x: float): float { return x + 1.5; }
fn apply(f: fn(int): int, v: int): int { return f(v); }
fn main() {
    let f: fn(int): int = add1;
    let g: fn(float): float = add1;
    io.println(f(2));
    io.println(g(2.0));
    io.println(apply(add1, 5));
    f = add1;
    io.println(f(9));
}
EOF

err_prog 'an overloaded function with no type written' "has more than one version" <<'EOF'
#include <std/io>
fn add1(x: int): int { return x + 1; }
fn add1(x: float): float { return x; }
fn main() { let f = add1; }
EOF

err_prog 'no version has the written type' "no version of 'add1'" <<'EOF'
#include <std/io>
fn add1(x: int): int { return x + 1; }
fn add1(x: float): float { return x; }
fn main() { let f: fn(string): int = add1; }
EOF

if [ "$FAIL" -ne 0 ]; then
    echo "FAILED $FAIL test(s)"
    exit 1
fi
echo "All tests passed"
