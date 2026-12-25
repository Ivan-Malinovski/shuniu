//! Native plan windows only. No account data or raw provider text on USB.
#[path = "native_usage.rs"]
mod native;
use chrono::Utc;
pub use native::claude_usage;
use std::{
    sync::mpsc,
    thread,
    time::{Duration, Instant},
};

const INTERVAL: Duration = Duration::from_secs(300);
const MAX_AGE: i64 = 600;

#[derive(Clone, Copy)]
struct Window {
    minutes: u16,
    left: u8,
    reset: Option<i64>,
    fetched: i64,
}

type Plans = [Vec<Window>; 2];

#[derive(Default)]
struct CodexSnapshot {
    windows: Vec<Window>,
    resets: Option<ResetBank>,
}

struct ResetBank {
    count: u64,
    fetched: i64,
}

impl ResetBank {
    // Zero is legacy padding/unavailable. 1..100 mean 0..99 available;
    // 101 is displayed as 99+ to fit the narrow three-card layout.
    fn encode(&self, now: i64) -> u8 {
        if (0..MAX_AGE).contains(&(now - self.fetched)) {
            self.count.min(100) as u8 + 1
        } else {
            0
        }
    }
}

// Optional H/v1 tail at byte 31 in the 64-byte HID frame. A zero-filled
// legacy tail is disabled. Each provider has two packed rows, most depleted
// first. Zero duration = absent; zero countdown = reset time unavailable.
fn encode(plans: &Plans, now: i64, packet: &mut Vec<u8>) {
    packet.push(1);
    for plan in plans {
        let mut count = 0;
        for w in plan {
            if !(0..MAX_AGE).contains(&(now - w.fetched)) {
                continue;
            }
            let remaining = match w.reset {
                Some(t) if t <= now => continue,
                Some(t) => u16::try_from((t - now + 59) / 60).unwrap_or(0),
                None => 0,
            };
            packet.extend(w.minutes.to_le_bytes());
            packet.push(w.left);
            packet.extend(remaining.to_le_bytes());
            count += 1;
            if count == 2 {
                break;
            }
        }
        packet.extend([0; 10].into_iter().take(10 - 5 * count));
    }
}

#[derive(Default)]
pub(crate) struct Feed {
    last: Option<Instant>,
    pending: Option<mpsc::Receiver<CodexSnapshot>>,
    resets: Option<ResetBank>,
    plans: Plans,
}
impl Feed {
    pub(crate) fn restrict(&mut self, mask: u8) {
        if mask & crate::telemetry::CLAUDE == 0 {
            self.plans[0].clear();
        }
        if mask & crate::telemetry::CODEX == 0 {
            self.plans[1].clear();
            self.resets = None;
            self.last = None;
            self.pending = None; // discard an in-flight reply after disabling Codex
        }
    }

    pub(crate) fn append(&mut self, packet: &mut Vec<u8>) {
        if let Some(rx) = &self.pending {
            match rx.try_recv() {
                Ok(codex) => {
                    self.plans[1] = codex.windows;
                    self.resets = codex.resets;
                    self.pending = None;
                }
                Err(mpsc::TryRecvError::Disconnected) => self.pending = None,
                Err(mpsc::TryRecvError::Empty) => (),
            }
        }
        let now = Utc::now().timestamp();
        encode(&self.plans, now, packet);
        packet.push(if self.pending.is_some() { 2 } else { 1 });
        packet.push(0); // provider mask is filled in by select_providers
        packet.push(self.resets.as_ref().map_or(0, |bank| bank.encode(now)));
    }

    fn due(&self, mode: u8, tap: bool) -> bool {
        let elapsed = self.last.map(|t| t.elapsed()).unwrap_or(Duration::MAX);
        self.pending.is_none()
            && match mode {
                0 => elapsed >= INTERVAL || (tap && elapsed >= Duration::from_secs(10)),
                1 => tap && elapsed >= Duration::from_secs(10),
                2 => elapsed >= INTERVAL,
                _ => false,
            }
    }

    // Wait for the receiver's persisted preference before any provider query.
    pub(crate) fn control(&mut self, mode: u8, tap: bool) {
        if self.due(mode, tap) {
            self.last = Some(Instant::now());
            let (tx, rx) = mpsc::channel();
            self.pending = Some(rx);
            thread::spawn(move || {
                let _ = tx.send(native::codex());
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;
    #[test]
    fn expiry_and_disabled_windows_are_not_reported() {
        let now = 1_800_000_000;
        let window = Window {
            minutes: 1440,
            left: 77,
            reset: Some(now + 61),
            fetched: now,
        };
        let mut feed = Feed {
            plans: [vec![window], vec![window]],
            ..Default::default()
        };
        let mut packet = vec![];
        encode(&feed.plans, now, &mut packet);
        assert_eq!(&packet[..6], &[1, 160, 5, 77, 2, 0]);
        for t in [now + 61, now + MAX_AGE] {
            packet.clear();
            encode(&feed.plans, t, &mut packet);
            assert_eq!(packet[1..], [0; 20]);
        }
        let (tx, rx) = mpsc::channel();
        feed.pending = Some(rx);
        feed.restrict(crate::telemetry::CLAUDE);
        assert!(tx.send(CodexSnapshot::default()).is_err());
        assert!(feed.plans[1].is_empty());
        assert_eq!(feed.plans[0].len(), 1);
        feed.restrict(0);
        assert!(feed.plans[0].is_empty());
    }
    #[test]
    fn manual_never_polls_on_start_or_timeout() {
        let mut f = Feed::default();
        assert!(!f.due(1, false));
        assert!(f.due(1, true));
        assert!(f.due(0, false));
        assert!(!f.due(3, true));
        f.last = Some(Instant::now());
        assert!(!f.due(0, true));
        f.last = Some(Instant::now() - Duration::from_secs(20));
        assert!(f.due(0, true));
        assert!(!f.due(2, true));
        f.last = Some(Instant::now() - INTERVAL);
        assert!(!f.due(1, false));
        assert!(f.due(2, false));
    }
    #[test]
    fn legacy_options_preserve_both_agents() {
        let opts: crate::telemetry::Options =
            serde_json::from_value(json!({"herdr":true,"agents":true,"cards":false})).unwrap();
        assert!(!opts.usage);
        assert_eq!(opts.providers(), 7);
    }
}
