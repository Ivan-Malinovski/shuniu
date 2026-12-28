//! Receiver-owned countdown and Pomodoro. Never retry a toggle or skip.
use super::{Args, Error, Result, invalid, select, usb};
use serde_json::{Value, json};

fn duration(value: &str) -> Option<u16> {
    let (n, factor) = if let Some(n) = value.strip_suffix('s') {
        (n, 1)
    } else if let Some(n) = value.strip_suffix('m') {
        (n, 60)
    } else {
        (value.strip_suffix('h')?, 3600)
    };
    if !n.bytes().all(|c| c.is_ascii_digit()) {
        return None;
    }
    let seconds = n.parse::<u16>().ok()?.checked_mul(factor)?;
    (1..=5999).contains(&seconds).then_some(seconds)
}

fn decode(r: &[u8; 64]) -> Result<Value> {
    let phase = match r[11] {
        0 => "idle",
        1 => "countdown",
        2 => "focus",
        3 => "short-break",
        4 => "long-break",
        5 => "done",
        _ => return Err(invalid("Invalid timer phase")),
    };
    let state = match (r[11], r[12]) {
        (0 | 5, 0) => phase,
        (_, 0) => "paused",
        (_, 1) => "running",
        (_, 2) => "waiting",
        _ => return Err(invalid("Invalid timer state")),
    };
    let mut result = json!({"phase":phase,"state":state,"round":r[13],
        "remaining_seconds":u16::from_le_bytes([r[14],r[15]]),
        "duration_seconds":u16::from_le_bytes([r[16],r[17]])});
    if r[10] != 1 {
        result["error"] =
            json!("Action unavailable in this state; cancel before replacing a running timer");
        return Err(Error(5, result));
    }
    Ok(result)
}

pub(super) fn execute(a: &Args) -> Result<Value> {
    let action = a.args.first().map(String::as_str);
    let (op, seconds) = match (a.command.as_str(), action, a.args.len()) {
        ("timer", Some("start"), 2) => (
            1,
            duration(&a.args[1]).ok_or_else(|| invalid("Use 1s..5999s, 1m..99m or 1h"))?,
        ),
        ("pomodoro", Some("start"), 1) => (2, 0),
        (_, Some("status"), 1) if !a.dry_run => (0, 0),
        (_, Some("pause"), 1) => (3, 0),
        (_, Some("resume"), 1) => (4, 0),
        (_, Some("skip"), 1) => (5, 0),
        (_, Some("cancel"), 1) => (6, 0),
        ("timer", Some("toggle"), 1) => (7, 0),
        _ => return Err(invalid("Unknown timer command or arguments; run schema")),
    };
    if a.dry_run {
        return Ok(
            json!({"command":a.command,"action":action,"seconds":seconds,"delivery":"dry-run","persistent":false}),
        );
    }
    if op != 0 && a.device.as_deref().is_none_or(str::is_empty) {
        return Err(invalid("Select --device using devices before writing"));
    }
    let board = select(usb::discover()?, a.device.as_deref())?;
    let mut device = board.open()?;
    let r = device.timer(op, seconds).map_err(|_| Error(5, json!({"error":"Timer reply unavailable. Check firmware and timer status before retrying."})))?;
    decode(&r)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn commands() {
        use clap::Parser;
        let run = |s: &str| {
            execute(
                &Args::try_parse_from(std::iter::once("shuniu").chain(s.split_whitespace()))
                    .unwrap(),
            )
        };
        for s in [
            "timer start",
            "timer start 0s --dry-run",
            "timer start 100m --dry-run",
            "timer start 5999h --dry-run",
            "timer start 15 --dry-run",
            "timer start 15m",
            "timer toggle",
            "pomodoro start",
            "pomodoro start 10m --dry-run",
            "timer status --dry-run",
        ] {
            assert!(matches!(run(s), Err(Error(2, _))), "{s}");
        }
        assert!(run("timer start 15m --dry-run").is_ok_and(|v| v["seconds"] == 900));
        assert!(run("pomodoro start --dry-run").is_ok());
        assert_eq!(duration("5999s"), Some(5999));
        assert_eq!(duration("1h"), Some(3600));
    }
    #[test]
    fn phase_reply() {
        let mut r = [0; 64];
        r[10..18].copy_from_slice(&[1, 2, 2, 3, 220, 5, 220, 5]);
        assert!(decode(&r).is_ok_and(|v| v["state"] == "waiting"
            && v["round"] == 3
            && v["remaining_seconds"] == 1500));
        r[10] = 0;
        assert!(matches!(decode(&r), Err(Error(5, _))));
    }
}
