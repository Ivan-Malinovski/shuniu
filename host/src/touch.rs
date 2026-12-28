// SPDX-License-Identifier: MIT
use super::*;
use sha2::{Digest, Sha256};
use std::{fs, io::Write};
const STOCK: &str = "b8dba66ac140d781adbaabe7ef1058cd1a35f9a3512dd1ff611af81185dd8573";
type Table = [u8; 186];
fn fail(msg: &str) -> Error {
    Error(5, json!({"error":msg}))
}
const NOISE_BASE: u8 = 10;
const STOCK_NOISE: u8 = 5;
const MINI_BASE: u8 = 16;
const FIRST_ON: u8 = 18;
const FIRST_OFF: u8 = 19;
const SHAPE_ON: u8 = 20;
const SHAPE_OFF: u8 = 21;
const SITO_ON: u8 = 22;
const SITO_OFF: u8 = 23;
const SWITCH1: usize = 0x804d - 0x8047;
const SITO: u8 = 4;
const SWITCH3: usize = 0x8070 - 0x8047;
const SHAPE: u8 = 1;
const FIRST_DIS: u8 = 0x20;
const SWITCH2: usize = 0x804e - 0x8047;
const MINI: usize = 0x805d - 0x8047;

pub fn mode(s: &str) -> Option<u8> {
    match s {
        "factory" => Some(0),
        "mini-0" => Some(MINI_BASE),
        "mini-1" => Some(MINI_BASE + 1),
        "sito-on" => Some(SITO_ON),
        "sito-off" => Some(SITO_OFF),
        "shape-on" => Some(SHAPE_ON),
        "shape-off" => Some(SHAPE_OFF),
        "first-on" => Some(FIRST_ON),
        "first-off" => Some(FIRST_OFF),
        "precision" => Some(1),
        _ => match s.split_once('-')? {
            ("filter", digit) => match digit.as_bytes() {
                [n @ b'0'..=b'8'] => Some(n - b'0' + 1),
                _ => None,
            },
            ("noise", digit) => match digit.as_bytes() {
                [n @ b'0'..=b'5'] => Some(n - b'0' + NOISE_BASE),
                _ => None,
            },
            _ => None,
        },
    }
}
fn profile(mut t: Table, m: u8) -> Table {
    if m == SITO_OFF {
        t[SWITCH1] &= !SITO;
    } else if m == SITO_ON {
        t[SWITCH1] |= SITO;
    } else if m == SHAPE_OFF {
        t[SWITCH3] &= !SHAPE;
    } else if m == SHAPE_ON {
        t[SWITCH3] |= SHAPE;
    } else if m == FIRST_OFF {
        t[SWITCH2] |= FIRST_DIS;
    } else if m == FIRST_ON {
        t[SWITCH2] &= !FIRST_DIS;
    } else if m >= MINI_BASE {
        t[MINI] = (t[MINI] & 0xf0) | (m - MINI_BASE);
    } else if m >= NOISE_BASE {
        t[11] = m - NOISE_BASE;
    } else {
        t[1..5].copy_from_slice(if m == 0 {
            &[224, 1, 16, 1]
        } else {
            &[128, 7, 64, 4]
        });
        t[9] = if m == 0 { 8 } else { m - 1 };
        if m == 0 {
            t[11] = STOCK_NOISE;
            t[MINI] &= 0xf0;
            t[SWITCH2] &= !FIRST_DIS;
            t[SWITCH3] |= SHAPE;
            t[SWITCH1] |= SITO;
        }
        t[15] = if m == 0 { 5 } else { 2 };
    }
    t[184] = t[..184].iter().fold(0u8, |sum, b| sum.wrapping_sub(*b));
    t
}
fn valid_fields(t: Table) -> bool {
    t == profile(t, 0) || (t[MINI] & 15 <= 1 && t[9] <= 8 && t[11] <= STOCK_NOISE && profile(t, t[9] + 1) == t)
}
fn known(t: Table) -> bool {
    valid_fields(t) && format!("{:x}", Sha256::digest(profile(t, 0))) == STOCK
}
struct Snapshot {
    table: Table,
    generation: u32,
    result: u8,
    noise_supported: bool,
    mini_supported: bool,
    first_supported: bool,
    shape_supported: bool,
    sito_supported: bool,
    firmware: Option<u16>,
}
impl Snapshot {
    fn target(&self, mode: u8) -> Result<Table> {
        if mode >= MINI_BASE {
            if mode >= SITO_ON && (mode > SITO_OFF || !self.sito_supported) {
                return Err(fail("Requires SITO support on the receiver"));
            }
            if mode >= SHAPE_ON && !self.shape_supported {
                return Err(fail("Requires shape support on the receiver"));
            }
            if mode >= FIRST_ON && !self.first_supported {
                return Err(fail("Requires first-debounce support on the receiver"));
            }
            if !self.mini_supported || self.firmware != Some(0x1060) {
                return Err(fail("Requires filter support on GT911 0x1060"));
            }
            if self.table == profile(self.table, 0) {
                return Err(fail("Filter adjustment requires precision mode"));
            }
        } else if mode >= NOISE_BASE {
            if !self.noise_supported {
                return Err(fail("Receiver does not support noise adjustment"));
            }
            if self.table == profile(self.table, 0) {
                return Err(fail(
                    "Noise adjustment requires an active precision profile",
                ));
            }
        }
        Ok(profile(self.table, mode))
    }
}
fn snapshot(d: &mut usb::Device) -> Result<Snapshot> {
    let mut table = [0; 186];
    let first = d.touch_page(0)?;
    table[..48].copy_from_slice(&first[10..58]);
    let mut noise_supported = false;
    let mut mini_supported = false;
    let mut first_supported = false;
    let mut shape_supported = false;
    let mut sito_supported = false;
    let mut firmware = None;
    for page in 1..4 {
        let r = d.touch_page(page)?;
        if page == 1 {
            noise_supported = &r[58..64] == b"NR0..5";
        }
        if page == 2 && matches!(&r[58..62], b"GTfw" | b"GTm1" | b"GTd1" | b"GTs1" | b"GTi1") {
            sito_supported = &r[58..62] == b"GTi1";
            shape_supported = sito_supported || &r[58..62] == b"GTs1";
            first_supported = shape_supported || &r[58..62] == b"GTd1";
            mini_supported = first_supported || &r[58..62] == b"GTm1";
            firmware = Some(u16::from_le_bytes([r[62], r[63]]));
        }
        let start = page as usize * 48;
        let n = 48.min(186 - start);
        table[start..start + n].copy_from_slice(&r[10..10 + n]);
    }
    if first != d.touch_page(0)? {
        return Err(fail("Touch state changed; retry status"));
    }
    Ok(Snapshot {
        table,
        generation: if first[58] == 1 {
            u32::from_le_bytes(first[60..64].try_into().unwrap())
        } else {
            0
        },
        result: first[59],
        noise_supported,
        mini_supported,
        first_supported,
        shape_supported,
        sito_supported,
        firmware,
    })
}
// GT911 programming guide, V1040+. Old receivers only expose the table;
// don't infer the controller's firmware version from its config revision.
fn filters(t: &Table, firmware: Option<u16>) -> Value {
    let mini = t[MINI] & 15;
    json!({
        "controller_version_raw": firmware, "guide": "GT911 V1040+",
        "enlarged_first_debounce": t[SWITCH2] & FIRST_DIS == 0,
        // 0x804F Shake_Count: raw de-jitter fields, not time in ms.
        "shake_press": t[8] & 15, "shake_release": t[8] >> 4,
        "first_filter": t[9] >> 6, "normal_filter": t[9] & 63,
        "noise_reduction": t[11] & 15, "period_ms": 5 + u16::from(t[15] & 15),
        "x_threshold": t[16], "y_threshold": t[17],
        "mini_filter_raw": mini, "mini_filter_effective": if mini == 0 {4} else {mini},
        "strong_smooth": t[SWITCH3] & 0x20 != 0,
        "shape_enabled": t[SWITCH3] & SHAPE != 0,
        "stretch_rank": (t[6] >> 4) & 3, "sito_bit": t[SWITCH1] & SITO != 0,
    })
}
fn backup(id: &str, t: Table) -> Vec<u8> {
    [id.as_bytes(), b"\n", STOCK.as_bytes(), b"\n", &t].concat()
}
pub fn execute(val: &str, a: &Args) -> Result<Value> {
    let m = mode(val);
    if m.is_none() && !matches!(val, "status" | "filters" | "backup") {
        return Err(invalid("Unknown touch profile"));
    }
    if a.dry_run {
        if m.is_none() {
            return Err(invalid("Dry run requires a profile"));
        }
        return Ok(json!({"delivery":"dry-run","profile":val,"persistent":true}));
    }
    if !matches!(val, "status" | "filters") && a.device.as_deref().is_none_or(str::is_empty) {
        return Err(invalid("Select --device before writing"));
    }
    if m.is_some() && !a.confirm_touch {
        return Err(invalid("Persistent profile requires --confirm-touch"));
    }
    let b = select(usb::discover()?, a.device.as_deref())?;
    let _guard = usb::lock("touch.lock")?;
    let mut d = b.open()?;
    let s = snapshot(&mut d)?;
    if val == "filters" {
        return Ok(filters(&s.table, s.firmware));
    }
    let t = s.table;
    let stock = profile(t, 0);
    let recognized = known(t);
    let path = usb::directory()?.join(format!("touch-{}.bak", b.id()));
    let expected = backup(&b.id(), stock);
    let verified = || {
        recognized
            && fs::symlink_metadata(&path)
                .is_ok_and(|f| f.is_file() && f.len() == expected.len() as u64)
            && fs::read(&path).is_ok_and(|v| v == expected)
    };
    if val == "status" {
        let supported = recognized && s.generation != 0;
        return Ok(json!({
            "recognized": recognized, "profiles_supported": supported,
            "sito_supported": supported && s.sito_supported && s.firmware == Some(0x1060),
            "shape_supported": supported && s.shape_supported && s.firmware == Some(0x1060),
            "first_supported": supported && s.first_supported && s.firmware == Some(0x1060),
            "mini_supported": supported && s.mini_supported && s.firmware == Some(0x1060),
            "mini_filter_raw": t[MINI] & 15,
            "noise_supported": supported && s.noise_supported, "noise_reduction": t[11],
            "backup_verified": verified(), "pending": s.result == 1,
            "width": u16::from_le_bytes([t[1],t[2]]), "height": u16::from_le_bytes([t[3],t[4]]),
            "filter": t[9], "period_ms": u16::from(t[15])+5,
        }));
    }
    if !recognized || s.result == 1 {
        return Err(fail("Unknown calibration or active transaction"));
    }
    if val == "backup" {
        if !verified() {
            if t != stock {
                return Err(fail("Backup requires the original factory configuration"));
            }
            let mut opts = fs::OpenOptions::new();
            opts.create_new(true).write(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                opts.mode(0o600);
            }
            let mut f = opts
                .open(&path)
                .map_err(|_| fail("Cannot create backup; never overwriting an existing file"))?;
            f.write_all(&expected)
                .and_then(|_| f.sync_all())
                .map_err(|_| fail("Cannot save factory backup"))?;
        }
        if !verified() {
            return Err(fail("Backup verification failed"));
        }
        return Ok(json!({"backup_verified":true}));
    }
    if s.generation == 0 {
        return Err(fail("Requires receiver touch protocol v1"));
    }
    if !verified() {
        return Err(fail(
            "Missing or invalid per-device factory backup; run touch backup first",
        ));
    }
    let mode = m.unwrap();
    let target = s.target(mode)?;
    if target == t {
        return Ok(json!({"profile":val,"delivery":"unchanged"}));
    }
    d.touch_profile(mode, s.generation)?;
    let next = s.generation.wrapping_add(1).max(1);
    for _ in 0..30 {
        thread::sleep(Duration::from_millis(50));
        let r = d.touch_page(0)?;
        if r[59] == 1 {
            continue;
        }
        if r[59] == 4 {
            return Err(fail("Write failed; prior profile restored"));
        }
        if r[59] == 3 {
            return Err(fail(
                "Touch active or controller changed; lift fingers and check status",
            ));
        }
        let after = snapshot(&mut d)?;
        if after.generation == next && after.result == 2 && after.table == target {
            return Ok(json!({"profile":val,"delivery":"verified"}));
        }
        break;
    }
    Err(fail(
        "Touch configuration unconfirmed; check status before retrying",
    ))
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn filter_bits() {
        let mut t = [0; 186];
        t[7] = 0x20;
        t[9] = 0x83;
        t[16] = 3;
        t[17] = 7;
        t[22] = 0xf0;
        t[41] = 0x20;
        t[8] = 0xa3;
        let f = filters(&t, None);
        assert_eq!(f["shake_press"], 3);
        assert_eq!(f["shake_release"], 10);
        assert!(f["controller_version_raw"].is_null());
        assert_eq!(f["first_filter"], 2);
        assert_eq!(f["normal_filter"], 3);
        assert_eq!(f["x_threshold"], 3);
        assert_eq!(f["y_threshold"], 7);
        assert_eq!(f["mini_filter_effective"], 4);
        assert_eq!(f["enlarged_first_debounce"], false);
        assert_eq!(f["strong_smooth"], true);
        t[22] = 0x91;
        assert_eq!(filters(&t, Some(1040))["mini_filter_effective"], 1);
    }
    #[test]
    fn sito_trial() {
        assert_eq!(mode("sito-on"), Some(22));
        assert_eq!(mode("sito-off"), Some(23));
        assert_eq!(mode("sito-0"), None);
        for flags in 0..=u8::MAX {
            let mut raw = [0; 186];
            raw[SWITCH1] = flags;
            let stock = profile(raw, 0);
            let mut s = Snapshot {
                table: stock, generation: 1, result: 0, noise_supported: true,
                mini_supported: true, first_supported: true, shape_supported: true,
                sito_supported: true, firmware: Some(0x1060),
            };
            assert!(s.target(SITO_OFF).is_err());
            assert!(!valid_fields(profile(stock, SITO_OFF)));
            let base = profile(profile(profile(profile(stock, 1), 11), 17), FIRST_OFF);
            s.table = base;
            s.sito_supported = false;
            assert!(s.target(SITO_OFF).is_err());
            s.sito_supported = true;
            assert!(s.target(24).is_err());
            let Ok(trial) = s.target(SITO_OFF) else { panic!("missing trial") };
            assert!(valid_fields(trial));
            assert_eq!(trial[SWITCH1] ^ base[SWITCH1], SITO);
            assert_eq!(trial[SWITCH1], flags & !SITO);
            let f = filters(&trial, s.firmware);
            assert_eq!(f["sito_bit"], false);
            assert_eq!(f["shape_enabled"], true);
            for i in 0..186 {
                if i != SWITCH1 && i != 184 { assert_eq!(trial[i], base[i]); }
            }
            assert_eq!(profile(trial, 0), stock);
            s.table = trial;
            assert_eq!(s.target(SITO_ON).ok(), Some(base));
            s.firmware = Some(0x1050);
            assert!(s.target(SITO_ON).is_err());
        }
    }
    #[test]
    fn shape_trial() {
        assert_eq!(mode("shape-on"), Some(20));
        assert_eq!(mode("shape-off"), Some(21));
        assert_eq!(mode("shape-0"), None);
        let mut raw = [0; 186];
        raw[6] = 0x34;
        raw[SWITCH3] = 0xe7;
        let stock = profile(raw, 0);
        let mut s = Snapshot {
            table: stock, generation: 1, result: 0, noise_supported: true,
            mini_supported: true, first_supported: true, shape_supported: true, sito_supported: false,
            firmware: Some(0x1060),
        };
        assert!(s.target(SHAPE_OFF).is_err());
        assert!(!valid_fields(profile(stock, SHAPE_OFF)));
        let base = profile(profile(profile(profile(stock, 1), 11), 17), FIRST_OFF);
        s.table = base;
        s.shape_supported = false;
        assert!(s.target(SHAPE_OFF).is_err());
        s.shape_supported = true;
        assert!(s.target(22).is_err());
        let Ok(trial) = s.target(SHAPE_OFF) else { panic!("missing trial") };
        assert!(valid_fields(trial));
        assert_eq!(trial[SWITCH3], 0xe6);
        let f = filters(&trial, s.firmware);
        assert_eq!(f["shape_enabled"], false);
        assert_eq!(f["stretch_rank"], 3);
        assert_eq!(f["sito_bit"], true);
        assert_eq!(f["strong_smooth"], true);
        for i in 0..186 {
            if i != SWITCH3 && i != 184 { assert_eq!(trial[i], base[i]); }
        }
        assert_eq!(profile(trial, 0), stock);
        s.table = trial;
        assert_eq!(s.target(SHAPE_ON).ok(), Some(base));
        s.firmware = Some(0x1050);
        assert!(s.target(SHAPE_ON).is_err());
    }
    #[test]
    fn first_debounce_trial() {
        assert_eq!(mode("first-off"), Some(19));
        assert_eq!(mode("first-on"), Some(18));
        assert_eq!(mode("first-0"), None);
        let mut raw = [0; 186];
        raw[SWITCH2] = 0xd7;
        let stock = profile(raw, 0);
        let mut s = Snapshot {
            table: stock, generation: 1, result: 0, noise_supported: true,
            mini_supported: true, first_supported: true, shape_supported: false, sito_supported: false, firmware: Some(0x1060),
        };
        assert!(s.target(FIRST_OFF).is_err());
        assert!(!valid_fields(profile(stock, FIRST_OFF)));
        let base = profile(profile(profile(stock, 1), 11), 17);
        s.table = base;
        s.first_supported = false;
        assert!(s.target(FIRST_OFF).is_err());
        s.first_supported = true;
        assert!(s.target(20).is_err());
        let Ok(trial) = s.target(FIRST_OFF) else { panic!("missing trial") };
        assert!(valid_fields(trial));
        assert_eq!(trial[SWITCH2], 0xf7);
        assert_eq!(filters(&trial, s.firmware)["enlarged_first_debounce"], false);
        for i in 0..186 {
            if i != SWITCH2 && i != 184 { assert_eq!(trial[i], base[i]); }
        }
        assert_eq!(profile(trial, 0), stock);
        s.table = trial;
        assert_eq!(s.target(FIRST_ON).ok(), Some(base));
        s.firmware = Some(0x1050);
        assert!(s.target(FIRST_OFF).is_err());
    }
    #[test]
    fn mini_trial() {
        assert_eq!(mode("mini-0"), Some(16));
        assert_eq!(mode("mini-1"), Some(17));
        for name in ["mini-2", "mini-01", "mini--1"] {
            assert_eq!(mode(name), None);
        }
        let mut raw = [0; 186];
        raw[MINI] = 0xb0;
        let stock = profile(raw, 0);
        let mut s = Snapshot { table: stock, generation: 1, result: 0,
            noise_supported: true, mini_supported: true, first_supported: false, shape_supported: false, sito_supported: false, firmware: Some(0x1060) };
        assert!(s.target(17).is_err());
        s.table = profile(profile(stock, 1), 11);
        let Ok(trial) = s.target(17) else { panic!("missing trial") };
        assert!(valid_fields(trial));
        assert_eq!(trial[MINI], 0xb1);
        for i in 0..186 {
            if i != MINI && i != 184 { assert_eq!(trial[i], s.table[i]); }
        }
        assert_eq!(profile(trial, 16), s.table);
        assert_eq!(profile(trial, 0), stock);
        assert!(!valid_fields(profile(stock, 17)));
        s.mini_supported = false;
        assert!(s.target(17).is_err());
        s.mini_supported = true;
        s.firmware = None;
        assert!(s.target(17).is_err());
    }
    #[test]
    fn noise_levels() {
        for bad in [
            "noise-6",
            "noise-00",
            "noise--1",
            "noise-",
            "noise-1.0",
            "noise-10",
        ] {
            assert_eq!(mode(bad), None);
        }
        let stock = profile([0; 186], 0);
        let mut s = Snapshot {
            table: stock,
            generation: 1,
            result: 0,
            noise_supported: true,
            mini_supported: false,
            first_supported: false,
            shape_supported: false,
            sito_supported: false,
            firmware: None,
        };
        assert!(s.target(11).is_err());
        s.table = profile(stock, 1);
        s.noise_supported = false;
        assert!(s.target(11).is_err());
        s.noise_supported = true;
        for filter in 0..=8 {
            s.table = profile(stock, filter + 1);
            for level in 0..=5 {
                let m = mode(&format!("noise-{level}")).unwrap();
                assert_eq!(m, 10 + level);
                let Ok(trial) = s.target(m) else {
                    panic!("expected a valid noise preset")
                };
                assert!(valid_fields(trial));
                assert_eq!(trial[11], level);
                assert_eq!(trial[9], filter);
                assert_eq!(profile(trial, 1)[11], level);
                assert_eq!(profile(trial, 15), s.table);
                assert_eq!(profile(trial, 0), stock);
                assert_eq!(trial.iter().fold(0u8, |a, b| a.wrapping_add(*b)), 0);
            }
        }
        assert!(!valid_fields(profile(stock, 11)));
        s.table[11] = 6;
        assert!(!valid_fields(profile(s.table, 1)));
    }
    #[test]
    fn profiles() {
        assert_eq!(mode("precision"), Some(1));
        assert_eq!(mode("factory"), Some(0));
        for bad in ["filter-9", "filter-00", "filter--1", "filter-", "zero"] {
            assert!(mode(bad).is_none())
        }
        let base = profile([0; 186], 0);
        assert!(!known(base));
        for i in 0..=8 {
            let t = profile(base, mode(&format!("filter-{i}")).unwrap());
            assert_eq!(t[9], i);
            assert_eq!(profile(t, 0), base);
            assert_eq!(t.iter().fold(0u8, |a, b| a.wrapping_add(*b)), 0);
        }
        assert_ne!(backup("a", base), backup("b", base));
    }
}
