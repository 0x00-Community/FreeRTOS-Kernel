#!/bin/bash
# usage: BOARD=user@host SSHPASS=... c920/run.sh NAME     (after c920/build.sh NAME)
# Copies out/NAME.bin and c920run.c to the KS1 board host, checks the copy,
# then, holding the board lock: runs the test (30 s limit, a timeout is a
# failure) and always soft resets the card afterwards so the NOR firmware is
# back.  Exit status is the test result.
set -u
H=$(cd "$(dirname "$0")" && pwd); NAME=$1; BIN="$H/out/$NAME.bin"
: "${BOARD:?set BOARD=user@host}"; : "${SSHPASS:?set SSHPASS}"
LOCK=${BOARD_LOCK:-/opt/data/locks/board.lock}; DIR=${BOARD_DIR:-riscv-smp-c920}
SSH="sshpass -e ssh -o StrictHostKeyChecking=no $BOARD"
SUM=$(shasum -a 256 "$BIN" | cut -d' ' -f1)
$SSH "mkdir -p ~/$DIR" || exit 2
sshpass -e scp -q "$BIN" "$H/c920run.c" "$BOARD:$DIR/" || exit 2
$SSH "cd ~/$DIR && echo '$SUM  $NAME.bin' | sha256sum -c --quiet && gcc -O2 -Wall -Wextra -o c920run c920run.c" || exit 2
$SSH "cd ~/$DIR && flock -w 900 $LOCK sh -c 'echo \"riscv-smp-c920 $NAME \$(date)\" > $LOCK.who; timeout 30 ./c920run run $NAME.bin; r=\$?; [ \$r = 124 ] && echo \"c920run: TIMEOUT 30 s\"; ./c920run reset; exit \$r'"
