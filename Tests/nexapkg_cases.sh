#!/bin/sh
# nexapkg: what a project's packages go through, end to end, with no network.
#
# The git packages are repositories made here and reached through file://, so
# every step a real one takes (the cache mirror, tags, the lock) is exercised.
# HOME is pointed into the work folder: the git cache is ~/.nexa/cache/git.
#
#   - a program in src/ finds the project's packages (.nexa/packages at the root)
#   - a local package is kept relative in nexapkg.json, and its own
#     nexapkg.json dependencies are installed with it
#   - "add" installs at once, and is undone when the source cannot be fetched,
#     with git's own words on why
#   - "NexaC build" installs what is missing, at the locked commit even after
#     the tag has moved; "update" moves the lock
#   - a file deleted from a local package is gone from its install
#   - outdated, list, clean, and an install from the cache with the repo gone
#
# Usage: Tests/nexapkg_cases.sh [path-to-NexaC]

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")
if ! git --version >/dev/null 2>&1; then
    echo "nexapkg_cases: skipped (no git)"
    exit 0
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM
export HOME="$WORK/home" USERPROFILE="$WORK/home"
export GIT_CONFIG_GLOBAL="$WORK/gitconfig"
mkdir -p "$HOME"
git config --global user.email nexa@example.invalid
git config --global user.name nexa
git config --global init.defaultBranch main
git config --global core.autocrlf false

fails=0
pass() { echo "ok $1"; }
fail() { echo "FAIL $1"; shift; for l in "$@"; do echo "  $l"; done; fails=$((fails + 1)); }
pkg() { "$NEXAC" nexapkg "$@"; }
# The program "NexaC build" made, wherever and whatever it is called.
runapp() {
    f=$(find . -maxdepth 2 -type f \( -name 'main.exe' -o -name 'main' \) | head -1)
    [ -n "$f" ] && "$f"
}

cd "$WORK"
mkdir repo && (cd repo && git init -q &&
    printf 'fn shout(s: string): string {\n    return s + "!";\n}\n' > loud.nxa &&
    git add . && git commit -qm one && git tag v1.0.0)
mkdir -p libs/base libs/greet app/src
printf 'fn base_word(): string {\n    return "hello";\n}\n' > libs/base/base.nxa
printf '#include <base/base>\nfn greet(n: string): string {\n    return base_word() + " " + n;\n}\n' > libs/greet/greet.nxa
printf '{\n  "name": "greet",\n  "dependencies": {\n    "base": "file:../base"\n  }\n}\n' > libs/greet/nexapkg.json
printf 'old\n' > libs/greet/old.txt
printf '#include <std/io>\n#include <greet/greet>\n#include <loud/loud>\nfn main() {\n    io.println(shout(greet("nexa")));\n}\n' > app/src/main.nxa
cd app
"$NEXAC" init . >/dev/null 2>&1

# ---- add -----------------------------------------------------------------------
out=$(pkg add ../libs/greet 2>&1)
if grep -q '"greet": "file:../libs/greet"' nexapkg.json && [ -f .nexa/packages/greet/greet.nxa ] &&
   [ -f .nexa/packages/base/base.nxa ]; then pass "add local: relative, installed with its own dependency"
else fail "add local" "$out" "$(cat nexapkg.json)"; fi

out=$(pkg add "file://$WORK/repo@v1.0.0" as loud 2>&1)
if grep -q '"loud": "file://' nexapkg.json && [ -f .nexa/packages/loud/loud.nxa ] && grep -q '"commit"' nexapkg.lock
then pass "add git (file://, a tag, as a name): installed and locked"
else fail "add git" "$out" "$(cat nexapkg.json)"; fi
c1=$(sed -n 's/.*"commit": "\([0-9a-f]*\)".*/\1/p' nexapkg.lock)

out=$(pkg add "file://$WORK/nope" as nope 2>&1); rc=$?
if [ "$rc" -ne 0 ] && ! grep -q nope nexapkg.json && echo "$out" | grep -q "git: "
then pass "add of what cannot be fetched: not kept, git says why"
else fail "add bad source" "exit $rc" "$out"; fi

# ---- build ---------------------------------------------------------------------
rm -rf .nexa/packages
out=$("$NEXAC" build 2>&1)
if [ "$(runapp)" = "hello nexa!" ]; then pass "build from src/: installs what is missing, finds the packages"
else fail "build" "$out"; fi

rm ../libs/greet/old.txt
pkg install >/dev/null 2>&1
if [ ! -e .nexa/packages/greet/old.txt ]; then pass "a file deleted from a local package is gone"
else fail "stale file" "$(ls .nexa/packages/greet)"; fi

# ---- the lock ------------------------------------------------------------------
(cd ../repo && printf 'fn shout(s: string): string {\n    return s + "!!";\n}\n' > loud.nxa &&
    git commit -qam two && git tag -f v1.0.0 >/dev/null && git tag v1.2.0)
rm -rf .nexa/packages
out=$("$NEXAC" build 2>&1)
if [ "$(runapp)" = "hello nexa!" ]; then pass "a moved tag: the locked commit is what installs"
else fail "lock holds" "$out" "$(runapp)"; fi

out=$(pkg outdated 2>&1)
if echo "$out" | grep -q "update with: nexapkg update loud" && echo "$out" | grep -q "newer version v1.2.0"
then pass "outdated: a newer commit and a newer version tag"
else fail "outdated" "$out"; fi

pkg update loud >/dev/null 2>&1
"$NEXAC" build >/dev/null 2>&1
c2=$(sed -n 's/.*"commit": "\([0-9a-f]*\)".*/\1/p' nexapkg.lock)
if [ "$(runapp)" = "hello nexa!!" ] && [ "$c1" != "$c2" ]; then pass "update moves the lock"
else fail "update" "$(runapp)" "$c1 $c2"; fi

out=$(pkg list 2>&1)
if echo "$out" | grep -q "^    base <- " && echo "$out" | grep -q "loud <- .*\[${c2%"${c2#???????}"}\]"
then pass "list: what a package brought in, under it; the locked commit"
else fail "list" "$out"; fi

# ---- the cache -----------------------------------------------------------------
mv ../repo ../repo.gone
rm -rf .nexa/packages
out=$(pkg install 2>&1); rc=$?
mv ../repo.gone ../repo
if [ "$rc" -eq 0 ] && [ -f .nexa/packages/loud/loud.nxa ]; then pass "the repository gone: installed from the cache"
else fail "cache" "exit $rc" "$out"; fi

# ---- clean ---------------------------------------------------------------------
pkg clean >/dev/null 2>&1
if [ ! -e .nexa/packages ] && [ ! -e .nexa/build ] && [ -d "$HOME/.nexa/cache/git" ]; then
    pass "clean: packages and build records, the cache kept"
else fail "clean" "$(ls -a .nexa "$HOME/.nexa/cache" 2>&1)"; fi
pkg clean --cache >/dev/null 2>&1
if [ ! -e "$HOME/.nexa/cache/git" ]; then pass "clean --cache"; else fail "clean --cache"; fi

echo
if [ "$fails" -eq 0 ]; then
    echo "nexapkg_cases: all passed"
    exit 0
fi
echo "nexapkg_cases: $fails failed"
exit 1
