#![cfg_attr(windows, windows_subsystem = "windows")]
use eframe::egui::{self, Color32, RichText, ViewportCommand as V};
use shuniu::{
    companion::{Config, Request, Worker},
    startup,
    usb::{self, Board},
};
use std::time::Duration;
use tray_icon::{
    Icon, TrayIcon, TrayIconBuilder, TrayIconEvent,
    menu::{Menu, MenuEvent, MenuItem, PredefinedMenuItem, Submenu},
};
const ICON: &[u8; 16384] = include_bytes!("../icon.rgba");
const CONTROLS: &[(&str, &[u8])] = &[
    ("Home", b"P\0"),
    ("Touchpad", b"P\x05"),
    ("Settings on device", b"U\0"),
    ("Stats for Nerds", b"U\x03"),
    ("Battery history", b"U\x04"),
    ("Half power", b"U\x08"),
    ("0°", b"R\0\x01"),
    ("90°", b"R\x01\x01"),
    ("180°", b"R\x02\x01"),
    ("270°", b"R\x03\x01"),
    ("Show", b"V\x01"),
    ("Hide", b"V\0"),
];
struct Tray {
    icon: TrayIcon,
    controls: Vec<MenuItem>,
}
impl Tray {
    fn new() -> anyhow::Result<Self> {
        let menu = Menu::new();
        menu.append(&MenuItem::with_id("open", "Shuniu settings", true, None))?;
        menu.append(&PredefinedMenuItem::separator())?;
        let rotation = Submenu::new("Rotation", true);
        let buttons = Submenu::new("Buttons", true);
        let mut controls = vec![];
        for (i, (label, _)) in CONTROLS.iter().enumerate() {
            let item = MenuItem::with_id(i.to_string(), label, false, None);
            match i {
                0..6 => menu.append(&item)?,
                6..10 => rotation.append(&item)?,
                _ => buttons.append(&item)?,
            }
            controls.push(item)
        }
        menu.append(&rotation)?;
        menu.append(&buttons)?;
        menu.append(&PredefinedMenuItem::separator())?;
        menu.append(&MenuItem::with_id("quit", "Quit Shuniu", true, None))?;
        let icon = TrayIconBuilder::new()
            .with_menu(Box::new(menu))
            .with_tooltip("Shuniu")
            .with_icon(Icon::from_rgba(ICON.to_vec(), 64, 64)?)
            .build()?;
        Ok(Self { icon, controls })
    }
}
struct App {
    worker: Option<Worker>,
    cfg: Config,
    boards: Vec<Board>,
    idx: usize,
    tray: Option<Tray>,
    online: bool,
    status: String,
    error: String,
    login: bool,
    hide: bool,
    quit: bool,
}
impl App {
    fn offline() -> Self {
        Self {
            worker: None,
            cfg: Config::default(),
            boards: vec![],
            idx: 0,
            tray: None,
            online: false,
            status: "Select a receiver to connect.".into(),
            error: String::new(),
            login: false,
            hide: false,
            quit: false,
        }
    }
    fn start(worker: Worker) -> Self {
        let mut s = Self::offline();
        s.login = startup::enabled();
        s.worker = Some(worker);
        s.tray = Tray::new().ok();
        match Config::load() {
            Ok(c) => s.cfg = c,
            Err(_) => s.error = "Saved settings unavailable. Select your receiver again.".into(),
        };
        if s.cfg.board.is_some() {
            s.hide = s.tray.is_some() && std::env::args().any(|a| a == "--tray");
            s.changed(false)
        } else {
            s.scan()
        }
        s
    }
    fn scan(&mut self) {
        self.idx = 0;
        self.boards = usb::discover().unwrap_or_default();
        self.message(
            if self.boards.is_empty() {
                "No receiver found. Check USB access and scan again."
            } else {
                "Confirm the USB identity before connecting."
            },
            false,
        )
    }
    fn message(&mut self, text: &str, on: bool) {
        if self.status == text && self.online == on {
            return;
        }
        self.status = text.into();
        self.online = on;
        if let Some(t) = &self.tray {
            let _ = t.icon.set_tooltip(Some(format!("Shuniu · {text}")));
            for c in &t.controls {
                c.set_enabled(on)
            }
        }
    }
    fn changed(&mut self, save: bool) {
        if let Some(w) = &self.worker {
            if w.tx.try_send(Request::Configure(self.cfg.clone())).is_err() {
                self.error = "Queue busy. Settings not applied; reopen Shuniu.".into();
                self.cfg = Config::load().unwrap_or_default();
                return;
            }
            if save && self.cfg.save().is_err() {
                self.error = "Could not save settings. Check permissions.".into()
            }
        }
        self.message(
            if self.cfg.board.is_some() {
                "Connecting…"
            } else {
                "Disconnected. Scan to choose a receiver."
            },
            false,
        )
    }
    fn request(&mut self, i: usize) {
        if self.online
            && let (Some(b), Some(w), Some((_, cmd))) =
                (&self.cfg.board, &self.worker, CONTROLS.get(i))
            && w.tx
                .try_send(Request::Control(b.clone(), cmd.to_vec()))
                .is_err()
        {
            self.error = "Control queue full; retry shortly.".into()
        }
    }
    fn draw(&mut self, ui: &mut egui::Ui) {
        let cream = Color32::from_rgb(248, 222, 184);
        let mint = Color32::from_rgb(136, 226, 194);
        egui::Frame::new()
            .fill(Color32::from_rgb(26, 37, 42))
            .inner_margin(20.)
            .show(ui, |ui| {
                ui.set_min_size(ui.available_size());
                egui::ScrollArea::vertical().show(ui, |ui| self.contents(ui, cream, mint));
            });
    }
    fn contents(&mut self, ui: &mut egui::Ui, cream: Color32, mint: Color32) {
        ui.spacing_mut().item_spacing = egui::vec2(8., 9.);
        ui.spacing_mut().interact_size.y = 26.;
        ui.visuals_mut().override_text_color = Some(cream);
        ui.horizontal(|ui| {
            ui.label(RichText::new("Shuniu").strong().size(26.).color(cream));
            ui.label(
                RichText::new(env!("CARGO_PKG_VERSION"))
                    .monospace()
                    .color(mint),
            );
        });
        ui.colored_label(if self.online { mint } else { cream }, &self.status);
        if let Some(b) = &self.cfg.board {
            let label = b.label();
            ui.horizontal(|ui| {
                ui.monospace(label);
                if ui.button("Forget").clicked() {
                    self.cfg.board = None;
                    self.boards.clear();
                    self.changed(true)
                }
            });
        } else {
            ui.horizontal_wrapped(|ui| {
                let selected = self
                    .boards
                    .get(self.idx)
                    .map(Board::label)
                    .unwrap_or_else(|| "Choose receiver".into());
                egui::ComboBox::from_id_salt("receiver")
                    .width(238.)
                    .selected_text(selected)
                    .show_ui(ui, |ui| {
                        for (i, b) in self.boards.iter().enumerate() {
                            ui.selectable_value(&mut self.idx, i, b.label());
                        }
                    });
                if ui.button("Scan").clicked() {
                    self.scan()
                }
                if ui
                    .add_enabled(!self.boards.is_empty(), egui::Button::new("Connect"))
                    .clicked()
                {
                    self.cfg.board = self.boards.get(self.idx).cloned();
                    self.changed(true)
                }
            });
        }
        ui.separator();
        ui.strong("Integrations");
        let before = self.cfg.options;
        let opts = &mut self.cfg.options;
        ui.horizontal(|ui| {
            ui.checkbox(&mut opts.herdr, "Herdr");
            let mut claude = !opts.no_claude;
            let mut codex = !opts.no_codex;
            ui.checkbox(&mut claude, "Claude");
            ui.checkbox(&mut codex, "Codex");
            opts.no_claude = !claude;
            opts.no_codex = !codex;
        });
        ui.add_enabled_ui(!opts.no_claude || !opts.no_codex, |ui| {
            ui.checkbox(&mut opts.agents, "Agent activity · processes and hooks");
            ui.checkbox(&mut opts.usage, "Plan limits")
                .on_hover_text("Codex uses codex app-server. For Claude Code, connect shuniu claude-usage to your status line.");
        });
        let cards = self.worker.as_ref().is_none_or(|w| w.cards);
        let label = if cards {
            "Plugin cards"
        } else {
            "Plugin cards · endpoint unavailable"
        };
        ui.add_enabled(
            cards,
            egui::Checkbox::new(&mut self.cfg.options.cards, label),
        );
        #[cfg(target_os = "linux")]
        ui.add_enabled(self.cfg.options.cards, egui::Checkbox::new(&mut self.cfg.options.now_playing, "Now Playing · MPRIS"));
        if self.worker.as_ref().is_some_and(|w| !w.hooks) {
            ui.label("Hooks unavailable. Process detection still works.");
        }
        if self.cfg.options != before {
            self.changed(true)
        }
        if ui.checkbox(&mut self.login, "Start at login").changed()
            && startup::configure(self.login).is_err()
        {
            self.login = startup::enabled();
            self.error = "Cannot update login settings.".into()
        }
        ui.separator();
        ui.strong("Display controls");
        ui.add_enabled_ui(self.online, |ui| {
            for range in [0..3, 3..6, 6..10, 10..12] {
                ui.horizontal_wrapped(|ui| {
                    if range.start == 6 {
                        ui.label("Rotation");
                    }
                    if range.start == 10 {
                        ui.label("Buttons");
                    }
                    for i in range {
                        if ui.button(CONTROLS[i].0).clicked() {
                            self.request(i)
                        }
                    }
                });
            }
        });
        ui.small("Pointer issues? On Shuniu, open Settings → Swipe Pages and switch Touchpad Mode to Mouse.");
        if !self.error.is_empty() {
            ui.colored_label(Color32::LIGHT_RED, &self.error);
        }
        ui.horizontal(|ui| {
            if self.tray.is_some() && ui.button("Hide to tray").clicked() {
                self.hide = true
            }
            if ui.button("Quit Shuniu").clicked() {
                self.quit = true;
                ui.ctx().send_viewport_cmd(V::Close)
            }
        });
    }
}
impl eframe::App for App {
    fn logic(&mut self, ctx: &egui::Context, _: &mut eframe::Frame) {
        ctx.request_repaint_after(Duration::from_millis(500));
        if let Some(w) = &self.worker {
            let latest =
                w.rx.take_latest()
                    .filter(|u| Some(&u.board) == self.cfg.board.as_ref());
            if let Some(u) = latest {
                self.message(
                    match (u.online, u.failed) {
                        (true, false) => "Connected",
                        (true, true) => "Connected · Last command failed; retry.",
                        (false, true) => "Command failed after three attempts. Check connection.",
                        _ => "Waiting for receiver. Check USB and HID permissions.",
                    },
                    u.online,
                )
            }
        }
        if self.tray.is_none() {
            return;
        }
        let mut open = false;
        while let Ok(ev) = MenuEvent::receiver().try_recv() {
            match ev.id.0.as_str() {
                "open" => open = true,
                "quit" => {
                    self.quit = true;
                    ctx.send_viewport_cmd(V::Close)
                }
                id => {
                    if let Ok(i) = id.parse() {
                        self.request(i)
                    }
                }
            }
        }
        while let Ok(e) = TrayIconEvent::receiver().try_recv() {
            open |= matches!(
                e,
                TrayIconEvent::Click {
                    button: tray_icon::MouseButton::Left,
                    ..
                }
            )
        }
        if !self.quit && ctx.input(|i| i.viewport().close_requested()) {
            ctx.send_viewport_cmd(V::CancelClose);
            self.hide = true
        }
        if open {
            self.hide = false;
            ctx.send_viewport_cmd(V::Visible(true));
            ctx.send_viewport_cmd(V::Minimized(false));
            ctx.send_viewport_cmd(V::Focus)
        } else if self.hide {
            ctx.send_viewport_cmd(V::Visible(false));
            self.hide = false
        }
    }
    fn ui(&mut self, ui: &mut egui::Ui, _: &mut eframe::Frame) {
        self.draw(ui)
    }
}
fn main() -> eframe::Result {
    if std::env::args().any(|a| a == "--self-test") {
        let mut app = App::offline();
        let ctx = egui::Context::default();
        let mut out = ctx.run_ui(Default::default(), |ui| app.draw(ui));
        assert!(!out.shapes.is_empty());
        out.textures_delta.clear(); // No GPU upload in the headless renderer.
        assert_eq!(CONTROLS.len(), 12);
        Icon::from_rgba(ICON.to_vec(), 64, 64).unwrap();
        return Ok(());
    }
    let worker = Worker::start();
    let opts = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([460., 620.])
            .with_min_inner_size([420., 580.])
            .with_icon(egui::IconData {
                rgba: ICON.to_vec(),
                width: 64,
                height: 64,
            }),
        ..Default::default()
    };
    eframe::run_native(
        "Shuniu",
        opts,
        Box::new(move |cc| {
            cc.egui_ctx.set_visuals(egui::Visuals::dark());
            match worker {
                Ok(w) => Ok(Box::new(App::start(w))),
                Err(_) => Ok(Box::new(Blocked)),
            }
        }),
    )
}
struct Blocked;
impl eframe::App for Blocked {
    fn ui(&mut self, ui: &mut egui::Ui, _: &mut eframe::Frame) {
        ui.heading("Shuniu");
        ui.label("Another companion is running or local settings are inaccessible. Check your tray and permissions.");
    }
}
