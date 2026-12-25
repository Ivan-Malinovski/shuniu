#!/usr/bin/env bash
# Read-only. Redirect stdout to a private JSONL file; uses the CLI's unique-device rule.
set -euo pipefail
cli=${1:-shuniu}
count=${2:-480}
[[ $count =~ ^[1-9][0-9]*$ ]] || exit 2
for ((i=0;i<count;i++)); do
  if s=$("$cli" status 2>/dev/null) && p=$("$cli" policy 2>/dev/null); then
    jq -cn --argjson s "$s" --argjson p "$p" '
      def side($k): {level:$s[$k].battery_pct, online:$s[$k].subscribed,
        presses:$s[$k].presses, actual:$p[$k].latency, interval:$p[$k].interval_ms,
        fallback:$p.last_wake[$k].fallback};
      {time:now|floor,uptime:$s.uptime_ms,profile:$p.profile,test:$p.adaptive_test,
       phase:$p.phase,target:$p.requested_latency,left:side("left"),right:side("right")}'
  else
    jq -cn '{time:now|floor,gap:true}'
  fi
  if ((i+1<count)); then sleep 60; fi
done
