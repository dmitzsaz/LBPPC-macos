#!/bin/bash
# spot.sh label [ENV=VAL...]: HSH level start (1448 draws, standing): GPU thread us/draw and idle over 10 s
label=$1; shift
cd ~/LBPPC
pgrep -f 'mac_bench.py serve' >/dev/null && bsend quit >/dev/null && sleep 3
(env "$@" .venv-mac/bin/python tools/mac_bench.py serve --fps 0 --save m5 > ${LBPPC_BENCH_DIR:-$HOME/LBPPC-deps/bench}/serve.txt 2>&1 &)
sleep 2
bsend script to-hsh >/dev/null
bsend measure 12 >/dev/null
echo "$label: $(grep 'Frame stats' ${LBPPC_BENCH_DIR:-$HOME/LBPPC-deps/bench}/game.log | tail -2 | grep -oE '[0-9.]+ us/draw, [0-9]+ draws/frame, idle [0-9.]+%' | tr '\n' ' ')"
cp ${LBPPC_BENCH_DIR:-$HOME/LBPPC-deps/bench}/game.log ${LBPPC_BENCH_DIR:-$HOME/LBPPC-deps/bench}/game-$label.log
bsend quit >/dev/null
