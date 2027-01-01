#!/bin/bash
# Runs the host display library's tests and their controls.
#
# usage: runTests.sh root work-directory
#
# root is the top of the pidp1-mods tree, and the work directory is made and filled here.
# A control is a test that must fail.
# Some are the test with one condition changed, and the rest link the test with a copy of the
# library that has one line of its source changed.
# Two more are built with a 340 that sets its stop flag again at the end of a run, as the emulator's
# does not. The library must hide that flag, and one without the line that hides it must fail.
# The libraries are built side by side, each from a copy of the good one with only the changed file
# compiled again, and then the tests run side by side, each on its own port.
# The last ones keep processors busy, so they wait for the rest.
# H2, H6, H9, H9b and H12 measure time, and can fail on a machine that is too busy to run them steadily.

if [ $# -ne 2 ]
then
    echo "usage: $0 root work-directory" >&2
    exit 2
fi

ROOT=$(realpath "$1") || exit 2
SOURCE=$(realpath "$(dirname "$0")/..") || exit 2
mkdir -p "$2" || exit 2
WORK=$(realpath "$2") || exit 2
PORT=34510
wrong=0
tests=0
builds=()

# build NAME [FILE SED-SCRIPT [340-DIRECTORY]] makes the library, or a changed copy of it, and its
# test programs. The directory has another type340emu.c and type340emu.h to build it from.
build()
{
    rm -rf "${WORK:?}/$1"
    if [ $# -gt 1 ]
    then
        cp -rp "$WORK/good" "$WORK/$1" || exit 2
        sed -i "$3" "$WORK/$1/$2"
        if cmp -s "$SOURCE/$2" "$WORK/$1/$2"
        then
            echo "the change for $1 did not change $2" >&2
            exit 2
        fi
    else
        cp -r "$SOURCE" "$WORK/$1" || exit 2
        make -s -C "$WORK/$1" clean || exit 2
    fi
    make -s -C "$WORK/$1" ROOT="$ROOT" ${4:+"TYPE340=$4"} || exit 2
    if [ $# -eq 1 ]
    then
        for program in client testType30 testType33 testType340
        do
            gcc -O2 -Wall -Wextra -Wno-unknown-pragmas -I"$WORK/$1/include" \
                -DGLYPHTABLE="\"$ROOT/Am1Includes/SYMGEN/ascchars.ac\"" \
                -c "$WORK/$1/Tests/$program.c" -o "$WORK/$program.o" || exit 2
        done
    fi
    for program in testType30 testType33 testType340
    do
        link "$1" $program || exit 2
    done
}

# link LIBRARY PROGRAM
link()
{
    gcc "$WORK/$2.o" "$WORK/client.o" -o "$WORK/$1/$2" "$WORK/$1/libpdp1display.a" -lm -lpthread
}

# run EXPECTED LIBRARY PROGRAM TEST [argument...] starts a test, whose output and verdict go to a log.
run()
{
    tests=$((tests + 1))
    PORT=$((PORT + 10))
    runOne $PORT "$@" >"$WORK/$tests.log" 2>&1 &
}

runOne()
{
    local port=$1 expected=$2 library=$3 program=$4 name=$5 status
    shift 5
    echo "$name $*, $library library, must $expected"
    timeout 60 "$WORK/$library/$program" "$name" "$port" "$@"
    status=$?
    if [ "$expected" = pass ] && [ $status -ne 0 ]
    then
        echo "WRONG: exit $status"
    elif [ "$expected" = fail ] && [ $status -ne 1 ]
    then
        echo "WRONG: the control did not fail, exit $status"
    fi
}

build good
build no-ones-complement type30.c '/^        --coordinate;$/d' &
builds+=($!)
build no-pacing type30.c 's/^#define POINT_TIME .*/#define POINT_TIME 0/' &
builds+=($!)
build no-signal-mask connection.c 's/sigfillset(/sigemptyset(/' &
builds+=($!)
build no-aperture-on-connect connection.c '/setLightpenRadius2(SCREEN, cP->penRadius2);/d' &
builds+=($!)
build level-as-dpy type33.c 's/type30Intensity(level)/(level \& 07)/' &
builds+=($!)
build place-not-kept type30.c 's/^    return(&beam);$/    static Beam other; return(\&other);/' &
builds+=($!)
build dark-not-timed type33.c 's/^#define DARK_TIME .*/#define DARK_TIME 0/' &
builds+=($!)
build worker-not-first connection.c 's/^    startWorker();$//' &
builds+=($!)
build outside-empty type340.c 's/^    return( (tP->escaped)?ESCAPE_WORD:T340_HALT );/    return(0);/' &
builds+=($!)
build one-window type340.c 's/^#define WINDOWS .*/#define WINDOWS 1/' &
builds+=($!)
build last-window-reused type340.c 's/if( tP->nextWindow == tP->lastWindow )/if( false )/' &
builds+=($!)
build no-340-mask type340.c 's/sigfillset(/sigemptyset(/' &
builds+=($!)
build where-next-window type340.c 's/tP->windows\[bank - FIRST_WINDOW\]/tP->windows[(bank + 1) % WINDOWS]/' &
builds+=($!)
build flags-of-any-list type340.c 's/unsigned int startCommand;/unsigned int startCommand, other;/;s/store_n(&(tP->startCommand)/store_n(\&(tP->other)/' &
builds+=($!)
LATE=$WORK/late-stop-flag
rm -rf "$LATE"
mkdir "$LATE" || exit 2
cp "$ROOT"/IOTs/Type340Display/type340emu.[ch] "$LATE" || exit 2
sed -i 's/^ *emuResponseSet(ctlP);$/emuOrFlags(FLAG_STOP);\n&/' "$LATE/type340emu.c"
if cmp -s "$ROOT/IOTs/Type340Display/type340emu.c" "$LATE/type340emu.c"
then
    echo "the change for late-stop-flag did not change type340emu.c" >&2
    exit 2
fi
build first-stop-flag type340.c 's/^        flags &= ~FLAG_STOP;$//' "$LATE" &
builds+=($!)
build late-stop-flag-hidden type340.c 's/^#define WINDOWS .*/& \/\/ as it is/' "$LATE" &
builds+=($!)
for pid in "${builds[@]}"
do
    wait "$pid" || exit 2
done

make -s -C "$WORK/good/Samples" clean
make -s -C "$WORK/good/Samples" || exit 2

run pass good testType30 H1
run fail no-ones-complement testType30 H1
run pass good testType30 H2
run fail no-pacing testType30 H2
run pass good testType30 H3
run fail good testType30 H3 control
run pass good testType30 H3b
run fail no-aperture-on-connect testType30 H3b
run pass good testType30 H4
run fail no-signal-mask testType30 H4
run pass good testType30 H5
run fail good testType30 H5 control
run pass good testType30 H5b
run fail worker-not-first testType30 H5b
run pass good testType30 H15
run fail good testType30 H15 control
SAMPLE=$WORK/good/Samples/findAndFollow
run pass good testType33 H10
run fail good testType33 H10 control
run pass good testType33 H11
run fail level-as-dpy testType33 H11
run fail place-not-kept testType33 H11
run pass good testType33 H12
run fail dark-not-timed testType33 H12
run pass good testType33 H13
run fail good testType33 H13 control
run pass good testType33 H16 "$SAMPLE"
run fail good testType33 H16 "$SAMPLE" control
run pass good testType340 H6
run fail good testType340 H6 control
run pass good testType340 H6b
run fail outside-empty testType340 H6b
run pass good testType340 H7
run fail where-next-window testType340 H7
run pass good testType340 H8
run fail good testType340 H8 control
run pass good testType340 H17 "$WORK/good/Samples/bounce"
run fail good testType340 H17 "$WORK/good/Samples/drawLines"
run pass good testType340 H18
run fail no-340-mask testType340 H18
wait
run pass good testType340 H9
run fail good testType340 H9 control
run fail good testType340 H9 lost
run fail no-pacing testType340 H9
wait
run pass good testType340 H9b "$WORK/good/Samples/dual"
run fail good testType340 H9b "$WORK/good/Samples/drawLines"
wait
run pass good testType340 H7b
run fail one-window testType340 H7b
run fail last-window-reused testType340 H7b
run pass good testType340 H7c
run fail flags-of-any-list testType340 H7c
run pass late-stop-flag-hidden testType340 H7c
run fail first-stop-flag testType340 H7c
wait
for i in $(seq $tests)
do
    cat "$WORK/$i.log"
    if grep -q "^WRONG" "$WORK/$i.log"
    then
        wrong=$((wrong + 1))
    fi
done

# The test program has functions named display and checkLightpen, as display.c does.
# It has linked above, and must not with the library's names left as they are.
echo "H14, a library with its names left as they are, must not link"
rm -rf "$WORK/names"
cp -r "$SOURCE" "$WORK/names"
make -s -C "$WORK/names" clean
make -s -C "$WORK/names" ROOT="$ROOT" PUBLIC=. || exit 2
if link names testType30 2>"$WORK/names.log"
then
    echo "WRONG: it linked"
    wrong=$((wrong + 1))
else
    grep -m 2 "multiple definition" "$WORK/names.log" || { echo "WRONG: another error"; wrong=$((wrong + 1)); }
fi

echo "H10b, 97 glyphs asked for, must not build"
rm -rf "$WORK/count"
cp -r "$SOURCE" "$WORK/count"
make -s -C "$WORK/count" clean
if make -s -C "$WORK/count" ROOT="$ROOT" GLYPHS=97 2>"$WORK/count.log"
then
    echo "WRONG: it built"
    wrong=$((wrong + 1))
else
    grep "does not have 97 glyphs" "$WORK/count.log" || { echo "WRONG: another error"; wrong=$((wrong + 1)); }
fi

echo
echo "$wrong wrong"
[ $wrong -eq 0 ]
