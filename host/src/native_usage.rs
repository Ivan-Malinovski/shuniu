//! Native harness adapters. Keep credentials and session storage in the CLIs.
use super::{CodexSnapshot, Feed, ResetBank, Window};
use chrono::Utc;
use serde::Deserialize;
use serde_json::{Value, json};
use std::io::{self, Write};

// Only deserialize the fields we forward. A status line can also contain local
// paths, session identifiers and other private data; never log or relay it.
#[derive(Deserialize)]
struct Status {
    rate_limits: Option<Limits>,
}
#[derive(Deserialize)]
struct Limits {
    five_hour: Option<Limit>,
    seven_day: Option<Limit>,
}
#[derive(Deserialize)]
struct Limit {
    used_percentage: Option<f64>,
    resets_at: Option<i64>,
}

type Reading = Option<(u8, Option<i64>)>;
fn remaining(used: f64) -> Option<u8> {
    (0.0..=100.0).contains(&used).then(|| (100.0 - used) as u8)
}

/// Produce a bounded, aggregate-only message for the local event endpoint.
pub fn claude_usage(input: &[u8]) -> serde_json::Result<Option<String>> {
    let Some(limits) = serde_json::from_slice::<Status>(input)?.rate_limits else {
        return Ok(None);
    };
    let readings = [limits.five_hour, limits.seven_day].map(|w| {
        let w = w?;
        Some((remaining(w.used_percentage?)?, w.resets_at))
    });
    Ok(Some(format!("Q1 {}", serde_json::to_string(&readings)?)))
}

impl Feed {
    pub(crate) fn receive_claude(&mut self, events: &[Vec<u8>]) {
        for raw in events.iter().rev() {
            let Some(payload) = raw.strip_prefix(b"Q1 ") else {
                continue;
            };
            let Ok(readings) = serde_json::from_slice::<[Reading; 2]>(payload) else {
                continue;
            };
            let fetched = Utc::now().timestamp();
            let mut rows: Vec<_> = readings
                .into_iter()
                .zip([300, 10080])
                .filter_map(|(reading, minutes)| {
                    let (left, reset) = reading?;
                    (left <= 100).then_some(Window {
                        minutes,
                        left,
                        reset,
                        fetched,
                    })
                })
                .collect();
            rows.sort_by_key(|w| (w.left, w.minutes));
            self.plans[0] = rows;
            break;
        }
    }
}

fn codex_snapshot(result: &Value, fetched: i64) -> CodexSnapshot {
    // The optional credit detail list can be capped or absent. Never count
    // its entries or infer a balance from the scheduled window reset times.
    let resets = result["rateLimitResetCredits"]["availableCount"]
        .as_u64()
        .map(|count| ResetBank { count, fetched });
    CodexSnapshot {
        windows: codex_windows(result, fetched),
        resets,
    }
}

fn codex_windows(result: &Value, fetched: i64) -> Vec<Window> {
    let mut limits = &result["rateLimitsByLimitId"]["codex"];
    if limits.as_object().is_none_or(|m| m.is_empty()) {
        limits = &result["rateLimits"];
    }
    if limits["limitId"].as_str().is_some_and(|id| id != "codex") {
        return vec![];
    }
    let mut windows: Vec<_> = ["primary", "secondary"]
        .into_iter()
        .filter_map(|key| {
            let w = &limits[key];
            let minutes = u16::try_from(w["windowDurationMins"].as_u64()?).ok()?;
            let left = remaining(w["usedPercent"].as_f64()?)?;
            let reset = if w["resetsAt"].is_null() {
                None
            } else {
                Some(w["resetsAt"].as_i64()?)
            };
            (minutes > 0).then_some(Window {
                minutes,
                left,
                reset,
                fetched,
            })
        })
        .collect();
    windows.sort_by_key(|w| (w.left, w.minutes));
    windows
}

// One stdio app-server per poll. Wait for initialization before requesting
// account limits. Do not start a thread/turn, request credentials or force login.
#[derive(Default)]
struct Rpc {
    started: bool,
    ready: bool,
    partial: Vec<u8>,
}
impl Rpc {
    fn step(&mut self, stdin: &mut impl Write, chunk: &[u8]) -> io::Result<Option<Vec<u8>>> {
        if !self.started {
            self.started = true;
            writeln!(
                stdin,
                "{}",
                json!({"id":1,"method":"initialize","params":{"clientInfo":{
                "name":"shuniu","title":"Shuniu","version":env!("CARGO_PKG_VERSION")}}})
            )?;
        }
        for part in chunk.split_inclusive(|&c| c == b'\n') {
            self.partial.extend_from_slice(part);
            if !part.ends_with(b"\n") {
                continue;
            }
            let Ok(reply) = serde_json::from_slice::<Value>(&self.partial) else {
                return Err(io::ErrorKind::InvalidData.into());
            };
            self.partial.clear();
            if reply["id"] != if self.ready { 2 } else { 1 } {
                continue;
            }
            if !reply["result"].is_object() {
                return Err(io::ErrorKind::InvalidData.into());
            }
            if self.ready {
                return Ok(Some(serde_json::to_vec(&reply["result"])?));
            }
            self.ready = true;
            writeln!(stdin, "{}", json!({"method":"initialized"}))?;
            writeln!(
                stdin,
                "{}",
                json!({"method":"account/rateLimits/read","id":2,"params":{"excludeResetCreditDetails":true}})
            )?;
        }
        Ok(None)
    }
}

pub(super) fn codex() -> CodexSnapshot {
    let mut rpc = Rpc::default();
    crate::telemetry::capture(
        "codex",
        &["app-server"],
        15_000,
        Some(&mut |stdin, chunk| rpc.step(stdin, chunk)),
    )
    .and_then(|bytes| serde_json::from_slice(&bytes).ok())
    .map(|report| codex_snapshot(&report, Utc::now().timestamp()))
    .unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn status_line_is_filtered_and_weekly_only_is_valid() {
        let msg = claude_usage(br#"{"session_id":"private","cwd":"private","rate_limits":{"seven_day":{"used_percentage":13.2,"resets_at":1800000000},"spend_limit":{"used_usd":10}}}"#).unwrap().unwrap();
        assert_eq!(msg, "Q1 [null,[86,1800000000]]");
        let mut feed = Feed::default();
        feed.receive_claude(&[msg.into_bytes(), b"claude done demo".to_vec()]);
        assert_eq!(feed.plans[0].len(), 1);
        assert_eq!(feed.plans[0][0].minutes, 10080);
        assert_eq!(feed.plans[0][0].left, 86);
        assert!(claude_usage(b"{}").unwrap().is_none());
        let empty = claude_usage(br#"{"rate_limits":{"five_hour":{"used_percentage":101}}}"#)
            .unwrap()
            .unwrap();
        feed.receive_claude(&[empty.into_bytes()]);
        assert!(feed.plans[0].is_empty());
    }

    #[test]
    fn late_codex_reply_preserves_claude() {
        let mut feed = Feed::default();
        let msg = claude_usage(br#"{"rate_limits":{"five_hour":{"used_percentage":12},"seven_day":{"used_percentage":99}}}"#).unwrap().unwrap();
        feed.receive_claude(&[msg.into_bytes()]);
        let (tx, rx) = std::sync::mpsc::channel();
        feed.pending = Some(rx);
        tx.send(Default::default()).unwrap();
        let mut data = vec![];
        feed.append(&mut data);
        assert_eq!(&data[1..11], &[96, 39, 1, 0, 0, 44, 1, 88, 0, 0]);
    }

    #[test]
    fn bank_is_count_only_and_expires_independently_of_windows() {
        let now = 1_800_000_000;
        for (summary, byte) in [
            (json!(null), 0),
            (json!({"credits":[]}), 0),
            (json!({"availableCount":-1}), 0),
            (json!({"availableCount":"1"}), 0),
            (json!({"availableCount":0,"credits":null}), 1),
            (json!({"availableCount":3,"credits":[{}]}), 4),
            (json!({"availableCount":99}), 100),
            (json!({"availableCount":1000}), 101),
        ] {
            let snapshot = codex_snapshot(&json!({"rateLimitResetCredits":summary}), now);
            let encoded = |t| snapshot.resets.as_ref().map_or(0, |bank| bank.encode(t));
            assert_eq!(encoded(now), byte);
            assert_eq!(encoded(now + super::super::MAX_AGE), 0);
        }
    }

    #[test]
    fn reset_bank_survives_provider_framing_but_not_disable_or_missing_data() {
        use crate::telemetry::{self, ALL, CLAUDE};
        let mut feed = Feed::default();
        let packet = |feed: &mut Feed, mask| {
            let mut data = telemetry::report(None, [0; 2], [0; 3], &[]);
            feed.append(&mut data);
            telemetry::select_providers(&mut data, ALL, mask);
            assert_eq!(data.len(), 48);
            assert_eq!(data[46], 0x87);
            data[47]
        };
        for (count, byte) in [(Some(0), 1), (Some(3), 4), (None, 0), (Some(1), 2)] {
            let (tx, rx) = std::sync::mpsc::channel();
            feed.pending = Some(rx);
            let report = json!({"rateLimitResetCredits":{"availableCount":count}});
            tx.send(codex_snapshot(&report, Utc::now().timestamp()))
                .unwrap();
            assert_eq!(packet(&mut feed, ALL), byte);
            assert_eq!(packet(&mut feed, CLAUDE), 0);
        }
        feed.restrict(CLAUDE);
        assert_eq!(packet(&mut feed, ALL), 0);
    }

    #[test]
    fn codex_uses_returned_durations_and_never_guesses() {
        let rows = codex_windows(
            &json!({"rateLimitsByLimitId":{"codex":{
            "primary":{"usedPercent":18,"windowDurationMins":120},
            "secondary":{"usedPercent":42,"windowDurationMins":10080,"resetsAt":1900000000}
        }},"rateLimits":{"primary":{"usedPercent":88,"windowDurationMins":300}}}),
            1800000000,
        );
        assert_eq!(rows.len(), 2);
        assert_eq!(
            (rows[0].minutes, rows[0].left, rows[0].reset),
            (10080, 58, Some(1900000000))
        );
        assert_eq!(rows[1].minutes, 120);
        let result = json!({"rateLimits":{"primary":{"usedPercent":70},"secondary":{"usedPercent":100,"windowDurationMins":1440}}});
        let rows = codex_windows(&result, 1800000000);
        assert_eq!(rows.len(), 1);
        assert_eq!((rows[0].minutes, rows[0].left), (1440, 0));
    }

    #[cfg(unix)]
    #[test]
    fn stdio_round_trip_without_installed_harness() {
        let fake = r#"
            read -r init || exit 1
            printf '%s\n' '{"id":1,"result":{}}'
            read -r initialized || exit 1
            read -r call || exit 1
            case "$call" in *account/rateLimits/read*) ;; *) exit 1 ;; esac
            printf '%s\n' '{"id":2,"result":{"rateLimits":{"secondary":{"usedPercent":65,"windowDurationMins":10080}}}}'
            read -r until_eof
        "#;
        let mut rpc = Rpc::default();
        let bytes = crate::telemetry::capture(
            "sh",
            &["-c", fake],
            2000,
            Some(&mut |stdin, chunk| rpc.step(stdin, chunk)),
        )
        .unwrap();
        let rows = codex_windows(&serde_json::from_slice(&bytes).unwrap(), 123);
        assert_eq!(rows.len(), 1);
        assert_eq!((rows[0].minutes, rows[0].left), (10080, 35));
    }

    #[test]
    fn rpc_waits_for_init_and_handles_fragmented_lines() {
        let mut rpc = Rpc::default();
        let mut req = vec![];
        assert!(rpc.step(&mut req, b"").unwrap().is_none());
        assert_eq!(
            serde_json::from_slice::<Value>(&req).unwrap()["method"],
            "initialize"
        );
        req.clear();
        rpc.step(&mut req, b"{\"id\":1,").unwrap();
        assert!(req.is_empty());
        rpc.step(&mut req, b"\"result\":{}}\n{\"method\":\"event\"}\n")
            .unwrap();
        let requests: Vec<Value> = serde_json::Deserializer::from_slice(&req)
            .into_iter()
            .map(Result::unwrap)
            .collect();
        assert_eq!(
            requests,
            vec![
                json!({"method":"initialized"}),
                json!({"id":2,"method":"account/rateLimits/read","params":{"excludeResetCreditDetails":true}})
            ]
        );
        let result = rpc
            .step(&mut req, b"{\"id\":2,\"result\":{\"rateLimits\":{}}}\n")
            .unwrap()
            .unwrap();
        assert_eq!(
            serde_json::from_slice::<Value>(&result).unwrap(),
            json!({"rateLimits":{}})
        );
    }
}
