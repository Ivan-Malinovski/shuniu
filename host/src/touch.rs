// SPDX-License-Identifier: MIT
use super::*;
use sha2::{Digest, Sha256};
use std::{fs, io::Write};
const STOCK: &str = "b8dba66ac140d781adbaabe7ef1058cd1a35f9a3512dd1ff611af81185dd8573";
type Table = [u8; 186];
fn fail(msg: &str) -> Error {
    Error(5, json!({"error":msg}))
}
pub fn mode(s: &str) -> Option<u8> {
    match s {
        "factory" => Some(0),
        "precision" => Some(1),
        _ => match s.strip_prefix("filter-")?.as_bytes() {
            [n @ b'0'..=b'8'] => Some(n - b'0' + 1),
            _ => None,
        },
    }
}
fn profile(mut t: Table, m: u8) -> Table {
    t[1..5].copy_from_slice(if m == 0 {
        &[224, 1, 16, 1]
    } else {
        &[128, 7, 64, 4]
    });
    t[9] = if m == 0 { 8 } else { m - 1 };
    t[15] = if m == 0 { 5 } else { 2 };
    t[184] = t[..184].iter().fold(0u8, |sum, b| sum.wrapping_sub(*b));
    t
}
fn known(t: Table) -> bool {
    let stock = profile(t, 0);
    format!("{:x}", Sha256::digest(stock)) == STOCK && (0..=9).any(|m| profile(stock, m) == t)
}
struct Snapshot {
    table: Table,
    generation: u32,
    result: u8,
}
fn snapshot(d: &mut usb::Device) -> Result<Snapshot> {
    let mut table = [0; 186];
    let first = d.touch_page(0)?;
    table[..48].copy_from_slice(&first[10..58]);
    for page in 1..4 {
        let r = d.touch_page(page)?;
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
    })
}
fn backup(id: &str, t: Table) -> Vec<u8> {
    [id.as_bytes(), b"\n", STOCK.as_bytes(), b"\n", &t].concat()
}
pub fn execute(val: &str, a: &Args) -> Result<Value> {
    let m = mode(val);
    if m.is_none() && !matches!(val, "status" | "backup") {
        return Err(invalid("Unknown touch profile"));
    }
    if a.dry_run {
        if m.is_none() {
            return Err(invalid("Dry run requires a profile"));
        }
        return Ok(json!({"delivery":"dry-run","profile":val,"persistent":true}));
    }
    if val != "status" && a.device.as_deref().is_none_or(str::is_empty) {
        return Err(invalid("Select --device before writing"));
    }
    if m.is_some() && !a.confirm_touch {
        return Err(invalid("Persistent profile requires --confirm-touch"));
    }
    let b = select(usb::discover()?, a.device.as_deref())?;
    let _guard = usb::lock("touch.lock")?;
    let mut d = b.open()?;
    let s = snapshot(&mut d)?;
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
        return Ok(
            json!({"recognized":recognized,"profiles_supported":recognized&&s.generation!=0,"backup_verified":verified(),"width":u16::from_le_bytes([t[1],t[2]]),"height":u16::from_le_bytes([t[3],t[4]]),"filter":t[9],"period_ms":u16::from(t[15])+5,"pending":s.result==1}),
        );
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
    let target = profile(stock, mode);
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
