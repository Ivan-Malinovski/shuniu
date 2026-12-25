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
        .stdin(Stdio::null())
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
    while Instant::now() < deadline && buf.len() <= 4_194_304 {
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
            Ok(0) => match child.try_wait() {
                Ok(Some(status)) => return status.success().then_some(buf),
                Err(_) => break,
                _ => {}
            },
            Ok(n) => {
                buf.extend_from_slice(&chunk[..n]);
                continue;
            }
            Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {}
            Err(_) => break,
        }
        thread::sleep(Duration::from_millis(5));
    }
    let _ = child.kill();
    let _ = child.wait();
    None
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
    fn processes(&mut self) -> [u8; 2] {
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
                "claude" => 0,
                "codex" => 1,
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
            self.processes()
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
