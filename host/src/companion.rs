//! The USB worker never waits for process, GPU or Herdr sampling.
#[path = "latest.rs"]
mod latest;
use crate::{
    ipc::{CARDS, EVENTS, Listener},
    plugins::{Cards, Events},
    telemetry::{self, Dashboard, Options},
    usb::{self, Board},
};
use serde::{Deserialize, Serialize};
use std::{
    sync::mpsc::{self, Receiver, SyncSender},
    thread,
    time::{Duration, Instant},
};
#[derive(Default, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Config {
    pub board: Option<Board>,
    pub options: Options,
}
impl Config {
    pub fn load() -> anyhow::Result<Self> {
        let p = usb::directory()?.join("host.json");
        if !p.exists() {
            return Ok(Self::default());
        }
        let c: Self = serde_json::from_slice(&std::fs::read(p)?)?;
        anyhow::ensure!(c.board.as_ref().is_none_or(Board::valid));
        Ok(c)
    }
    pub fn save(&self) -> anyhow::Result<()> {
        let d = usb::directory()?;
        let tmp = d.join("host.json.tmp");
        std::fs::write(&tmp, serde_json::to_vec(self)?)?;
        std::fs::rename(tmp, d.join("host.json"))?;
        Ok(())
    }
}
pub enum Request {
    Configure(Config),
    Control(Board, Vec<u8>),
}
pub struct Update {
    pub board: Board,
    pub online: bool,
    pub failed: bool,
}
pub struct Worker {
    pub tx: SyncSender<Request>,
    pub rx: latest::Receiver<Update>,
    pub hooks: bool,
    pub cards: bool,
    _lock: std::fs::File,
}
impl Worker {
    pub fn start() -> anyhow::Result<Self> {
        let lock = usb::lock("companion.lock")?;
        let hooks = Listener::new(EVENTS, 64).ok();
        let cards = Listener::new(CARDS, 512).ok();
        let (tx, requests) = mpsc::sync_channel(16);
        let (updates, rx) = latest::channel();
        let worker = Self {
            tx,
            rx,
            hooks: hooks.is_some(),
            cards: cards.is_some(),
            _lock: lock,
        };
        thread::spawn(move || run(requests, updates, hooks, cards));
        Ok(worker)
    }
}
fn run(
    requests: Receiver<Request>,
    updates: latest::Sender<Update>,
    hooks: Option<Listener>,
    cards: Option<Listener>,
) {
    let (sample, work) = mpsc::sync_channel(1);
    let (done, results) = mpsc::channel();
    thread::spawn(move || {
        let mut d = None;
        while let Ok((epoch, opts, started)) = work.recv() {
            let data = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                d.get_or_insert_with(Dashboard::default)
                    .collect(opts, vec![])
            }))
            .ok();
            if data.is_none() {
                d = None;
            }
            if done.send((epoch, started, data)).is_err() {
                break;
            }
        }
    });
    // Bound MPRIS separately from USB, hooks and telemetry. A late reply
    // from a previous configuration must not surface after disabling it.
    #[cfg(target_os = "linux")]
    let (music, frames) = {
        let (ask, requests) = mpsc::sync_channel::<u64>(1);
        let (send, frames) = mpsc::sync_channel(1);
        thread::spawn(move || {
            let mut reader = crate::media::Player::default();
            while let Ok(id) = requests.recv() {
                if send.send((id, reader.packet())).is_err() {
                    break;
                }
            }
        });
        (ask, frames)
    };
    let mut cfg = Config::default();
    let mut epoch = 0u64;
    let mut latest = None;
    let mut events = Events::default();
    let mut deck = Cards::default();
    let mut usage = crate::usage::Feed::default();
    // Do not start a provider before the first dashboard exchange.
    let mut allowed = None;
    let start = Instant::now();
    let mut next = start;
    let mut failed = false;
    let mut clear = false;
    let mut sampling = false;
    loop {
        match requests.recv_timeout(next.saturating_duration_since(Instant::now())) {
            Ok(Request::Configure(c)) => {
                epoch += 1;
                latest = None;
                failed = false;
                clear |= cfg.options.cards && !c.options.cards;
                if cfg.board != c.board
                    || !c.options.cards
                    || cfg.options.now_playing != c.options.now_playing
                {
                    clear |= cfg.options.now_playing;
                    deck = Cards::default()
                }
                if cfg.board != c.board {
                    allowed = None;
                }
                if cfg.board != c.board
                    || !c.options.agents
                    || cfg.options.providers() != c.options.providers()
                {
                    events = Events::default();
                }
                if cfg.board != c.board || !c.options.usage {
                    usage = crate::usage::Feed::default();
                }
                cfg = c;
                next = Instant::now();
                continue;
            }
            Ok(Request::Control(b, p)) => {
                if cfg.board.as_ref() != Some(&b) {
                    continue;
                }
                failed = true;
                for attempt in 0..3 {
                    if attempt != 0 {
                        thread::sleep(Duration::from_millis(150))
                    }
                    if b.transmit(std::slice::from_ref(&p)).is_ok() {
                        failed = false;
                        break;
                    }
                }
                let _ = updates.send(Update {
                    board: b,
                    online: !failed,
                    failed,
                });
                continue;
            }
            Err(mpsc::RecvTimeoutError::Disconnected) => break,
            Err(_) => {}
        }
        next = Instant::now() + Duration::from_secs(2);
        let now = start.elapsed().as_millis() as u64;
        let e = hooks.as_ref().map(|l| l.drain(64)).unwrap_or_default();
        let c = cards.as_ref().map(|l| l.drain(32)).unwrap_or_default();
        let Some(b) = cfg.board.as_ref() else {
            continue;
        };
        let opts = cfg.options.restrict(allowed.unwrap_or(0));
        let mask = opts.providers();
        usage.restrict(mask);
        for (id, t, data) in results.try_iter() {
            sampling = false;
            if id == epoch {
                latest = data.map(|v| (t, v))
            }
        }
        if opts.usage && mask & telemetry::CLAUDE != 0 {
            usage.receive_claude(&e);
        }
        let rows = if opts.agents {
            events.poll(now, e)
        } else {
            vec![]
        };
        if !sampling && allowed.is_some() {
            sampling = sample.try_send((epoch, opts, Instant::now())).is_ok();
        }
        let mut packet = latest
            .as_ref()
            .filter(|(t, _)| t.elapsed() < Duration::from_secs(8))
            .map(|(_, data)| data.clone())
            .unwrap_or_else(|| telemetry::report(None, [0; 2], [255; 3], &[]));
        telemetry::merge_hooks(&mut packet, &rows);
        if opts.usage {
            usage.append(&mut packet);
        }
        // Always advertise the host selection, not the intersection: a saved
        // receiver choice must never enable a provider the host disabled.
        telemetry::select_providers(&mut packet, cfg.options.providers(), mask);
        let mut packets = Vec::new();
        if opts.cards {
            #[cfg(target_os = "linux")]
            let c = if opts.now_playing {
                let mut cards = c;
                for (id, frame) in frames.try_iter() {
                    if id == epoch {
                        cards.push(frame);
                    }
                }
                let _ = music.try_send(epoch);
                cards
            } else {
                c
            };
            if let Some(card) = deck.poll(now, c) {
                clear = card.len() == 2;
                packets.push(card)
            } else if clear {
                packets.push(vec![b'C', 1])
            }
        } else if clear {
            packets.push(vec![b'C', 1])
        }
        let online = b
            .open()
            .and_then(|mut device| {
                let control = device.dashboard(&packet, &telemetry::clock())?;
                // Older receivers have no selection reply in activity-only mode.
                let selected = control
                    .map(|(_, _, m, _)| m)
                    .or(allowed)
                    .unwrap_or(telemetry::ALL);
                if allowed != Some(selected) {
                    allowed = Some(selected);
                    epoch += 1;
                    latest = None;
                    events = Events::default();
                    usage.restrict(cfg.options.providers() & selected);
                }
                if let Some((mode, tap, enabled, finished)) = control {
                    if finished {
                        let _ = thread::Builder::new().spawn(countdown_notice);
                    }
                    if opts.usage && cfg.options.providers() & enabled & telemetry::CODEX != 0 {
                        usage.control(mode, tap);
                    }
                }
                for card in &packets {
                    device.send(card)?;
                }
                Ok(())
            })
            .is_ok();
        if online {
            clear = false
        } else {
            allowed = None;
        }
        if updates
            .send(Update {
                board: b.clone(),
                online,
                failed,
            })
            .is_err()
        {
            break;
        }
    }
}

// Best effort; never wait for the notification service on the USB thread.
fn countdown_notice() {
    #[cfg(target_os = "linux")]
    {
        use zbus::{blocking::Connection, zvariant::Value};
        let Ok(bus) = Connection::session() else {
            return;
        };
        let hints = std::collections::HashMap::<&str, Value>::new();
        let _ = bus.call_method(
            Some("org.freedesktop.Notifications"),
            "/org/freedesktop/Notifications",
            Some("org.freedesktop.Notifications"),
            "Notify",
            &(
                "Shuniu",
                0u32,
                "alarm-clock",
                "Shuniu",
                "Timer finished",
                Vec::<&str>::new(),
                hints,
                -1i32,
            ),
        );
    }
    #[cfg(target_os = "macos")]
    let _ = std::process::Command::new("/usr/bin/osascript")
        .args([
            "-e",
            r#"display notification "Timer finished" with title "Shuniu""#,
        ])
        .output();
}
