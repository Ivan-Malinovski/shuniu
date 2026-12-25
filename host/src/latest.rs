// SPDX-License-Identifier: MIT
//! Single-consumer status mailbox. A paused tray needs the newest sample,
//! not a replay of every update since it last painted.
use std::sync::{Arc, Mutex, mpsc};

type Slot<T> = Arc<Mutex<Option<T>>>;
pub(super) struct Sender<T>(Slot<T>, mpsc::SyncSender<()>);
pub struct Receiver<T>(Slot<T>, mpsc::Receiver<()>);

pub(super) fn channel<T>() -> (Sender<T>, Receiver<T>) {
    let (wake, ready) = mpsc::sync_channel(1);
    let slot = Arc::new(Mutex::new(None));
    (Sender(slot.clone(), wake), Receiver(slot, ready))
}

impl<T> Sender<T> {
    pub(super) fn send(&self, value: T) -> Result<(), ()> {
        let mut slot = self.0.lock().unwrap();
        *slot = Some(value);
        match self.1.try_send(()) {
            Ok(()) | Err(mpsc::TrySendError::Full(_)) => Ok(()),
            Err(mpsc::TrySendError::Disconnected(_)) => Err(()),
        }
    }
}

impl<T> Receiver<T> {
    // A publish between receiving the wake and locking the slot may leave
    // a redundant wake. Never turn it into a duplicate update or a shutdown.
    pub fn recv(&self) -> Result<T, mpsc::RecvError> {
        loop {
            self.1.recv()?;
            if let Some(value) = self.0.lock().unwrap().take() {
                return Ok(value);
            }
        }
    }
    pub fn take_latest(&self) -> Option<T> {
        self.1.try_recv().ok()?;
        self.0.lock().unwrap().take()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn paused_desktop() {
        let (tx, rx) = channel();
        for i in 0..=302400 {
            tx.send(i).unwrap();
        } // one week at 2 s
        assert_eq!(rx.take_latest(), Some(302400));
        assert_eq!(rx.take_latest(), None);
        drop(rx);
        assert!(tx.send(1).is_err());
    }
    #[test]
    fn final_update_before_shutdown() {
        let (tx, rx) = channel();
        let writer = std::thread::spawn(move || {
            for i in 1..=10000 {
                tx.send(i).unwrap();
            }
        });
        let mut last = 0;
        while let Ok(next) = rx.recv() {
            assert!(next > last);
            last = next;
        }
        writer.join().unwrap();
        assert_eq!(last, 10000);
    }
}
