//! Opt-in MPRIS sampler. No commands, URLs or player metadata go to logs.
use crate::plugins::Card;
use std::{
    collections::HashMap,
    time::{Duration, Instant},
};
use unicode_normalization::{UnicodeNormalization, char::is_combining_mark};
use zbus::{
    blocking::{Connection, Proxy},
    zvariant::OwnedValue,
};

fn label(app: &str, links: &[String]) -> &'static str {
    for link in links {
        let Ok(url) = url::Url::parse(link) else {
            continue;
        };
        let Some(host) = url.domain() else { continue };
        for (domain, name) in [
            ("music.youtube.com", "YT MUSIC"),
            ("youtube.com", "YOUTUBE"),
            ("youtu.be", "YOUTUBE"),
            ("ytimg.com", "YOUTUBE"),
            ("spotify.com", "SPOTIFY"),
            ("twitch.tv", "TWITCH"),
            ("soundcloud.com", "SOUNDCLD"),
            ("vimeo.com", "VIMEO"),
        ] {
            if host == domain || host.strip_suffix(domain).is_some_and(|p| p.ends_with('.')) {
                return name;
            }
        }
    }
    match app.split('.').next().unwrap_or("") {
        "brave" => "BRAVE",
        "firefox" => "FIREFOX",
        "chrome" => "CHROME",
        "chromium" => "CHROMIUM",
        "spotify" => "SPOTIFY",
        "vlc" => "VLC",
        "mpv" => "MPV",
        "plasma-browser-integration" => "BROWSER",
        _ => "MEDIA",
    }
}
fn clean(s: &str) -> String {
    s.chars()
        .take(512)
        .nfkd()
        .filter(|c| !is_combining_mark(*c))
        .flat_map(char::to_uppercase)
        .map(|c| {
            if c.is_ascii_alphanumeric() || ".:%+-".contains(c) {
                c
            } else {
                ' '
            }
        })
        .collect::<String>()
        .split_whitespace()
        .collect::<Vec<_>>()
        .join(" ")
}
fn pages(source: &str, title: &str, artist: &str) -> Vec<String> {
    let mut line = clean(title);
    let artist = clean(artist);
    if line.is_empty() {
        return vec![];
    }
    if !artist.is_empty() && !line.contains(&artist) {
        line.push_str(" - ");
        line.push_str(&artist);
    }
    let mut rest = line.as_str();
    let mut out = vec![];
    while !rest.is_empty() {
        let end = if rest.len() > 34 {
            rest[..35].rfind(' ').unwrap_or(34)
        } else {
            rest.len()
        };
        out.push(format!("{source}:{}", &rest[..end]));
        rest = rest[end..].trim_start();
    }
    out
}
fn read(bus: &Connection, name: &str) -> zbus::Result<Vec<String>> {
    let p = Proxy::new(
        bus,
        name,
        "/org/mpris/MediaPlayer2",
        "org.mpris.MediaPlayer2.Player",
    )?;
    if p.get_property::<String>("PlaybackStatus")? != "Playing" {
        return Ok(vec![]);
    }
    let mut meta: HashMap<String, OwnedValue> = p.get_property("Metadata")?;
    let artist = meta
        .remove("xesam:artist")
        .map(|v| {
            if let Ok(s) = <&str>::try_from(&v) {
                return s.to_owned();
            }
            Vec::<String>::try_from(v)
                .unwrap_or_default()
                .into_iter()
                .take(3)
                .collect::<Vec<_>>()
                .join(" ")
        })
        .unwrap_or_default();
    let mut field = |key: &str| {
        meta.remove(key)
            .and_then(|v| String::try_from(v).ok())
            .unwrap_or_default()
    };
    let source = label(
        name.trim_start_matches("org.mpris.MediaPlayer2."),
        &[field("xesam:url"), field("mpris:artUrl")],
    );
    Ok(pages(source, &field("xesam:title"), &artist))
}
fn playing(bus: &Connection) -> zbus::Result<Vec<String>> {
    let p = Proxy::new(
        bus,
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
    )?;
    let mut names: Vec<String> = p.call("ListNames", &())?;
    names.retain(|n| n.starts_with("org.mpris.MediaPlayer2."));
    names.sort_by_key(|n| (!n.contains("plasma-browser-integration"), n.clone()));
    for name in names.iter().take(8) {
        if let Ok(lines) = read(bus, name) {
            if !lines.is_empty() {
                return Ok(lines);
            }
        }
    }
    Ok(vec![])
}
#[derive(Default)]
pub struct Player {
    bus: Option<Connection>,
    last: Vec<String>,
    start: Option<Instant>,
}
impl Player {
    fn poll(&mut self) -> zbus::Result<Vec<String>> {
        if self.bus.is_none() {
            self.bus = Some(
                zbus::blocking::connection::Builder::session()?
                    .method_timeout(Duration::from_millis(450))
                    .build()?,
            );
        }
        playing(self.bus.as_ref().unwrap())
    }
    pub fn packet(&mut self) -> Vec<u8> {
        let lines = self.poll().unwrap_or_else(|_| {
            self.bus = None;
            vec![]
        });
        if lines != self.last {
            self.start = Some(Instant::now());
            self.last = lines;
        }
        let text = if self.last.is_empty() {
            String::new()
        } else {
            let index = self.start.unwrap().elapsed().as_secs() / 5;
            self.last[index as usize % self.last.len()].clone()
        };
        serde_json::to_vec(&Card {
            v: 1,
            id: "now-playing".into(),
            text,
            ttl: 12,
        })
        .unwrap()
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn sources() {
        assert_eq!(
            label("brave", &["https://music.youtube.com/watch".into()]),
            "YT MUSIC"
        );
        assert_eq!(
            label("brave.instance", &["https://notyoutube.com/".into()]),
            "BRAVE"
        );
    }
    #[test]
    fn lines() {
        assert_eq!(pages("VLC", "Café", "Artist"), ["VLC:CAFE - ARTIST"]);
        assert_eq!(pages("MPV", &"w".repeat(35), "")[1], "MPV:W");
        assert!(pages("MPV", "", "x").is_empty());
    }
    #[test]
    #[ignore = "requires active MPRIS playback"]
    fn live() {
        let raw = Player::default().packet();
        let c: Card = serde_json::from_slice(&raw).unwrap();
        c.validate().unwrap();
        assert!(!c.text.is_empty());
    }
}
