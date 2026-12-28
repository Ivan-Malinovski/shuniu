mod touch;
mod timer;
use clap::Parser;
use serde_json::{Value, json};
use shuniu::{
    companion::{Config, Request, Worker},
    ipc, plugins, protocol as p,
    telemetry::Options,
    usb::{self, Board},
};
use std::{
    process::ExitCode,
    thread,
    time::{Duration, Instant},
};
#[derive(Parser)]
#[command(
    version,
    about = "Shuniu JSON v1. Run schema for commands. Writes require --device."
)]
struct Args {
    command: String,
    args: Vec<String>,
    #[arg(long)]
    device: Option<String>,
    #[arg(long)]
    dry_run: bool,
    #[arg(long)]
    save: bool,
    #[arg(long,value_parser=clap::value_parser!(u64).range(1..=120))]
    wait: Option<u64>,
    #[arg(long)]
    ttl: Option<u32>,
    #[arg(long)]
    confirm_boot: bool,
    #[arg(long)]
    confirm_touch: bool,
    #[arg(long)]
    herdr: bool,
    #[arg(long)]
    agents: bool,
    #[arg(long)]
    cards: bool,
    /// Disable Claude activity and plan limits, even when --agents or --usage is set.
    #[arg(long)]
    no_claude: bool,
    /// Disable Codex activity and polling, even when --agents or --usage is set.
    #[arg(long)]
    no_codex: bool,
    /// Show plan limits from Codex app-server and Claude Code status-line updates.
    #[arg(long)]
    usage: bool,
    /// Include local Linux MPRIS playback in Home cards.
    #[arg(long)]
    now_playing: bool,
    /// Wait through login until the exact receiver is present (serve only).
    #[arg(long)]
    wait_device: bool,
}
struct Error(u8, Value);
impl From<anyhow::Error> for Error {
    fn from(_: anyhow::Error) -> Self {
        Self(
            4,
            json!({"error":"Check receiver, HID permissions, firmware and local endpoints","kind":"IO"}),
        )
    }
}
type Result<T> = std::result::Result<T, Error>;
fn invalid(s: &str) -> Error {
    Error(2, json!({"error":s}))
}
fn emit(mut v: Value, code: u8) -> ExitCode {
    v["v"] = json!(1);
    v["ok"] = json!(code == 0);
    println!("{v}");
    ExitCode::from(code)
}
fn select(rows: Vec<Board>, id: Option<&str>) -> Result<Board> {
    let mut matches = rows
        .into_iter()
        .filter(|b| id.is_none_or(|x| x == b.id()))
        .collect::<Vec<_>>();
    if matches.len() != 1 {
        return Err(Error(
            3,
            json!({"error":"Need exactly one matching receiver","matches":matches.len()}),
        ));
    }
    Ok(matches.pop().unwrap())
}
fn policy(data: &[u8; 64]) -> Result<Value> {
    p::policy(data).ok_or_else(|| Error(5, json!({"error":"Power protocol v1 unavailable"})))
}
fn query_available(b: &Board, op: u8) -> Result<Option<[u8; 64]>> {
    match b.query(op) {
        Ok(data) => Ok(Some(data)),
        Err(e)
            if matches!(
                e.downcast_ref::<std::fs::TryLockError>(),
                Some(std::fs::TryLockError::WouldBlock)
            ) =>
        {
            Ok(None)
        }
        Err(e) => Err(e.into()),
    }
}
fn power(b: &Board, mut packet: Vec<u8>, mut result: Value, wait: Option<u64>) -> Result<Value> {
    let mut d = b.open()?;
    let prev = d.query(b'Q')?;
    policy(&prev)?;
    if packet[1] == 4 && prev[14] < 4 {
        return Err(Error(5, json!({"error":"Adaptive unavailable; update receiver"})));
    }
    if prev[13] != 1 {
        return Err(Error(
            5,
            json!({"error":"Power receipts unavailable; update receiver"}),
        ));
    }
    let mut token = [0; 3];
    while token == [0; 3] || token == prev[29..32] {
        getrandom::fill(&mut token)
            .map_err(|_| Error(4, json!({"error":"Cannot create receipt"})))?
    }
    packet.extend(token);
    d.send(&packet)?;
    drop(d);
    let Some(secs) = wait else { return Ok(result) };
    let deadline = Instant::now() + Duration::from_secs(secs);
    let mut last = Value::Null;
    loop {
        if let Some(data) = query_available(b, b'Q')? {
            last = policy(&data)?;
            match p::receipt(&data, &packet) {
                Some(false) => {
                    return Err(Error(
                        7,
                        json!({"error":"Receiver could not save profile","policy":last}),
                    ));
                }
                Some(true)
                    if last["profile"] == result["value"]
                        && ["left", "right"]
                            .iter()
                            .all(|s| last[s]["state"] == "applied") =>
                {
                    result["delivery"] = json!("confirmed");
                    result["policy"] = last;
                    return Ok(result);
                }
                _ => {}
            }
        }
        if Instant::now() >= deadline {
            if last.is_null() {
                return Err(Error(
                    4,
                    json!({"error":"Receiver busy after write; setting may still apply"}),
                ));
            }
            return Err(Error(
                6,
                json!({"error":"Not confirmed; setting may still apply","policy":last}),
            ));
        }
        thread::sleep(
            Duration::from_millis(500).min(deadline.saturating_duration_since(Instant::now())),
        )
    }
}
const READS: &[&str] = &[
    "devices",
    "status",
    "policy",
    "performance",
    "graphics",
    "latency-stats",
    "pad-stats",
    "pad-compare",
    "schema",
    "metadata",
    "watch",
    "doctor",
];
fn schema() -> Value {
    let mut v = json!({"read":READS,"write":{"sleep":"Adaptive seconds 30..86400 or never","rotations":"comma-separated angles"},"local":["card ID TEXT [--ttl N]","notify TEXT","todos FILE","event AGENT STATE [SLOT]","claude-usage < status.json"],"other":["screenshot NEW.png","serve --device ID [--herdr --agents --usage --no-claude --no-codex --cards --now-playing --wait-device]","boot --device ID --confirm-boot"],"options":{"power":"--wait 1..120","rotate":"--save"}});
    v["timer"] = json!({"read":"timer status", "write":["timer start 15m (1..5999 seconds; s, m or h)", "pomodoro start", "timer pause|resume|skip|cancel|toggle"], "requires":"--device ID for writes"});
    v["touch"] = json!({"read":"touch status", "diagnostics":"touch filters", "backup":"touch backup --device ID", "persistent":"touch precision|filter-0..filter-8|noise-0..noise-5|mini-0|mini-1|first-off|first-on|shape-off|shape-on|sito-off|sito-on|factory --device ID --confirm-touch"});
    for (key, _, choices) in p::WRITES {
        v["write"][key] = json!(choices)
    }
    v
}
fn local(a: &Args) -> Result<Value> {
    let args = &a.args;
    let ttl = a.ttl.unwrap_or(60);
    let card = match (a.command.as_str(), args.as_slice()) {
        ("claude-usage", []) => {
            use std::io::Read;
            const MAX: u64 = 256 * 1024;
            let mut input = Vec::new();
            std::io::stdin().lock().take(MAX + 1).read_to_end(&mut input)
                .map_err(|_| invalid("Could not read status line"))?;
            if input.len() > MAX as usize { return Err(invalid("Status line too large")); }
            let Some(msg) = shuniu::claude_usage(&input).map_err(|_| invalid("Invalid status line"))? else {
                return Ok(json!({"delivery":"no-limits"}));
            };
            let sent = !a.dry_run && ipc::send(ipc::EVENTS, msg.as_bytes()).is_ok();
            return Ok(json!({"delivery":if a.dry_run{"dry-run"}else if sent{"sent"}else{"offline"}}));
        }
        ("event", [agent, state, ..]) if args.len() <= 3 => {
            let e = plugins::event(agent, state, args.get(2).map_or("default", String::as_str))
                .map_err(|_| invalid("Invalid agent event"))?;
            let sent = !a.dry_run && ipc::send(ipc::EVENTS, e.as_bytes()).is_ok();
            return Ok(
                json!({"delivery":if a.dry_run{"dry-run"}else if sent{"sent"}else{"offline"}}),
            );
        }
        ("card", [id, text]) => plugins::Card {
            v: 1,
            id: id.clone(),
            text: text.clone(),
            ttl,
        },
        ("notify", [text]) => plugins::Card {
            v: 1,
            id: "notify".into(),
            text: text.clone(),
            ttl,
        },
        ("todos", [file]) => {
            let text =
                std::fs::read_to_string(file).map_err(|_| invalid("Cannot read Markdown file"))?;
            plugins::Card {
                v: 1,
                id: "todos".into(),
                text: format!("TODO: {} OPEN", plugins::todos(&text)),
                ttl: 90,
            }
        }
        _ => return Err(invalid("Invalid local command; run schema")),
    };
    card.validate()
        .map_err(|_| invalid("Invalid card id, text or TTL"))?;
    if !a.dry_run {
        ipc::send(ipc::CARDS, &serde_json::to_vec(&card).unwrap())?
    }
    Ok(json!({"delivery":if a.dry_run{"dry-run"}else{"sent"},"id":card.id}))
}
fn execute(a: Args) -> Result<Value> {
    let cmd = a.command.as_str();
    let val = a.args.first().map_or("", String::as_str);
    if a.now_playing && !cfg!(target_os = "linux") { return Err(invalid("Now Playing requires Linux MPRIS")); }
    if a.confirm_touch && (cmd != "touch" || touch::mode(val).is_none()) {
        return Err(invalid("Unexpected --confirm-touch"));
    }
    if (a.save && cmd != "rotate")
        || (a.wait.is_some() && cmd != "power")
        || (a.ttl.is_some() && !matches!(cmd, "card" | "notify"))
        || a.confirm_boot != (cmd == "boot")
        || ((a.herdr || a.agents || a.usage || a.no_claude || a.no_codex || a.cards || a.now_playing || a.wait_device) && cmd != "serve")
    {
        return Err(invalid("Invalid options; boot requires --confirm-boot"));
    }
    if matches!(cmd, "card" | "notify" | "todos" | "event" | "claude-usage") {
        if a.device.is_some() {
            return Err(invalid("Local commands target the companion"));
        }
        return local(&a);
    }
    if matches!(cmd, "timer" | "pomodoro") {
        return timer::execute(&a);
    }
    let read = READS.contains(&cmd);
    let special = matches!(cmd, "boot" | "serve" | "screenshot");
    let n = if read || matches!(cmd, "boot" | "serve") {
        0
    } else {
        1
    };
    if a.args.len() != n || ((read || special) && a.dry_run) {
        return Err(invalid("Unexpected argument count or --dry-run"));
    }
    if cmd == "schema" {
        return Ok(schema());
    }
    if cmd == "touch" {
        return touch::execute(val, &a);
    }
    let mut packet = vec![];
    let mut result = json!({"command":cmd,"value":val,"persistent":a.save||matches!(cmd,"power"|"rotations"|"sleep"),"delivery":"sent"});
    if !read && !special {
        packet = p::encode(cmd, val, a.save)
            .ok_or_else(|| invalid("Unknown command or invalid value; run schema"))?;
        if a.dry_run {
            result["delivery"] = json!("dry-run");
            return Ok(result);
        }
    }
    if !read && cmd != "screenshot" && a.device.as_deref().is_none_or(str::is_empty) {
        return Err(invalid("Select --device using devices before writing"));
    }
    if a.wait_device
        && !a.device.as_ref().is_some_and(|id| {
            id.len() == 16
                && id
                    .bytes()
                    .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
        })
    {
        return Err(invalid("Use an exact id from devices with --wait-device"));
    }
    let mut waiting = false;
    let rows = loop {
        let rows = usb::discover()?;
        if !a.wait_device || rows.iter().any(|b| Some(b.id()) == a.device) {
            break rows;
        }
        if !waiting {
            emit(json!({"connected":false,"waiting":true}), 0);
            waiting = true;
        }
        thread::sleep(Duration::from_secs(2));
    };
    if matches!(cmd, "devices" | "doctor") {
        let mut out = json!({"devices":rows.iter().map(|b|json!({"id":b.id(),"vid":format!("{:04x}",b.vid),"pid":format!("{:04x}",b.pid)})).collect::<Vec<_>>()});
        if cmd == "doctor" {
            out["os"] = json!(std::env::consts::OS);
            out["version"] = json!(env!("CARGO_PKG_VERSION"));
            out["unique"] = json!(rows.len() == 1)
        }
        return Ok(out);
    }
    let b = select(rows, a.device.as_deref())?;
    match cmd {
        "status" => return Ok(p::status(&b.query(b'D')?)),
        "policy" => {
            let q = b.query(b'Q')?;
            let mut v = policy(&q)?;
            if q[24] & 16 != 0 {
                let n = b.query(b'N')?;
                if let Some(history) = p::wake_history(&n) { v["last_wake"] = history; }
                if let Some(trial) = p::wake_trial(&n) { v["wake_test"] = trial; }
                v["adaptive_seconds"] = json!(u32::from_le_bytes(n[9..13].try_into().unwrap()));
            }
            return Ok(v);
        }
        "sleep" => {
            let mut d = b.open()?;
            if d.query(b'Q')?[24] & 16 == 0 { return Err(invalid("Update receiver first")); }
            let n = d.query(b'N')?;
            let last = u32::from_le_bytes(n[13..17].try_into().unwrap());
            let seconds = u32::from_le_bytes(packet[1..5].try_into().unwrap());
            let token = ((last >> 17) & 0x3fff) % 0x3fff + 1;
            let request = seconds | (token << 17);
            packet[1..5].copy_from_slice(&request.to_le_bytes());
            d.send(&packet)?;
            drop(d);
            for _ in 0..30 {
                thread::sleep(Duration::from_millis(100));
                if let Some(n) = query_available(&b, b'N')? {
                    let ack = u32::from_le_bytes(n[13..17].try_into().unwrap());
                    if ack == request && n[9..13] == seconds.to_le_bytes() {
                        result["delivery"] = json!("saved");
                        return Ok(result);
                    }
                    if ack == (request | (1 << 31)) { return Err(invalid("Sleep save failed")); }
                }
            }
            return Err(Error(5, json!({"error":"Save not confirmed; check policy"})));
        }
        "pad-compare" => return Ok(p::pad_compare(&b.open()?.pad_compare()?)),
        "pad-stats" => return Ok(p::pad_stats(&b.query(b'd')?)),
        "latency-stats" => return Ok(p::latency_stats(&b.query(b'Z')?)),
        "graphics" => {
            let (base, pacing) = b.open()?.graphics()?;
            return Ok(p::graphics(&base, pacing.as_ref()));
        }
        "performance" => return Ok(p::perf(&b.query(b'F')?)),
        "metadata" => return Ok(p::metadata(&b.query(b'M')?)),
        "watch" => loop {
            if let Some(r) = query_available(&b, b'D')? {
                emit(p::status(&r), 0);
            }
            thread::sleep(Duration::from_secs(1))
        },
        "screenshot" => {
            let data = b.open()?.snapshot()?;
            p::screenshot(&data, val.as_ref())?;
            return Ok(json!({"output":val}));
        }
        "boot" => b.open()?.boot()?,
        "power" => return power(&b, packet, result, a.wait),
        "serve" => {
            let worker = Worker::start()?;
            let options = Options {
                herdr: a.herdr,
                agents: a.agents,
                usage: a.usage,
                no_claude: a.no_claude,
                no_codex: a.no_codex,
                cards: a.cards || a.now_playing,
                now_playing: a.now_playing,
            };
            worker
                .tx
                .send(Request::Configure(Config {
                    board: Some(b),
                    options,
                }))
                .map_err(|_| Error(4, json!({"error":"Worker unavailable"})))?;
            let mut prior = None;
            while let Ok(u) = worker.rx.recv() {
                if prior != Some(u.online) {
                    emit(
                        json!({"connected":u.online,"cards":worker.cards&&options.cards,"hooks":worker.hooks&&a.agents}),
                        0,
                    );
                    prior = Some(u.online)
                }
            }
            return Err(Error(4, json!({"error":"Worker stopped"})));
        }
        "skip-test" => {
            let mut d = b.open()?;
            let q = d.query(b'Q')?;
            if q[15] != 4 || q[24] & 0x40 != 0 { return Err(invalid("Requires Adaptive without accelerated sleep")); }
            d.send(&packet)?;
            let after = d.query(b'Q')?;
            if (after[24] & 0x20 != 0) != (val == "start") { return Err(invalid("Skip override not confirmed")); }
            result["policy"] = policy(&after)?;
        }
        "wake-test" => {
            let mut d = b.open()?;
            let q = d.query(b'Q')?;
            if q[24] & 16 == 0 || p::wake_trial(&d.query(b'N')?).is_none() {
                return Err(invalid("Update receiver for wake-test support"));
            }
            if val == "start" && q[24] & 0x40 == 0 {
                return Err(invalid("Start adaptive-test first"));
            }
            d.send(&packet)?;
            let trial = p::wake_trial(&d.query(b'N')?).ok_or_else(|| invalid("Missing wake-test report"))?;
            if trial["armed"] != (val == "start") {
                return Err(invalid("Wake test not confirmed; check right V2 and test state"));
            }
            result["wake_test"] = trial;
        }
        "adaptive-test" => {
            let before = b.query(b'Q')?;
            if before[24] & 0x80 == 0 || (val == "start" && before[15] != 4) {
                return Err(invalid("Requires adaptive-test firmware and Adaptive profile"));
            }
            b.transmit(&[packet])?;
            let after = b.query(b'Q')?;
            if after[24] & 0xc0 != (if val == "start" { 0xc0 } else { 0x80 }) {
                return Err(invalid("Test state not confirmed; check policy"));
            }
            result["adaptive_test"] = json!(val == "start");
        }
        "rotations" => b.transmit(&[packet, vec![b'U', 2]])?,
        _ => b.transmit(&[packet])?,
    }
    Ok(result)
}
fn main() -> ExitCode {
    let a = match Args::try_parse() {
        Ok(a) => a,
        Err(e) if e.exit_code() == 0 => {
            let _ = e.print();
            return ExitCode::SUCCESS;
        }
        Err(e) => return emit(json!({"error":e.to_string()}), 2),
    };
    match execute(a) {
        Ok(v) => emit(v, 0),
        Err(Error(c, v)) => emit(v, c),
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn watcher_id_contract() {
        let board = Board::new(0x1209, 1, "0123456789ab").unwrap();
        assert_eq!(board.id(), "48766325610c6eb0");
    }
    #[test]
    fn ambiguous() {
        assert!(select(vec![], None).is_err());
        let b = usb::Board::new(0x1209, 1, "0123456789AB").unwrap();
        assert!(!b.id().contains("0123456789AB"));
        assert!(select(vec![b.clone(), b.clone()], Some(&b.id())).is_err());
        assert!(select(vec![b.clone()], Some("bad")).is_err());
        assert!(select(vec![b.clone()], Some(&b.id())).is_ok())
    }
    #[test]
    fn refuse_unsafe() {
        for s in [
            "serve --device invalid --wait-device",
            "status --wait-device",
            "page home",
            "boot",
            "power balanced --wait 0",
            "status --dry-run",
            "pet unknown --dry-run",
            "raw BDOWNLOAD",
            "page home --save",
            "menu power --wait 1",
            "rotate 45 --dry-run",
            "card bad! x --dry-run",
        ] {
            if let Ok(a) =
                Args::try_parse_from(std::iter::once("shuniu").chain(s.split_whitespace()))
            {
                assert!(matches!(execute(a), Err(Error(2, _))), "{s}")
            }
        }
    }
    #[test]
    fn dry_runs() {
        for (key, _, values) in p::WRITES {
            for value in *values {
                let a = Args::try_parse_from(["shuniu", key, value, "--dry-run"]).unwrap();
                assert!(execute(a).is_ok_and(|v| v["delivery"] == "dry-run"))
            }
        }
    }
}
