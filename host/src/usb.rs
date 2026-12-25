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
    // Only read immediately after our usage-enabled H update, while holding
    // the same device lock. Ignore unrelated reports from older receivers.
    pub(crate) fn usage_control(&self) -> Option<(u8, bool, u8)> {
        let r = self.read().ok()?;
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
        ))
    }
    pub fn touch_page(&mut self, page: u8) -> Result<[u8; 64]> {
        ensure!(page < 4);
        self.write(&frame(&[b'I', page])?)?;
        let r = self.read()?;
        ensure!(r.starts_with(MAGIC) && r[7..10] == [b'I', page, 1]);
        Ok(r)
    }
    pub fn touch_profile(&mut self, mode: u8, generation: u32) -> Result<()> {
        ensure!(mode <= 9 && generation != 0);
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
        ensure!(b"DFQMNZ".contains(&op));
        self.write(&frame(&[op])?)?;
        let r = self.read()?;
        ensure!(
            r.starts_with(MAGIC)
                && match op {
                    b'D' => r[7] <= 3,
                    b'Z' => r[7] == b'Z' && r[8] == 1,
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
        self.write(&frame(b"S\x01")?)?;
        let mut data = vec![];
        let now = Instant::now();
        let mut total = 0;
        while now.elapsed() < Duration::from_secs(10) {
            let r = self.read()?;
            if r[1] == 1 {
                std::thread::sleep(Duration::from_millis(25));
                continue;
            }
            let start = u16::from_le_bytes([r[2], r[3]]) as usize;
            let n = u16::from_le_bytes([r[4], r[5]]) as usize;
            ensure!(
                r[1] == 2
                    && start == data.len()
                    && start < n
                    && n <= 24576
                    && (total == 0 || total == n)
            );
            total = n;
            data.extend_from_slice(&r[6..6 + 58.min(n - start)]);
            if data.len() == n {
                return Ok(data);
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
