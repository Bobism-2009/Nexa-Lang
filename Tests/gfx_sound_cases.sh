#!/bin/sh
# Cover for the gfx sound engine (BOB-39): gfx.sound, gfx.play, gfx.loop,
# gfx.stop, gfx.volume.
#
# Two halves, both headless -- nothing here opens a window or needs a display,
# and nothing here needs an audio device either.
#
#   codegen   Which call each gfx.* form reaches and what NexaC fills in for
#             the arguments left off: the default volume, gfx.stop()'s "every
#             voice", and which of gfx.play and gfx.loop sets the loop bit.
#             These are decisions that live in the transpiler rather than the
#             runtime, so no behavioural test can see them. Transpile only
#             (--source), so this half runs anywhere NexaC does.
#
#   nowindow  Sound does not need a window, which the reference now says in so
#             many words, so it has to stay true. Two things make it true and
#             neither is obvious from the outside: a program that only plays a
#             sound still gets the whole platform audio block, and gfx.poll()
#             pumps the mixer BEFORE it gives up on there being no window. Get
#             the order wrong and a windowless program feeds the card nothing --
#             gfx.play starts a voice, the mixer never mixes it, and the program
#             plays silence while every call still answers as though it worked.
#             Checked in the emitted C++, so no audio device is needed.
#
#   semantics Tests/gfx_sound_semantics.cpp builds the generated runtime and
#             drives the WAV reader and the mixer directly. Skipped, loudly,
#             when there is no C++ compiler.
#
# The semantics half has one piece of scaffolding in it. The mixer only runs
# with the audio stream open, and no machine has all four devices -- this one
# has none of them, so a test that went through the public API here would assert
# nothing about the mixing at all. The generated file therefore has its whole
# platform audio block, which GfxRuntime.hpp brackets with [nexa:audio-*]
# markers for exactly this purpose, cut out and replaced by a speaker that
# simply remembers every sample it is handed. Everything above that seam -- the
# RIFF reader, the voice table, the gain arithmetic, the saturation -- is the
# same code all four backends run, so checking it here checks it everywhere.
#
# Replacing the marked range rather than the backend's own lines is what keeps
# this half running on any machine: which of waveOut, AudioQueue, kernel PCM or
# Web Audio was emitted below the marker makes no difference to it.
#
# The Linux backend itself, which is the one this machine could run, has its own
# cover in Tests/gfx_pcm_cases.sh.
#
# Emit slicing (a program that never plays a sound carries none of this) is
# covered in Tests/gfx_emit_cases.sh, and the arity diagnostics in
# Tests/Lang/errors/gfx_*.nxa.
#
# Usage: Tests/gfx_sound_cases.sh [path-to-NexaC]      (run from the repo root)

set -u

NEXAC="${1:-./NexaC}"
if [ ! -x "$NEXAC" ]; then
    echo "FAIL: NexaC not found or not executable: $NEXAC"
    exit 1
fi
NEXAC=$(cd "$(dirname "$NEXAC")" && pwd)/$(basename "$NEXAC")

HERE=$(cd "$(dirname "$0")" && pwd)

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT INT TERM

fails=0

# --- codegen ----------------------------------------------------------------

# expect_source <label> <grep-ERE> <body>
# Asserts the transpiled main contains a line matching the pattern.
expect_source() {
    label=$1
    want=$2
    body=$3

    printf '#include <std/gfx>\nfn main() {\n%s\n}\n' "$body" > "$WORK/case.nxa"
    if ! "$NEXAC" "$WORK/case.nxa" --source "$WORK/case.cpp" > "$WORK/case.log" 2>&1; then
        echo "FAIL $label: NexaC could not transpile"
        sed 's/^/  /' "$WORK/case.log"
        fails=$((fails + 1))
        return
    fi
    if ! awk '/^int main\(/ { inmain = 1 } inmain { print } inmain && /^\}/ { exit }' \
            "$WORK/case.cpp" | grep -Eq "$want"; then
        echo "FAIL $label: main has no line matching /$want/"
        awk '/^int main\(/ { inmain = 1 } inmain { print } inmain && /^\}/ { exit }' \
            "$WORK/case.cpp" | sed 's/^/  /'
        fails=$((fails + 1))
        return
    fi
    echo "ok codegen: $label"
}

echo "-- codegen: what each gfx sound call emits"

expect_source "gfx.sound loads by path" \
    '__nexa_gfx_sound\("beep\.wav"\)' \
    '    let s: int = gfx.sound("beep.wav");'

# play and loop are one runtime call apart in the last argument.
expect_source "gfx.play defaults to full volume" \
    '__nexa_gfx_voice_start\(1, 255, 0\)' \
    '    let v: int = gfx.play(1);'

expect_source "gfx.play passes a volume through" \
    '__nexa_gfx_voice_start\(1, 64, 0\)' \
    '    let v: int = gfx.play(1, 64);'

expect_source "gfx.loop sets the loop bit" \
    '__nexa_gfx_voice_start\(1, 255, 1\)' \
    '    let v: int = gfx.loop(1);'

expect_source "gfx.loop passes a volume through" \
    '__nexa_gfx_voice_start\(1, 64, 1\)' \
    '    let v: int = gfx.loop(1, 64);'

# gfx.stop() with nothing to stop in particular is voice 0, which the runtime
# reads as "all of them".
expect_source "gfx.stop() is every voice" \
    '__nexa_gfx_stop\(0\)' \
    '    let n: int = gfx.stop();'

expect_source "gfx.stop(v) is one voice" \
    '__nexa_gfx_stop\(7\)' \
    '    let n: int = gfx.stop(7);'

# The two forms of gfx.volume are two different functions, the way gfx.alpha is.
expect_source "gfx.volume() reads" \
    '__nexa_gfx_volume_get\(\)' \
    '    let v: int = gfx.volume();'

expect_source "gfx.volume(v) writes" \
    '__nexa_gfx_volume_set\(128\)' \
    '    let v: int = gfx.volume(128);'

# gfx.audio_flush() means "start playing what is queued", so the mixer gets its
# turn before the partial buffer goes out.
expect_source "gfx.audio_flush pumps the mixer first" \
    '__nexa_gfx_mix_pump\(\), __nexa_gfx_audio_flush\(\)' \
    '    let n: int = gfx.audio_flush();'

# --- semantics --------------------------------------------------------------

pick_cxx() {
    if [ -n "${NEXA_CXX:-}" ]; then
        echo "$NEXA_CXX"
        return
    fi
    for c in clang++ g++ c++; do
        if command -v "$c" > /dev/null 2>&1; then
            echo "$c"
            return
        fi
    done
    echo ""
}

CXX=$(pick_cxx)

# Even a program that only plays a sound carries the window code -- gfx.poll
# names IsWindow, TranslateMessage and DispatchMessage -- so the driver links
# user32 on Windows, as a real NexaC build does. Without it the link failed on
# "undefined symbol: IsWindow" and the semantics half never ran here.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*|Windows*) WINLIBS="-luser32" ;;
    *)                             WINLIBS= ;;
esac

echo "-- semantics: the WAV reader and the mixer"

if [ -z "$CXX" ]; then
    echo "SKIP semantics: no C++ compiler on this machine"
else
    # One call to each, so the generated file carries the whole sound runtime.
    printf '%s' '#include <std/gfx>
fn main() {
    let s: int = gfx.sound("beep.wav");
    let v: int = gfx.play(s);
    let l: int = gfx.loop(s, 128);
    let a: int = gfx.stop(v);
    let b: int = gfx.stop();
    let m: int = gfx.volume();
    let n: int = gfx.volume(200);
    gfx.poll();
}
' > "$WORK/gen.nxa"

    if ! "$NEXAC" "$WORK/gen.nxa" --source "$WORK/gen.cpp" > "$WORK/gen.log" 2>&1; then
        echo "FAIL semantics: NexaC could not transpile the driver program"
        sed 's/^/  /' "$WORK/gen.log"
        fails=$((fails + 1))
    else
        # The seam described at the top of this file: whichever backend was
        # emitted, replace it with a stream that opens and a speaker that
        # remembers, so the mixer above it runs. Deliberately no clamp in the
        # fake gfx.sample -- the saturation cases check that the mixer never
        # hands out a sample outside the 16-bit range, which a clamping sink
        # would quietly make unfalsifiable.
        cat > "$WORK/fake_audio.cpp" <<'FAKE_AUDIO'
static int __nexa_audio_rate = 0;
static std::vector<int> __nexa_cap;
static void __nexa_gfx_audio_close() {}
static int __nexa_gfx_audio(int rate) { __nexa_audio_rate = rate; return 1; }
static int __nexa_gfx_sample(int s) { __nexa_cap.push_back(s); return 1; }
static int __nexa_gfx_audio_queued() { return (int)__nexa_cap.size(); }
static void __nexa_gfx_audio_flush() {}
FAKE_AUDIO

        awk -v stub="$WORK/fake_audio.cpp" '
            /\[nexa:audio-backend-begin\]/ {
                cut = 1
                while ((getline l < stub) > 0) print l
                next
            }
            /\[nexa:audio-backend-end\]/ { cut = 0; next }
            !cut { print }
        ' "$WORK/gen.cpp" > "$WORK/patched.cpp"

        # If the swap stopped matching, say so rather than testing nothing: the
        # markers are in GfxRuntime.hpp's audio block and are emitted on purpose,
        # so losing them means someone rewrote that block without reading the
        # comment above it.
        if ! grep -q '__nexa_cap' "$WORK/patched.cpp" ||
                grep -q 'nexa:audio-backend' "$WORK/patched.cpp"; then
            echo "FAIL semantics: the [nexa:audio-*] markers no longer bracket the audio block"
            echo "  (see the comment above the audio block in include/GfxRuntime.hpp)"
            fails=$((fails + 1))
        elif ! "$CXX" -std=c++17 -O1 -I "$HERE/gfx_x11_stub" \
                -DNEXA_GEN="\"$WORK/patched.cpp\"" \
                -DNEXA_WAV_DIR="\"$HERE\"" \
                "$HERE/gfx_sound_semantics.cpp" "$HERE/gfx_x11_stub/x11_stub.cpp" \
                $WINLIBS \
                -o "$WORK/semantics" > "$WORK/build.log" 2>&1; then
            echo "FAIL semantics: could not build the driver"
            sed 's/^/  /' "$WORK/build.log"
            fails=$((fails + 1))
        else
            out=$("$WORK/semantics" 2>&1)
            status=$?
            printf '%s\n' "$out" | grep '^ok ' | sed 's/^ok /ok semantics: /'
            if [ $status -ne 0 ]; then
                printf '%s\n' "$out" | grep -v '^ok ' | sed 's/^/  /'
                fails=$((fails + 1))
            fi
        fi
    fi
fi

# A program that plays a sound and never opens a window.
printf '#include <std/gfx>
fn main(): int {
    gfx.play(gfx.sound("s.wav"));
    gfx.poll();
    return 0;
}
' > "$WORK/nowin.nxa"
if ! "$NEXAC" "$WORK/nowin.nxa" --source "$WORK/nowin.cpp" > "$WORK/nw.log" 2>&1; then
    echo "FAIL nowindow: NexaC could not transpile a windowless sound program"
    sed 's/^/  /' "$WORK/nw.log" | tail -4
    fails=$((fails + 1))
else
    if grep -q '__nexa_gfx_audio' "$WORK/nowin.cpp" && grep -q '__nexa_gfx_mix_pump' "$WORK/nowin.cpp"; then
        echo "ok nowindow: a program that only plays a sound still gets the stream and the mixer"
    else
        echo "FAIL nowindow: no audio stream or no mixer in a program that calls gfx.play"
        fails=$((fails + 1))
    fi
    # The order inside gfx.poll is the whole of it: the pump has to come before
    # the "no window, nothing to do" return.
    body=$(awk '/^static void __nexa_gfx_poll/ {on=1} on {print} on && /^}/ {exit}' "$WORK/nowin.cpp")
    pump=$(printf '%s
' "$body" | grep -n '__nexa_gfx_mix_pump' | head -1 | cut -d: -f1)
    ready=$(printf '%s
' "$body" | grep -n 'ready) return' | head -1 | cut -d: -f1)
    if [ -z "$pump" ]; then
        echo "FAIL nowindow: gfx.poll does not pump the mixer at all"
        fails=$((fails + 1))
    elif [ -z "$ready" ]; then
        echo "ok nowindow: gfx.poll pumps the mixer with no window check to clear"
    elif [ "$pump" -lt "$ready" ]; then
        echo "ok nowindow: gfx.poll pumps the mixer before it checks for a window"
    else
        echo "FAIL nowindow: gfx.poll checks for a window before pumping, so a"
        echo "               windowless program would play silence"
        fails=$((fails + 1))
    fi
    # The stream opens when a sound loads, not at its first play: opening a
    # device takes 70-160 ms on Windows, and a game that loads at startup
    # would otherwise hitch the first time it plays anything.
    sbody=$(awk '/^static int __nexa_gfx_sound\(/ {on=1} on {print} on && /^}/ {exit}' "$WORK/nowin.cpp")
    if printf '%s
' "$sbody" | grep -q '__nexa_gfx_audio(44100)'; then
        echo "ok load: gfx.sound opens the stream, so the first play does not stall"
    else
        echo "FAIL load: the stream waits for the first gfx.play, which stalls that frame"
        fails=$((fails + 1))
    fi
fi

if [ $fails -eq 0 ]; then
    echo "gfx_sound ok"
    exit 0
fi
echo "gfx_sound: $fails failure(s)"
exit 1
