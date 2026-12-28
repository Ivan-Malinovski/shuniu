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
pub fn pad_compare(r: &Data) -> Value {
    let steps = |base: usize| -> Vec<Value> {
        (0..7)
            .take_while(|i| r[base + 1 + 3*i] != 0)
            .map(|i| json!({
                "max_axis_raw": r[base + 1 + 3*i], "ms": word(r, base + 2 + 3*i),
                "usb_complete": r[base] & (1 << i) != 0
            }))
            .collect()
    };
    let candidate = r[38] == b'C';
    let mut result = json!({"valid": r[9] != 0, "held": r[9] == 1, "samples": word(r, 10),
        "still_samples": if candidate { 0 } else { word(r, 12) },
        "pause_ms": if candidate { 0 } else { word(r, 14) },
        "initial": steps(16), "restart": if candidate { vec![] } else { steps(40) }});
    if matches!(r[38], b'R' | b'C' | b'N') {
        result["sample_gaps"] = json!(r[39]);
        result["trailing_still_ms"] = json!(word(r, 62));
        if candidate {
            result["candidate"] = json!({"still_samples":word(r, 12),
                "pause_ms":word(r, 14), "steps":steps(40)});
        }
    }
    result
}
#[test]
fn paired_motion() {
    let mut r = [0; 64];
    assert_eq!(pad_compare(&r)["valid"], false);
    r[9] = 2;
    r[14..16].copy_from_slice(&2000u16.to_le_bytes());
    r[16..20].copy_from_slice(&[1, 8, 41, 0]);
    r[40..47].copy_from_slice(&[2, 1, 0, 9, 2, 10, 9]);
    let t = pad_compare(&r);
    assert_eq!(t["initial"][0]["max_axis_raw"], 8);
    assert_eq!(t["pause_ms"], 2000);
    assert_eq!(t["restart"][0]["usb_complete"], false);
    assert_eq!(t["restart"][1]["usb_complete"], true);
    assert_eq!(t["restart"][1]["ms"], 2314);
    assert!(t["candidate"].is_null());
    r[38] = b'C';
    r[39] = 2;
    r[62] = 90;
    r[14..16].copy_from_slice(&320u16.to_le_bytes());
    let c = pad_compare(&r);
    assert_eq!(c["candidate"]["steps"], t["restart"]);
    assert_eq!(c["candidate"]["pause_ms"], 320);
    assert_eq!(c["restart"], json!([]));
    assert_eq!(c["pause_ms"], 0);
    assert_eq!(c["sample_gaps"], 2);
    assert_eq!(c["trailing_still_ms"], 90);
}
pub fn pad_stats(r: &Data) -> Value {
    let count = word(r, 10);
    let mut result = json!({"unit":"ms", "window":128, "samples":count,
        "completed":num(r, 22), "path":"GT911 read to native USB completion"});
    for (j, name) in ["last", "median", "p95", "p99", "max"].iter().enumerate() {
        result[*name] = json!((count > 0).then(|| word(r, 12 + j * 2) as f64 / 10.0));
    }
    if &r[26..28] == b"F1" {
        let completed = r[29];
        let steps: Vec<_> = (0..7)
            .map(|i| (i, 32 + 4 * i))
            .take_while(|(_, off)| r[off + 3] != 0)
            .map(|(i, off)| json!({
                "sample":r[off + 2], "ms":word(r, off), "max_axis_raw":r[off + 3],
                "usb_complete":completed & (2 << i) != 0
            }))
            .collect();
        result["onset"] = json!({
            "held":r[28] != 0, "samples":word(r, 30), "steps":steps,
            "down_usb_ms":(completed & 1 != 0).then(|| word(r, 60) as f64 / 10.0),
            "first_change_usb_ms":(completed & 2 != 0).then(|| word(r, 62) as f64 / 10.0)
        });
        if r[9] & 0x80 != 0 {
            result["onset"]["midpoints_submitted"] = json!(r[9] & 0x7f);
        }
    }
    result
}
#[test]
fn pad_timing_report() {
    let mut r = [0; 64];
    assert!(pad_stats(&r)["median"].is_null());
    r[10] = 128;
    r[14] = 8;
    r[16..18].copy_from_slice(&312u16.to_le_bytes());
    r[22..26].copy_from_slice(&70000u32.to_le_bytes());
    let v = pad_stats(&r);
    assert_eq!(v["median"], 0.8);
    assert_eq!(v["p95"], 31.2);
    assert_eq!(v["completed"], 70000);
    assert!(v.get("onset").is_none());
    r[26..40].copy_from_slice(b"F1\x00\x05\x08\x00\x0e\x00\x03\x01\x15\x00\x04\x1a");
    r[60] = 9;
    let t = &pad_stats(&r)["onset"];
    assert_eq!(t["down_usb_ms"], 0.9);
    assert!(t["first_change_usb_ms"].is_null());
    assert_eq!(t["steps"].as_array().unwrap().len(), 2);
    assert_eq!(t["steps"][0]["usb_complete"], false);
    assert_eq!(t["steps"][1]["usb_complete"], true);
    assert_eq!(t["steps"][1]["max_axis_raw"], 26);
    assert!(t.get("midpoints_submitted").is_none());
    r[9] = 0x83;
    assert_eq!(pad_stats(&r)["onset"]["midpoints_submitted"], 3);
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
pub fn graphics(r: &Data, timing: Option<&Data>) -> Value {
    let twin = r[9] & 8 != 0;
    let worker = twin.then(|| {
        let states = ["cold", "ready", "core_in_use", "boot_timeout", "trap", "timeout",
                      "bad_batch", "stack_guard", "transfer_abort"];
        let status = states.get(num(r, 52) as usize).unwrap_or(&"unknown");
        json!({"state":status, "ui_frames":num(r, 44), "geometry_frames":num(r, 48)})
    });
    let pairs = num(r, 40);
    let hz = num(r, 56);
    let spin_frames = word(r, 60);
    let spin_ms = word(r, 62);
    let spin_mean = |at| timing.filter(|_| spin_frames > 0)
        .map(|t| f64::from(num(t, at)) / f64::from(spin_frames));
    let avg = |at| (pairs > 0 && hz > 0).then(|| {
        f64::from(num(r, at)) * 1e6 / f64::from(hz) / f64::from(pairs)
    });
    let slide = timing.filter(|t| &t[28..30] == b"SL" && num(t, 32) != 0).map(|t| {
        json!({"count":num(t, 32), "intermediate_frames":t[30], "interrupted":t[31] != 0,
               "prepare_ms":num(t, 36), "send_ms":num(t, 40),
               "mean_transfer_us": (&t[44..46] == b"TX").then(|| num(t, 48)),
               "peak_transfer_us": (&t[44..46] == b"TX").then(|| num(t, 52))})
    });
    json!({
        "graphics_worker":worker, "last_slide":slide,
        "settings_scroll":timing.filter(|t| &t[56..58] == b"LS").map(|t| {
            let frames = u16::from_le_bytes([t[58], t[59]]);
            json!({"frames":frames, "last_transfer_us":(frames != 0).then(|| num(t, 60))})
        }),
        "colour_build": r[9] & 1 != 0, "vector_build": r[9] & 2 != 0,
        "side": word(r, 10), "frames": num(r, 12), "last_frame_ms": num(r, 16),
        "spin": {"frames": spin_frames, "elapsed_ms": spin_ms,
            "max_gap_ms": timing.filter(|_| spin_frames > 1).map(|t| num(t, 16)),
            "mean_draw_us": spin_mean(20), "mean_scan_send_us": spin_mean(24),
            "fps": (spin_ms > 0 && spin_frames > 1).then(|| {
                1000.0 * f64::from(spin_frames - 1) / f64::from(spin_ms)
            })},
        "triangles": num(r, 20), "draw_us": num(r, 24), "scan_send_us": num(r, 28),
        "pixels_sent": num(r, 32), "peak_draw_scan_us": num(r, 36),
        "copy_256_bytes": {"pairs": pairs, "scalar_mean_us": avg(44),
            "vector_mean_us": avg(48), "mismatches": if twin {0} else {num(r, 52)}}
    })
}
#[test]
fn graphics_trial() {
    let mut r = [0; 64];
    assert!(graphics(&r, None)["copy_256_bytes"]["scalar_mean_us"].is_null());
    assert!(graphics(&r, None)["spin"]["fps"].is_null());
    r[60] = 101;
    r[62..64].copy_from_slice(&4000u16.to_le_bytes());
    assert_eq!(graphics(&r, None)["spin"]["fps"], 25.0);
    assert!(graphics(&r, None)["spin"]["max_gap_ms"].is_null());
    let mut t = [0; 64];
    t[16] = 90;
    t[20..24].copy_from_slice(&101_000u32.to_le_bytes());
    t[24..28].copy_from_slice(&303_000u32.to_le_bytes());
    let sampled = graphics(&r, Some(&t));
    assert_eq!(sampled["spin"]["max_gap_ms"], 90);
    assert!(sampled["last_slide"].is_null());
    assert!(sampled["graphics_worker"].is_null());
    let mut dual = r;
    dual[9] |= 8;
    dual[44] = 15;
    dual[48] = 3;
    dual[52] = 1;
    let report = graphics(&dual, None);
    assert_eq!(report["graphics_worker"]["state"], "ready");
    assert_eq!(report["graphics_worker"]["ui_frames"], 15);
    assert_eq!(report["graphics_worker"]["geometry_frames"], 3);
    assert_eq!(report["copy_256_bytes"]["mismatches"], 0);
    t[28..33].copy_from_slice(b"SL\x03\x00\x01");
    t[36] = 155;
    t[40] = 93;
    let v = graphics(&r, Some(&t));
    assert_eq!(v["last_slide"]["prepare_ms"], 155);
    assert_eq!(v["last_slide"]["send_ms"], 93);
    assert_eq!(v["last_slide"]["intermediate_frames"], 3);
    assert!(v["last_slide"]["mean_transfer_us"].is_null());
    t[44..46].copy_from_slice(b"TX");
    t[48..52].copy_from_slice(&12_345u32.to_le_bytes());
    t[52..56].copy_from_slice(&16_789u32.to_le_bytes());
    let drag = graphics(&r, Some(&t));
    assert_eq!(drag["last_slide"]["mean_transfer_us"], 12_345);
    assert_eq!(drag["last_slide"]["peak_transfer_us"], 16_789);
    assert!(drag["settings_scroll"].is_null());
    t[56..58].copy_from_slice(b"LS");
    assert!(graphics(&r, Some(&t))["settings_scroll"]["last_transfer_us"].is_null());
    t[58..60].copy_from_slice(&289u16.to_le_bytes());
    t[60..64].copy_from_slice(&10_345u32.to_le_bytes());
    let list = graphics(&r, Some(&t));
    assert_eq!(list["settings_scroll"]["frames"], 289);
    assert_eq!(list["settings_scroll"]["last_transfer_us"], 10_345);
    assert_eq!(sampled["spin"]["mean_draw_us"], 1000.0);
    assert_eq!(sampled["spin"]["mean_scan_send_us"], 3000.0);
    assert!(graphics(&[0; 64], Some(&t))["spin"]["mean_draw_us"].is_null());
    r[9] = 3;
    r[40] = 2;
    r[44] = 10;
    r[48] = 5;
    r[56..60].copy_from_slice(&1_000_000u32.to_le_bytes());
    let g = graphics(&r, None);
    assert_eq!(g["vector_build"], true);
    assert_eq!(g["copy_256_bytes"]["scalar_mean_us"], 5.0);
    assert_eq!(g["copy_256_bytes"]["vector_mean_us"], 2.5);
}
pub fn perf(r: &Data) -> Value {
    let mut out = json!({"last_pixels":num(r,8),"last_us":num(r,12),"transfers":num(r,16)});
    if r[20] == 1 {
        for (index, key) in ["peak_us", "fifo_bursts", "gpio_replays", "skipped_batches", "touch_polls"].iter().enumerate() {
            out[*key] = json!(num(r, 24 + index * 4));
        }
    }
    if r[20] == 1 && r[23] != 0 {
        let paths = ["unknown", "fifo", "dma", "fifo:update", "fifo:config", "fifo:start",
                     "fifo:spi-timeout", "fifo:underrun", "gpio", "fifo:prime", "dma:20MHz"];
        out["lcd_path"] = json!(paths.get(r[23] as usize).unwrap_or(&"unknown"));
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
pub const RGB_BYTES: usize = 480 * 272 * 2;
fn rgb888(c: u16) -> [u8; 3] {
    let c = u32::from(c);
    [
        ((c >> 11) * 255 / 31) as u8,
        (((c >> 5) & 63) * 255 / 63) as u8,
        ((c & 31) * 255 / 31) as u8,
    ]
}
pub fn decode(mut data: &[u8]) -> Result<Vec<u8>> {
    // Native panel byte order. No RGB5 palette packet can reach this size.
    if data.len() == RGB_BYTES {
        return Ok(data
            .chunks_exact(2)
            .flat_map(|p| rgb888(u16::from_be_bytes([p[0], p[1]])))
            .collect());
    }
    ensure!(data.len() <= 24576);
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
        let color = rgb888(palette[(b >> 5) as usize]);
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
    assert!(perf(&report).get("lcd_path").is_none());
    report[23] = 2;
    assert_eq!(perf(&report)["lcd_path"], "dma");
    report[23] = 6;
    assert_eq!(perf(&report)["lcd_path"], "fifo:spi-timeout");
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
