#!/usr/bin/env bash
# tools/fast_bench/kld.sh PACK.basalt BASE.kld [exact|fast|faster]: how far the answers move from the full-precision model, in the
# engine's normal mode. Lower KLD is better. BASE: dsv41-bf16-base.kld of
# https://huggingface.co/datasets/jesdga/basalt-kld-bases (6.6 GB).
#   K=8        chunks of 512 tokens; 100 is the full test
# Needs jq. Prints one JSON line.
set -euo pipefail
root=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)
[[ $# -ge 2 && -r $1 && -r $2 ]] || { sed -n '2,7s/^# \{0,1\}//p' "$0"; exit 1; }
pack=$1 base=$2 mode=${3:-exact}
# the launcher's own settings for the mode, so both measure the same thing
settings=$(DRY=1 "$root/tools/deepseek-fast.sh" "$pack" "$mode")
while IFS= read -r line; do [[ $line == SSDAMN_* ]] && export "${line?}"; done <<<"$settings"
free=$(awk '/^MemAvailable/ {print int($2 / 1048576)}' /proc/meminfo)
budget=$((free - ${LEAVE_GIB:-14})); max=${RAM_GIB:-42}; ((budget > max)) && budget=$max
flags=(); [[ $mode == exact ]] || flags=(--route-prior 0.1 --route-tail-skip 3)
"$root/bin/basalt-bench" --model "$pack" --kld "${K:-8}" --kld-base "$base" -o json -- --low-ram --resident-budget-gib "$budget" \
    --max-context 262144 --vram-reserve-mib 768 "${flags[@]}" |
    jq -c --arg mode "$mode" '[.. | objects | select(has("kld_mean"))][0] | {mode: $mode, chunks, rows, ppl, base_ppl, kld_mean, kld_median, top1_pct}'
