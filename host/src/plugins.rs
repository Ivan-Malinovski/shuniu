//! Bounded v1 cards and hook state. Time is supplied by the monotonic companion clock.
use anyhow::{Result, ensure};
use serde::{Deserialize, Serialize};
use std::collections::{HashMap, HashSet};
fn ttl() -> u32 {
    60
}
#[derive(Serialize, Deserialize)]
pub struct Card {
    pub v: u8,
    pub id: String,
    pub text: String,
    #[serde(default = "ttl")]
    pub ttl: u32,
}
fn identifier(s: &str) -> bool {
    (1..=24).contains(&s.len())
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"_-".contains(&b))
}
impl Card {
    fn media(id: &str, text: &str) -> bool {
        id == "now-playing"
            && text.split_once(':').is_some_and(|(source, title)| {
                (1..=9).contains(&source.len())
                    && (1..=34).contains(&title.len())
                    && source
                        .bytes()
                        .all(|b| b.is_ascii_alphanumeric() || b == b' ')
            })
    }
    pub fn validate(&self) -> Result<()> {
        ensure!(
            self.v == 1
                && identifier(&self.id)
                && self.id == self.id.to_ascii_lowercase()
                && (10..=3600).contains(&self.ttl)
        );
        ensure!(
            (self.text.len() <= 20 || Self::media(&self.id, &self.text))
                && (self.text.is_empty() || !self.text.trim().is_empty())
                && self
                    .text
                    .bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b" .:%+-".contains(&b))
        );
        Ok(())
    }
}
#[derive(Default)]
pub struct Cards {
    rows: Vec<(String, String, u64)>,
    started: Option<u64>,
}
impl Cards {
    pub fn poll(&mut self, now: u64, msgs: Vec<Vec<u8>>) -> Option<Vec<u8>> {
        self.rows.retain(|r| r.2 > now);
        for raw in msgs {
            let Ok(c) = serde_json::from_slice::<Card>(&raw) else {
                continue;
            };
            if c.validate().is_err() {
                continue;
            }
            if c.text.is_empty() {
                self.rows.retain(|r| r.0 != c.id);
                continue;
            }
            let row = (
                c.id,
                c.text.to_ascii_uppercase(),
                now + u64::from(c.ttl) * 1000,
            );
            if let Some(r) = self.rows.iter_mut().find(|r| r.0 == row.0) {
                *r = row
            } else if self.rows.len() < 8 {
                self.rows.push(row)
            }
        }
        let mut packet = b"C\x01".to_vec();
        if self.rows.is_empty() {
            self.started.take()?;
        } else {
            let slot = (now - *self.started.get_or_insert(now)) / 8000;
            if slot % 2 == 0 {
                let (id, text, _) = &self.rows[(slot as usize / 2) % self.rows.len()];
                if Card::media(id, text) {
                    packet[1] = 2;
                }
                packet.extend(text.as_bytes());
            }
        }
        Some(packet)
    }
}
pub fn event(agent: &str, state: &str, slot: &str) -> Result<String> {
    ensure!(
        matches!(agent, "codex" | "claude")
            && matches!(state, "working" | "blocked" | "done" | "off" | "idle")
            && identifier(slot)
    );
    Ok(format!("{agent} {state} {slot}"))
}
pub type Agent = (String, String);
#[derive(Default)]
pub struct Events {
    rows: HashMap<(String, String), (String, u64)>,
}
impl Events {
    pub fn poll(&mut self, now: u64, msgs: Vec<Vec<u8>>) -> Vec<Agent> {
        let mut done = HashSet::new();
        self.rows.retain(|_, r| r.1 > now);
        for msg in msgs {
            let Ok(s) = std::str::from_utf8(&msg) else {
                continue;
            };
            let fields = s.split_ascii_whitespace().collect::<Vec<_>>();
            let [a, status, slot] = fields.as_slice() else {
                continue;
            };
            if event(a, status, slot).is_err() {
                continue;
            }
            let key = (a.to_string(), slot.to_string());
            match *status {
                "off" => {
                    if done.contains(&key) {
                        self.rows.insert(key, ("done".into(), now + 6000));
                    } else {
                        self.rows.remove(&key);
                    }
                }
                _ if self.rows.len() < 64 || self.rows.contains_key(&key) => {
                    let life = if *status == "done" {
                        done.insert(key.clone());
                        60000
                    } else {
                        done.remove(&key);
                        900000
                    };
                    self.rows.insert(key, (status.to_string(), now + life));
                }
                _ => {}
            }
        }
        self.rows
            .iter()
            .map(|((a, _), (s, _))| (a.clone(), s.clone()))
            .collect()
    }
}
pub fn todos(text: &str) -> usize {
    text.lines()
        .filter(|l| {
            let s = l.trim_start();
            let Some(rest) = s
                .strip_prefix(['-', '*', '+'])
                .and_then(|x| x.strip_prefix(" [ ]"))
            else {
                return false;
            };
            rest.is_empty() || rest.starts_with(char::is_whitespace)
        })
        .count()
}
