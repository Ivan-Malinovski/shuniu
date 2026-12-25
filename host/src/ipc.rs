//! Local-only v1 transports. One bounded message per datagram or pipe connection.
use anyhow::{Result, ensure};
pub const CARDS: &str = "shuniu-cards";
pub const EVENTS: &str = "lily58-dashboard";
#[cfg(unix)]
mod local {
    use super::*;
    use std::os::unix::net::{SocketAddr, UnixDatagram};
    #[cfg(target_os = "linux")]
    use std::os::{fd::AsRawFd, linux::net::SocketAddrExt};
    use std::time::Duration;
    fn address(name: &str) -> Result<SocketAddr> {
        #[cfg(target_os = "linux")]
        {
            Ok(SocketAddr::from_abstract_name(format!(
                "{name}-{}",
                unsafe { libc::getuid() }
            ))?)
        }
        #[cfg(target_os = "macos")]
        {
            Ok(SocketAddr::from_pathname(
                crate::usb::directory()?.join(name),
            )?)
        }
    }
    pub fn send(name: &str, msg: &[u8]) -> Result<()> {
        let s = UnixDatagram::unbound()?;
        s.set_write_timeout(Some(Duration::from_millis(200)))?;
        ensure!(s.send_to_addr(msg, &address(name)?)? == msg.len());
        Ok(())
    }
    pub struct Listener {
        sock: UnixDatagram,
        limit: usize,
    }
    impl Listener {
        pub fn new(name: &str, limit: usize) -> Result<Self> {
            let addr = address(name)?;
            #[cfg(target_os = "macos")]
            {
                use std::os::unix::fs::FileTypeExt;
                let p = addr.as_pathname().unwrap();
                if let Ok(m) = p.symlink_metadata() {
                    ensure!(m.file_type().is_socket());
                    let probe = UnixDatagram::unbound()?;
                    match probe.connect(p) {
                        Err(e) if e.kind() == std::io::ErrorKind::ConnectionRefused => {
                            std::fs::remove_file(p)?
                        }
                        _ => anyhow::bail!("endpoint in use"),
                    }
                }
            }
            let sock = UnixDatagram::bind_addr(&addr)?;
            sock.set_nonblocking(true)?;
            #[cfg(target_os = "linux")]
            {
                let flag: libc::c_int = 1;
                ensure!(
                    unsafe {
                        libc::setsockopt(
                            sock.as_raw_fd(),
                            libc::SOL_SOCKET,
                            libc::SO_PASSCRED,
                            (&flag as *const i32).cast(),
                            4,
                        )
                    } == 0
                );
            }
            Ok(Self { sock, limit })
        }
        #[cfg(target_os = "linux")]
        fn recv(&self, data: &mut [u8]) -> Option<usize> {
            // SAFETY: msghdr references aligned, live buffers until recvmsg returns.
            // Reject truncation and require a complete kernel-supplied UID credential.
            unsafe {
                let mut control = [0usize; 8];
                let mut vec = libc::iovec {
                    iov_base: data.as_mut_ptr().cast(),
                    iov_len: data.len(),
                };
                let mut h: libc::msghdr = std::mem::zeroed();
                h.msg_control = control.as_mut_ptr().cast();
                h.msg_controllen = std::mem::size_of_val(&control);
                h.msg_iov = &mut vec;
                h.msg_iovlen = 1;
                let n = libc::recvmsg(self.sock.as_raw_fd(), &mut h, libc::MSG_CMSG_CLOEXEC);
                if n < 0 {
                    return None;
                }
                let mut accepted = false;
                let mut c = libc::CMSG_FIRSTHDR(&h);
                while !c.is_null() {
                    if (*c).cmsg_level == libc::SOL_SOCKET {
                        let bytes = (*c).cmsg_len.saturating_sub(libc::CMSG_LEN(0) as usize);
                        match (*c).cmsg_type {
                            libc::SCM_CREDENTIALS if bytes == size_of::<libc::ucred>() => {
                                accepted = (*libc::CMSG_DATA(c).cast::<libc::ucred>()).uid
                                    == libc::getuid();
                            }
                            libc::SCM_RIGHTS => {
                                for i in 0..bytes / size_of::<i32>() {
                                    libc::close(*libc::CMSG_DATA(c).cast::<i32>().add(i));
                                }
                            }
                            _ => {}
                        }
                    }
                    c = libc::CMSG_NXTHDR(&h, c)
                }
                Some(
                    if accepted && h.msg_flags & (libc::MSG_TRUNC | libc::MSG_CTRUNC) == 0 {
                        n as usize
                    } else {
                        0
                    },
                )
            }
        }
        #[cfg(target_os = "macos")]
        fn recv(&self, data: &mut [u8]) -> Option<usize> {
            self.sock.recv(data).ok()
        }
        pub fn drain(&self, count: usize) -> Vec<Vec<u8>> {
            let mut msgs = vec![];
            let mut buf = vec![0; self.limit + 1];
            for _ in 0..count {
                let Some(n) = self.recv(&mut buf) else { break };
                if n > 0 && n <= self.limit {
                    msgs.push(buf[..n].to_vec())
                }
            }
            msgs
        }
    }
}
#[cfg(windows)]
#[path = "pipes.rs"]
mod local;
pub use local::{Listener, send};
