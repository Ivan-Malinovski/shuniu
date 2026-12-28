//! Only the vendor feature collection is opened. Never detach kernel input drivers.
use anyhow::{Context, Result, ensure};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    fs::{self, File},
    path::PathBuf,
};
const PRODUCT: &str = "Shuniu";
const MAGIC: &[u8; 7] = b"\x07L58S3:";
#[derive(Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Board {
    pub vid: u16,
    pub pid: u16,
    serial: String,
}
impl Board {
    pub fn new(vid: u16, pid: u16, serial: &str) -> Result<Self> {
        let b = Self {
            vid,
            pid,
            serial: serial.to_ascii_uppercase(),
        };
        ensure!(b.valid(), "invalid board");
        Ok(b)
    }
    pub fn valid(&self) -> bool {
        (1..65535).contains(&self.vid)
            && (1..65535).contains(&self.pid)
            && self.vid != 0x2fe3
            && (self.vid, self.pid) != (0x303a, 0x1001)
            && self.serial.len() == 12
            && self.serial.bytes().all(|b| b.is_ascii_hexdigit())
    }
    pub fn id(&self) -> String {
        format!(
            "{:x}",
            Sha256::digest(format!("{:04x}:{:04x}:{}", self.vid, self.pid, self.serial))
        )[..16]
            .into()
    }
    pub fn label(&self) -> String {
        format!("{:04x}:{:04x} · {}", self.vid, self.pid, self.id())
    }
    pub fn open(&self) -> Result<Device> {
        ensure!(self.valid());
        platform::open(self)
    }
    pub fn transmit(&self, packets: &[Vec<u8>]) -> Result<()> {
        let mut d = self.open()?;
        for p in packets {
            d.send(p)?;
        }
        Ok(())
    }
    pub fn query(&self, op: u8) -> Result<[u8; 64]> {
        self.open()?.query(op)
    }
}
pub fn directory() -> Result<PathBuf> {
    let dir = std::env::home_dir()
        .context("missing home")?
        .join(".shuniu");
    let mut b = fs::DirBuilder::new();
    #[cfg(unix)]
    {
        use std::os::unix::fs::DirBuilderExt;
        b.mode(0o700);
    }
    b.recursive(true).create(&dir)?;
    let m = fs::symlink_metadata(&dir)?;
    ensure!(m.is_dir());
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        ensure!(
            m.uid() == unsafe { libc::getuid() } && m.mode() & 0o077 == 0,
            "private directory required"
        );
    }
    Ok(dir)
}
pub fn lock(name: &str) -> Result<File> {
    let f = File::options()
        .create(true)
        .truncate(false)
        .read(true)
        .write(true)
        .open(directory()?.join(name))?;
    f.try_lock()?;
    Ok(f)
}
pub fn discover() -> Result<Vec<Board>> {
    Ok(platform::scan()?.into_iter().map(|(b, _)| b).collect())
}
pub use platform::Device;
fn frame(p: &[u8]) -> Result<[u8; 64]> {
    ensure!(!p.is_empty() && p.len() <= 57);
    let mut b = [0; 64];
    b[..7].copy_from_slice(MAGIC);
    b[7..7 + p.len()].copy_from_slice(p);
    Ok(b)
}
fn dashboard_frame(data: &[u8], clock: &[u8]) -> Result<[u8; 64]> {
    ensure!(data.len() == 48 && data.starts_with(b"H\x01"));
    ensure!(clock.len() == 6 && clock[0] == b'T');
    let mut r = frame(data)?;
    r[55..57].copy_from_slice(b"T1");
    r[57..62].copy_from_slice(&clock[1..]);
    Ok(r)
}
#[derive(Default)]
struct Capture {
    data: Vec<u8>,
    total: usize,
    format: u8,
}
impl Capture {
    fn append(&mut self, r: &[u8; 64]) -> Result<bool> {
        use crate::protocol::RGB_BYTES;
        ensure!(r[0] == 7 && (self.format == 0 || self.format == r[1]));
        if r[1] == 5 {
            let pos = u32::from_le_bytes([r[2], r[3], r[4], 0]) as usize;
            ensure!(pos * 2 == self.data.len() && pos < RGB_BYTES / 2 && r[5] <= 19);
            let payload = &r[6..];
            if r[5] == 0 {
                let size = 58.min(RGB_BYTES - self.data.len());
                self.data.extend_from_slice(&payload[..size]);
            } else {
                let runs = payload[..r[5] as usize * 3].chunks_exact(3);
                let n: usize = runs.clone().map(|run| run[0] as usize).sum();
                ensure!((30..=512).contains(&n) && (pos + n) * 2 <= RGB_BYTES);
                ensure!(runs.clone().all(|run| run[0] != 0));
                for run in runs {
                    for _ in 0..run[0] {
                        self.data.extend_from_slice(&run[1..]);
                    }
                }
            }
            self.format = 5;
            return Ok(self.data.len() == RGB_BYTES);
        }
        let start = u16::from_le_bytes([r[2], r[3]]) as usize;
        let n = u16::from_le_bytes([r[4], r[5]]) as usize;
        let (offset, total) = match r[1] {
            2 if n <= 24576 => (start, n),
            4 if n == RGB_BYTES.div_ceil(58) => (start * 58, RGB_BYTES),
            _ => anyhow::bail!("unexpected screenshot report"),
        };
        ensure!(offset == self.data.len() && offset < total);
        ensure!(self.total == 0 || self.total == total);
        self.format = r[1];
        self.total = total;
        self.data
            .extend_from_slice(&r[6..6 + 58.min(total - offset)]);
        Ok(self.data.len() == total)
    }
}

const WRITE_OPS: &[u8] = b"HTCPUVRKGLWJYXz";
#[test]
fn cli_writes_allowed() {
    for (name, op, _) in crate::protocol::WRITES {
        assert!(WRITE_OPS.contains(op), "missing {name}");
    }
    assert!(!WRITE_OPS.contains(&b'B'));
}
impl Device {
    pub fn send(&mut self, p: &[u8]) -> Result<()> {
        ensure!(p.first().is_some_and(|x| WRITE_OPS.contains(x)));
        self.write(&frame(p)?)
    }
    // Only read immediately after our dashboard H update, while holding
    // the same device lock. Ignore unrelated reports from older receivers.
    pub(crate) fn dashboard(
        &mut self,
        data: &[u8],
        clock: &[u8],
    ) -> Result<Option<(u8, bool, u8, bool)>> {
        self.write(&dashboard_frame(data, clock)?)?;
        let reply = self.read().ok();
        let control = reply.as_ref().and_then(Self::usage_control);
        if control.is_none() || !reply.is_some_and(|r| &r[13..15] == b"T1") {
            self.send(clock)?;
        }
        Ok(control)
    }
    fn usage_control(r: &[u8; 64]) -> Option<(u8, bool, u8, bool)> {
        // Old H replies have zero padding, which means all agents are allowed.
        let mask = match r[11] {
            0 => crate::telemetry::ALL,
            0x80..=0x87 => r[11] & crate::telemetry::ALL,
            _ => return None,
        };
        (r.starts_with(MAGIC) && r[7..9] == [b'H', 1] && r[9] <= 2 && r[10] <= 1).then_some((
            r[9],
            r[10] == 1,
            mask,
            r[12] == 1,
        ))
    }
    pub fn timer(&mut self, op: u8, seconds: u16) -> Result<[u8; 64]> {
        ensure!(
            op <= 7
                && if op == 1 {
                    (1..=5999).contains(&seconds)
                } else {
                    seconds == 0
                }
        );
        let [lo, hi] = seconds.to_le_bytes();
        self.write(&frame(&[b'O', 1, op, lo, hi])?)?;
        let r = self.read()?;
        ensure!(r.starts_with(MAGIC) && r[7..10] == [b'O', 1, op]);
        Ok(r)
    }
    pub fn graphics(&mut self) -> Result<([u8; 64], Option<[u8; 64]>)> {
        let base = self.query(b'E')?;
        if base[9] & 4 == 0 {
            return Ok((base, None));
        }
        self.write(&frame(&[b'E', 1])?)?;
        let timing = self.read()?;
        ensure!(timing.starts_with(MAGIC) && timing[7..10] == [b'E', 1, 0x80]);
        ensure!(timing[12..16] == base[12..16], "Graphics snapshot changed; retry");
        Ok((base, Some(timing)))
    }
    pub fn pad_compare(&mut self) -> Result<[u8; 64]> {
        self.write(&frame(&[b'd', 1, b'Q'])?)?;
        let r = self.read()?;
        ensure!(r.starts_with(MAGIC) && r[7..9] == [b'd', 2], "Requires paired trace firmware");
        Ok(r)
    }
    pub fn touch_page(&mut self, page: u8) -> Result<[u8; 64]> {
        ensure!(page < 4);
        self.write(&frame(&[b'I', page])?)?;
        let r = self.read()?;
        ensure!(r.starts_with(MAGIC) && r[7..10] == [b'I', page, 1]);
        Ok(r)
    }
    pub fn touch_profile(&mut self, mode: u8, generation: u32) -> Result<()> {
        ensure!(mode <= 23 && generation != 0);
        let mut msg = b"iGT911-V1".to_vec();
        msg.push(mode);
        msg.extend_from_slice(&generation.to_le_bytes());
        self.write(&frame(&msg)?)
    }
    pub fn boot(&mut self) -> Result<()> {
        self.query(b'D')?;
        self.write(&frame(b"BDOWNLOAD")?)
    }
    pub fn query(&mut self, op: u8) -> Result<[u8; 64]> {
        ensure!(b"DEFQMNZd".contains(&op));
        self.write(&frame(&[op])?)?;
        let r = self.read()?;
        ensure!(
            r.starts_with(MAGIC)
                && match op {
                    b'D' => r[7] <= 3,
                    b'd' => r[7] == b'd' && r[8] == 1,
                    b'Z' => r[7] == b'Z' && r[8] == 1,
                    b'E' => r[7] == b'E' && r[8] == 1,
                    b'F' => r[7] == b'F',
                    b'N' => r[7] == b'N' && r[8] == 1,
                    b'M' => r[7] == 0,
                    _ => true,
                }
        );
        Ok(r)
    }
    pub fn snapshot(&mut self) -> Result<Vec<u8>> {
        use std::time::{Duration, Instant};
        self.write(&frame(b"S\x01RGB6R1")?)?;
        let mut capture = Capture::default();
        let now = Instant::now();
        while now.elapsed() < Duration::from_secs(20) {
            let r = self.read()?;
            if r[1] == 1 && capture.data.is_empty() {
                std::thread::sleep(Duration::from_millis(25));
                continue;
            }
            if capture.append(&r)? {
                return Ok(capture.data);
            }
        }
        anyhow::bail!("timeout")
    }
}
#[cfg(target_os = "linux")]
mod platform {
    use super::*;
    use std::os::{fd::AsRawFd, unix::fs::MetadataExt};
    fn candidate(path: PathBuf) -> Result<(Board, PathBuf)> {
        let dev = path.join("device").canonicalize()?;
        ensure!(
            dev.file_name()
                .unwrap_or_default()
                .to_string_lossy()
                .starts_with("0003:")
        );
        let iface = dev.parent().context("interface")?;
        ensure!(iface.to_string_lossy().ends_with(":1.0"));
        let root = iface.parent().context("usb")?;
        let prop = |k: &str| fs::read_to_string(root.join(k));
        ensure!(prop("product")?.trim() == PRODUCT);
        let num = |k: &str| -> Result<u16> { Ok(u16::from_str_radix(prop(k)?.trim(), 16)?) };
        let b = Board::new(num("idVendor")?, num("idProduct")?, prop("serial")?.trim())?;
        ensure!(
            fs::read(dev.join("report_descriptor"))?
                .windows(9)
                .any(|x| x == b"\x06\x58\xff\x09\x01\xa1\x01\x85\x07")
        );
        Ok((b, path.canonicalize()?))
    }
    pub fn scan() -> Result<Vec<(Board, PathBuf)>> {
        let root = std::path::Path::new("/sys/class/hidraw");
        if !root.exists() {
            return Ok(vec![]);
        }
        Ok(fs::read_dir(root)?
            .flatten()
            .filter_map(|e| candidate(e.path()).ok())
            .collect())
    }
    pub struct Device(File);
    pub fn open(board: &Board) -> Result<Device> {
        let mut rows = scan()?.into_iter().filter(|(b, _)| b == board);
        let (_, p) = rows.next().context("not found")?;
        ensure!(rows.next().is_none());
        let f = File::options()
            .read(true)
            .write(true)
            .open(PathBuf::from("/dev").join(p.file_name().context("node")?))?;
        f.try_lock()?;
        let dev = fs::read_to_string(p.join("dev"))?;
        let (major, minor) = dev.trim().split_once(':').context("dev")?;
        ensure!(
            f.metadata()?.rdev() == libc::makedev(major.parse()?, minor.parse()?)
                && candidate(p)?.0 == *board
        );
        Ok(Device(f))
    }
    impl Device {
        fn ioctl(&self, op: libc::c_ulong, r: &mut [u8; 64]) -> Result<()> {
            // SAFETY: Linux HID feature requests encoded with fixed 64 byte size.
            let n = unsafe { libc::ioctl(self.0.as_raw_fd(), op, r.as_mut_ptr()) };
            if n < 0 {
                return Err(std::io::Error::last_os_error().into());
            }
            ensure!(n == 64);
            Ok(())
        }
        pub(super) fn write(&self, data: &[u8; 64]) -> Result<()> {
            let mut report = *data;
            self.ioctl(0xc0404806, &mut report)
        }
        pub(super) fn read(&self) -> Result<[u8; 64]> {
            let mut r = [0; 64];
            r[0] = 7;
            self.ioctl(0xc0404807, &mut r)?;
            ensure!(r[0] == 7);
            Ok(r)
        }
    }
}
#[cfg(not(target_os = "linux"))]
mod platform {
    use super::*;
    use hidapi::{HidApi, HidDevice};
    use std::ffi::CString;
    fn matches(api: &HidApi) -> Vec<(Board, CString)> {
        let mut rows = vec![];
        for d in api.device_list() {
            if d.product_string() != Some(PRODUCT) || d.usage_page() != 0xff58 || d.usage() != 1 {
                continue;
            }
            if let Ok(b) = Board::new(
                d.vendor_id(),
                d.product_id(),
                d.serial_number().unwrap_or_default(),
            ) {
                let row = (b, d.path().to_owned());
                if !rows.contains(&row) {
                    rows.push(row)
                }
            }
        }
        rows
    }
    pub fn scan() -> Result<Vec<(Board, CString)>> {
        Ok(matches(&HidApi::new()?))
    }
    pub struct Device {
        dev: HidDevice,
        _guard: File,
    }
    pub fn open(board: &Board) -> Result<Device> {
        let guard = lock("dashboard.lock")?;
        let api = HidApi::new()?;
        let mut rows = matches(&api).into_iter().filter(|(b, _)| b == board);
        let (_, p) = rows.next().context("not found")?;
        ensure!(rows.next().is_none());
        #[cfg(target_os = "macos")]
        {
            api.set_open_exclusive(false);
            ensure!(!api.get_open_exclusive());
        }
        let dev = api.open_path(&p)?;
        #[cfg(target_os = "macos")]
        {
            ensure!(!dev.is_open_exclusive()?);
        }
        ensure!(
            dev.get_product_string()?.as_deref() == Some(PRODUCT)
                && dev
                    .get_serial_number_string()?
                    .unwrap_or_default()
                    .eq_ignore_ascii_case(&board.serial)
        );
        Ok(Device { dev, _guard: guard })
    }
    impl Device {
        pub(super) fn write(&self, r: &[u8; 64]) -> Result<()> {
            Ok(self.dev.send_feature_report(r)?)
        }
        pub(super) fn read(&self) -> Result<[u8; 64]> {
            let mut r = [0; 64];
            r[0] = 7;
            ensure!(self.dev.get_feature_report(&mut r)? == 64 && r[0] == 7);
            Ok(r)
        }
    }
}

#[test]
fn dashboard_clock_packet() -> Result<()> {
    let mut data = crate::telemetry::report(None, [0; 2], [255; 3], &[]);
    crate::telemetry::select_providers(&mut data, 7, 7);
    let clock = [b'T', 23, 59, 6, 31, 12];
    let r = dashboard_frame(&data, &clock)?;
    assert_eq!(r[..55], frame(&data)?[..55]);
    assert_eq!(&r[55..57], b"T1");
    assert_eq!(r[57..62], clock[1..]);
    assert_eq!(r[62..], [0, 0]);
    assert!(dashboard_frame(&data[..47], &clock).is_err());
    assert!(dashboard_frame(&data, &clock[..5]).is_err());
    Ok(())
}

#[test]
fn run_capture_packets() -> Result<()> {
    use crate::protocol::RGB_BYTES;
    let mut capture = Capture::default();
    let mut r = [0; 64];
    r[..9].copy_from_slice(&[7, 5, 0, 0, 0, 1, 29, 0xab, 0xcd]);
    assert!(capture.append(&r).is_err()); // too short to encode
    r[5] = 20;
    assert!(capture.append(&r).is_err());
    r[5] = 3;
    r[6..15].copy_from_slice(&[255, 0xab, 0xcd, 255, 0xab, 0xcd, 3, 0xab, 0xcd]);
    assert!(capture.append(&r).is_err()); // over the per-packet limit
    r[12] = 0;
    assert!(capture.append(&r).is_err());
    r[12] = 2;
    for i in 0..254u32 {
        r[2..5].copy_from_slice(&(512 * i).to_le_bytes()[..3]);
        assert!(!capture.append(&r)?);
        assert!(capture.append(&r).is_err()); // duplicate offset
    }
    assert!(capture.data.chunks_exact(2).all(|c| c == [0xab, 0xcd]));
    r[5] = 0;
    r[6..].fill(0x55);
    for i in 0..18u32 {
        r[2..5].copy_from_slice(&(512 * 254 + 29 * i).to_le_bytes()[..3]);
        assert_eq!(capture.append(&r)?, i == 17);
    }
    assert_eq!(capture.data.len(), RGB_BYTES);
    assert_eq!(capture.data[RGB_BYTES - 1024..], [0x55; 1024]);
    Ok(())
}

#[test]
fn colour_capture_packets() -> Result<()> {
    use crate::protocol::{RGB_BYTES, decode};
    let mut capture = Capture::default();
    let mut r = [0; 64];
    r[..2].copy_from_slice(&[7, 4]);
    let packets = RGB_BYTES.div_ceil(58) as u16;
    r[4..6].copy_from_slice(&(packets - 1).to_le_bytes());
    assert!(capture.append(&r).is_err());
    r[4..6].copy_from_slice(&packets.to_le_bytes());
    r[2] = 1;
    assert!(capture.append(&r).is_err());
    for i in 0..packets {
        r[2..4].copy_from_slice(&i.to_le_bytes());
        r[6..].fill(0);
        r[6..12].copy_from_slice(&[0xf8, 0, 0x07, 0xe0, 0, 0x1f]);
        assert_eq!(capture.append(&r)?, i + 1 == packets);
        assert!(capture.append(&r).is_err());
    }
    assert_eq!(capture.data.len(), RGB_BYTES);
    let rgb = decode(&capture.data)?;
    assert_eq!(rgb.len(), 480 * 272 * 3);
    assert_eq!(&rgb[..9], &[255, 0, 0, 0, 255, 0, 0, 0, 255]);
    assert!(decode(&capture.data[1..]).is_err());
    Ok(())
}

#[test]
fn legacy_capture_packets() -> Result<()> {
    let mut data = b"RGB5".to_vec();
    data.extend_from_slice(&[0xff; 16]);
    data.extend_from_slice(&[31; 480 * 272 / 32]);
    let mut capture = Capture::default();
    for (i, chunk) in data.chunks(58).enumerate() {
        let mut r = [0; 64];
        r[..2].copy_from_slice(&[7, 2]);
        r[2..4].copy_from_slice(&((i * 58) as u16).to_le_bytes());
        r[4..6].copy_from_slice(&(data.len() as u16).to_le_bytes());
        r[6..6 + chunk.len()].copy_from_slice(chunk);
        assert_eq!(capture.append(&r)?, i * 58 + chunk.len() == data.len());
    }
    assert_eq!(
        crate::protocol::decode(&capture.data)?,
        vec![255; 480 * 272 * 3]
    );
    Ok(())
}
