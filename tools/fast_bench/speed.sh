#!/usr/bin/env bash
# tools/fast_bench/speed.sh PACK.basalt [exact|fast|faster] [serve flags...]: starts the server, warms it up, writes code and a chat
# answer at temperature 0, prints tokens per second and how long the engine waited for the SSD, and stops the server.
#   N=250      tokens an answer        WARM=100   tokens of the warm-up        PORT=8097
# Needs curl and jq. Close other programs that use the card.
set -euo pipefail
root=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)
[[ $# -ge 1 && -r $1 ]] || { sed -n '2,5s/^# \{0,1\}//p' "$0"; exit 1; }
port=${PORT:-8097}; url=http://127.0.0.1:$port
label=${2:-exact}; log=$(mktemp -t deepseek-fast.XXXXXX.log)
curl -s -m 2 -o /dev/null "$url/health" && { echo "port $port is taken: set PORT" >&2; exit 1; }
"$root/tools/deepseek-fast.sh" "$@" --host 127.0.0.1 --port "$port" >"$log" 2>&1 &
server=$!
trap 'kill $server 2>/dev/null || true; wait $server 2>/dev/null || true' EXIT
for _ in $(seq 180); do
    curl -sf -m 2 "$url/health" | grep -q '"loaded": *true' && break
    kill -0 $server 2>/dev/null || { echo "the server did not start; its log: $log" >&2; tail -5 "$log" >&2; exit 1; }
    sleep 1
done
ask() {   # prompt, tokens -> "tokens milliseconds"
    jq -n --arg p "$1" --argjson n "$2" '{model: "x", messages: [{role: "user", content: $p}], max_tokens: $n, temperature: 0, reasoning_effort: "none"}' |
        curl -sf -m 300 "$url/v1/chat/completions" -H 'Content-Type: application/json' -d @- | jq -r '.timings | "\(.predicted_n) \(.predicted_ms)"'
}
ask 'Write a short bash script that lists the biggest files.' "${WARM:-100}" >/dev/null
code=$(ask 'Write a Python LRU cache class with TTL, type hints and unit tests.' "${N:-250}")
# in Russian, as in the published numbers: "Explain in detail how the TCP handshake works and why it is needed."
chat=$(ask 'Расскажи подробно, как работает TCP handshake и зачем он нужен.' "${N:-250}")
echo "$code $chat" | awk -v n="$label" '{printf "%-8s code %.1f tok/s | chat %.1f tok/s | both %.1f tok/s\n", n, $1/$2*1000, $3/$4*1000, ($1+$3)/($2+$4)*1000}'
kill $server; wait $server 2>/dev/null || true; trap - EXIT
engine=$(ls -t ~/.cache/basalt/*/engine.log 2>/dev/null | head -1 || true)
[[ -z $engine ]] || grep 'TIER final: waited' "$engine" | tail -1 | sed 's/.*TIER final: /         /'
echo "         server log: $log"
