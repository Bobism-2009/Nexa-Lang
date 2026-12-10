#!/bin/sh
# What a program costs to ship, and the behaviour the size work must keep.
#
# A Nexa program that cannot throw is built without the C++ exception runtime.
# On Windows the static libc++ (and on Linux the static libstdc++) used to pull
# that runtime in anyway -- with the
# C++ demangler and mingw's own printf/strtod -- through operator new, the
# prebuilt std::string members, libc++'s abort message and std::to_string:
# ~200KB on every program that used a string, a slice or a map, against 14KB
# for one that did not. NexaC now closes each of those ways in (see
# kNexaSlimRuntime in NexaC.cpp), and Result.value() / io.to_int no longer need
# exceptions at all.
#
#   size       Windows and Linux: an everyday program -- strings, a slice, a map,
#              an f-string, a Result, io.to_int, io.parse_int / parse_float /
#              to_float, io.eprintln, time.unix / format, a thread.mutex, a defer, float32 and
#              bits, std/math, all of std/random, the std/file extras, std/term colour and termios flags, an inline_asm! block,
#              range loops (a..b, a..<b, over chars), an enum taken apart by match (as a statement and as a value, with a guard), a match
#              on a Result and on ints (with ranges) and strings, and an Option with its methods, ?, m.get and xs.first,
#              xs.filter / any / all / map / find given function literals, #define / #if / # / __has_include / #pragma, s.tokens,
#              xs.sort_by (on ints, as filter/map are: a []Item costs a page on Linux), xs.sort, _Pragma, __DATE__,
#              a range loop with a step, s.trim / upper / replace / substring / index_of / count /
#              repeat and s[a:b] / xs[a:] (each one function, however often called), a string
#              built from + and one printed from it, and try / catch / throw (NexaC's own errors, with the .value()
#              calls above caught too), and 0.1.18's: a returned closure, 1e2 / 0b11 / 1_000, xs.count(f), xs + ys
#              and +=, for (i, x in xs), Some(v) and one-statement match arms, a throw arm, a tuple returned and
#              taken apart, an enum printed by name, and os.used_mem / peak_mem -- is
#              under 64KB, and prints
#              exactly what the same program built without the slimming
#              (NEXA_NO_SLIM=1) prints. It does not include std/gfx3d, so the
#              generated C++ carries no Vulkan runtime.
#
#   literal    Windows and Linux: the std::to_string rewrite leaves a string that
#              happens to spell it alone.
#
#   hello      Windows: hello world starts on NexaC's own entry point, not MinGW's
#              crt2.o, so it carries none of the C runtime's startup code: 1.5KB at
#              most (it was 13.8KB, then 4KB), prints, and exits 0. Linux (glibc 2.34+): the
#              same below glibc's crt1.o, under 4.5KB on x86-64 (it was 14.4KB;
#              4,104 bytes since the section headers went and libm stopped being
#              linked for nothing) and 18KB on aarch64, whose 16KB pages set the
#              floor. With "relro": false in nexapkg.json, under 2KB on x86-64.
#
#   value      Everywhere: .value() on an error, with no try/catch around it,
#              keeps what the program printed before it, says what the error
#              was on stderr, and exits non-zero.
#
#   catch      Everywhere: with a try/catch in the program, .value() on an
#              error is still an exception the catch receives.
#
#   uncaught   Everywhere, and in every kind of build -- the default, the
#              stock runtime (NEXA_NO_SLIM=1), --debug, and a program with
#              inline_cpp: a throw nothing catches keeps what the program
#              printed, says "Uncaught error: <text>" on stderr and exits
#              non-zero. (The stock handler dropped that output when stdout
#              was a file or a pipe.) Windows and Linux: that program, whose
#              errors are NexaC's own and not C++ exceptions, is under 16KB
#              (it was 62-68KB with the exception runtime).
#
#   maximize   Windows and Linux: a program that calls os.maximizeconsolewindow
#              is built (not run) under 8KB on Windows and 20KB on Linux.
#
#   grepkeys   The same for a program that reads a key with os.grepkeys.
#
#   local_ip   Windows and Linux: a program that prints os.local_ip() is built
#              under 8KB.
#
#   upnp       Windows and Linux: a tcp server that calls upnp.forward is built
#              under 16KB on Windows and 24KB on Linux.
#
#   struct_slice_fns  Windows and Linux (x86-64): two sort_by and two filter calls
#              on a list of structs, under 10KB on Windows and 18KB on Linux.
#
#   sh Tests/binary_size_cases.sh           (from the repo root)
#
# Usage: Tests/binary_size_cases.sh [path-to-NexaC]

set -u

NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexasize)
trap 'rm -rf "$WORK"' EXIT
FAIL=0
PASS=0
CR=$(printf '\r')

ok() { PASS=$((PASS + 1)); echo "ok   $1"; }
bad() { FAIL=$((FAIL + 1)); echo "FAIL $1: $2"; }

WINDOWS=0
SLIM=0
case "$(uname -s 2>/dev/null)" in
    MINGW*|MSYS*|CYGWIN*) WINDOWS=1; SLIM=1 ;;
    Linux) SLIM=1 ;;
esac
EXE=""
[ "$WINDOWS" = 1 ] && EXE=".exe"

cat > "$WORK/every.nxa" <<'EOF'
#include <std/io>
#include <std/time>
#include <std/thread>
#include <std/math>
#include <std/random>
#include <std/file>
#include <std/term>
#include <std/inline>
#include <std/os>

#pragma once
_Pragma("once")
#define SCALE(x) ((x) * 2)
#define NAME_OF(x) #x
#if (defined(_WIN32) || defined(__linux__)) && __has_include(<std/io>)
#define OS_OK 1
#else
#define OS_OK 0
#endif

struct Item {
    name: string;
    qty: int = 1;
}

enum Mood { Calm; Busy; }

enum Shape {
    Circle { r: float; };
    Box { w: int; h: int; };
    Dot;
}

fn parse(s: string): Result[int] {
    let n = io.to_int(s);
    if (n == 0 && s != "0") { return err("not a number: " + s); }
    return ok(n);
}

fn twice(s: string): Result[int] {
    return ok(parse(s)? * 2);
}

fn checked(n: int): int {
    return match (n) { ..99 => n, _ => throw "too big: " + n };
}
fn adder(k: int): fn(int): int { return fn (x: int): int { return x + k; }; }
fn ends(xs: []int): (int, int) { return (xs[0], xs[len(xs) - 1]); }
fn first_long(words: []string): Option[string] {
    for (w in words) {
        if (w.len() > 1) { return Some(w); }
    }
    return None;
}

fn loud(words: []string): Option[string] {
    return Some(first_long(words)?.upper());
}

fn main() {
    let items = [Item { name: "pen", qty: 3 }, Item { name: "cup", qty: 12 }, Item { name: "map" }];
    let totals = {"ink": 0, "pen": 1};
    for (it in items) { totals[it.name] += it.qty; }
    for (i in 1..<len(items)) { totals[items[i].name] += i; }
    for (c in 'a'..'c') { totals["pen"] += (int)(c) - 96; }
    let words = "7,x,-4".split(",");
    for (t in " a;; b ".tokens("; ")) { totals["pen"] += len(t); }
    for (k in 6..0 step -2) { totals["pen"] += k; }
    let sum = 0;
    for (w in words) {
        let r = parse(w);
        if (r.ok()) { sum += r.value(); } else { io.println(r.error()); }
        let t = twice(w);
        if (t.ok()) { sum += t.value(); }
    }
    io.println(f"{len(items)} items, {totals["cup"]:>4} cups, sum {sum}, {2.5 * sum:.2}");
    io.println(totals, " ", words, " ", 1 + 2 + 3);
    // The string methods and slices, one function each, and a string built in one go.
    let line = " Pen, Cup " + sum + " x" + len(words) + "!";
    io.println(line.trim().upper(), "|", line.replace(" ", "_"), "|", line.substring(1, 3), "|",
               line.index_of("Cup"), "|", line.count(" "), "|", line[1:4], "|", words[1:], "|", "ab".repeat(sum % 3 + 1));
    io.println("built " + line + " of " + len(line));
    // io.parse_int's error text once brought the exception runtime back
    // (libc++'s prebuilt "text" + s): 16KB became 90KB.
    let p = io.parse_int("12x");
    if (!p.ok()) { io.eprintln(p.error(), " ", sum); }
    io.println(io.parse_float(" 2.5 ").value() + io.to_float("0.5"));
    let half: float32 = 0.5;
    sum += (int)(from_bits32(bits(half)) * 4.0);
    let m = thread.mutex();
    thread.lock(m);
    defer thread.unlock(m);
    sum += 1;
    io.println(term.bold(term.color("ok", "green")), " ", term.underline("x"), " ", os.peak_mem() >= os.used_mem());
    // inline_asm!: nop is an instruction on every CPU, so this one builds anywhere.
    inline_asm!(inout sum) {
        nop
    }
    // termios flags: stdin is /dev/null here, so reads give -1 and writes 0.
    io.println(term.c_lflag() & term.ICANON, " ", term.set_c_lflag(term.c_lflag() & ~term.ECHO), " ",
               term.c_cc(term.VMIN), " ", term.restore(), " ", term.ISTRIP);
    random.seed(5);
    let bag = [3, 1, 2];
    random.shuffle(bag);
    sum += random.choice(bag) + (int)(random.float(0, 4));
    io.println(math.clamp(math.hypot(3, 4), 0, 4), " ", math.atan2(1, 1) < 1.0, " ", bag, " ", random.chance(0.5),
               " ", random.bool(), " ", sum);
    let nowhere = "_nexa_no_such_dir/notes.txt";
    io.println(file.stem(nowhere), " ", len(file.lines(nowhere)), " ", len(file.walk(nowhere)), " ",
               file.size(nowhere), " ", file.modified(nowhere), " ", file.remove_all(nowhere));
    let when: long = 1000000000;
    io.println(time.format_utc("%F %T", when), " ", time.unix() > when, " ", time.month(when));
    let shapes = [Shape.Circle { r: 1.5 }, Shape.Box { w: 2, h: sum }, Shape.Dot];
    for (s in shapes) {
        let area = match (s) { Shape.Circle { r } => r * r * 3.0, Shape.Box { w, h } => w * h, _ => 0 };
        match (s) {
            Shape.Box { w, h } if w == h => { io.println("square ", w); }
            Shape.Box { w } => io.println("box ", w, " ", area),
            _ => { io.println(match (s) { Shape.Dot => "dot", _ => "round" }, " ", area); }
        }
    }
    for (w in words) {
        match (twice(w)) {
            Ok { v } if v > 10 => { io.println("big ", v); }
            Ok { v } => { io.println(match (v) { -8 => "minus eight", 0 | 1 => "small", 2..9 => "few", ..-1 => "below", _ => "other" }); }
            Err { e } => { io.println(match (w) { "x" => "an x", _ => "?" }, ": ", e); }
        }
    }
    io.println(match (first_long(words)) { Some(w) => w, None => "none" });
    let lw = loud(words);
    io.println(lw.or("-"), " ", lw.is_some(), " ", loud([]).is_none(), " ", lw.value().len());
    io.println(totals.get("cup").or(0), " ", totals.get("nope").is_none(), " ", words.first().or(""), " ", items.last().value().name);
    bag.sort_by(fn (a, b) { return a > b; });
    bag.sort();
    let few = bag.filter(fn (x) { return x > 1; });
    io.println(len(few), " ", items.any(fn (it) { return it.qty > 10; }), " ", bag.all(fn (x: int) { return x > 0; }),
               " ", bag.map(fn (x) { return x * sum; }).sum(), " ",
               items.find(fn (it) { return it.name == "cup"; }).value().qty);
    io.println(SCALE(OS_OK), " ", NAME_OF(items[0]), " ", __LINE__, " ", len(__DATE__));
    let add = adder(sum);
    let more = bag + [0b11, 1_000];
    more += [(int)(1e2)];
    let (lo, hi) = ends(more);
    for (i, x in more) { if (i == 0) { io.println(add(x), " ", more.count(fn (v) { return v > 2; }), " ", lo + hi, " ", Mood.Busy); } }
    try {
        io.println(checked(sum), " ", checked(sum * 100));
    } catch (e) {
        io.println("caught ", e);
    }
}
EOF

if [ "$SLIM" = 1 ]; then
    if "$NEXAC" "$WORK/every.nxa" -o "$WORK/every$EXE" >"$WORK/b1.log" 2>&1 &&
       NEXA_NO_SLIM=1 "$NEXAC" "$WORK/every.nxa" -o "$WORK/stock$EXE" >"$WORK/b2.log" 2>&1; then
        size=$(wc -c < "$WORK/every$EXE" | tr -d ' ')
        if [ "$size" -lt 65536 ]; then ok "size ($size bytes)"; else bad size "$size bytes, over 64KB"; fi
        a=$("$WORK/every$EXE" </dev/null | tr -d "$CR")
        b=$("$WORK/stock$EXE" </dev/null | tr -d "$CR")
        if [ "$a" = "$b" ] && [ -n "$a" ]; then ok "size_same_output"; else bad size_same_output "slim printed [$a], stock printed [$b]"; fi
        if "$NEXAC" "$WORK/every.nxa" --source "$WORK/every.cpp" >"$WORK/every.src.log" 2>&1; then
            if grep -q 'nexa_vk14' "$WORK/every.cpp" || grep -q 'vulkan-1.dll' "$WORK/every.cpp"; then
                bad vulkan "a program without std/gfx3d carries the Vulkan runtime"
            else
                ok "no vulkan without std/gfx3d"
            fi
        else
            bad vulkan "could not emit source: $(tail -3 "$WORK/every.src.log")"
        fi
    else
        bad size "build failed: $(tail -3 "$WORK/b1.log" "$WORK/b2.log" 2>/dev/null)"
    fi

    cat > "$WORK/lit.nxa" <<'EOF'
#include <std/io>
fn main() {
    let n = 5;
    io.println("std::to_string(" + n + ")");
}
EOF
    if "$NEXAC" "$WORK/lit.nxa" -o "$WORK/lit$EXE" >"$WORK/b3.log" 2>&1; then
        out=$("$WORK/lit$EXE" | tr -d "$CR")
        if [ "$out" = "std::to_string(5)" ]; then ok literal; else bad literal "printed [$out]"; fi
    else
        bad literal "build failed: $(tail -3 "$WORK/b3.log")"
    fi
else
    echo "skip size, literal (Windows and Linux only)"
fi

# The most hello world may be. Windows: 1536, what it is -- a byte more is a regression
# (4096 until NexaC's entry took over __main and the load configuration, and the
# constants went in with the code: three 512-byte blocks fewer).
HELLO_MAX=
[ "$WINDOWS" = 1 ] && HELLO_MAX=1536
if [ "$(uname -s 2>/dev/null)" = Linux ]; then
    glibc=$(getconf GNU_LIBC_VERSION 2>/dev/null | sed -n 's/^glibc 2\.\([0-9]*\).*/\1/p')
    if [ -n "$glibc" ] && [ "$glibc" -ge 34 ]; then
        case "$(uname -m)" in
            x86_64) HELLO_MAX=4608 ;;
            # 16KB pages (see the aarch64 link flags): the code and the data each start a page.
            aarch64) HELLO_MAX=18432 ;;
        esac
    fi
fi
if [ -n "$HELLO_MAX" ]; then
    printf '#include <std/io>
fn main() {
    io.println("Hello, Nexa");
}
' > "$WORK/hello.nxa"
    if "$NEXAC" "$WORK/hello.nxa" -o "$WORK/hello$EXE" > "$WORK/bh.log" 2>&1; then
        size=$(wc -c < "$WORK/hello$EXE" | tr -d ' ')
        out=$("$WORK/hello$EXE" | tr -d "$CR"); rc=$?
        if [ "$size" -gt "$HELLO_MAX" ]; then bad hello "$size bytes, over $HELLO_MAX (the startup code is back?)"
        elif [ "$out" != "Hello, Nexa" ] || [ $rc -ne 0 ]; then bad hello "printed [$out], exit $rc"
        else ok "hello ($size bytes)"; fi
    else
        bad hello "build failed: $(tail -3 "$WORK/bh.log")"
    fi
    # "relro": false: no RELRO, so no page of padding before the data (1,344 bytes).
    if [ "$HELLO_MAX" = 4608 ]; then
        mkdir -p "$WORK/norelro"
        cp "$WORK/hello.nxa" "$WORK/norelro/hello.nxa"
        printf '{\n  "name": "nr",\n  "relro": false\n}\n' > "$WORK/norelro/nexapkg.json"
        if "$NEXAC" "$WORK/norelro/hello.nxa" -o "$WORK/norelro/hello" > "$WORK/bh.log" 2>&1; then
            size=$(wc -c < "$WORK/norelro/hello" | tr -d ' ')
            out=$("$WORK/norelro/hello")
            if [ "$size" -ge 2048 ]; then bad hello_norelro "$size bytes, 2048 or more"
            elif [ "$out" != "Hello, Nexa" ]; then bad hello_norelro "printed [$out]"
            else ok "hello_norelro ($size bytes)"; fi
        else
            bad hello_norelro "build failed: $(tail -3 "$WORK/bh.log")"
        fi
    fi
fi

# Networking. The http client was 15KB on Windows and 34KB on Linux while it put
# requests together as chains of std::string + and substr; a udp program with
# nobody's threads was 20KB on Windows because the sender table's thread_local
# kept it off NexaC's own entry point. Now 11.8KB / 22.1KB and 9.7KB (14KB on
# Linux): the ceilings leave room for a toolchain, not for those to come back.
NET_HTTP_MAX=; NET_UDP_MAX=
[ "$WINDOWS" = 1 ] && { NET_HTTP_MAX=14336; NET_UDP_MAX=12288; }
[ "$HELLO_MAX" = 4608 ] && [ "$WINDOWS" != 1 ] && { NET_HTTP_MAX=26624; NET_UDP_MAX=16384; }
if [ -n "$NET_HTTP_MAX" ]; then
    printf '#include <std/network>\n#include <std/io>\nfn main() {\n    let r = http.get("http://127.0.0.1:1/x");\n    io.println(r.ok());\n}\n' > "$WORK/hget.nxa"
    if "$NEXAC" "$WORK/hget.nxa" -o "$WORK/hget$EXE" > "$WORK/bn.log" 2>&1; then
        size=$(wc -c < "$WORK/hget$EXE" | tr -d ' ')
        if [ "$size" -ge "$NET_HTTP_MAX" ]; then bad http_client "$size bytes, $NET_HTTP_MAX or more"
        else ok "http_client ($size bytes)"; fi
    else
        bad http_client "build failed: $(tail -3 "$WORK/bn.log")"
    fi
    printf '#include <std/network>\n#include <std/io>\nfn main() {\n    let u = udp.open(0);\n    udp.send(u, "127.0.0.1", udp.port(u), "hi");\n    io.println(udp.recv(u), " ", udp.sender(u));\n}\n' > "$WORK/udp.nxa"
    if "$NEXAC" "$WORK/udp.nxa" -o "$WORK/udp$EXE" > "$WORK/bu.log" 2>&1; then
        size=$(wc -c < "$WORK/udp$EXE" | tr -d ' ')
        out=$("$WORK/udp$EXE" | tr -d "$CR")
        if [ "$size" -ge "$NET_UDP_MAX" ]; then bad udp "$size bytes, $NET_UDP_MAX or more"
        elif [ "$out" != "hi 127.0.0.1" ]; then bad udp "printed [$out]"
        else ok "udp ($size bytes)"; fi
    else
        bad udp "build failed: $(tail -3 "$WORK/bu.log")"
    fi
fi

# sort_by and filter on a list of structs: each literal took its struct by value,
# a copy of the struct (and its string) at every call, and each sort carried the
# whole merge sort with a string's move inlined at every step -- 12KB on Windows and
# 20KB on Linux for two of each. Now 9KB / 16KB: a literal that changes nothing gets
# the element by reference, and two calls or more share one sort or filter.
SLICE_FN_MAX=
[ "$WINDOWS" = 1 ] && SLICE_FN_MAX=10240
[ "$HELLO_MAX" = 4608 ] && [ "$WINDOWS" != 1 ] && SLICE_FN_MAX=18432
if [ -n "$SLICE_FN_MAX" ]; then
    printf '#include <std/io>\nstruct Item { name: string; qty: int; }\nfn main() {\n    let n = io.to_int("40");\n    let items: []Item;\n    let i = 0;\n    while (i < n) { items.push(Item { name: "item-" + ((i * 7) %% n), qty: (i * 5) %% 13 }); i += 1; }\n    items.sort_by(fn (a, b) { return a.qty < b.qty; });\n    let low = items.filter(fn (it) { return it.qty < 3; });\n    items.sort_by(fn (a, b) { return a.name < b.name; });\n    let early = items.filter(fn (it) { return it.name < "item-2"; });\n    io.println(items[0].name, " ", items[39].name, " ", len(low), " ", low[0].qty, " ", len(early), " ", items.any(fn (it) { return it.qty == 12; }));\n}\n' > "$WORK/slicefn.nxa"
    if "$NEXAC" "$WORK/slicefn.nxa" -o "$WORK/slicefn$EXE" > "$WORK/bs.log" 2>&1; then
        size=$(wc -c < "$WORK/slicefn$EXE" | tr -d ' ')
        out=$("$WORK/slicefn$EXE" | tr -d "$CR")
        if [ "$size" -ge "$SLICE_FN_MAX" ]; then bad struct_slice_fns "$size bytes, $SLICE_FN_MAX or more"
        elif [ "$out" != "item-0 item-9 10 0 12 true" ]; then bad struct_slice_fns "printed [$out]"
        else ok "struct_slice_fns ($size bytes)"; fi
    else
        bad struct_slice_fns "build failed: $(tail -3 "$WORK/bs.log")"
    fi
fi

# inline_cpp! used to cost a program the exception runtime, RTTI and NexaC's own
# entry point whatever the C++ said: one extern "C" function doubling an int made
# hello world 226KB on Windows. Now only C++ that throws, catches or asks for a
# type pays for it -- and that C++ still catches what it throws.
if [ "$SLIM" = 1 ]; then
    printf '#include <std/io>\n#include <std/inline>\ninline_cpp! {\n#include <cstdio>\nextern "C" int nt_twice(int x) { return x * 2; }\n}\nextern fn nt_twice(x: int): int;\nfn main() {\n    let s = "n=" + nt_twice(21);\n    io.println(s);\n}\n' > "$WORK/icpp.nxa"
    if "$NEXAC" "$WORK/icpp.nxa" -o "$WORK/icpp$EXE" > "$WORK/bi.log" 2>&1; then
        size=$(wc -c < "$WORK/icpp$EXE" | tr -d ' ')
        out=$("$WORK/icpp$EXE" | tr -d "$CR")
        if [ "$size" -ge 32768 ]; then bad inline_cpp "$size bytes, 32KB or more"
        elif [ "$out" != "n=42" ]; then bad inline_cpp "printed [$out]"
        else ok "inline_cpp ($size bytes)"; fi
    else
        bad inline_cpp "build failed: $(tail -3 "$WORK/bi.log")"
    fi
    printf '#include <std/io>\n#include <std/inline>\ninline_cpp! {\n#include <stdexcept>\nextern "C" int nt_safe(int x) {\n    try { if (x < 0) throw std::runtime_error("neg"); return x; }\n    catch (const std::exception&) { return -1; }\n}\n}\nextern fn nt_safe(x: int): int;\nfn main() { io.println("" + nt_safe(-5) + " " + nt_safe(3)); }\n' > "$WORK/icppt.nxa"
    if "$NEXAC" "$WORK/icppt.nxa" -o "$WORK/icppt$EXE" > "$WORK/bi.log" 2>&1; then
        out=$("$WORK/icppt$EXE" | tr -d "$CR")
        if [ "$out" != "-1 3" ]; then bad inline_cpp_throws "printed [$out]"
        else ok "inline_cpp_throws"; fi
    else
        bad inline_cpp_throws "build failed: $(tail -3 "$WORK/bi.log")"
    fi
    # With try/catch/throw of the program's own as well, that C++ used to cost the
    # whole program C++'s exceptions (229KB on Windows, 131KB on Linux): C++ that
    # cannot throw now leaves the program's errors NexaC's own.
    printf '#include <std/io>\n#include <std/inline>\ninline_cpp! { static int nt_twice2(int x) { return x * 2; } }\nfn check(n: int): int { if (n < 0) { throw "neg " + n; } return n; }\nfn main() {\n    let t = 0;\n    inline_cpp! { t = nt_twice2(21); }\n    try { io.println(check(t)); io.println(check(-t)); } catch (e) { io.println("caught ", e); }\n}\n' > "$WORK/icpptry.nxa"
    if "$NEXAC" "$WORK/icpptry.nxa" -o "$WORK/icpptry$EXE" > "$WORK/bi.log" 2>&1; then
        size=$(wc -c < "$WORK/icpptry$EXE" | tr -d ' ')
        out=$("$WORK/icpptry$EXE" | tr -d "$CR" | tr '\n' '|')
        if [ "$size" -ge 32768 ]; then bad inline_cpp_try "$size bytes, 32KB or more"
        elif [ "$out" != "42|caught neg -42|" ]; then bad inline_cpp_try "printed [$out]"
        else ok "inline_cpp_try ($size bytes)"; fi
    else
        bad inline_cpp_try "build failed: $(tail -3 "$WORK/bi.log")"
    fi
    # A standard header kept a program off NexaC's own entry point as if it were a
    # library's: hello world with #include <cstring> was 13.8KB on Windows, 14.4KB
    # on Linux. Only a header of the program's own or a library's does that now.
    printf '#include <std/io>\n#include <cstring>\nfn main() {\n    io.println("hi");\n}\n' > "$WORK/hdr.nxa"
    if "$NEXAC" "$WORK/hdr.nxa" -o "$WORK/hdr$EXE" > "$WORK/bi.log" 2>&1; then
        size=$(wc -c < "$WORK/hdr$EXE" | tr -d ' ')
        if [ "$size" -ge 10240 ]; then bad std_header "$size bytes, 10KB or more"
        else ok "std_header ($size bytes)"; fi
    else
        bad std_header "build failed: $(tail -3 "$WORK/bi.log")"
    fi
fi

cat > "$WORK/value.nxa" <<'EOF'
#include <std/io>
fn load(): Result[string] { return err("no such file"); }
fn main() {
    io.println("before");
    let s = load().value();
    io.println("after " + s);
}
EOF
if "$NEXAC" "$WORK/value.nxa" -o "$WORK/value$EXE" >"$WORK/b4.log" 2>&1; then
    "$WORK/value$EXE" >"$WORK/v.out" 2>"$WORK/v.err" </dev/null
    code=$?
    out=$(tr -d "$CR" < "$WORK/v.out")
    if [ "$code" -ne 0 ] && [ "$out" = "before" ] && grep -q "no such file" "$WORK/v.err"; then
        ok value
    else
        bad value "exit $code, stdout [$out], stderr [$(cat "$WORK/v.err")]"
    fi
else
    bad value "build failed: $(tail -3 "$WORK/b4.log")"
fi

cat > "$WORK/catch.nxa" <<'EOF'
#include <std/io>
fn load(): Result[string] { return err("no such file"); }
fn main() {
    try {
        let s = load().value();
        io.println("after " + s);
    } catch (e) {
        io.println("caught: " + e);
    }
}
EOF
if "$NEXAC" "$WORK/catch.nxa" -o "$WORK/catch$EXE" >"$WORK/b5.log" 2>&1; then
    out=$("$WORK/catch$EXE" </dev/null 2>&1 | tr -d "$CR")
    if [ "$out" = "caught: no such file" ]; then ok catch; else bad catch "printed [$out]"; fi
else
    bad catch "build failed: $(tail -3 "$WORK/b5.log")"
fi

cat > "$WORK/uncaught.nxa" <<'EOF'
#include <std/io>
fn main() {
    let s = "a";
    try {
        s += "b";
        io.println(s);
    } catch (e) {
        io.println(e);
    }
    throw "boom: " + s;
}
EOF
# The same with C++ of its own in the program, which keeps the stock runtime.
cat > "$WORK/uncaught_cpp.nxa" <<'EOF'
#include <std/io>
#include <std/inline>
fn main() {
    let s = "ab";
    inline_cpp! {
        (void)0;
    }
    io.println(s);
    throw "boom: " + s;
}
EOF

# check NAME SOURCE [ENV=VALUE] [flags...]: built that way, an uncaught throw keeps
# the program's output ("ab"), names what was thrown and exits non-zero.
check_uncaught() {
    name=$1; src=$2; shift 2
    envset=""
    case "${1:-}" in *=*) envset=$1; shift ;; esac
    exe="$WORK/$name$EXE"
    if env $envset "$NEXAC" "$src" "$@" -o "$exe" >"$WORK/$name.log" 2>&1; then
        "$exe" >"$WORK/$name.out" 2>"$WORK/$name.err" </dev/null
        code=$?
        out=$(tr -d "$CR" < "$WORK/$name.out")
        if [ "$code" -ne 0 ] && [ "$out" = "ab" ] && grep -q "Uncaught error: boom: ab" "$WORK/$name.err"; then
            ok "$name"
        else
            bad "$name" "exit $code, stdout [$out], stderr [$(head -3 "$WORK/$name.err")]"
        fi
    else
        bad "$name" "build failed: $(tail -3 "$WORK/$name.log")"
    fi
}

check_uncaught uncaught "$WORK/uncaught.nxa"
check_uncaught uncaught_stock "$WORK/uncaught.nxa" NEXA_NO_SLIM=1
check_uncaught uncaught_debug "$WORK/uncaught.nxa" NEXA_NO_SLIM= --debug
check_uncaught uncaught_inline_cpp "$WORK/uncaught_cpp.nxa"
rm -f "$WORK"/*.debug.cpp 2>/dev/null

if [ "$SLIM" = 1 ] && [ -f "$WORK/uncaught$EXE" ]; then
    size=$(wc -c < "$WORK/uncaught$EXE" | tr -d ' ')
    if [ "$size" -lt 16384 ]; then ok "uncaught_size ($size bytes)"; else bad uncaught_size "$size bytes, over 16KB"; fi
fi

# std/ui's two fonts and std/gfx3d's SPIR-V are baked in DEFLATEd. Raw, they
# were 94KB and 54KB of every ui and every 3D program: a button was 165KB on
# Windows, one cube 141KB. Built here and not run, since both open a window.
# The cube was 98KB until the Vulkan scene renderer gfx3d never called
# (offscreen target, shadow map, eleven shaders) went: 61KB.
size_guard() {
    name=$1; limit=$2; src=$3
    if "$NEXAC" "$src" -o "$WORK/$name$EXE" > "$WORK/$name.log" 2>&1; then
        size=$(wc -c < "$WORK/$name$EXE" | tr -d ' ')
        if [ "$size" -ge "$limit" ]; then bad "$name" "$size bytes, $limit or more"
        else ok "$name ($size bytes)"; fi
    else
        bad "$name" "build failed: $(tail -3 "$WORK/$name.log")"
    fi
}
if [ "$WINDOWS" = 1 ]; then
    printf '#include <std/ui>\nfn main() {\n    if (ui.open("u", 200, 100) == 0) { return; }\n    while (!gfx.closed()) {\n        gfx.poll();\n        ui.background();\n        if (ui.button(10, 10, 80, 24, "OK")) { break; }\n        gfx.present();\n    }\n}\n' > "$WORK/ui_button.nxa"
    size_guard ui_button 114688 "$WORK/ui_button.nxa"
    printf '#include <std/gfx3d>\nfn main() {\n    if (gfx3d.open("c", 200, 100) != 1) { return; }\n    while (gfx3d.closed() != 1) {\n        gfx3d.poll();\n        gfx3d.clear(0, 0, 0);\n        gfx3d.cube(0.0, 0.0, 0.0, 1.0, 200, 80, 40);\n        gfx3d.present();\n    }\n}\n' > "$WORK/gfx3d_cube.nxa"
    size_guard gfx3d_cube 73728 "$WORK/gfx3d_cube.nxa"
    # gfx.threads: the pool and its loops are ~7KB, and its one thread starter
    # keeps the slim entry (NexaC.cpp), which a CreateThread used to lose: 34KB.
    printf '#include <std/gfx>\nfn main() {\n    gfx.open("g", 320, 200, 1);\n    gfx.threads(1);\n    while (gfx.closed() != 1) {\n        gfx.poll();\n        gfx.clear(0, 0, 0);\n        gfx.fill_circle(160, 100, 80, 255, 255, 255);\n        gfx.present();\n    }\n}\n' > "$WORK/gfx_threads.nxa"
    size_guard gfx_threads 32768 "$WORK/gfx_threads.nxa"
fi
# On Linux a window speaks X11 through NexaC's own client rather than a static
# libX11 baked in: a window that draws was 1.1MB, the ui button 1.2MB.
if [ "$(uname -s 2>/dev/null)" = Linux ]; then
    printf '#include <std/gfx>\nfn main() {\n    gfx.open("g", 8, 8, 4);\n    while (gfx.closed() != 1) {\n        gfx.poll();\n        gfx.clear(0, 0, 0);\n        gfx.plot(1, 1, 255, 255, 255);\n        gfx.present();\n    }\n}\n' > "$WORK/gfx_window.nxa"
    size_guard gfx_window 49152 "$WORK/gfx_window.nxa"
    printf '#include <std/gfx>\nfn main() {\n    gfx.open("g", 320, 200, 1);\n    gfx.threads(1);\n    while (gfx.closed() != 1) {\n        gfx.poll();\n        gfx.clear(0, 0, 0);\n        gfx.fill_circle(160, 100, 80, 255, 255, 255);\n        gfx.present();\n    }\n}\n' > "$WORK/gfx_threads.nxa"
    size_guard gfx_threads 57344 "$WORK/gfx_threads.nxa"
    printf '#include <std/ui>\nfn main() {\n    if (ui.open("u", 200, 100) == 0) { return; }\n    while (!gfx.closed()) {\n        gfx.poll();\n        ui.background();\n        if (ui.button(10, 10, 80, 24, "OK")) { break; }\n        gfx.present();\n    }\n}\n' > "$WORK/ui_button.nxa"
    size_guard ui_button 147456 "$WORK/ui_button.nxa"
fi
# os.maximizeconsolewindow: ShowWindow on Windows; on Linux the xterm escape and
# hand-written X11, Wayland (wlroots) and D-Bus (KWin) requests, no client
# library: 17.9KB on x86-64. Built, not run -- run, it would maximize the
# terminal the suite is in.
printf '#include <std/os>\n#include <std/io>\nfn main() {\n    os.maximizeconsolewindow();\n    io.println("hi");\n}\n' > "$WORK/maximize.nxa"
if [ "$WINDOWS" = 1 ]; then size_guard maximize 8192 "$WORK/maximize.nxa"
elif [ "$(uname -s 2>/dev/null)" = Linux ]; then size_guard maximize 20480 "$WORK/maximize.nxa"
fi
# os.grepkeys: _getch on Windows; on Linux a key mode of its own and the escape
# sequences decoded to the Windows names: 9.8KB on x86-64. Built, not run.
printf '#include <std/os>\n#include <std/io>\nfn main() {\n    let k: string = os.grepkeys();\n    io.println(k);\n}\n' > "$WORK/grepkeys.nxa"
if [ "$WINDOWS" = 1 ]; then size_guard grepkeys 8192 "$WORK/grepkeys.nxa"
elif [ "$(uname -s 2>/dev/null)" = Linux ]; then size_guard grepkeys 16384 "$WORK/grepkeys.nxa"
fi

# os.local_ip: one UDP socket connected (nothing is sent) and its own address
# read back, formatted by hand: 6.0KB on Windows, 5.5KB on x86-64 Linux.
printf '#include <std/os>\n#include <std/io>\nfn main() {\n    io.println(os.local_ip());\n}\n' > "$WORK/local_ip.nxa"
if [ "$WINDOWS" = 1 ] || [ "$(uname -s 2>/dev/null)" = Linux ]; then size_guard local_ip 8192 "$WORK/local_ip.nxa"; fi
# upnp: SSDP discovery, the device description and SOAP over fixed buffers,
# no XML or HTTP library: a tcp server plus upnp.forward was 11.8KB on Windows
# (std::string had made it 24KB). Built, not run -- run, it would ask the
# router on this network for a port.
printf '#include <std/network>\nfn main() {\n    let s = tcp.listen(7777);\n    upnp.forward(7777);\n    tcp.close(s);\n}\n' > "$WORK/upnp.nxa"
if [ "$WINDOWS" = 1 ]; then size_guard upnp 16384 "$WORK/upnp.nxa"
elif [ "$(uname -s 2>/dev/null)" = Linux ]; then size_guard upnp 24576 "$WORK/upnp.nxa"
fi
# musl: a static program on an installed x86_64-linux / arm64-linux target --
# what nexapkg.json "libc": "musl" builds. Hello world is musl's startup, puts
# and the exit flush and nothing else: 3,820 bytes on x86-64 (4,880 before the
# section headers were dropped and musl built -Oz; 3,712 with "relro": false),
# 5,388 on arm64. The
# everyday program cannot throw, so it links libc++abi without exceptions and
# no unwinder: 97.9KB on x86-64 (it was 132.7KB), 99.6KB on arm64, with the
# 0.1.18 additions (93.9KB / 96.4KB before them). Skipped
# where the target is not installed or no clang here can build it.
for T in x86_64-linux arm64-linux; do
    "$NEXAC" nexapkg target list 2>/dev/null | grep -q "^  $T " || { echo "skip musl_$T: not installed"; continue; }
    case $T in x86_64-linux) hl=4096; el=102400 ;; *) hl=6144; el=106496 ;; esac
    if ! "$NEXAC" "$WORK/hello.nxa" --target $T -o "$WORK/m-hello" > "$WORK/m.log" 2>&1; then
        if grep -q 'needs clang' "$WORK/m.log"; then echo "skip musl_$T: no clang here can build it"; continue; fi
        bad "musl_hello_$T" "build failed: $(tail -3 "$WORK/m.log")"; continue
    fi
    size=$(wc -c < "$WORK/m-hello" | tr -d ' ')
    if [ "$size" -lt "$hl" ]; then ok "musl_hello_$T ($size bytes)"; else bad "musl_hello_$T" "$size bytes, $hl or more"; fi
    # e_shnum (bytes 60-61 of a 64-bit ELF): no section headers left.
    if [ "$(od -A n -t u2 -j 60 -N 2 "$WORK/m-hello" | tr -d ' ')" = 0 ]; then ok "musl_no_sections_$T"
    else bad "musl_no_sections_$T" "the section headers are still there"; fi
    if "$NEXAC" "$WORK/every.nxa" --target $T -o "$WORK/m-every" > "$WORK/m.log" 2>&1; then
        size=$(wc -c < "$WORK/m-every" | tr -d ' ')
        if [ "$size" -lt "$el" ]; then ok "musl_every_$T ($size bytes)"; else bad "musl_every_$T" "$size bytes, $el or more"; fi
    else
        bad "musl_every_$T" "build failed: $(tail -3 "$WORK/m.log")"
    fi
done

echo
echo "$PASS passed, $FAIL failed"
[ "$FAIL" -eq 0 ]
