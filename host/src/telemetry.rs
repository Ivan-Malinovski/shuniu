//! Never inspect prompts, command lines or agent storage. Only counts leave the host.
use crate::plugins::Agent;
use chrono::{Datelike, Local, Timelike};
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::{
    collections::{HashMap, HashSet},
    io::Read,
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};
use sysinfo::{ProcessRefreshKind, ProcessesToUpdate, System, UpdateKind};
#[derive(Copy, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Options {
    pub herdr: bool,
    pub agents: bool,
    pub cards: bool,
    #[serde(default)]
    pub now_playing: bool,
    #[serde(default)]
    pub usage: bool,
    #[serde(default)]
    pub no_claude: bool,
    #[serde(default)]
    pub no_codex: bool,
}
// Wire order follows the original three activity rows.
pub(crate) const HERDR: u8 = 1;
pub(crate) const CLAUDE: u8 = 2;
pub(crate) const CODEX: u8 = 4;
pub(crate) const ALL: u8 = HERDR | CLAUDE | CODEX;
impl Options {
    pub(crate) fn providers(self) -> u8 {
        let native = self.agents || self.usage;
        u8::from(self.herdr) * HERDR
            | u8::from(native && !self.no_claude) * CLAUDE
            | u8::from(native && !self.no_codex) * CODEX
    }
    pub(crate) fn restrict(mut self, enabled: u8) -> Self {
        self.herdr &= enabled & HERDR != 0;
        self.no_claude |= enabled & CLAUDE == 0;
        self.no_codex |= enabled & CODEX == 0;
        self.agents &= !self.no_claude || !self.no_codex;
        self
    }
}
pub fn clock() -> Vec<u8> {
    let t = Local::now();
    vec![
        b'T',
        t.hour() as u8,
        t.minute() as u8,
        t.weekday().num_days_from_monday() as u8,
        t.day() as u8,
        t.month() as u8,
    ]
}
fn output(program: &str, args: &[&str], limit: u64) -> Option<Vec<u8>> {
    capture(program, args, limit, None)
}

// A protocol callback gets an empty slice at startup, then each chunk of stdout.
// Return a complete response or an error to end the child without waiting for EOF.
type Exchange<'a> =
    &'a mut dyn FnMut(&mut std::process::ChildStdin, &[u8]) -> std::io::Result<Option<Vec<u8>>>;
pub(crate) fn capture(
    program: &str,
    args: &[&str],
    limit: u64,
    mut exchange: Option<Exchange<'_>>,
) -> Option<Vec<u8>> {
    let name = if cfg!(windows) {
        format!("{program}.exe")
    } else {
        program.to_owned()
    };
    let exe = std::env::split_paths(&std::env::var_os("PATH")?)
        .filter(|d| d.is_absolute())
        .map(|d| d.join(&name))
        .find(|p| p.is_file())?;
    let mut cmd = Command::new(exe);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x08000000);
    }
    let mut child = cmd
        .args(args)
        .stdin(if exchange.is_some() {
            Stdio::piped()
        } else {
            Stdio::null()
        })
        .stderr(Stdio::null())
        .stdout(Stdio::piped())
        .spawn()
        .ok()?;
    let mut out = child.stdout.take()?;
    let deadline = Instant::now() + Duration::from_millis(limit);
    // Never block on an inherited pipe when a helper or descendant stalls.
    let mut buf = Vec::new();
    let mut chunk = [0; 16384];
    #[cfg(unix)]
    {
        use std::os::fd::AsRawFd;
        // SAFETY: this is our own live, read-only child stdout.
        if unsafe { libc::fcntl(out.as_raw_fd(), libc::F_SETFL, libc::O_NONBLOCK) } < 0 {
            let _ = child.kill();
            let _ = child.wait();
            return None;
        }
    }
    let mut total = 0;
    let mut reply = None;
    let mut size = 0;
    while Instant::now() < deadline && total <= 4_194_304 {
        if let Some(step) = &mut exchange {
            match step(child.stdin.as_mut()?, &chunk[..size]) {
                Ok(None) => (),
                Ok(value) => {
                    reply = value;
                    break;
                }
                Err(_) => break,
            }
        } else {
            buf.extend_from_slice(&chunk[..size]);
        }
        size = 0;
        #[cfg(windows)]
        {
            use std::os::windows::io::AsRawHandle;
            use std::ptr::null_mut;
            let mut avail = 0;
            // SAFETY: owned pipe, no data buffer, only the available-byte count is used.
            let ok = unsafe {
                windows_sys::Win32::System::Pipes::PeekNamedPipe(
                    out.as_raw_handle(),
                    null_mut(),
                    0,
                    null_mut(),
                    &mut avail,
                    null_mut(),
                )
            };
            if ok != 0 && avail == 0 {
                thread::sleep(Duration::from_millis(5));
                continue;
            }
        }
        match out.read(&mut chunk) {
            Ok(0) if exchange.is_some() => break,
            Ok(0) => match child.try_wait() {
                Ok(Some(status)) => return status.success().then_some(buf),
                Err(_) => break,
                _ => {}
            },
            Ok(n) => {
                size = n;
                total += n;
                continue;
            }
            Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {}
            Err(_) => break,
        }
        thread::sleep(Duration::from_millis(5));
    }
    // Closing stdin lets app-server exit cleanly, including through a CLI wrapper.
    if child.stdin.take().is_some() {
        for _ in 0..20 {
            if matches!(child.try_wait(), Ok(Some(_))) {
                return reply;
            }
            thread::sleep(Duration::from_millis(10));
        }
    }
    let _ = child.kill();
    let _ = child.wait();
    reply
}
fn query(program: &str, args: &[&str], limit: u64) -> Option<Value> {
    serde_json::from_slice(&output(program, args, limit)?).ok()
}
fn classic() -> Option<Vec<Agent>> {
    let data = query("herdr", &["agent", "list"], 1200)?;
    data["result"]["agents"]
        .as_array()?
        .iter()
        .map(|a| {
            a.is_object().then(|| {
                (
                    a["agent"].as_str().unwrap_or_default().into(),
                    a["agent_status"].as_str().unwrap_or_default().into(),
                )
            })
        })
        .collect()
}
#[derive(Default)]
struct Core {
    cache: HashMap<String, (Instant, Agent)>,
    cursor: usize,
}
impl Core {
    fn collect(&mut self) -> Option<Vec<Agent>> {
        let ls = query("herdr-core", &["ls", "--json"], 450)?;
        let mut seen = HashSet::new();
        let addrs = ls["terminals"]
            .as_array()?
            .iter()
            .filter_map(|t| {
                let a = t["address"].as_str()?;
                if matches!(
                    t["agent"].as_str()?,
                    "fish" | "bash" | "zsh" | "sh" | "python3"
                ) || a.is_empty()
                    || a.starts_with('-')
                    || a.contains('\0')
                    || !seen.insert(a)
                {
                    return None;
                }
                Some(a)
            })
            .collect::<Vec<_>>();
        let now = Instant::now();
        self.cache
            .retain(|a, r| seen.contains(a.as_str()) && r.0 > now);
        for _ in &addrs {
            if now.elapsed() >= Duration::from_millis(1200) {
                break;
            }
            let a = addrs[self.cursor % addrs.len()];
            self.cursor = (self.cursor + 1) % addrs.len();
            let Some(row) = query("herdr-core", &["get", "--json", a], 450) else {
                continue;
            };
            self.cache.remove(a);
            let status = &row["status"];
            if let Some(app) = status["app"].as_str().filter(|x| !x.is_empty()) {
                let state = match status["state"].as_str().unwrap_or_default() {
                    "waiting" | "needs_input" | "attention" => "blocked",
                    s => s,
                };
                self.cache.insert(
                    a.into(),
                    (now + Duration::from_secs(15), (app.into(), state.into())),
                );
            }
        }
        Some(self.cache.values().map(|x| x.1.clone()).collect())
    }
}
fn summary<'a>(rows: impl Iterator<Item = &'a Agent>, fallback: u8) -> [u8; 6] {
    let mut out = [0u8; 6];
    for (_, s) in rows {
        out[0] = out[0].saturating_add(1);
        let i = match s.to_ascii_lowercase().as_str() {
            "working" => 1,
            "blocked" => 2,
            "done" => 3,
            "idle" => continue,
            _ => 4,
        };
        out[i] = out[i].saturating_add(1)
    }
    out[5] = fallback;
    out
}
pub fn report(
    agents: Option<&[Agent]>,
    processes: [u8; 2],
    metrics: [u8; 3],
    hooks: &[Agent],
) -> Vec<u8> {
    let mut out = vec![b'H', 1, agents.is_some() as u8];
    let rows = agents.unwrap_or_default();
    out.extend(summary(rows.iter(), 0));
    for (i, name) in ["claude", "codex"].iter().enumerate() {
        out.extend(summary(
            rows.iter().chain(hooks).filter(|(app, _)| {
                let s = app.to_ascii_lowercase();
                s == *name || s.strip_suffix("-code") == Some(*name)
            }),
            processes[i],
        ))
    }
    out.extend(metrics);
    out
}
type Samples = HashMap<(sysinfo::Pid, u64), u64>;
pub struct Dashboard {
    system: System,
    old: [Samples; 2],
    until: [Instant; 2],
    gpu: u8,
    next_gpu: Instant,
    core: Core,
}
impl Default for Dashboard {
    fn default() -> Self {
        Self {
            system: System::new(),
            old: Default::default(),
            until: [Instant::now(); 2],
            gpu: 255,
            next_gpu: Instant::now(),
            core: Core::default(),
        }
    }
}
impl Dashboard {
    fn processes(&mut self, options: Options) -> [u8; 2] {
        let mut groups: [Samples; 2] = Default::default();
        self.system.refresh_processes_specifics(
            ProcessesToUpdate::All,
            true,
            ProcessRefreshKind::nothing()
                .with_cpu()
                .with_user(UpdateKind::Always)
                .without_tasks(),
        );
        let Some(uid) = sysinfo::get_current_pid()
            .ok()
            .and_then(|id| self.system.process(id))
            .and_then(|p| p.user_id())
        else {
            return [0, 0];
        };
        for (pid, p) in self.system.processes() {
            if p.user_id() != Some(uid) || p.status() == sysinfo::ProcessStatus::Zombie {
                continue;
            }
            let name = p.name().to_string_lossy().to_ascii_lowercase();
            let i = match name.strip_suffix(".exe").unwrap_or(&name) {
                "claude" if !options.no_claude => 0,
                "codex" if !options.no_codex => 1,
                _ => continue,
            };
            groups[i].insert((*pid, p.start_time()), p.accumulated_cpu_time());
        }
        let now = Instant::now();
        let mut result = [0; 2];
        for (i, g) in groups.iter().enumerate() {
            let ms = g
                .iter()
                .map(|(k, t)| t.saturating_sub(*self.old[i].get(k).unwrap_or(t)))
                .sum::<u64>();
            if g.is_empty() {
                self.until[i] = now;
                continue;
            }
            if ms >= 50 {
                self.until[i] = now + Duration::from_secs(6)
            }
            result[i] = 1 + (self.until[i] > now) as u8;
        }
        self.old = groups;
        result
    }
    pub fn collect(&mut self, options: Options, events: Vec<Agent>) -> Vec<u8> {
        let states = if options.agents {
            self.processes(options)
        } else {
            self.old = Default::default();
            self.until = [Instant::now(); 2];
            [0, 0]
        };
        let mut agents = None;
        if options.herdr {
            let a = classic();
            let b = self.core.collect();
            if a.is_some() || b.is_some() {
                let mut all = a.unwrap_or_default();
                all.extend(b.unwrap_or_default());
                if !options.agents {
                    for row in &mut all {
                        row.0.clear()
                    }
                }
                agents = Some(all)
            }
        } else {
            self.core = Core::default()
        }
        self.system.refresh_cpu_usage();
        self.system.refresh_memory();
        let cpu = self.system.global_cpu_usage().round().clamp(0., 100.) as u8;
        let ram = (100. * self.system.used_memory() as f64
            / self.system.total_memory().max(1) as f64)
            .round()
            .min(100.) as u8;
        if !cfg!(target_os = "macos") && Instant::now() >= self.next_gpu {
            self.next_gpu = Instant::now() + Duration::from_secs(10);
            self.gpu = output(
                "nvidia-smi",
                &[
                    "--query-gpu=utilization.gpu",
                    "--format=csv,noheader,nounits",
                ],
                1000,
            )
            .and_then(|b| {
                std::str::from_utf8(&b)
                    .ok()?
                    .lines()
                    .next()?
                    .trim()
                    .parse::<u8>()
                    .ok()
            })
            .filter(|x| *x <= 100)
            .unwrap_or(255)
        }
        report(
            agents.as_deref(),
            states,
            [cpu, ram, self.gpu],
            if options.agents { &events } else { &[] },
        )
    }
}

/// Hook counts must reflect the current tick, even when Herdr is slow.
pub fn merge_hooks(packet: &mut [u8], hooks: &[Agent]) {
    let extra = report(None, [0; 2], [0; 3], hooks);
    for start in [9, 15] {
        for i in start..start + 5 {
            packet[i] = packet[i].saturating_add(extra[i]);
        }
    }
}

// H/v1 payload offsets 24..46 hold the optional usage extension. Byte 46
// carries a tagged mask even when all agents are off or activity is the only feed.
pub(crate) fn select_providers(packet: &mut Vec<u8>, host: u8, active: u8) {
    if active & HERDR == 0 {
        packet[2] = 0;
    }
    for (i, flag) in [HERDR, CLAUDE, CODEX].into_iter().enumerate() {
        if active & flag == 0 {
            packet[3 + 6 * i..9 + 6 * i].fill(0);
        }
    }
    packet.resize(48, 0);
    packet[46] = 0x80 | host;
    if active & CODEX == 0 {
        packet[47] = 0; // optional Codex reset bank
    }
}

#[cfg(test)]
mod provider_tests {
    use super::*;
    #[test]
    fn receiver_can_only_narrow_host_selection() {
        for host in 0..=ALL {
            let opts = Options {
                agents: true,
                usage: true,
                herdr: host & HERDR != 0,
                no_claude: host & CLAUDE == 0,
                no_codex: host & CODEX == 0,
                ..Default::default()
            };
            for receiver in 0..=ALL {
                let active = opts.restrict(receiver).providers();
                assert_eq!(active, host & receiver);
                let mut packet = vec![1; 24];
                select_providers(&mut packet, host, active);
                assert_eq!(packet[46], 0x80 | host);
                assert_eq!(packet[2], active & HERDR);
                assert_eq!(&packet[21..24], &[1; 3]);
                for i in 0..3 {
                    assert_eq!(
                        &packet[3 + 6 * i..9 + 6 * i],
                        &[u8::from(active & (1 << i) != 0); 6]
                    );
                }
            }
        }
    }
}
