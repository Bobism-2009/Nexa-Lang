#!/bin/sh
# Wear tests: the language features of 0.1.17 and 0.1.18 used together -- match (statement
# and value, guards, ranges, Ok/Err, payload variants), Option and ?, range loops with
# step, the slice functions (find, any, all, filter, map, sort_by) with literals,
# try/catch/throw and defer, generic functions and structs. Each program prints what
# was worked out by hand. The short cases after them are the bugs these programs found.
#
# Usage: Tests/combo_cases.sh [path-to-NexaC]   (from the repo root)

set -u
NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexacombo)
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

run_prog 'match values and ranges inside slice literals, sort_by and first().or on structs' '4
it2
free low it11
it11' <<'EOF'
#include <std/io>
struct Item { name: string; price: int; }
enum Kind { Cheap; Mid; Dear { over: int; }; }
fn kind(p: int): Kind {
    return match (p) { 0..9 => Kind.Cheap, 10..99 => Kind.Mid, _ => Kind.Dear { over: p - 99 } };
}
fn main() {
    let xs: []Item = [];
    for (i in 0..<12) { xs.push(Item { name: "it" + i, price: i * i * 3 }); }
    let dear = xs.filter(fn (it) { return match (kind(it.price)) { Kind.Dear { over } => over > 50, _ => false }; });
    io.println(len(dear));
    let f = xs.find(fn (it) { return match (kind(it.price)) { Kind.Mid => true, _ => false }; });
    match (f) { Some { it } => { io.println(it.name); } None => { io.println("none"); } }
    let names = xs.map(fn (it) { return match (it.price) { 0 => "free", 1..50 => "low", _ => it.name }; });
    io.println(names[0] + " " + names[3] + " " + names[11]);
    xs.sort_by(fn (a, b) { return a.price > b.price; });
    io.println(xs.first().or(Item { name: "x", price: 0 }).name);
}
EOF

run_prog 'Option ? through two lookups, match on m.get with a throw, break and continue in range-step arms' '13
-1
a=6
caught neg -7
c=20
q=-100
18' <<'EOF'
#include <std/io>
fn lookup(m: map[string]int, k: string): Option[int] { return m.get(k); }
fn sum2(m: map[string]int, a: string, b: string): Option[int] {
    return Some(lookup(m, a)? + lookup(m, b)?);
}
fn checked(n: int): int {
    if (n < 0) { throw "neg " + n; }
    return n * 2;
}
fn main() {
    let m: map[string]int = {};
    m["a"] = 3; m["b"] = -7; m["c"] = 10;
    io.println(sum2(m, "a", "c").or(-1));
    io.println(sum2(m, "a", "z").or(-1));
    let keys = ["a", "b", "c", "q"];
    for (k in keys) {
        try {
            let v = match (m.get(k)) { Some { v } => checked(v), None => -100 };
            io.println(k + "=" + v);
        } catch (e) {
            io.println("caught " + e);
        }
    }
    let total = 0;
    for (i in 10..0 step -3) {
        match (i) {
            0 => { break; }
            4 => { continue; }
            _ => { total += i; }
        }
    }
    io.println(total);
}
EOF

run_prog 'a generic struct list, a generic fn returning Some and None, a guarded Option arm' '2
yo
-
pos 1
xhizyo
y' <<'EOF'
#include <std/io>
struct Box[T] { v: T; tag: string; }
fn pick[T](xs: []Box[T], want: string): Option[T] {
    for (b in xs) { if (b.tag == want) { return Some(b.v); } }
    return None;
}
fn main() {
    let a: []Box[int] = [Box { v: 1, tag: "x" }, Box { v: 2, tag: "y" }];
    let s: []Box[string] = [Box { v: "hi", tag: "x" }, Box { v: "yo", tag: "z" }];
    io.println(pick(a, "y").or(0));
    io.println(pick(s, "z").or("-"));
    io.println(pick(s, "y").or("-"));
    match (pick(a, "x")) { Some { n } if n > 0 => { io.println("pos " + n); } Some { n } => { io.println("np"); } None => { io.println("no"); } }
    let tags = s.map(fn (b) { return b.tag + b.v; });
    io.println(tags[0] + tags[1]);
    a.sort_by(fn (p, q) { return p.v > q.v; });
    io.println(a[0].tag);
}
EOF

run_prog 'char ranges over for (c in s), Result arms inside map, filter/any/all over strings' 'A
B
?bad char x
?empty
F
3
true
true' <<'EOF'
#include <std/io>
fn grade(n: int): string {
    return match (n) { 90.. => "A", 80..89 => "B", 70..79 => "C", ..69 => "F" };
}
fn parse(s: string): Result[int] {
    if (len(s) == 0) { return err("empty"); }
    let n = 0;
    for (c in s) {
        match (c) {
            '0'..'9' => { n = n * 10 + (c - '0'); }
            _ => { return err("bad char " + c); }
        }
    }
    return ok(n);
}
fn main() {
    let ins = ["95", "81", "7x", "", "60"];
    let out = ins.map(fn (s) {
        return match (parse(s)) { Ok { v } => grade(v), Err { e } => "?" + e };
    });
    for (o in out) { io.println(o); }
    let good = ins.filter(fn (s) { return parse(s).ok(); });
    io.println(len(good));
    io.println(ins.any(fn (s) { return len(s) == 0; }));
    io.println(ins.all(fn (s) { return len(s) < 3; }));
}
EOF

run_prog 'a lexer: payload enums, char ranges, throw in an arm, nested match values' '9
6
err: unexpected $
7
4' <<'EOF'
#include <std/io>
enum Tok { Num { n: int; }; Op { c: char; }; End; }
fn lex(s: string): []Tok {
    let out: []Tok = [];
    let i = 0;
    while (i < len(s)) {
        let c = s[i];
        match (c) {
            ' ' => { i += 1; continue; }
            '0'..'9' => {
                let n = 0;
                while (i < len(s) && s[i] >= '0' && s[i] <= '9') { n = n * 10 + (s[i] - '0'); i += 1; }
                out.push(Tok.Num { n: n });
                continue;
            }
            '+' | '-' | '*' => { out.push(Tok.Op { c: c }); }
            _ => { throw "unexpected " + c; }
        }
        i += 1;
    }
    out.push(Tok.End);
    return out;
}
fn eval(ts: []Tok): int {
    let acc = 0;
    let op = '+';
    for (t in ts) {
        match (t) {
            Tok.Num { n } => { acc = match (op) { '+' => acc + n, '-' => acc - n, '*' => acc * n, _ => acc }; }
            Tok.Op { c } => { op = c; }
            Tok.End => { break; }
        }
    }
    return acc;
}
fn main() {
    let srcs = ["1 + 2 * 3", "10 - 4", "2 $ 3", "7"];
    for (s in srcs) {
        try { io.println(eval(lex(s))); } catch (e) { io.println("err: " + e); }
    }
    let nums = lex("4 5 6 + 1").filter(fn (t) { return match (t) { Tok.Num => true, _ => false }; });
    io.println(len(nums));
}
EOF

run_prog 'shared filter and sort_by over structs, a literal writing a capture, nested any' '40
0 49
person-with-long-name-0 27
true
40
f0
31' <<'EOF'
#include <std/io>
struct P { name: string; age: int; friends: []string; }
fn main() {
    let ps: []P = [];
    for (i in 0..<40) { ps.push(P { name: "person-with-long-name-" + (i % 7), age: (i * 37) % 50, friends: ["f" + i, "g"] }); }
    let lim = 20;
    let olds = ps.filter(fn (p) { return p.age > lim; });
    let youngs = ps.filter(fn (p) { return p.age <= lim && len(p.friends) > 1; });
    ps.sort_by(fn (a, b) { return a.age < b.age; });
    olds.sort_by(fn (a, b) { return a.name < b.name || (a.name == b.name && a.age < b.age); });
    io.println(len(olds) + len(youngs));
    io.println(ps[0].age + " " + ps[39].age);
    io.println(olds[0].name + " " + olds[0].age);
    let cnt = 0;
    let all = ps.all(fn (p) { cnt += 1; return p.age >= 0; });
    io.println(all);
    io.println(cnt);
    let fr = ps.map(fn (p) { return p.friends.first().or("none"); });
    io.println(fr[0]);
    let w = ps.find(fn (p) { return p.friends.any(fn (f) { return f == "f13"; }); });
    io.println(w.or(ps[0]).age);
}
EOF

run_prog 'a generic fn that filters twice and sorts twice through function values' '18 11 16 record-name-number-2
9 4' <<'EOF'
#include <std/io>
struct Rec { name: string; score: int; }
fn top[T](xs: []T, keep: fn(T): bool, before: fn(T, T): bool): []T {
    let a = xs.filter(keep);
    let b = a.filter(fn (x) { return keep(x); });
    b.sort_by(before);
    a.sort_by(fn (p, q) { return before(q, p); });
    return b;
}
fn main() {
    let rs: []Rec = [];
    for (i in 0..<50) { rs.push(Rec { name: "record-name-number-" + i, score: (i * 31) % 17 }); }
    let t = top(rs, fn (r: Rec): bool { return r.score > 10; }, fn (a: Rec, b: Rec): bool { return a.score < b.score; });
    io.println(len(t) + " " + t[0].score + " " + t[len(t) - 1].score + " " + t[0].name);
    let ns = top([5, 3, 9, 1, 7], fn (x: int): bool { return x > 2; }, fn (a: int, b: int): bool { return a > b; });
    io.println(ns[0] + " " + len(ns));
}
EOF

run_prog 'Option ? and a guarded match in a fn with defer, throw caught per call' '70
-1
true
checked 1
95
checked 2
0
checked 3
E no funds for 3' <<'EOF'
#include <std/io>
struct Acct { id: int; bal: int; }
fn find_acct(xs: []Acct, id: int): Option[Acct] { return xs.find(fn (a) { return a.id == id; }); }
fn withdraw(xs: []Acct, id: int, amt: int): Option[int] {
    let a = find_acct(xs, id)?;
    if (a.bal < amt) { return None; }
    return Some(a.bal - amt);
}
fn must(xs: []Acct, id: int, amt: int): int {
    defer { io.println("checked " + id); }
    match (withdraw(xs, id, amt)) {
        Some { left } if left == 0 => { return 0; }
        Some { left } => { return left; }
        None => { throw "no funds for " + id; }
    }
    return -1;
}
fn main() {
    let xs = [Acct { id: 1, bal: 100 }, Acct { id: 2, bal: 5 }];
    io.println(withdraw(xs, 1, 30).or(-1));
    io.println(withdraw(xs, 2, 30).or(-1));
    io.println(withdraw(xs, 9, 1).is_none());
    for (id in 1..3) {
        try { io.println(must(xs, id, 5)); } catch (e) { io.println("E " + e); }
    }
}
EOF

run_prog 'a stack machine: payload enums with guards, last().or, Result out of a loop' 'ok 42
err pop on empty
err too many steps
err bad jump -2
PPA?' <<'EOF'
#include <std/io>
enum Cmd { Push { v: int; }; Pop; Add; Jmp { to: int; }; Halt; }
fn run(prog: []Cmd): Result[int] {
    let st: []int = [];
    let pc = 0;
    let steps = 0;
    while (true) {
        steps += 1;
        if (steps > 1000) { return err("too many steps"); }
        if (pc >= len(prog)) { return err("ran off end"); }
        let c = prog[pc];
        pc += 1;
        match (c) {
            Cmd.Push { v } => { st.push(v); }
            Cmd.Pop => { if (len(st) == 0) { return err("pop on empty"); } st.pop(); }
            Cmd.Add => {
                let a = st.last().or(0); st.pop();
                let b = st.last().or(0); st.pop();
                st.push(a + b);
            }
            Cmd.Jmp { to } if to < 0 => { return err("bad jump " + to); }
            Cmd.Jmp { to } => { pc = to; }
            Cmd.Halt => { break; }
        }
    }
    return ok(st.last().or(-1));
}
fn main() {
    let p1 = [Cmd.Push { v: 2 }, Cmd.Push { v: 40 }, Cmd.Add, Cmd.Halt];
    let p2 = [Cmd.Pop];
    let p3 = [Cmd.Jmp { to: 0 }];
    let p4 = [Cmd.Push { v: 1 }, Cmd.Jmp { to: -2 }];
    for (p in [p1, p2, p3, p4]) {
        match (run(p)) { Ok { v } => { io.println("ok " + v); } Err { e } => { io.println("err " + e); } }
    }
    let kinds = p1.map(fn (c) { return match (c) { Cmd.Push => "P", Cmd.Add => "A", _ => "?" }; });
    io.println(kinds.join(""));
}
EOF

run_prog 'nested match on m.get and first(), a list of Options, char and size_t range steps' 'a: first 3
b: empty
c: missing
2
26
102
3
ace
3210' <<'EOF'
#include <std/io>
fn main() {
    let m: map[string][]int = {};
    m["a"] = [3, 1, 2];
    m["b"] = [];
    let ks = ["a", "b", "c"];
    for (k in ks) {
        let v = match (m.get(k)) {
            Some { xs } => match (xs.first()) { Some { f } => "first " + f, None => "empty" },
            None => "missing"
        };
        io.println(k + ": " + v);
    }
    let opts: []Option[int] = [Some(3), None, Some(10)];
    let somes = opts.filter(fn (o) { return o.is_some(); });
    io.println(len(somes));
    let vals = opts.map(fn (o) { return o.or(0) * 2; });
    io.println(vals.sum());
    let total = 0;
    for (o in opts) { match (o) { Some { v } if v > 5 => { total += 100; } Some { v } => { total += v; } None => { total -= 1; } } }
    io.println(total);
    let w = "hello world";
    let up = 0;
    for (c in w) { match (c) { 'a' | 'e' | 'i' | 'o' | 'u' => { up += 1; } _ => {} } }
    io.println(up);
    for (i in 'a'..'e' step 2) { io.print(i); }
    io.println("");
    let sz: size_t = 3;
    for (u in sz..0 step -1) { io.print(u); }
    io.println("");
}
EOF

run_prog 'recursion with filter().map(), sort_by with a tie-break, nested any over indices' '2
b,c
root,a,b,c
1 root
root' <<'EOF'
#include <std/io>
struct Node { name: string; kids: []int; }
fn depth(ns: []Node, i: int): int {
    let d = 0;
    for (k in ns[i].kids) { let kd = depth(ns, k) + 1; if (kd > d) { d = kd; } }
    return d;
}
fn main() {
    let ns: []Node = [Node { name: "root", kids: [1, 2] }, Node { name: "a", kids: [3] }, Node { name: "b", kids: [] }, Node { name: "c", kids: [] }];
    io.println(depth(ns, 0));
    let leaves = ns.filter(fn (n) { return len(n.kids) == 0; }).map(fn (n) { return n.name; });
    io.println(leaves.join(","));
    let byk = ns;
    byk.sort_by(fn (a, b) { return len(a.kids) > len(b.kids) || (len(a.kids) == len(b.kids) && a.name < b.name); });
    io.println(byk.map(fn (n) { return n.name; }).join(","));
    let deep = ns.filter(fn (n) { return n.kids.any(fn (k) { return len(ns[k].kids) > 0; }); });
    io.println(len(deep) + " " + deep.first().or(ns[3]).name);
    io.println(ns[0].name);
}
EOF

run_prog 'struct fields holding fns, nested literals naming each other, Ok arms using Options' 'ok 3 bad 1 [small] half 6
bad: x1
ok 2 bad 0 [] half -1
3' <<'EOF'
#include <std/io>
struct Rule { name: string; check: fn(int): bool; }
fn parse_all(xs: []string): Result[[]int] {
    let out: []int = [];
    for (s in xs) {
        let n = 0;
        for (c in s) {
            match (c) { '0'..'9' => { n = n * 10 + (c - '0'); } _ => { return err("bad: " + s); } }
        }
        out.push(n);
    }
    return ok(out);
}
fn first_even(xs: []int): Option[int] { return xs.find(fn (x) { return x % 2 == 0; }); }
fn half_first_even(xs: []int): Option[int] { let v = first_even(xs)?; return Some(v / 2); }
fn main() {
    let rules = [Rule { name: "pos", check: fn (n: int): bool { return n > 0; } }, Rule { name: "small", check: fn (n: int): bool { return n < 100; } }];
    for (inp in [["12", "7", "300"], ["4", "x1"], ["9", "11"]]) {
        match (parse_all(inp)) {
            Ok { ns } => {
                let bad = ns.filter(fn (n) { return !rules.all(fn (r) { return r.check(n); }); });
                let names = rules.filter(fn (r) { return ns.any(fn (n) { return !r.check(n); }); }).map(fn (r) { return r.name; });
                io.println("ok " + len(ns) + " bad " + len(bad) + " [" + names.join(",") + "] half " + half_first_even(ns).or(-1));
            }
            Err { e } => { io.println(e); }
        }
    }
    let fs = [fn (x: int): Option[int] { if (x > 0) { return Some(x); } return None; }];
    io.println(fs[0](3).or(0) + fs[0](-3).or(0));
}
EOF

run_prog 'range steps in a fn called from map and sort_by, find on structs' '275
4321
found 31' <<'EOF'
#include <std/io>
#include <std/thread>
struct Job { id: int; data: []int; }
fn work(j: Job): int {
    let s = 0;
    for (i in 0..<len(j.data) step 2) { s += match (j.data[i] % 3) { 0 => j.data[i], 1 => 1, _ => 0 }; }
    return s;
}
fn main() {
    let jobs: []Job = [];
    for (k in 1..4) { let d: []int = []; for (v in 0..(k * 10)) { d.push(v); } jobs.push(Job { id: k, data: d }); }
    let res = jobs.map(fn (j) { return work(j); });
    io.println(res.sum());
    jobs.sort_by(fn (a, b) { return work(a) > work(b); });
    io.println(jobs.map(fn (j) { return "" + j.id; }).join(""));
    let mx = jobs.find(fn (j) { return j.id == 3; });
    match (mx) { Some { j } => { io.println("found " + len(j.data)); } None => {} }
}
EOF

run_prog 'match values with guards on payload variants, inside filter, map and sort_by' '3
19
CSRT
2
many' <<'EOF'
#include <std/io>
enum Shape { Circle { r: float; }; Rect { w: float; h: float; }; Tri { a: float; b: float; c: float; }; }
fn area(s: Shape): float {
    return match (s) {
        Shape.Circle { r } => 3.0 * r * r,
        Shape.Rect { w, h } if w == h => w * w,
        Shape.Rect { w, h } => w * h,
        Shape.Tri { a, b, c } => (a + b + c) / 2.0,
    };
}
struct Scene { shapes: []Shape; name: string; }
fn main() {
    let sc = Scene { shapes: [Shape.Circle { r: 1.0 }, Shape.Rect { w: 2.0, h: 3.0 }, Shape.Rect { w: 2.0, h: 2.0 }, Shape.Tri { a: 3.0, b: 4.0, c: 5.0 }], name: "s" };
    let big = sc.shapes.filter(fn (s) { return area(s) > 3.5; });
    io.println(len(big));
    let as = sc.shapes.map(fn (s) { return area(s); });
    io.println(as[0] + as[1] + as[2] + as[3]);
    let sorted = sc.shapes;
    sorted.sort_by(fn (x, y) { return area(x) < area(y); });
    let kinds = sorted.map(fn (s) { return match (s) { Shape.Circle => "C", Shape.Rect { w, h } if w == h => "S", Shape.Rect => "R", Shape.Tri => "T" }; });
    io.println(kinds.join(""));
    let rects = 0;
    for (s in sc.shapes) { match (s) { Shape.Rect => { rects += 1; } _ => {} } }
    io.println(rects);
    let lab = match (len(big)) { 0 => "none", 1..2 => "few", _ => "many" };
    io.println(lab);
}
EOF

run_prog 'a generic struct whose methods filter and answer Options, an empty Bag[string]' '2
2
three-long-label-here
2 1
true' <<'EOF'
#include <std/io>
struct Bag[T] {
    items: []T;
    fn keep(f: fn(T): bool): []T { return self.items.filter(f); }
    fn head(): Option[T] { return self.items.first(); }
    fn count_if(f: fn(T): bool): int { return len(self.items.filter(f)); }
}
struct Pt { x: int; label: string; }
fn main() {
    let b = Bag { items: [Pt { x: 3, label: "three-long-label-here" }, Pt { x: -1, label: "neg" }, Pt { x: 8, label: "eight" }] };
    io.println(len(b.keep(fn (p: Pt): bool { return p.x > 0; })));
    io.println(b.count_if(fn (p: Pt): bool { return len(p.label) > 4; }));
    io.println(b.head().or(Pt { x: 0, label: "z" }).label);
    let e = Bag { items: [1, 2, 3] };
    io.println(e.count_if(fn (n: int): bool { return n % 2 == 1; }) + " " + e.head().or(0));
    let none: Bag[string] = Bag { items: [] };
    io.println(none.head().is_none());
}
EOF

run_prog 'three struct filters, a map to Option with ?, a throwing sort_by, defer with continue' '5 3 5
30
word-number-0
0
z0,o1,z3,o4' <<'EOF'
#include <std/io>
struct W { s: string; n: int; }
fn pos(n: int): Option[int] { if (n > 0) { return Some(n); } return None; }
fn main() {
    let ws: []W = [];
    for (i in 0..<9) { ws.push(W { s: "word-number-" + (8 - i), n: i - 3 }); }
    let a = ws.filter(fn (w) { return w.n > 0; });
    let b = ws.filter(fn (w) { return match (w.n) { -3..-1 => true, _ => false }; });
    let c = ws.filter(fn (w) { return pos(w.n).is_some(); });
    io.println(len(a) + " " + len(b) + " " + len(c));
    let doubled = ws.map(fn (w): Option[int] { let v = pos(w.n)?; return Some(v * 2); });
    io.println(doubled.filter(fn (o) { return o.is_some(); }).map(fn (o) { return o.or(0); }).sum());
    try {
        ws.sort_by(fn (x, y) { if (x.n == 2 && y.n == 2) { throw "dup"; } return x.s < y.s; });
        io.println(ws[0].s);
    } catch (e) { io.println("E " + e); }
    let m: map[string]int = {};
    for (w in ws) { m[w.s] = w.n; }
    let tot = 0;
    for (k, v in m) {
        match (v) {
            3 => { continue; }
            5 => { break; }
            _ => { tot += v; }
        }
    }
    io.println(tot);
    let i = 0;
    let log: []string = [];
    while (i < 5) {
        defer { i += 1; }
        match (i % 3) { 0 => { log.push("z" + i); continue; } 1 => { log.push("o" + i); } _ => {} }
    }
    io.println(log.join(","));
}
EOF

# -- what the programs above found --

run_prog 'for (c in s) gives chars a match can range over' '3' <<'EOF'
#include <std/io>
fn main() { let n = 0; for (c in "a1b22") { match (c) { '0'..'9' => { n += 1; } _ => {} } } io.println(n); }
EOF

run_prog 'return None, let o: Option[T] = None and [Some(x), None] in fns that name a type' 'none 4 -1 b
2 4 true' <<'EOF'
#include <std/io>
struct S { fn g[T](x: T, ok: bool): Option[T] { let o: Option[T] = None; if (ok) { return Some(x); } return o; } }
fn pick[T](xs: []T, w: T): Option[T] { for (x in xs) { if (x == w) { return Some(x); } } return None; }
fn both[T](x: T): []Option[T] { let v: []Option[T] = [Some(x), None]; return v; }
fn main() {
    let s = S {};
    io.println(s.g("q", false).or("none"), " ", s.g(4, true).or(0), " ", pick([1, 2], 3).or(-1), " ", pick(["a", "b"], "b").or("-"));
    io.println(len(both("s")), " ", both(4)[0].or(0), " ", both(4)[1].is_none());
}
EOF

run_prog '[]T = [], Box { v: x } and Some(x) kept in a let, in fns that name a type' '1 2 t u 5' <<'EOF'
#include <std/io>
struct B[T] { v: T; }
fn mk[T](x: T): []T { let v: []T = []; v.push(x); return v; }
fn boxed[T](x: T): []B[T] { let v: []B[T] = []; v.push(B { v: x }); let w = B { v: x }; v.push(w); return v; }
fn opt[T](x: T): T { let o = Some(x); let b = B { v: o }; return b.v.or(x); }
fn main() { io.println(len(mk("s")), " ", len(boxed(3)), " ", boxed("t")[1].v, " ", opt("u"), " ", opt(5)); }
EOF

run_prog 'a typed list or map literal gives None its type' '1 7 1' <<'EOF'
#include <std/io>
fn main() {
    let os: []Option[int] = [Some(3), None, Some(10)];
    let m: map[string]Option[int] = {"a": Some(1), "b": None};
    io.println(len(os.filter(fn (o) { return o.is_none(); })), " ", m["b"].or(7), " ", m["a"].or(7));
}
EOF

run_prog 'a method on an element of a temporary list reads a copy, not freed memory' 'a string longer than any short-string buffer
1 47 yy
1 true 5 yy
another string longer than a short-string buffer 48' <<'EOF'
#include <std/io>
struct P { tags: []string; m: map[string]int; }
fn mk(): []P { let m: map[string]int = {}; m["k"] = 5; return [P { tags: ["a string longer than any short-string buffer", "yy"], m: m }]; }
fn mo(): []Option[string] { return [Some("another string longer than a short-string buffer")]; }
fn main() {
    io.println(mk()[0].tags.first().or("none"));
    io.println(len(mk()[0].tags.filter(fn (t) { return len(t) > 3; })), " ", mk()[0].tags.join(",").len(), " ", mk()[0].tags.last().or(""));
    io.println(mk()[0].tags.index_of("yy"), " ", mk()[0].tags.has("yy"), " ", mk()[0].m.get("k").or(0), " ", mk()[0].tags.pop());
    io.println(mo()[0].or(""), " ", mo()[0].value().len());
}
EOF

run_prog 'a name os is a list in a program without <std/os>' '3' <<'EOF'
#include <std/io>
fn n(os: []int): int { return len(os.filter(fn (x) { return x > 1; })); }
fn main() { let os = [1, 2, 3]; os.push(4); io.println(n(os)); }
EOF

run_prog 'Ok and Err arms bind their values beside Options' '2
2' <<'EOF'
#include <std/io>
fn p(): Result[string] { return ok("ab"); }
fn f(xs: string): Option[int] { return Some(len(xs)); }
fn main() { match (p()) { Ok { s } => { io.println(f(s).or(0)); } Err { e } => { io.println(e); } } io.println(match (p()) { Ok { v } => f(v).or(1), Err { e } => f(e).or(2) }); }
EOF

run_prog 'a literal inside a literal reads the outer ones parameter and locals' '2
2
10' <<'EOF'
#include <std/io>
struct R { k: int; }
fn main() {
    let xs = [1, 2, 3];
    let ys = [R { k: 2 }, R { k: 3 }];
    io.println(len(xs.filter(fn (n) { return ys.any(fn (y) { return y.k == n; }); })));
    io.println(len(xs.filter(fn (n) { let a = n * 10; return ys.any(fn (y) { let b = y.k * 10; return b == a; }); })));
    let f = fn (a: int): int { let q = a + 1; let g = fn (b: int): int { let w = b * 2; return w + q; }; return g(a); };
    io.println(f(3));
}
EOF

if [ "$FAIL" -ne 0 ]; then
    echo "FAILED $FAIL test(s)"
    exit 1
fi
echo "All tests passed"
