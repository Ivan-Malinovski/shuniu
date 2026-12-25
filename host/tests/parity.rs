use serde_json::json;
use shuniu::{ipc, plugins::*, protocol as p, telemetry as t};
#[test]
fn controls() {
    for (cmd, op, values) in p::WRITES {
        for (i, val) in values.iter().enumerate() {
            let data = p::encode(cmd, val, true).unwrap();
            assert_eq!(data[0], *op);
            assert_eq!(
                data[1],
                match cmd {
                    &"skip-test" => 120 * i,
                    &"latency" => 30 * (i + 1),
                    &"power" => i + 1,
                    _ => i,
                } as u8
            );
        }
    }
    assert_eq!(p::encode("rotate", "270", false).unwrap(), b"R\x03\0");
    assert_eq!(p::encode("rotations", "180,270", false).unwrap(), b"G\x0c");
    for s in ["", "45", "270,0,", "-90"] {
        assert!(p::encode("rotations", s, false).is_none())
    }
}
#[test]
fn battery_status() {
    let mut d = [0; 64];
    d[7..13].copy_from_slice(&[1, 81, 255, 204, 127, 100]);
    d[40] = 1;
    d[48] = 85;
    d[56] = 14;
    let s = p::status(&d);
    assert_eq!(s["left"]["presses"], 14);
    assert_eq!(s["left"]["rssi_dbm"], -52);
    assert_eq!(s["left"]["subscribed"], true);
    assert!(s["right"]["battery_pct"].is_null());
    assert!(s["right"]["rssi_dbm"].is_null());
    assert_eq!(s["uptime_ms"], 100)
}
#[test]
fn power_and_receipts() {
    let mut q = [0; 64];
    assert!(p::policy(&q).is_none());
    q[7..14].copy_from_slice(b"Q\x01\x02\x02\xfe\x3c\x01");
    q[24] = 3;
    q[16] = 6;
    q[18] = 30;
    q[28..32].copy_from_slice(b"\x02abc");
    let s = p::policy(&q).unwrap();
    assert_eq!(
        s["left"],
        json!({"interval_ms":7.5,"latency":30,"state":"applied"})
    );
    assert_eq!(s["right"]["state"], "legacy");
    assert_eq!(s["requested_latency"], 60);
    assert_eq!(p::receipt(&q, b"W\x02old"), None);
    assert_eq!(p::receipt(&q, b"W\x02abc"), Some(true));
    q[28] |= 128;
    assert_eq!(p::receipt(&q, b"W\x02abc"), Some(false));
    q[24] = 0;
    assert_eq!(p::policy(&q).unwrap()["left"]["state"], "offline")
}
#[test]
fn screenshot() {
    let mut buf = vec![31; 4080];
    let pixels = p::decode(&buf).unwrap();
    assert_eq!(pixels.len(), 480 * 272 * 3);
    let mut header = b"RGB5".to_vec();
    header.extend([255; 16]);
    header.extend(&buf);
    assert!(p::decode(&header).unwrap().iter().all(|c| *c == 255));
    buf.pop();
    assert!(p::decode(&buf).is_err());
    header.push(1);
    assert!(p::decode(&header).is_err());
    assert!(p::decode(b"RGB5").is_err())
}
#[test]
fn cards() {
    let mut deck = Cards::default();
    let card = |id: &str, text: &str| {
        json!({"v":1,"id":id,"text":text,"ttl":20})
            .to_string()
            .into_bytes()
    };
    assert!(
        deck.poll(0, vec![card("A", "text"), card("a", "🦀"), vec![255]])
            .is_none()
    );
    assert_eq!(
        deck.poll(1, vec![card("a", "hi"), card("b", "middle")])
            .unwrap(),
        b"C\x01HI"
    );
    assert_eq!(deck.poll(8001, vec![]).unwrap(), b"C\x01");
    assert_eq!(deck.poll(16001, vec![]).unwrap(), b"C\x01MIDDLE");
    assert_eq!(deck.poll(20001, vec![]).unwrap(), b"C\x01");
    assert!(deck.poll(20002, vec![]).is_none());
    let media = format!("ABCDEFGHI:{}", "A".repeat(34));
    assert_eq!(deck.poll(20003, vec![card("now-playing", &media)]).unwrap(),
               format!("C\x02{media}").as_bytes());
    assert_eq!(todos("- [ ] a\n* [x] b\n + [ ]\n - [ ]c"), 2)
}
#[test]
fn events() {
    let mut e = Events::default();
    let rows = e.poll(
        1,
        vec![
            b"claude done 1".to_vec(),
            b"claude off 1".to_vec(),
            b"codex blocked 2".to_vec(),
        ],
    );
    assert_eq!(rows.len(), 2);
    let agents = vec![
        ("codex-code".into(), "working".into()),
        ("a".into(), "idle".into()),
    ];
    let mut r = t::report(Some(&agents), [1, 2], [9, 80, 255], &[]);
    t::merge_hooks(&mut r, &rows);
    assert_eq!(r, t::report(Some(&agents), [1, 2], [9, 80, 255], &rows));
    assert_eq!(&r[3..9], &[2, 1, 0, 0, 0, 0]);
    assert_eq!(&r[9..15], &[1, 0, 0, 1, 0, 1]);
    assert_eq!(&r[15..], &[2, 1, 1, 0, 0, 2, 9, 80, 255]);
    assert_eq!(e.poll(6001, vec![]).len(), 1);
    assert!(e.poll(900001, vec![]).is_empty());
    assert_eq!(t::clock().len(), 6)
}
#[test]
fn saturation() {
    let rows = vec![("claude".into(), "working".into()); 512];
    let mut packet = t::report(Some(&rows), [0; 2], [255; 3], &[]);
    t::merge_hooks(&mut packet, &rows);
    assert_eq!(&packet[9..11], &[255, 255]);
    assert_eq!(packet.len(), 24)
}
#[test]
fn local_transport() {
    let name = format!("shuniu-test-{}", std::process::id());
    let l = ipc::Listener::new(&name, 64).unwrap();
    assert!(ipc::Listener::new(&name, 64).is_err());
    ipc::send(&name, b"codex working test").unwrap();
    for _ in 0..100 {
        let rows = l.drain(10);
        if !rows.is_empty() {
            assert_eq!(rows, [b"codex working test"]);
            return;
        }
        std::thread::sleep(std::time::Duration::from_millis(20))
    }
    panic!("no IPC message")
}

#[test]
fn week_of_card_and_hook_churn() {
    let mut deck = Cards::default();
    let mut hooks = Events::default();
    // Two-second worker cadence, with time crossing the 32-bit millisecond limit.
    let start = u32::MAX as u64 - 1000;
    for tick in 0..302400u64 {
        let now = start + tick * 2000;
        let phase = tick % 60;
        let mut cards = Vec::new();
        let mut events = Vec::new();
        if phase == 0 {
            cards.push(br#"{"v":1,"id":"build","text":"ok","ttl":10}"#.to_vec());
            events.push(b"codex working compiler".to_vec());
        } else if phase == 1 {
            cards.push(vec![0xff; 512]);
            cards.push(br#"{"v":2,"id":"build","text":"bad"}"#.to_vec());
            events.push(b"codex unknown compiler".to_vec());
        } else if phase == 2 {
            events.push(b"codex done compiler".to_vec());
        }
        let result = deck.poll(now, cards);
        match phase {
            0..=3 => assert_eq!(result.unwrap(), b"C\x01OK"),
            4..=5 => assert_eq!(result.unwrap(), b"C\x01"),
            _ => assert!(result.is_none()),
        }
        let rows = hooks.poll(now, events);
        match phase {
            0..=1 => assert_eq!(rows[0].1, "working"),
            2..=31 => assert_eq!(rows[0].1, "done"),
            _ => assert!(rows.is_empty()),
        }
    }
}
