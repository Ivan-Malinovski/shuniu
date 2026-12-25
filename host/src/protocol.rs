//! Layouts mirror receiver/control.inc. All multibyte fields are little endian.
use anyhow::{Result, ensure};
use serde_json::{Value, json};
pub const MODES: &[&str] = &["performance", "balanced", "endurance", "adaptive"];
pub const WRITES: &[(&str, u8, &[&str])] = &[
    (
        "page",
        b'P',
        &["home", "agents", "system", "layers", "typing", "touchpad"],
    ),
    (
        "menu",
        b'U',
        &[
            "settings",
            "pages",
            "rotation",
            "links",
            "battery",
            "receiver",
            "bluetooth",
            "storage",
            "power",
            "timing",
            "latency",
        ],
    ),
    ("buttons", b'V', &["hide", "show"]),
    ("pet", b'K', &["cat", "silver"]),
    ("rotate", b'R', &["0", "90", "180", "270"]),
    ("power", b'W', MODES),
    ("latency-test", b'z', &["stop", "start"]),
    ("wake-test", b'X', &["stop", "start"]),
    ("adaptive-test", b'J', &["stop", "start"]),
    ("skip-test", b'L', &["stop", "start"]),
    ("latency", b'L', &["normal", "eco"]),
];
pub fn encode(cmd: &str, value: &str, save: bool) -> Option<Vec<u8>> {
    if cmd == "sleep" {
        let seconds = if value == "never" { 0u32 } else { value.parse().ok()? };
        if seconds != 0 && !(30..=86400).contains(&seconds) { return None; }
        let mut bytes = vec![b'Y'];
        bytes.extend(seconds.to_le_bytes());
        return Some(bytes);
    }
    if cmd == "rotations" {
        let mut bits = 0;
        for a in value.split(',') {
            bits |= 1 << ["0", "90", "180", "270"].iter().position(|x| *x == a)?;
        }
        return Some(vec![b'G', bits]);
    }
    let (_, op, values) = WRITES.iter().find(|r| r.0 == cmd)?;
    let i = values.iter().position(|v| *v == value)? as u8;
    Some(match op {
        b'R' => vec![*op, i, save as u8],
        b'W' => vec![*op, i + 1],
        b'L' if cmd == "skip-test" => vec![*op, 120 * i],
        b'L' => vec![*op, 30 + 30 * i],
        _ => vec![*op, i],
    })
}
type Data = [u8; 64];
fn word(r: &Data, i: usize) -> u16 {
    u16::from_le_bytes([r[i], r[i + 1]])
}
fn num(r: &Data, i: usize) -> u32 {
    u32::from_le_bytes(r[i..i + 4].try_into().unwrap())
}
pub fn latency_stats(r: &Data) -> Value {
    let mut result = json!({"unit":"ms", "window":128, "wireless_seconds_left":r[9]});
    for (i, label) in ["receiver", "usb", "left_estimate", "right_estimate"].iter().enumerate() {
        let base = 10 + i * 12;
        let count = word(r, base);
        let mut row = json!({"samples":count});
        for (j, name) in ["last", "median", "p95", "p99", "max"].iter().enumerate() {
            row[*name] = json!((count > 0).then(|| word(r, base + 2 + j * 2) as f64 / 10.0));
        }
        if i >= 2 {
            let bound = r[62 + i - 2];
            row["clock_bound_ms"] = json!((bound > 0 && bound < 255).then(|| bound as f64 / 10.0));
            row["uncertainty"] = json!((count > 0).then(|| word(r, 58 + 2 * (i - 2)) as f64 / 10.0));
        }
        result[*label] = row;
    }
    result
}
#[test]
fn latency_report() {
    let mut r = [0; 64];
    r[34] = 2;
    r[38] = 37;
    r[58] = 80;
    let v = latency_stats(&r);
    assert_eq!(v["left_estimate"]["median"], 3.7);
    assert_eq!(v["left_estimate"]["uncertainty"], 8.0);
    assert!(v["right_estimate"]["median"].is_null());
}

pub fn status(r: &Data) -> Value {
    let mut v = json!({"uptime_ms":num(r,12),"links":r[7],"radio":word(r,18)});
    for (i, key) in [
        "stage",
        "scan_error",
        "link_error",
        "first_drop",
        "attempts",
    ]
    .iter()
    .enumerate()
    {
        v[key] = json!(num(r, 20 + i * 4) as i32);
    }
    for (i, k) in ["left", "right"].iter().enumerate() {
        let up = r[7] & (1 << i) != 0;
        let level = r[8 + i];
        let dbm = r[10 + i] as i8;
        let sub = num(r, 40 + 4 * i) as i32;
        v[k] = json!({"connected":up,"battery_pct":(up&&level<=100).then_some(level),"rssi_dbm":(up&&dbm!=127).then_some(dbm),"subscribed":up&&sub==1,"subscription_rc":sub,"remembered":r[16+i]!=0,"frames":num(r,48+4*i),"presses":num(r,56+4*i)});
    }
    v
}
pub fn policy(r: &Data) -> Option<Value> {
    if &r[7..9] != b"Q\x01" || !(1..=3).contains(&r[9]) {
        return None;
    }
    let mut v = json!({"profile":MODES[r[9] as usize-1],"requested_latency":r[12]});
    if r[24] & 0x80 != 0 {
        v["adaptive_test"] = json!(r[24] & 0x40 != 0);
    }
    if r[14] >= 4 {
        v["wake_hits"] = json!(r[26]);
        v["wake_probes"] = json!(r[27]);
    }
    if r[14] >= 4 && r[15] == 4 && matches!(r[9], 2 | 3) {
        v["profile"] = json!("adaptive");
        v["sleep_armed"] = json!(r[9] == 3);
        v["phase"] = json!(match r[12] { 30 => "active", 60 => "eco", 120 => "idle", _ => "unknown" });
    }
    if r[24] & 0x20 != 0 { v["phase"] = json!("fixed120"); }
    for (i, k) in ["left", "right"].iter().enumerate() {
        let up = r[24] & (1 << i) != 0;
        let interval = word(r, 16 + i * 4);
        let ok = up && interval > 0;
        let state = if !up {
            "offline"
        } else if r[10 + i] == r[9] {
            "applied"
        } else {
            match r[10 + i] {
                253 => "discovery",
                254 => "legacy",
                255 => "retry",
                _ => "pending",
            }
        };
        v[k] = json!({"state":state,"interval_ms":ok.then_some(interval as f64*1.25),"latency":ok.then_some(word(r,18+i*4))});
        if r[24] & 16 != 0 && up && r[10+i] != 0 {
            v[k]["power_version"] = json!(if r[24] & (4 << i) != 0 { 2 } else { 1 });
        }
        if up && r[25] == 1 {
            let base = 32 + 16 * i;
            for (j, key) in ["connect_ms", "ready_ms", "timing_requests", "timing_rc"].iter().enumerate() {
                let value = num(r, base + 4 * j) as i32;
                v[k][*key] = json!((j >= 2 || value >= 0).then_some(value));
            }
        }
    }
    Some(v)
}
pub fn receipt(r: &Data, p: &[u8]) -> Option<bool> {
    if p.len() != 5 || p[0] != b'W' || r[28] & 127 != p[1] || r[29..32] != p[2..] {
        return None;
    }
    Some(r[28] & 128 == 0)
}
pub fn perf(r: &Data) -> Value {
    let mut out = json!({"last_pixels":num(r,8),"last_us":num(r,12),"transfers":num(r,16)});
    if r[20] == 1 {
        for (index, key) in ["peak_us", "fifo_bursts", "gpio_replays", "skipped_batches", "touch_polls"].iter().enumerate() {
            out[*key] = json!(num(r, 24 + index * 4));
        }
    }
    if r[21] == 1 {
        for (i, side) in ["left", "right"].iter().enumerate() {
            for (j, label) in ["encryption_ms", "discovery_ms", "subscription_ms"].iter().enumerate() {
                let ms = word(r, 44 + 6 * i + 2 * j);
                out[*side][*label] = json!((ms != 65535).then_some(ms));
            }
        }
    }
    if r[22] == 1 {
        for (i, side) in ["left", "right"].iter().enumerate() {
            out[*side]["connect_failures"] = json!(word(r, 56 + 4 * i));
            out[*side]["last_connect_error"] = json!(word(r, 58 + 4 * i) as i16);
        }
    }
    out
}
pub fn metadata(r: &Data) -> Value {
    let mut out = json!({});
    for(i,key)in "records malformed loaded load_rc probe_before store_rc usb_retries agent_bits agent_stamp persisted retry_rc saves_retried".split_whitespace().enumerate(){out[key]=json!(num(r,8+4*i)as i32)}
    for (i, k) in ["left", "right"].iter().enumerate() {
        let ms = word(r, 56 + 4 * i) as f64 * 1.25;
        let latency = word(r, 58 + 4 * i);
        if ms > 0. {
            out[k] =
                json!({"interval_ms":ms,"latency":latency,"max_idle_ms":ms*(1.+latency as f64)})
        }
    }
    out
}
pub fn decode(mut data: &[u8]) -> Result<Vec<u8>> {
    let mut palette = [
        0x18e5u16, 0xff59, 0x9ed6, 0xfd6c, 0x3189, 0xd65c, 0x69ed, 0xb32e,
    ];
    if data.starts_with(b"RGB5") {
        ensure!(data.len() >= 20);
        for (i, v) in palette.iter_mut().enumerate() {
            *v = u16::from_le_bytes([data[4 + i * 2], data[5 + i * 2]])
        }
        data = &data[20..]
    }
    const SIZE: usize = 480 * 272 * 3;
    let mut rgb = Vec::with_capacity(SIZE);
    for &b in data {
        let c = palette[(b >> 5) as usize] as u32;
        let color = [
            ((c >> 11) * 255 / 31) as u8,
            (((c >> 5) & 63) * 255 / 63) as u8,
            ((c & 31) * 255 / 31) as u8,
        ];
        for _ in 0..=(b & 31) {
            rgb.extend_from_slice(&color)
        }
        ensure!(rgb.len() <= SIZE)
    }
    ensure!(rgb.len() == SIZE);
    Ok(rgb)
}
pub fn screenshot(data: &[u8], path: &std::path::Path) -> Result<()> {
    let pixels = decode(data)?;
    let mut enc = png::Encoder::new(std::fs::File::create_new(path)?, 480, 272);
    enc.set_color(png::ColorType::Rgb);
    enc.set_depth(png::BitDepth::Eight);
    let mut w = enc.write_header()?;
    w.write_image_data(&pixels)?;
    w.finish()?;
    Ok(())
}

#[test]
fn performance_extension_is_opt_in() {
    let mut report = [0; 64];
    report[40..44].copy_from_slice(&123456u32.to_le_bytes());
    assert!(perf(&report).get("touch_polls").is_none());
    report[20] = 1;
    assert_eq!(perf(&report)["touch_polls"], 123456);
}

#[test]
fn policy_timing_is_optional_and_signed() {
    let mut r = [0; 64];
    r[7..10].copy_from_slice(&[b'Q',1,2]);
    r[24] = 3;
    assert!(policy(&r).unwrap()["left"].get("ready_ms").is_none());
    r[25] = 1;
    r[36..40].copy_from_slice(&(-1i32).to_le_bytes());
    r[52..56].copy_from_slice(&432i32.to_le_bytes());
    r[60..64].copy_from_slice(&(-16i32).to_le_bytes());
    let value = policy(&r).unwrap();
    assert!(value["left"]["ready_ms"].is_null());
    assert_eq!(value["right"]["ready_ms"],432);
    assert_eq!(value["right"]["timing_rc"],-16);
}

#[test]
fn setup_phase_extension() {
    let mut r = [0; 64];
    assert!(perf(&r).get("left").is_none());
    r[21] = 1;
    for i in 0..6 {
        r[44+2*i..46+2*i].copy_from_slice(&(1000+i as u16).to_le_bytes());
    }
    r[48..50].fill(255);
    let v = perf(&r);
    assert_eq!(v["left"]["encryption_ms"], 1000);
    assert!(v["left"]["subscription_ms"].is_null());
    assert_eq!(v["right"]["discovery_ms"], 1004);
    assert_eq!(v["right"]["subscription_ms"], 1005);
}

#[test]
fn retry_diagnostics_survive_success() {
    let mut r = [0; 64];
    r[21] = 1;
    assert!(perf(&r)["right"].get("connect_failures").is_none());
    r[22] = 1;
    r[56..64].copy_from_slice(&[1, 0, 62, 0, 2, 0, 244, 255]);
    let v = perf(&r);
    assert_eq!(v["left"]["connect_failures"], 1);
    assert_eq!(v["left"]["last_connect_error"], 62);
    assert_eq!(v["right"]["connect_failures"], 2);
    assert_eq!(v["right"]["last_connect_error"], -12);
}

#[test]
fn adaptive_uses_existing_sleep_ack() {
    let mut r = [0; 64];
    r[7..16].copy_from_slice(&[b'Q',1,3,3,3,60,1,4,4]);
    r[24] = 3;
    assert_eq!(encode("power", "adaptive", false).unwrap(), [b'W',4]);
    let value = policy(&r).unwrap();
    assert_eq!(value["profile"],"adaptive");
    assert_eq!(value["phase"],"eco");
    assert_eq!(value["sleep_armed"], true);
    r[9..12].fill(2);
    let early = policy(&r).unwrap();
    assert_eq!(early["sleep_armed"], false);
    assert_eq!(early["profile"], "adaptive");
    assert_eq!(early["left"]["state"], "applied");
    r[9..12].fill(3);
    assert_eq!(value["left"]["state"],"applied");
    r[12]=30;
    assert_eq!(policy(&r).unwrap()["phase"],"active");
    r[12]=120;
    assert_eq!(policy(&r).unwrap()["phase"],"idle");
    r[14]=0;
    assert_eq!(policy(&r).unwrap()["profile"],"endurance");
}

#[test]
fn accelerated_policy() {
    assert_eq!(encode("adaptive-test", "start", false), Some(vec![b'J', 1]));
    assert_eq!(encode("adaptive-test", "stop", false), Some(vec![b'J', 0]));
    let mut r = [0; 64];
    r[7..10].copy_from_slice(b"Q\x01\x02");
    assert!(policy(&r).unwrap().get("adaptive_test").is_none());
    r[24] = 0xc0;
    let v = policy(&r).unwrap();
    assert_eq!(v["adaptive_test"], true);
    assert_eq!(v["left"]["state"], "offline");
}

#[test]
fn sleep_limits() {
    for value in ["1", "29", "86401", "-1"] { assert!(encode("sleep",value,false).is_none()); }
    for value in ["30", "60", "86400", "never"] { assert!(encode("sleep",value,false).is_some()); }
}

// N report extension. Zero stamps are absent, not a measured zero duration.
pub fn wake_trial(n: &Data) -> Option<Value> {
    if n[17] & 0xfe != 0xa0 || &n[7..9] != b"N\x01" { return None; }
    let mut v = json!({"armed": n[17] & 1 != 0});
    let touch = num(n, 18);
    for (i, label) in ["touch", "attempt", "ready", "first_press", "recovery"].iter().enumerate() {
        let stamp = num(n, 18 + 4*i);
        let delta = stamp.wrapping_sub(touch);
        v[format!("{label}_uptime_ms")] = json!((stamp != 0).then_some(stamp));
        if i > 0 {
            v[format!("touch_to_{label}_ms")] = json!((stamp != 0 && touch != 0 && delta < 120000).then_some(delta));
        }
    }
    Some(v)
}
#[test]
fn wake_report_is_optional_and_wrap_safe() {
    assert_eq!(encode("skip-test", "start", false), Some(vec![b'L', 120]));
    assert_eq!(encode("skip-test", "stop", false), Some(vec![b'L', 0]));
    assert_eq!(encode("wake-test", "start", false), Some(vec![b'X', 1]));
    let mut n = [0; 64];
    n[7..9].copy_from_slice(b"N\x01");
    assert!(wake_trial(&n).is_none());
    n[17] = 0xa1;
    assert_eq!(wake_trial(&n).unwrap()["armed"], true);
    n[17] = 0xa0;
    n[18..22].copy_from_slice(&(u32::MAX-99).to_le_bytes());
    n[30..34].copy_from_slice(&850u32.to_le_bytes());
    let result = wake_trial(&n).unwrap();
    assert_eq!(result["touch_to_first_press_ms"], 950);
    assert!(result["touch_to_ready_ms"].is_null());
}

// Optional N extension; the old right-side one-shot record stays at 17..38.
pub fn wake_history(n: &Data) -> Option<Value> {
    if n[38] != 1 || &n[7..9] != b"N\x01" { return None; }
    let mut result = json!({});
    for (i, side) in ["left", "right"].iter().enumerate() {
        let at = 39 + i * 12;
        let flags = n[at];
        if flags & 1 == 0 {
            result[*side] = Value::Null;
            continue;
        }
        let mut v = json!({"zero_requested": flags & 2 != 0, "fallback": flags & 4 != 0,
                           "advertised": flags & 8 != 0});
        if n[63] == 1 {
            v["peer_requests_mod16"] = json!(n[at+1] & 15);
            v["updates_mod16"] = json!(n[at+1] >> 4);
        }
        for (j, label) in ["touch_to_adv_ms", "adv_to_attempt_ms", "touch_to_attempt_ms",
                           "touch_to_ready_ms", "touch_to_first_press_ms"].iter().enumerate() {
            let ms = word(n, at + 2 + 2*j);
            v[*label] = json!((ms != u16::MAX).then_some(ms));
        }
        result[*side] = v;
    }
    Some(result)
}
#[test]
fn wake_history_is_optional_and_side_specific() {
    let mut n = [0; 64];
    n[7..9].copy_from_slice(b"N\x01");
    assert!(wake_history(&n).is_none());
    n[38] = 1;
    n[51] = 11;
    n[53..55].copy_from_slice(&859u16.to_le_bytes());
    n[61..63].copy_from_slice(&u16::MAX.to_le_bytes());
    let h = wake_history(&n).unwrap();
    assert!(h["left"].is_null());
    assert_eq!(h["right"]["zero_requested"], true);
    assert_eq!(h["right"]["touch_to_adv_ms"], 859);
    assert_eq!(h["right"]["adv_to_attempt_ms"], 0);
    assert!(h["right"]["touch_to_first_press_ms"].is_null());
    assert!(h["right"].get("updates_mod16").is_none());
    n[63] = 1;
    n[52] = 0x13;
    let h = wake_history(&n).unwrap();
    assert_eq!(h["right"]["peer_requests_mod16"], 3);
    assert_eq!(h["right"]["updates_mod16"], 1);
    n[39] = 5;
    assert_eq!(wake_history(&n).unwrap()["left"]["fallback"], true);
}
