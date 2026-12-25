use std::time::{Duration, Instant};
unsafe extern "C" {
    fn sim_init();
    fn sim_frame(time: u32, dst: *mut u8);
    fn sim_width() -> i32;
    fn sim_input(key: i32, x: i32, y: i32);
    fn event(x: *mut i32, y: *mut i32) -> i32;
    fn screen(width: i32, pixels: *const u8) -> i32;
    fn close_window();
}
fn main() {
    let test = std::env::args().nth(1).as_deref() == Some("--test");
    let mut pixels = vec![0u8; 480 * 272 * 3];
    let start = Instant::now();
    let mut script = b"rtfgs><s123456pbhlazx a".iter();
    // One thread owns all C state. Frame and window use exactly 480*272 RGB triples.
    unsafe {
        sim_init();
        'frames: loop {
            let frame = Instant::now();
            let (mut x, mut y) = (0, 0);
            loop {
                let key = event(&mut x, &mut y);
                if key < 0 {
                    break;
                }
                if key == 27 {
                    break 'frames;
                }
                let w = sim_width();
                if key >= 2 || ((0..w).contains(&x) && (0..(480 * 272 / w)).contains(&y)) {
                    sim_input(key, x, y);
                }
            }
            if test {
                if let Some(&k) = script.next() {
                    sim_input(k.into(), 0, 0)
                } else {
                    break;
                }
            }
            sim_frame(start.elapsed().as_millis() as u32, pixels.as_mut_ptr());
            assert_eq!(screen(sim_width(), pixels.as_ptr()), 0);
            if !test {
                std::thread::sleep(Duration::from_millis(17).saturating_sub(frame.elapsed()));
            }
        }
        close_window();
    }
}
