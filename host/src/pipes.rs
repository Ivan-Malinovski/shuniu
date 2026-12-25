use super::*;
use sha2::{Digest, Sha256};
use std::{
    collections::VecDeque,
    io::Write,
    os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle},
    ptr::null_mut,
    sync::{Arc, Mutex, mpsc},
    time::{Duration, Instant},
};
use unicode_casefold::UnicodeCaseFold;
use windows_sys::Win32::{
    Foundation::*,
    Security::{Authorization::*, *},
    Storage::FileSystem::*,
    System::{Pipes::*, Threading::*},
};
fn path(name: &str) -> Result<String> {
    let home = std::env::home_dir().ok_or_else(|| anyhow::anyhow!("home"))?;
    let hash = format!(
        "{:x}",
        Sha256::digest(
            home.to_string_lossy()
                .case_fold()
                .collect::<String>()
                .as_bytes()
        )
    );
    Ok(format!(r"\\.\pipe\{name}-{}", &hash[..20]))
}
pub fn send(name: &str, msg: &[u8]) -> Result<()> {
    let p = path(name)?;
    let mut data = msg.to_vec();
    data.push(b'\n');
    for _ in 0..20 {
        match std::fs::OpenOptions::new().write(true).open(&p) {
            Ok(mut pipe) => {
                pipe.write_all(&data)?;
                return Ok(());
            }
            Err(e) if e.raw_os_error() == Some(ERROR_PIPE_BUSY as i32) => {
                std::thread::sleep(Duration::from_millis(10))
            }
            Err(e) => return Err(e.into()),
        }
    }
    anyhow::bail!("busy")
}
// Security descriptor scoped to this process's user SID, not the accounts
// allowed by the default named-pipe DACL. No network clients or second server.
fn create(name: &str) -> Result<OwnedHandle> {
    let addr: Vec<u16> = path(name)?.encode_utf16().chain([0]).collect();
    unsafe {
        let mut tok = null_mut();
        ensure!(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut tok) != 0);
        let token = OwnedHandle::from_raw_handle(tok);
        let mut buf = [0usize; 128];
        let mut n = 0;
        ensure!(
            GetTokenInformation(
                token.as_raw_handle(),
                TokenUser,
                buf.as_mut_ptr().cast(),
                std::mem::size_of_val(&buf) as u32,
                &mut n
            ) != 0
        );
        let mut sid = null_mut();
        ensure!(
            ConvertSidToStringSidA((*buf.as_ptr().cast::<TOKEN_USER>()).User.Sid, &mut sid) != 0
        );
        let s = std::ffi::CStr::from_ptr(sid.cast())
            .to_string_lossy()
            .into_owned();
        LocalFree(sid.cast());
        let acl = format!("D:P(A;;GA;;;{s})\0");
        let mut desc = null_mut();
        ensure!(
            ConvertStringSecurityDescriptorToSecurityDescriptorA(
                acl.as_ptr(),
                SDDL_REVISION_1,
                &mut desc,
                null_mut()
            ) != 0
        );
        let sa = SECURITY_ATTRIBUTES {
            nLength: size_of::<SECURITY_ATTRIBUTES>() as u32,
            lpSecurityDescriptor: desc,
            bInheritHandle: 0,
        };
        let handle = CreateNamedPipeW(
            addr.as_ptr(),
            PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1,
            0,
            1024,
            200,
            &sa,
        );
        LocalFree(desc);
        ensure!(handle != INVALID_HANDLE_VALUE);
        Ok(OwnedHandle::from_raw_handle(handle))
    }
}
pub struct Listener {
    rx: Arc<Mutex<VecDeque<Vec<u8>>>>,
    stop: mpsc::Sender<()>,
}
impl Drop for Listener {
    fn drop(&mut self) {
        let _ = self.stop.send(());
    }
}
impl Listener {
    pub fn new(name: &str, limit: usize) -> Result<Self> {
        let pipe = create(name)?;
        let rx = Arc::new(Mutex::new(VecDeque::new()));
        let tx = rx.clone();
        let (stop, done) = mpsc::channel();
        std::thread::spawn(move || {
            let h = pipe.as_raw_handle();
            let mut data = vec![0; limit + 1];
            while done.try_recv().is_err() {
                unsafe {
                    if ConnectNamedPipe(h, null_mut()) == 0 {
                        match GetLastError() {
                            ERROR_PIPE_CONNECTED => {}
                            ERROR_NO_DATA => {}
                            _ => {
                                std::thread::sleep(Duration::from_millis(15));
                                continue;
                            }
                        }
                    }
                    let now = Instant::now();
                    let mut pos = 0;
                    while now.elapsed() < Duration::from_secs(1) && pos < data.len() {
                        let mut n = 0;
                        if ReadFile(
                            h,
                            data[pos..].as_mut_ptr(),
                            (data.len() - pos) as u32,
                            &mut n,
                            null_mut(),
                        ) == 0
                            && GetLastError() != ERROR_NO_DATA
                        {
                            break;
                        }
                        pos += n as usize;
                        if let Some(i) = data[..pos].iter().position(|x| *x == b'\n') {
                            let mut q = tx.lock().unwrap();
                            if q.len() == 128 {
                                q.pop_front();
                            }
                            q.push_back(data[..i].to_vec());
                            break;
                        }
                        if n == 0 {
                            std::thread::sleep(Duration::from_millis(5))
                        }
                    }
                    DisconnectNamedPipe(h);
                }
            }
        });
        Ok(Self { rx, stop })
    }
    pub fn drain(&self, count: usize) -> Vec<Vec<u8>> {
        let mut q = self.rx.lock().unwrap();
        let n = count.min(q.len());
        q.drain(..n).collect()
    }
}
