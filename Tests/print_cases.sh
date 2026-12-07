#!/bin/sh
# What io.print / io.println write, byte for byte, where a .expected file cannot
# say it: a string with a NUL in it is written whole ("a\0b" is three characters;
# printing stopped at the \0 once), in every way a string reaches a print.
#
# Usage: Tests/print_cases.sh [path-to-NexaC]     (run from the repo root)

set -u

NEXAC="${1:-./NexaC}"
case "$NEXAC" in
    /*|[A-Za-z]:*) ;;
    *) NEXAC="$(pwd)/$NEXAC" ;;
esac
WORK=$(mktemp -d 2>/dev/null || mktemp -d -t nexaprint)
trap 'rm -rf "$WORK"' EXIT

cat > "$WORK/zero.nxa" <<'NXA'
#include <std/io>

fn main() {
    let s = "a\0b";
    io.println(s);
    io.print(s);
    io.println("|", s, "|");
    io.println(s + "c");
}
NXA
if ! "$NEXAC" "$WORK/zero.nxa" -o "$WORK/zero" >"$WORK/build.log" 2>&1; then
    echo "FAIL print: build failed"; tail -3 "$WORK/build.log"; exit 1
fi
EXE="$WORK/zero"
[ -f "$EXE.exe" ] && EXE="$EXE.exe"
got=$("$EXE" | tr -d '\r' | od -An -c | tr -s ' \n' ' ')
want=' a \0 b \n a \0 b | a \0 b | \n a \0 b c \n '
if [ "$got" = "$want" ]; then
    echo "print ok"
else
    echo "FAIL print: a string with a NUL was not written whole"
    echo "  want:$want"
    echo "  got: $got"
    exit 1
fi

# A line of arguments printf can take together goes out as one printf: text, numbers and
# chars, with a % in the text doubled and a literal number written as its digits. A call
# still prints in its place (what it prints comes after the arguments before it), a bool
# and a string variable still print by themselves, and stderr gets the same.
cat > "$WORK/merge.nxa" <<'NXA'
#include <std/io>

fn noisy(): int {
    io.print("[n]");
    return 5;
}

fn main() {
    let n: int = 3;
    let f: float = 1.5;
    let c: char = 'z';
    let b: bool = true;
    let s = "bob";
    io.println("x: ", n, " y: ", f * 2.0, " c: ", c, " 100% ", 0x1F, " ", b);
    io.println("a: ", noisy(), " b: ", n);
    io.println(7, " apples ", s, " ", n - 10);
    io.print("p", n);
    io.println("");
    io.eprintln("e ", n, " ", f);
}
NXA
if ! "$NEXAC" "$WORK/merge.nxa" -o "$WORK/merge" >"$WORK/build.log" 2>&1; then
    echo "FAIL print merge: build failed"; tail -3 "$WORK/build.log"; exit 1
fi
EXE="$WORK/merge"
[ -f "$EXE.exe" ] && EXE="$EXE.exe"
got=$("$EXE" 2>"$WORK/err.txt" | tr -d '\r')
want='x: 3 y: 3 c: z 100% 31 true
a: [n]5 b: 3
7 apples bob -7
p3'
gerr=$(tr -d '\r' < "$WORK/err.txt")
if [ "$got" != "$want" ] || [ "$gerr" != "e 3 1.5" ]; then
    echo "FAIL print merge: printed"
    echo "$got"; echo "stderr: $gerr"
    exit 1
fi
"$NEXAC" "$WORK/merge.nxa" --source "$WORK/merge.cpp" >/dev/null 2>&1
if ! grep -q 'printf("x: %d y: %g c: %c 100%% 31 ", ' "$WORK/merge.cpp"; then
    echo "FAIL print merge: the first line is not one printf"; grep -n 'x: ' "$WORK/merge.cpp"; exit 1
fi
echo "print merge ok"
