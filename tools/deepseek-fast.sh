#!/usr/bin/env bash
# tools/deepseek-fast.sh PACK.basalt [exact|fast|faster] [serve flags...]: DeepSeek-V4.1-Flash on a PC short of RAM (docs/fast-mode.md).
#   exact    the model's own choice of experts; the default
#   fast     leaves out an expert below 10% of its token's weight in RAM, below 20% on the SSD: changes the answers a little
#   faster   the same at 12% and 25%: changes them more
# No root and no kernel module. Environment:
#   SSDAMN_SECOND=FILE   half of the experts on a second SSD, made by tools/second_drive.py; every mode, same answers
#   RAM_GIB=42           the most RAM the experts may take
#   LEAVE_GIB=14         RAM left to the system and the engine's buffers at the start
#   MIN_FREE_MIB=4096    the engine is ended when less RAM than this is free; 0: never
#   DRY=1                prints the command and the settings, starts nothing
set -euo pipefail
root=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
[[ $# -ge 1 && -r $1 ]] || { sed -n '2,12s/^# \{0,1\}//p' "$0"; exit 1; }
pack=$(readlink -f "$1"); shift
mode=exact
case ${1:-} in exact|fast|faster) mode=$1; shift ;; esac

# Keeps the drafter when a browser takes a little of the card. Without the drafter, code comes about a fifth slower.
export SSDAMN_DRAFTER_COPIES=${SSDAMN_DRAFTER_COPIES:-4}
args=()
if [[ $mode != exact ]]; then
    [[ $mode == fast ]] && ram=0.10 file=0.20 || ram=0.12 file=0.25
    export SSDAMN_RAM_SHARE=${SSDAMN_RAM_SHARE:-$ram} SSDAMN_FILE_SHARE=${SSDAMN_FILE_SHARE:-$file}
    export SSDAMN_AHEAD_RANKS=${SSDAMN_AHEAD_RANKS:-1} SSDAMN_PUSH_MOST=${SSDAMN_PUSH_MOST:-1}
    args+=(--route-prior 0.1 --route-tail-skip 3)   # the shares replace the rank 3, but the flag turns the skipping on
fi
if [[ -n ${SSDAMN_SECOND:-} && ! -r $SSDAMN_SECOND ]]; then
    echo "deepseek-fast: cannot read $SSDAMN_SECOND, going on with one drive" >&2
    unset SSDAMN_SECOND
fi

free=$(awk '/^MemAvailable/ {print int($2 / 1048576)}' /proc/meminfo)
budget=$((free - ${LEAVE_GIB:-14})); max=${RAM_GIB:-42}
((budget > max)) && budget=$max
if ((budget < 16)) && [[ ${DRY:-0} != 1 ]]; then
    echo "deepseek-fast: only $free GiB of RAM are free; close some programs, or lower LEAVE_GIB (now ${LEAVE_GIB:-14})" >&2
    exit 1
fi
cmd=("$root/bin/ssdamn" serve "$pack" --low-ram --resident-budget-gib "$budget" --max-context 262144 --max-running 1
     --conversation-cache-mib 1024 --vram-reserve-mib 768 "${args[@]}" "$@")
if [[ ${DRY:-0} == 1 ]]; then
    env | grep '^SSDAMN_' | sort || true
    printf '%q ' "${cmd[@]}"; echo
    exit
fi

# Ends the engine before the PC runs out of RAM: this shell becomes the server below, its children are the engine.
least=${MIN_FREE_MIB:-4096}
if ((least > 0)); then
    ( while kill -0 $$ 2>/dev/null; do
        avail=$(awk '/^MemAvailable/ {print int($2 / 1024)}' /proc/meminfo)
        if ((avail < least)); then
            echo "deepseek-fast: only $avail MiB of RAM left, ending the engine" >&2
            kids=$(pgrep -P $$ | grep -vx "$BASHPID" || true)
            kill -KILL $$ $kids 2>/dev/null
            exit
        fi
        sleep 0.5
    done ) &
fi
exec "${cmd[@]}"
