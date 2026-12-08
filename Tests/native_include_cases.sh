#!/bin/sh
# C and C++ files in a Nexa program: #include "lib.h" with lib.c beside it, a
# header-only C library, #include "lib.c" on its own; and for C++ the same with
# lib.hpp and lib.cpp, #include "lib.cpp", and a header that throws.
#
# The program is C++, and C is not C++: before this, a C header's code was
# compiled as C++ (malloc without a cast, restrict, designated initializers in
# any order and a parameter called "new" are all errors there), and its
# functions were called by their C++-mangled names, so a function in lib.c was
# never found at the link. Now C is compiled as C and the program sees its
# declarations under extern "C".
#
#   sh Tests/native_include_cases.sh [path-to-NexaC]

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM
cd "$WORK"

fails=0
pass() { echo "ok $1"; }
fail() { echo "FAIL $1"; shift; for l in "$@"; do echo "  $l"; done; fails=$((fails + 1)); }
# The program's output, without NexaC's own lines.
run() { "$NEXAC" "$1" -r 2>&1 | grep -v '^\[Nexa\] \(Parsing\|Transpiling\|Compiling\|Build succ\)' | tr -d '\r' | tr '\n' ' '; }

# ---- a header and its .c --------------------------------------------------------
printf 'int add_c(int a, int b);\nconst char* who(void);\n' > clib.h
cat > clib.c <<'EOF'
#include <stdlib.h>
#include "clib.h"
static int helper(int x) { return x; }
int add_c(int a, int b) { int* p = malloc(sizeof *p); *p = helper(a) + b; int r = *p; free(p); return r; }
const char* who(void) { return "c"; }
EOF
printf '#include <std/io>\n#include "clib.h"\nfn main() {\n    io.println(add_c(2, 3));\n    io.println(who());\n}\n' > pair.nxa
out=$(run pair.nxa)
if [ "$out" = "5 c " ]; then pass "a header and its .c: compiled as C, called by its C name"
else fail "header and .c" "$out"; fi

# ---- a header-only C library ------------------------------------------------------
cat > single.h <<'EOF'
#ifndef SINGLE_H
#define SINGLE_H
#include <stdlib.h>
#define TWICE(x) ((x) * 2)
typedef struct { int x, y; } Pt;
enum Color { RED, GREEN = 5 };
static const int LIMIT = 10;
static Pt mk(int x, int y) { Pt p = { .y = y, .x = x }; return p; }
static inline int sum(const int* restrict a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
static int* buf(int n) { int* p = malloc(n * sizeof *p); for (int i = 0; i < n; i++) p[i] = i; return p; }
static int abs(int new) { return new < 0 ? -new : new; }
#endif
EOF
printf '#include <std/io>\n#include "single.h"\nfn main() {\n    let p: Pt = mk(1, 2);\n    io.println(p.y);\n    io.println(sum(buf(5), 5));\n    io.println(TWICE(LIMIT) + GREEN);\n    io.println(abs(-7));\n}\n' > single.nxa
out=$(run single.nxa)
if [ "$out" = "2 10 25 7 " ]; then pass "a header-only C library: restrict, designated initializers, a parameter called new"
else fail "header-only C" "$out"; fi

# The same header from two Nexa files: declared, and its functions compiled, once.
printf '#include "single.h"\nfn seven(): int {\n    return abs(-7);\n}\n' > util.nxa
printf '#include <std/io>\n#include "single.h"\n#include "util.nxa"\nfn main() {\n    io.println(util.seven() + LIMIT);\n}\n' > twice.nxa
out=$(run twice.nxa)
if [ "$out" = "17 " ]; then pass "one C header included from two Nexa files"
else fail "header twice" "$out"; fi

# ---- a .c on its own ---------------------------------------------------------------
cat > solo.c <<'EOF'
#include <stdio.h>
typedef struct Vec { double x, y; } Vec;
static double sq(double v) { return v * v; }
double len2(Vec v) { return sq(v.x) + sq(v.y); }
int calls = 0;
void hello(const char* restrict name) { calls++; printf("hi %s\n", name); fflush(stdout); }
Vec mkv(double x, double y) { Vec v = { x, y }; return v; }
EOF
printf '#include <std/io>\n#include "solo.c"\nfn main() {\n    hello("nexa");\n    let v: Vec = mkv(3.0, 4.0);\n    io.println(len2(v));\n    io.println(calls);\n}\n' > solo.nxa
out=$(run solo.nxa)
if [ "$out" = "hi nexa 25 1 " ]; then pass "#include \"solo.c\": its functions, types and globals"
else fail "bare .c" "$out"; fi

# A C file's own main: called by the file's name.
mkdir cmain && cat > cmain/main.c <<'EOF'
#include <stdio.h>
int main(void) { printf("Hi\n"); fflush(stdout); return 0; }
EOF
printf '#include "main.c"\n\nfn main(): void {\n    main.main();\n}\n' > cmain/thing.nxa
out=$(run cmain/thing.nxa)
if [ "$out" = "Hi " ]; then pass "a C file's own main, called as main.main()"
else fail "C main" "$out"; fi
cat > cmain/game.c <<'EOF'
int main(int argc, char** argv) { return argc * 10; }
EOF
printf '#include <std/io>\n#include "game.c"\nfn main() {\n    io.println(game.main(4, null));\n}\n' > cmain/args.nxa
out=$(run cmain/args.nxa)
if [ "$out" = "40 " ]; then pass "a C main with argc and argv, called as game.main(4, null)"
else fail "C main args" "$out"; fi
printf '#include "game.c"\n' > cmain/nomain.nxa
out=$("$NEXAC" cmain/nomain.nxa -o cmain/nomain 2>&1)
if echo "$out" | grep -q "game.main()"; then pass "no fn main beside a C main: says how to call it"
else fail "no fn main" "$out"; fi

# ---- what is not C is left as it was ------------------------------------------------
printf 'namespace m { inline int tw(int x) { return x * 2; } }\n' > cpp.h
printf '#ifdef __cplusplus\nextern "C" {\n#endif\nint both(void);\n#ifdef __cplusplus\n}\n#endif\n' > both.h
printf 'int both(void) { return 9; }\n' > both.c
printf '#include <std/io>\n#include "cpp.h"\n#include "both.h"\nfn main() {\n    io.println(m::tw(4) + both());\n}\n' > mixed.nxa
"$NEXAC" mixed.nxa --source mixed.cpp >/dev/null 2>&1
out=$(run mixed.nxa)
if [ "$out" = "17 " ] && grep -q '#include ".*cpp.h"' mixed.cpp && grep -q '#include ".*both.h"' mixed.cpp
then pass "a C++ header, and one written for both, are included as they are (both.c still compiled)"
else fail "C++ headers" "$out" "$(grep -n include mixed.cpp | head -5)"; fi

# ---- C++: a header and its .cpp -----------------------------------------------------
cat > shapes.hpp <<'EOF'
#pragma once
#include <string>
namespace geo {
class Rect {
public:
    Rect(int w, int h);
    int area() const;
    std::string describe() const;
private:
    int w_, h_;
};
Rect make_rect(int w, int h);
int safe_div(int a, int b);
}
EOF
cat > shapes.cpp <<'EOF'
#include "shapes.hpp"
#include <stdexcept>
namespace geo {
Rect::Rect(int w, int h) : w_(w), h_(h) {}
int Rect::area() const { return w_ * h_; }
std::string Rect::describe() const { return std::to_string(w_) + "x" + std::to_string(h_); }
Rect make_rect(int w, int h) { return Rect(w, h); }
static int div_or_throw(int a, int b) { if (b == 0) throw std::runtime_error("zero"); return a / b; }
int safe_div(int a, int b) { try { return div_or_throw(a, b); } catch (const std::exception&) { return -1; } }
}
EOF
printf '#include <std/io>\n#include "shapes.hpp"\nfn main() {\n    let r: geo::Rect = geo::make_rect(3, 4);\n    io.println(r.area());\n    io.println(r.describe());\n    io.println(geo::safe_div(9, 3), " ", geo::safe_div(1, 0));\n}\n' > shapes.nxa
out=$(run shapes.nxa)
if [ "$out" = "12 3x4 3 -1 " ]; then pass "C++: a header and its .cpp (a class, a namespace, an exception caught inside)"
else fail "C++ pair" "$out"; fi
sed 's/"shapes.hpp"/"shapes.cpp"/' shapes.nxa > shapes_cpp.nxa
out=$(run shapes_cpp.nxa)
if [ "$out" = "12 3x4 3 -1 " ]; then pass "C++: #include \"shapes.cpp\" with its header beside it"
else fail "C++ include .cpp" "$out"; fi

printf '#include <vector>\nint total(int n) { std::vector<int> v; for (int i = 1; i <= n; i++) v.push_back(i); int s = 0; for (int x : v) s += x; return s; }\n' > total.cpp
printf '#include <std/io>\n#include "total.cpp"\nfn main() {\n    io.println(total(10));\n}\n' > total.nxa
out=$(run total.nxa)
if [ "$out" = "55 " ]; then pass "C++: a .cpp on its own"
else fail "C++ .cpp alone" "$out"; fi

# Declarations that read as C, made by a .cpp: C++'s, called by C++ names.
printf 'int mul(int a, int b);\n' > mul.h
printf '#include "mul.h"\nint mul(int a, int b) { return a * b; }\n' > mul.cpp
printf '#include <std/io>\n#include "mul.h"\nfn main() {\n    io.println(mul(6, 7));\n}\n' > mul.nxa
out=$(run mul.nxa)
if [ "$out" = "42 " ]; then pass "C++: a plain .h whose functions are in a .cpp"
else fail "C++ plain .h" "$out"; fi

# A header that throws and casts: the program is built with exceptions and RTTI.
cat > thr.hpp <<'EOF'
#include <stdexcept>
struct Base { virtual ~Base() {} };
struct Kid : Base {};
inline int checked(int x) { if (x < 0) throw std::runtime_error("negative"); return x; }
inline int safe(int x) { try { return checked(x); } catch (const std::exception&) { return -1; } }
inline int is_kid() { Kid k; Base* b = &k; return dynamic_cast<Kid*>(b) ? 1 : 0; }
EOF
printf '#include <std/io>\n#include "thr.hpp"\nfn main() {\n    io.println(safe(-5), " ", safe(4), " ", is_kid());\n}\n' > thr.nxa
out=$(run thr.nxa)
if [ "$out" = "-1 4 1 " ]; then pass "C++: a header with throw, try and dynamic_cast"
else fail "C++ exceptions" "$out"; fi

# ---- errors --------------------------------------------------------------------------
printf 'int broken(void) { return }\n' > bad.c
printf '#include <std/io>\n#include "bad.c"\nfn main() {\n    io.println(broken());\n}\n' > bad.nxa
out=$("$NEXAC" bad.nxa -o bad 2>&1); rc=$?
if [ "$rc" -ne 0 ] && echo "$out" | grep -q "bad.c did not compile as C"; then pass "a C file that does not compile: named"
else fail "bad C" "exit $rc" "$out"; fi

# ---- NexaC build ----------------------------------------------------------------------
mkdir proj && cp clib.h clib.c proj/ && cp pair.nxa proj/main.nxa
(
    cd proj
    "$NEXAC" init >/dev/null 2>&1
    "$NEXAC" build >/dev/null 2>&1
    sed 's/\*p = helper(a) + b;/*p = helper(a) + b + 100;/' clib.c > clib.c.new && mv clib.c.new clib.c
    "$NEXAC" build >/dev/null 2>&1
)
exe=$(find proj -maxdepth 1 -type f \( -name main.exe -o -name main \) | head -1)
out=$("$exe" 2>&1 | tr -d '\r' | tr '\n' ' ')
if [ "$out" = "105 c " ]; then pass "NexaC build rebuilds when a .c changes"
else fail "rebuild" "$out"; fi

echo
if [ "$fails" -eq 0 ]; then
    echo "native_include_cases: all passed"
    exit 0
fi
echo "native_include_cases: $fails failed"
exit 1
