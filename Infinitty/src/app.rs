// Infinitty - winit application: window, tabs, input, clipboard and GPU presentation.
// SPDX-License-Identifier: MIT

use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use winit::application::ApplicationHandler;
use winit::dpi::{LogicalSize, PhysicalPosition, PhysicalSize, Position, Size};
use winit::event::{ElementState, Ime, KeyEvent, MouseButton, MouseScrollDelta, WindowEvent};
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop, EventLoopProxy};
use winit::keyboard::{Key, KeyCode, ModifiersState, NamedKey, PhysicalKey};
use winit::window::{
    CursorIcon, Fullscreen, Icon, ResizeDirection, Window, WindowAttributes, WindowId,
};

use crate::input;
use crate::pty::{self, PtyEvent, PtySession};
use crate::render::{self, Renderer};
use crate::terminal::{MouseMode, Terminal};
use crate::theme::{self, AppIcon, GlassMode, ThemeId};
use crate::ui::{
    self, CellPos, CursorInfo, ExitContent, FrameInput, Hit, Layout, Selection, TabInfo,
};

const BLINK_INTERVAL: Duration = Duration::from_millis(530);
const MULTI_CLICK_INTERVAL: Duration = Duration::from_millis(450);
const DEFAULT_WINDOW_W: f64 = 1120.0;
const DEFAULT_WINDOW_H: f64 = 720.0;
const MIN_WINDOW_W: f64 = 360.0;
const MIN_WINDOW_H: f64 = 240.0;
pub const DEFAULT_APP_ID: &str = "com.openware.Infinitty";

/// Messages from the PTY threads and other background sources.
#[derive(Debug)]
pub enum UserEvent {
    Pty { tab_id: u64, event: PtyEvent },
}

/// Command-line options for the interactive emulator.
#[derive(Clone, Debug)]
pub struct AppConfig {
    pub shell: Option<String>,
    pub cwd: Option<PathBuf>,
    pub font_size: f32,
    pub title: Option<String>,
    pub app_id: String,
    pub command: Option<Vec<String>>,
    pub hold: bool,
    pub theme: ThemeId,
    pub glass: GlassMode,
    pub icon: AppIcon,
}

impl Default for AppConfig {
    fn default() -> Self {
        Self {
            shell: None,
            cwd: None,
            font_size: ui::FONT_SIZE_DEFAULT,
            title: None,
            app_id: DEFAULT_APP_ID.to_string(),
            command: None,
            hold: false,
            theme: ThemeId::default(),
            glass: GlassMode::default(),
            icon: AppIcon::default(),
        }
    }
}

/// Start the interactive emulator. Blocks until the window is closed and
/// returns the process exit status (the initial command's status in command
/// mode, or 0 when the window is closed normally).
pub fn run(config: AppConfig) -> Result<u8, String> {
    let event_loop = EventLoop::<UserEvent>::with_user_event()
        .build()
        .map_err(|e| format!("could not open a display: {e}"))?;
    event_loop.set_control_flow(ControlFlow::Wait);
    let proxy = event_loop.create_proxy();
    let mut app = App::new(config, proxy);
    event_loop
        .run_app(&mut app)
        .map_err(|e| format!("event loop error: {e}"))?;
    Ok(app.exit_code())
}

// ---------------------------------------------------------------------------
// Runtime (window + GPU surface + renderer)

struct Runtime {
    // Field order matters: the surface must be dropped before the window.
    surface: wgpu::Surface<'static>,
    window: Arc<Window>,
    device: wgpu::Device,
    renderer: Renderer,
    config: wgpu::SurfaceConfiguration,
}

impl Runtime {
    fn reconfigure(&mut self) {
        let size = self.window.inner_size();
        if size.width == 0 || size.height == 0 {
            return;
        }
        self.config.width = size.width;
        self.config.height = size.height;
        self.surface.configure(&self.device, &self.config);
    }
}

// ---------------------------------------------------------------------------
// Tabs

struct ExitNotice {
    code: u32,
    signal: Option<String>,
    failure: Option<String>,
    is_command: bool,
}

impl ExitNotice {
    fn failure(message: String, is_command: bool) -> Self {
        Self {
            code: 1,
            signal: None,
            failure: Some(message),
            is_command,
        }
    }

    fn title(&self) -> &'static str {
        if self.failure.is_some() {
            if self.is_command {
                "Could not start command"
            } else {
                "Could not start shell"
            }
        } else if self.is_command {
            "Command exited"
        } else {
            "Shell exited"
        }
    }

    fn detail(&self) -> String {
        if let Some(err) = &self.failure {
            format!("{err} - Press Enter to restart")
        } else if let Some(signal) = &self.signal {
            format!("Terminated by signal {signal} - Press Enter to restart")
        } else if self.code == 0 {
            "Session ended - Press Enter to restart".to_string()
        } else {
            format!("Exited with code {} - Press Enter to restart", self.code)
        }
    }
}

#[derive(Clone, Debug)]
enum SpawnSpec {
    Shell,
    Command { program: String, args: Vec<String> },
}

impl SpawnSpec {
    fn is_command(&self) -> bool {
        matches!(self, Self::Command { .. })
    }
}

struct Tab {
    id: u64,
    terminal: Terminal,
    pty: Option<PtySession>,
    default_title: String,
    spec: SpawnSpec,
    close_on_exit: bool,
    scroll_offset: usize,
    selection: Option<Selection>,
    exit: Option<ExitNotice>,
    bell: bool,
    preedit: String,
}

impl Tab {
    fn title(&self) -> &str {
        let emu_title = self.terminal.emulator().title.trim();
        if emu_title.is_empty() {
            &self.default_title
        } else {
            emu_title
        }
    }
}

fn title_for_shell(shell: Option<&str>) -> String {
    let path = match shell {
        Some(s) if !s.trim().is_empty() => s.trim().to_string(),
        _ => pty::default_shell(),
    };
    let base = std::path::Path::new(&path)
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("shell");
    if base.is_empty() {
        "shell".to_string()
    } else {
        base.to_string()
    }
}

fn title_for_program(program: &str) -> String {
    let base = std::path::Path::new(program)
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or(program)
        .trim();
    if base.is_empty() {
        "command".to_string()
    } else {
        base.to_string()
    }
}

fn sanitize_title(raw: &str, fallback: &str) -> String {
    let cleaned: String = raw
        .chars()
        .filter(|c| !c.is_control())
        .collect::<String>()
        .trim()
        .to_string();
    if cleaned.is_empty() {
        fallback.to_string()
    } else if cleaned.chars().count() > 72 {
        let mut out: String = cleaned.chars().take(71).collect();
        out.push('…');
        out
    } else {
        cleaned
    }
}

// ---------------------------------------------------------------------------
// Application state

pub struct App {
    config: AppConfig,
    proxy: EventLoopProxy<UserEvent>,
    runtime: Option<Runtime>,
    layout: Option<Layout>,

    tabs: Vec<Tab>,
    active: usize,
    next_tab_id: u64,

    mods: ModifiersState,
    focused: bool,
    hover: Hit,
    cursor_icon: CursorIcon,
    cursor_pos: (f64, f64),

    cursor_blink_on: bool,
    cursor_blink_deadline: Instant,

    // Local selection drag.
    selecting: bool,
    // Pointer drag on the scrollbar (grab offset from the thumb top).
    scrollbar_drag: Option<f32>,
    // Mouse reporting state.
    mouse_down: Option<MouseButton>,
    last_mouse_cell: Option<(usize, usize)>,

    // Multi-click detection.
    last_click: Option<(Instant, usize, usize)>,
    click_count: u8,
    last_drag_click: Option<Instant>,

    clipboard: Option<arboard::Clipboard>,
    window_title: String,
    fullscreen: bool,
    exit_code: u8,
    customize_open: bool,
    translucent: bool,
}

impl App {
    pub fn new(config: AppConfig, proxy: EventLoopProxy<UserEvent>) -> Self {
        let now = Instant::now();
        Self {
            config,
            proxy,
            runtime: None,
            layout: None,
            tabs: Vec::new(),
            active: 0,
            next_tab_id: 1,
            mods: ModifiersState::empty(),
            focused: true,
            hover: Hit::None,
            cursor_icon: CursorIcon::Default,
            cursor_pos: (0.0, 0.0),
            cursor_blink_on: true,
            cursor_blink_deadline: now + BLINK_INTERVAL,
            selecting: false,
            scrollbar_drag: None,
            mouse_down: None,
            last_mouse_cell: None,
            last_click: None,
            click_count: 0,
            last_drag_click: None,
            clipboard: None,
            window_title: String::new(),
            fullscreen: false,
            exit_code: 0,
            customize_open: false,
            translucent: false,
        }
    }

    pub fn exit_code(&self) -> u8 {
        self.exit_code
    }

    fn reset_blink(&mut self) {
        self.cursor_blink_on = true;
        self.cursor_blink_deadline = Instant::now() + BLINK_INTERVAL;
    }

    fn request_redraw(&mut self) {
        if let Some(rt) = &self.runtime {
            rt.window.request_redraw();
        }
    }

    /// Glass mode actually used for drawing: translucent surfaces get the
    /// selected effect, opaque ones fall back to a solid backdrop.
    fn effective_glass(&self) -> GlassMode {
        if self.translucent {
            self.config.glass
        } else {
            GlassMode::Solid
        }
    }

    fn set_customize_open(&mut self, open: bool) {
        self.customize_open = open;
        self.hover = match &self.layout {
            Some(l) if open => {
                ui::customize_hit(l, self.cursor_pos.0 as f32, self.cursor_pos.1 as f32)
                    .unwrap_or(Hit::None)
            }
            Some(l) => ui::hit_test(l, self.cursor_pos.0 as f32, self.cursor_pos.1 as f32),
            None => Hit::None,
        };
        self.request_redraw();
    }

    fn set_theme(&mut self, id: ThemeId) {
        self.config.theme = id;
        for tab in &mut self.tabs {
            tab.terminal.emulator_mut().set_theme(id);
        }
        self.request_redraw();
    }

    fn set_icon(&mut self, icon: AppIcon) {
        self.config.icon = icon;
        if let Some(rt) = &self.runtime {
            rt.window.set_window_icon(make_icon(icon));
        }
        self.request_redraw();
    }

    fn apply_customize_hit(&mut self, hit: Hit) {
        match hit {
            Hit::CustomizeClose => self.set_customize_open(false),
            Hit::CustomizeTheme(i) => {
                if let Some(id) = ThemeId::ALL.get(i) {
                    self.set_theme(*id);
                }
            }
            Hit::CustomizeGlass(i) => {
                if let Some(mode) = GlassMode::ALL.get(i) {
                    self.config.glass = *mode;
                    if let Some(rt) = &self.runtime {
                        rt.window.set_blur(mode.wants_blur());
                    }
                    self.request_redraw();
                }
            }
            Hit::CustomizeIcon(i) => {
                if let Some(icon) = AppIcon::ALL.get(i) {
                    self.set_icon(*icon);
                }
            }
            _ => {}
        }
    }

    // ------------------------------------------------------------- window/GPU

    fn init_runtime(&mut self, event_loop: &ActiveEventLoop) -> Result<Runtime, String> {
        let attributes = Window::default_attributes()
            .with_title("Infinitty")
            .with_inner_size(LogicalSize::new(DEFAULT_WINDOW_W, DEFAULT_WINDOW_H))
            .with_min_inner_size(LogicalSize::new(MIN_WINDOW_W, MIN_WINDOW_H))
            .with_decorations(false)
            .with_transparent(true)
            .with_blur(self.config.glass.wants_blur())
            .with_window_icon(make_icon(self.config.icon));
        let attributes = apply_app_id(attributes, &self.config.app_id);
        let window = Arc::new(
            event_loop
                .create_window(attributes)
                .map_err(|e| format!("could not create window: {e}"))?,
        );
        window.set_ime_allowed(true);

        let scale = window.scale_factor() as f32;
        let size = window.inner_size();
        let width = size.width.max(1);
        let height = size.height.max(1);

        let instance = wgpu::Instance::new(&wgpu::InstanceDescriptor {
            backends: wgpu::Backends::all(),
            ..Default::default()
        });
        let surface = instance
            .create_surface(window.clone())
            .map_err(|e| format!("could not create GPU surface: {e}"))?;
        let adapter = pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
            power_preference: wgpu::PowerPreference::HighPerformance,
            compatible_surface: Some(&surface),
            force_fallback_adapter: false,
        }))
        .or_else(|| {
            pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
                power_preference: wgpu::PowerPreference::LowPower,
                compatible_surface: Some(&surface),
                force_fallback_adapter: false,
            }))
        })
        .or_else(|| {
            pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
                power_preference: wgpu::PowerPreference::LowPower,
                compatible_surface: Some(&surface),
                force_fallback_adapter: true,
            }))
        })
        .ok_or_else(|| "no compatible GPU adapter found".to_string())?;
        let (device, queue) = pollster::block_on(adapter.request_device(
            &wgpu::DeviceDescriptor {
                label: Some("Infinitty device"),
                ..Default::default()
            },
            None,
        ))
        .map_err(|e| format!("could not create GPU device: {e}"))?;

        let caps = surface.get_capabilities(&adapter);
        let format = render::choose_surface_format(&caps);
        let config = render::surface_configuration(&caps, format, width, height);
        self.translucent = config.alpha_mode == wgpu::CompositeAlphaMode::PreMultiplied;
        surface.configure(&device, &config);

        let mut renderer = Renderer::new(device.clone(), queue.clone(), format, scale);
        if (self.config.font_size - renderer.logical_font_size()).abs() > 0.01 {
            renderer.set_font_size(self.config.font_size);
        }

        Ok(Runtime {
            surface,
            window,
            device,
            renderer,
            config,
        })
    }

    /// Recompute chrome/grid geometry and propagate grid changes to emulators
    /// and PTYs. Also synchronises the renderer scale and surface size.
    fn relayout(&mut self) {
        let Some(mut rt) = self.runtime.take() else {
            return;
        };
        let size = rt.window.inner_size();
        if size.width == 0 || size.height == 0 {
            self.runtime = Some(rt);
            return;
        }
        let scale = rt.window.scale_factor() as f32;
        rt.renderer.set_scale(scale);
        if rt.config.width != size.width || rt.config.height != size.height {
            rt.config.width = size.width;
            rt.config.height = size.height;
            rt.surface.configure(&rt.device, &rt.config);
        }
        let metrics = rt.renderer.metrics();
        let exit_visible = self
            .tabs
            .get(self.active)
            .map(|t| t.exit.is_some())
            .unwrap_or(false);
        let new_layout = ui::compute_layout(
            size.width,
            size.height,
            scale,
            &metrics,
            self.tabs.len().max(1),
            exit_visible,
        );
        let prev = self.layout.replace(new_layout);
        let layout = self.layout.as_ref().expect("layout was just set");
        let grid_changed = prev
            .as_ref()
            .map(|p| p.cols != layout.cols || p.rows != layout.rows)
            .unwrap_or(true);
        if grid_changed {
            for tab in &mut self.tabs {
                let emu = tab.terminal.emulator_mut();
                if emu.cols() != layout.cols || emu.rows() != layout.rows {
                    emu.resize(layout.cols, layout.rows);
                }
                if let Some(pty) = &tab.pty {
                    pty.resize(layout.cols, layout.rows);
                }
                let sb = if tab.terminal.emulator().alt_screen() {
                    0
                } else {
                    tab.terminal.emulator().scrollback_len()
                };
                tab.scroll_offset = tab.scroll_offset.min(sb);
            }
        }
        self.hover = if self.customize_open {
            ui::customize_hit(layout, self.cursor_pos.0 as f32, self.cursor_pos.1 as f32)
                .unwrap_or(Hit::None)
        } else {
            ui::hit_test(layout, self.cursor_pos.0 as f32, self.cursor_pos.1 as f32)
        };
        self.runtime = Some(rt);
        self.request_redraw();
    }

    fn draw_frame(&mut self) {
        let Some(mut rt) = self.runtime.take() else {
            return;
        };
        self.draw_with(&mut rt);
        self.runtime = Some(rt);
    }

    fn draw_with(&mut self, rt: &mut Runtime) {
        let Some(layout) = self.layout.as_ref() else {
            return;
        };
        let Some(tab) = self.tabs.get(self.active) else {
            return;
        };

        // Window title: "Infinitty — <title>".
        let title = sanitize_title(tab.title(), &tab.default_title);
        let window_title = format!("Infinitty \u{2014} {title}");
        if window_title != self.window_title {
            rt.window.set_title(&window_title);
            self.window_title = window_title;
        }

        let tab_titles: Vec<String> = self
            .tabs
            .iter()
            .map(|t| sanitize_title(t.title(), &t.default_title))
            .collect();
        let tab_infos: Vec<TabInfo> = self
            .tabs
            .iter()
            .enumerate()
            .map(|(i, t)| TabInfo {
                title: &tab_titles[i],
                active: i == self.active,
                bell: t.bell,
            })
            .collect();

        let exit_title;
        let exit_detail;
        let exit_content = match &tab.exit {
            Some(notice) => {
                exit_title = notice.title().to_string();
                exit_detail = sanitize_title(&notice.detail(), "Press Enter to restart");
                Some(ExitContent {
                    title: &exit_title,
                    detail: &exit_detail,
                })
            }
            None => None,
        };

        let emu = tab.terminal.emulator();
        let (crow, ccol) = emu.cursor();
        let scroll_offset = if emu.alt_screen() {
            0
        } else {
            tab.scroll_offset
        };
        let cursor_visible = emu.cursor_visible && tab.exit.is_none() && scroll_offset == 0;
        let cursor = CursorInfo {
            row: crow,
            col: ccol,
            style: emu.cursor_style,
            on: self.cursor_blink_on || !self.focused,
            focused: self.focused,
            visible: cursor_visible,
        };
        let preedit = if tab.preedit.is_empty() {
            None
        } else {
            Some(tab.preedit.as_str())
        };

        // Keep the IME candidate window next to the text cursor.
        let cc = ccol.min(layout.cols.saturating_sub(1));
        let cr = crow.min(layout.rows.saturating_sub(1));
        rt.window.set_ime_cursor_area(
            Position::Physical(PhysicalPosition::new(
                (layout.grid_x + cc as f32 * layout.cell_w) as i32,
                (layout.grid_y + cr as f32 * layout.cell_h) as i32,
            )),
            Size::Physical(PhysicalSize::new(
                layout.cell_w.ceil() as u32,
                layout.cell_h.ceil() as u32,
            )),
        );

        let input = FrameInput {
            layout,
            tabs: &tab_infos,
            emulator: emu,
            scroll_offset,
            selection: tab.selection,
            cursor,
            hover: self.hover,
            exit: exit_content,
            preedit,
            theme: self.config.theme,
            glass: self.effective_glass(),
            icon: self.config.icon,
            customize: self.customize_open,
        };
        let scene = ui::build_scene(&input);

        let frame = match rt.surface.get_current_texture() {
            Ok(frame) => frame,
            Err(wgpu::SurfaceError::Lost | wgpu::SurfaceError::Outdated) => {
                rt.reconfigure();
                rt.window.request_redraw();
                return;
            }
            Err(wgpu::SurfaceError::Timeout) => {
                rt.window.request_redraw();
                return;
            }
            Err(err) => {
                eprintln!("Infinitty: could not acquire a frame: {err}");
                return;
            }
        };
        let view = frame
            .texture
            .create_view(&wgpu::TextureViewDescriptor::default());
        rt.renderer
            .draw(&view, layout.width, layout.height, layout.chrome_h, &scene);
        rt.window.pre_present_notify();
        frame.present();
    }

    // ------------------------------------------------------------------- tabs

    fn spawn_for(
        &self,
        spec: &SpawnSpec,
        tab_id: u64,
        cols: usize,
        rows: usize,
    ) -> Result<PtySession, String> {
        let proxy = self.proxy.clone();
        let proxy = Arc::new(Mutex::new(proxy));
        let callback = Arc::new(move |event: PtyEvent| {
            if let Ok(proxy) = proxy.lock() {
                let _ = proxy.send_event(UserEvent::Pty { tab_id, event });
            }
        });
        let cols = cols.clamp(2, u16::MAX as usize) as u16;
        let rows = rows.clamp(1, u16::MAX as usize) as u16;
        match spec {
            SpawnSpec::Shell => pty::spawn(
                self.config.shell.as_deref(),
                cols,
                rows,
                self.config.cwd.as_deref(),
                callback,
            ),
            SpawnSpec::Command { program, args } => pty::spawn_command(
                program,
                args,
                cols,
                rows,
                self.config.cwd.as_deref(),
                callback,
            ),
        }
    }

    fn new_tab(&mut self, event_loop: &ActiveEventLoop) {
        let default_title = title_for_shell(self.config.shell.as_deref());
        self.open_tab(
            event_loop,
            SpawnSpec::Shell,
            default_title,
            !self.config.hold,
        );
    }

    fn open_initial_tab(&mut self, event_loop: &ActiveEventLoop) {
        let shell_title = self
            .config
            .title
            .clone()
            .unwrap_or_else(|| title_for_shell(self.config.shell.as_deref()));
        let (spec, default_title, close_on_exit) = match &self.config.command {
            Some(command) => match command.split_first() {
                Some((program, args)) => {
                    let default_title = self
                        .config
                        .title
                        .clone()
                        .unwrap_or_else(|| title_for_program(program));
                    (
                        SpawnSpec::Command {
                            program: program.clone(),
                            args: args.to_vec(),
                        },
                        default_title,
                        !self.config.hold,
                    )
                }
                None => (SpawnSpec::Shell, shell_title, !self.config.hold),
            },
            None => (SpawnSpec::Shell, shell_title, !self.config.hold),
        };
        self.open_tab(event_loop, spec, default_title, close_on_exit);
    }

    fn open_tab(
        &mut self,
        event_loop: &ActiveEventLoop,
        spec: SpawnSpec,
        default_title: String,
        close_on_exit: bool,
    ) {
        let Some(layout) = self.layout.as_ref() else {
            return;
        };
        let (cols, rows) = (layout.cols, layout.rows);
        let id = self.next_tab_id;
        self.next_tab_id += 1;
        let is_command = spec.is_command();
        let mut terminal = Terminal::new(cols, rows);
        terminal.emulator_mut().set_theme(self.config.theme);
        let (pty, exit) = match self.spawn_for(&spec, id, cols, rows) {
            Ok(session) => (Some(session), None),
            Err(err) => {
                if close_on_exit {
                    eprintln!("Infinitty: {err}");
                    self.exit_code = 127;
                    event_loop.exit();
                    return;
                }
                let label = if is_command {
                    "Could not start command"
                } else {
                    "Could not start shell"
                };
                terminal.feed(format!("\x1b[31m{label}: {err}\x1b[0m\r\n").as_bytes());
                (None, Some(ExitNotice::failure(err, is_command)))
            }
        };
        self.tabs.push(Tab {
            id,
            terminal,
            pty,
            default_title,
            spec,
            close_on_exit,
            scroll_offset: 0,
            selection: None,
            exit,
            bell: false,
            preedit: String::new(),
        });
        self.active = self.tabs.len() - 1;
        self.selecting = false;
        self.mouse_down = None;
        self.scrollbar_drag = None;
        self.last_click = None;
        self.click_count = 0;
        self.reset_blink();
        self.relayout();
    }

    fn close_tab(&mut self, index: usize, event_loop: &ActiveEventLoop) {
        if index >= self.tabs.len() {
            return;
        }
        if self.tabs.len() <= 1 {
            self.request_close(event_loop);
            return;
        }
        if let Some(pty) = self.tabs[index].pty.take() {
            pty.kill();
        }
        self.tabs.remove(index);
        if self.active > index {
            self.active -= 1;
        } else if self.active >= self.tabs.len() {
            self.active = self.tabs.len() - 1;
        }
        if self.active < self.tabs.len() {
            self.tabs[self.active].bell = false;
        }
        self.selecting = false;
        self.mouse_down = None;
        self.scrollbar_drag = None;
        self.reset_blink();
        self.relayout();
    }

    fn activate_tab(&mut self, index: usize) {
        if index >= self.tabs.len() {
            return;
        }
        if index == self.active {
            self.request_redraw();
            return;
        }
        let focused = self.focused;
        if focused {
            if let Some(old) = self.tabs.get_mut(self.active) {
                if old.exit.is_none() && old.terminal.emulator().focus_events {
                    if let Some(pty) = &old.pty {
                        pty.write(b"\x1b[O");
                    }
                }
            }
        }
        self.active = index;
        self.tabs[index].bell = false;
        self.tabs[index].preedit.clear();
        if focused {
            let tab = &mut self.tabs[index];
            if tab.exit.is_none() && tab.terminal.emulator().focus_events {
                if let Some(pty) = &tab.pty {
                    pty.write(b"\x1b[I");
                }
            }
        }
        self.selecting = false;
        self.mouse_down = None;
        self.scrollbar_drag = None;
        self.last_click = None;
        self.click_count = 0;
        self.reset_blink();
        self.relayout();
    }

    fn switch_tab_relative(&mut self, delta: isize) {
        let n = self.tabs.len();
        if n < 2 {
            return;
        }
        let next = (self.active as isize + delta).rem_euclid(n as isize) as usize;
        self.activate_tab(next);
    }

    fn restart_active(&mut self) {
        let Some(layout) = self.layout.as_ref() else {
            return;
        };
        let (cols, rows) = (layout.cols, layout.rows);
        let idx = self.active;
        if idx >= self.tabs.len() {
            return;
        }
        if let Some(old) = self.tabs[idx].pty.take() {
            old.kill();
        }
        let spec = self.tabs[idx].spec.clone();
        let close_on_exit = self.tabs[idx].close_on_exit;
        let is_command = spec.is_command();
        let id = self.next_tab_id;
        self.next_tab_id += 1;
        let mut terminal = Terminal::new(cols, rows);
        let (pty, exit) = match self.spawn_for(&spec, id, cols, rows) {
            Ok(session) => (Some(session), None),
            Err(err) => {
                let label = if is_command {
                    "Could not start command"
                } else {
                    "Could not start shell"
                };
                terminal.feed(format!("\x1b[31m{label}: {err}\x1b[0m\r\n").as_bytes());
                (None, Some(ExitNotice::failure(err, is_command)))
            }
        };
        let tab = &mut self.tabs[idx];
        tab.id = id;
        tab.terminal = terminal;
        tab.pty = pty;
        tab.exit = exit;
        tab.spec = spec;
        tab.close_on_exit = close_on_exit;
        tab.scroll_offset = 0;
        tab.selection = None;
        tab.bell = false;
        tab.preedit.clear();
        self.selecting = false;
        self.mouse_down = None;
        self.scrollbar_drag = None;
        self.reset_blink();
        self.relayout();
    }

    fn request_close(&mut self, event_loop: &ActiveEventLoop) {
        self.cleanup_sessions();
        event_loop.exit();
    }

    fn cleanup_sessions(&mut self) {
        for tab in &mut self.tabs {
            if let Some(pty) = tab.pty.take() {
                pty.kill();
            }
        }
    }

    // --------------------------------------------------------------- PTY events

    fn on_pty_data(&mut self, tab_id: u64, bytes: Vec<u8>) {
        let Some(idx) = self.tabs.iter().position(|t| t.id == tab_id) else {
            return;
        };
        let active_idx = self.active;
        let (responses, clipboard) = {
            let tab = &mut self.tabs[idx];
            let before_sb = tab.terminal.emulator().scrollback_len();
            let before_bell = tab.terminal.emulator().bell_count;
            tab.terminal.feed(&bytes);
            let responses = tab.terminal.emulator_mut().take_responses();
            let clipboard = tab.terminal.emulator_mut().take_clipboard();
            let after_sb = tab.terminal.emulator().scrollback_len();
            if tab.terminal.emulator().alt_screen() {
                tab.scroll_offset = 0;
            } else if tab.scroll_offset > 0 && after_sb > before_sb {
                tab.scroll_offset = (tab.scroll_offset + (after_sb - before_sb)).min(after_sb);
            }
            if tab.terminal.emulator().bell_count != before_bell && idx != active_idx {
                tab.bell = true;
            }
            if !responses.is_empty() {
                if let Some(pty) = &tab.pty {
                    pty.write(&responses);
                }
            }
            (responses, clipboard)
        };
        let _ = responses;
        if let Some(text) = clipboard {
            self.set_clipboard(text);
        }
        self.request_redraw();
    }

    fn on_pty_exit(
        &mut self,
        event_loop: &ActiveEventLoop,
        tab_id: u64,
        code: u32,
        signal: Option<String>,
    ) {
        let Some(idx) = self.tabs.iter().position(|t| t.id == tab_id) else {
            return;
        };
        if self.tabs[idx].close_on_exit {
            if self.tabs.len() <= 1 {
                self.exit_code = (code & 0xff) as u8;
                self.request_close(event_loop);
            } else {
                self.close_tab(idx, event_loop);
            }
            return;
        }
        let active_idx = self.active;
        {
            let tab = &mut self.tabs[idx];
            tab.pty = None;
            let is_command = tab.spec.is_command();
            tab.exit = Some(ExitNotice {
                code,
                signal,
                failure: None,
                is_command,
            });
            tab.scroll_offset = 0;
            tab.preedit.clear();
            if idx != active_idx {
                tab.bell = true;
            }
        }
        self.selecting = false;
        self.mouse_down = None;
        self.scrollbar_drag = None;
        self.reset_blink();
        self.relayout();
    }

    // ---------------------------------------------------------------- clipboard

    fn ensure_clipboard(&mut self) -> bool {
        if self.clipboard.is_some() {
            return true;
        }
        match arboard::Clipboard::new() {
            Ok(clipboard) => {
                self.clipboard = Some(clipboard);
                true
            }
            Err(err) => {
                eprintln!("Infinitty: clipboard unavailable: {err}");
                false
            }
        }
    }

    fn set_clipboard(&mut self, text: String) {
        if text.is_empty() || !self.ensure_clipboard() {
            return;
        }
        if let Some(clipboard) = self.clipboard.as_mut() {
            if let Err(err) = clipboard.set_text(text) {
                eprintln!("Infinitty: could not write to the clipboard: {err}");
            }
        }
    }

    fn copy_active(&mut self) {
        let text = {
            let Some(tab) = self.tabs.get(self.active) else {
                return;
            };
            let Some(selection) = tab.selection else {
                return;
            };
            selection.text(tab.terminal.emulator())
        };
        self.set_clipboard(text);
    }

    fn paste_active(&mut self) {
        if !self.ensure_clipboard() {
            return;
        }
        let text = match self.clipboard.as_mut().and_then(|cb| cb.get_text().ok()) {
            Some(text) => text,
            None => return,
        };
        if text.is_empty() {
            return;
        }
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        if tab.exit.is_some() || tab.pty.is_none() {
            return;
        }
        let bracketed = tab.terminal.emulator().bracketed_paste;
        let bytes = input::encode_paste(&text, bracketed);
        tab.selection = None;
        tab.scroll_offset = 0;
        if let Some(pty) = &tab.pty {
            pty.write(&bytes);
        }
        self.reset_blink();
        self.request_redraw();
    }

    // ------------------------------------------------------------------ scroll

    fn scroll_active(&mut self, delta_lines: isize) {
        if delta_lines == 0 {
            return;
        }
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        let emu = tab.terminal.emulator();
        let max = if emu.alt_screen() {
            0
        } else {
            emu.scrollback_len()
        };
        let next = (tab.scroll_offset as isize + delta_lines).clamp(0, max as isize) as usize;
        if next != tab.scroll_offset {
            tab.scroll_offset = next;
            self.request_redraw();
        }
    }

    fn set_scroll_offset(&mut self, offset: usize) {
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        let emu = tab.terminal.emulator();
        let max = if emu.alt_screen() {
            0
        } else {
            emu.scrollback_len()
        };
        let next = offset.min(max);
        if next != tab.scroll_offset {
            tab.scroll_offset = next;
            self.request_redraw();
        }
    }

    fn page_lines(&self) -> usize {
        self.layout
            .as_ref()
            .map(|l| l.rows.saturating_sub(1).max(1))
            .unwrap_or(10)
    }

    fn max_scroll(&self) -> usize {
        self.tabs
            .get(self.active)
            .map(|t| {
                let emu = t.terminal.emulator();
                if emu.alt_screen() {
                    0
                } else {
                    emu.scrollback_len()
                }
            })
            .unwrap_or(0)
    }

    // ------------------------------------------------------------------- font

    fn zoom_font(&mut self, delta: f32) {
        let Some(rt) = self.runtime.as_ref() else {
            return;
        };
        let current = rt.renderer.logical_font_size();
        let next = (current + delta).clamp(ui::FONT_SIZE_MIN, ui::FONT_SIZE_MAX);
        if (next - current).abs() < f32::EPSILON {
            return;
        }
        let Some(rt) = self.runtime.as_mut() else {
            return;
        };
        rt.renderer.set_font_size(next);
        self.relayout();
        self.reset_blink();
    }

    fn reset_font(&mut self) {
        let target = self.config.font_size;
        let Some(rt) = self.runtime.as_mut() else {
            return;
        };
        rt.renderer.set_font_size(target);
        self.relayout();
        self.reset_blink();
    }

    fn toggle_fullscreen(&mut self) {
        self.fullscreen = !self.fullscreen;
        if let Some(rt) = &self.runtime {
            rt.window.set_fullscreen(if self.fullscreen {
                Some(Fullscreen::Borderless(None))
            } else {
                None
            });
        }
    }

    fn toggle_maximized(&mut self) {
        if let Some(rt) = &self.runtime {
            let window = &rt.window;
            window.set_maximized(!window.is_maximized());
        }
    }

    // ------------------------------------------------------------------- input

    fn on_key(&mut self, event: KeyEvent, event_loop: &ActiveEventLoop) {
        if event.state != ElementState::Pressed {
            return;
        }
        self.reset_blink();
        let ctrl = self.mods.control_key();
        let shift = self.mods.shift_key();
        let alt = self.mods.alt_key();

        // While the customization picker is open it owns Escape and shortcuts.
        if self.customize_open {
            if !ctrl && !alt && matches!(&event.logical_key, Key::Named(NamedKey::Escape)) {
                self.set_customize_open(false);
                return;
            }
            if !event.repeat {
                if let PhysicalKey::Code(code) = event.physical_key {
                    if self.handle_shortcut(code, ctrl, shift, alt, event_loop) {
                        return;
                    }
                }
            }
            return;
        }

        let has_exit = self
            .tabs
            .get(self.active)
            .map(|t| t.exit.is_some())
            .unwrap_or(true);

        // Enter restarts a finished session.
        if has_exit && matches!(&event.logical_key, Key::Named(NamedKey::Enter)) && !ctrl && !alt {
            self.restart_active();
            return;
        }

        if !event.repeat {
            if let PhysicalKey::Code(code) = event.physical_key {
                if self.handle_shortcut(code, ctrl, shift, alt, event_loop) {
                    return;
                }
            }
        }

        if has_exit {
            return;
        }
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        if tab.pty.is_none() {
            return;
        }
        let bytes = {
            let emu = tab.terminal.emulator();
            input::encode_key(
                &event.logical_key,
                self.mods,
                event.text.as_deref(),
                emu.app_cursor_keys,
                emu.new_line_mode,
            )
        };
        if let Some(bytes) = bytes {
            if !bytes.is_empty() {
                tab.selection = None;
                tab.scroll_offset = 0;
                tab.preedit.clear();
                if let Some(pty) = &tab.pty {
                    pty.write(&bytes);
                }
                self.request_redraw();
            }
        }
    }

    fn handle_shortcut(
        &mut self,
        code: KeyCode,
        ctrl: bool,
        shift: bool,
        alt: bool,
        event_loop: &ActiveEventLoop,
    ) -> bool {
        let plain = !ctrl && !alt;
        match code {
            KeyCode::F11 if plain && !shift => {
                self.toggle_fullscreen();
                true
            }
            KeyCode::KeyT if ctrl && shift && !alt => {
                self.new_tab(event_loop);
                true
            }
            KeyCode::KeyW if ctrl && shift && !alt => {
                self.close_tab(self.active, event_loop);
                true
            }
            KeyCode::KeyQ if ctrl && shift && !alt => {
                self.request_close(event_loop);
                true
            }
            KeyCode::KeyC if ctrl && shift && !alt => {
                self.copy_active();
                true
            }
            KeyCode::KeyV if ctrl && shift && !alt => {
                self.paste_active();
                true
            }
            KeyCode::Insert if ctrl && !shift && !alt => {
                self.copy_active();
                true
            }
            KeyCode::Insert if shift && !ctrl && !alt => {
                self.paste_active();
                true
            }
            KeyCode::Tab if ctrl && !alt => {
                self.switch_tab_relative(if shift { -1 } else { 1 });
                true
            }
            KeyCode::PageDown if ctrl && !alt => {
                self.switch_tab_relative(1);
                true
            }
            KeyCode::PageUp if ctrl && !alt => {
                self.switch_tab_relative(-1);
                true
            }
            KeyCode::PageUp if shift && !ctrl && !alt => {
                let page = self.page_lines() as isize;
                self.scroll_active(page);
                true
            }
            KeyCode::PageDown if shift && !ctrl && !alt => {
                let page = self.page_lines() as isize;
                self.scroll_active(-page);
                true
            }
            KeyCode::Home if ctrl && shift && !alt => {
                let max = self.max_scroll();
                self.set_scroll_offset(max);
                true
            }
            KeyCode::End if ctrl && shift && !alt => {
                self.set_scroll_offset(0);
                true
            }
            KeyCode::Equal | KeyCode::NumpadAdd if ctrl && !alt => {
                self.zoom_font(1.0);
                true
            }
            KeyCode::Minus | KeyCode::NumpadSubtract if ctrl && !alt => {
                self.zoom_font(-1.0);
                true
            }
            KeyCode::Digit0 | KeyCode::Numpad0 if ctrl && !alt => {
                self.reset_font();
                true
            }
            KeyCode::Comma if ctrl && !alt => {
                let open = !self.customize_open;
                self.set_customize_open(open);
                true
            }
            code if alt && !ctrl && !shift && digit_index(code).is_some() => {
                let index = digit_index(code).unwrap_or(0);
                if index < self.tabs.len() {
                    self.activate_tab(index);
                }
                true
            }
            _ => false,
        }
    }

    fn on_ime_preedit(&mut self, text: String) {
        if let Some(tab) = self.tabs.get_mut(self.active) {
            if tab.exit.is_none() {
                tab.preedit = text;
                self.request_redraw();
            }
        }
    }

    fn on_ime_commit(&mut self, text: String) {
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        tab.preedit.clear();
        if tab.exit.is_none() && !text.is_empty() {
            tab.selection = None;
            tab.scroll_offset = 0;
            if let Some(pty) = &tab.pty {
                pty.write(text.as_bytes());
            }
        }
        self.request_redraw();
    }

    // ------------------------------------------------------------------- mouse

    fn mouse_reporting(&self) -> bool {
        self.tabs
            .get(self.active)
            .map(|t| {
                let emu = t.terminal.emulator();
                t.exit.is_none()
                    && t.pty.is_some()
                    && (emu.mouse_click || emu.mouse_drag || emu.mouse_motion)
            })
            .unwrap_or(false)
    }

    fn mouse_motion_enabled(&self) -> bool {
        self.tabs
            .get(self.active)
            .map(|t| {
                let emu = t.terminal.emulator();
                t.exit.is_none() && (emu.mouse_drag || emu.mouse_motion)
            })
            .unwrap_or(false)
    }

    fn mouse_sgr(&self) -> bool {
        self.tabs
            .get(self.active)
            .map(|t| t.terminal.emulator().mouse_sgr)
            .unwrap_or(false)
    }

    fn on_mouse_press(&mut self, button: MouseButton, event_loop: &ActiveEventLoop) {
        let Some(layout) = self.layout.clone() else {
            return;
        };
        self.on_mouse_press_inner(&layout, button, event_loop);
    }

    fn on_mouse_press_inner(
        &mut self,
        layout: &Layout,
        button: MouseButton,
        event_loop: &ActiveEventLoop,
    ) {
        let (x, y) = (self.cursor_pos.0 as f32, self.cursor_pos.1 as f32);
        if button == MouseButton::Left {
            if let Some(direction) = resize_direction(layout, x, y) {
                if let Some(rt) = &self.runtime {
                    let _ = rt.window.drag_resize_window(direction);
                }
                return;
            }
        }
        if self.customize_open {
            if button == MouseButton::Left {
                match ui::customize_hit(layout, x, y) {
                    Some(hit) => self.apply_customize_hit(hit),
                    None => self.set_customize_open(false),
                }
            }
            return;
        }
        let hit = ui::hit_test(layout, x, y);
        match hit {
            Hit::Customize => {
                if button == MouseButton::Left {
                    self.set_customize_open(true);
                }
            }
            Hit::CustomizePanel
            | Hit::CustomizeClose
            | Hit::CustomizeTheme(_)
            | Hit::CustomizeGlass(_)
            | Hit::CustomizeIcon(_) => {}
            Hit::WinClose => {
                if button == MouseButton::Left {
                    self.request_close(event_loop);
                }
            }
            Hit::WinMin => {
                if button == MouseButton::Left {
                    if let Some(rt) = &self.runtime {
                        rt.window.set_minimized(true);
                    }
                }
            }
            Hit::WinMax => {
                if button == MouseButton::Left {
                    self.toggle_maximized();
                }
            }
            Hit::Tab(i) => match button {
                MouseButton::Left => self.activate_tab(i),
                MouseButton::Middle => self.close_tab(i, event_loop),
                _ => {}
            },
            Hit::TabClose(i) => {
                if button == MouseButton::Left {
                    self.close_tab(i, event_loop);
                }
            }
            Hit::NewTab => {
                if button == MouseButton::Left {
                    self.new_tab(event_loop);
                }
            }
            Hit::ExitRestart => {
                if button == MouseButton::Left {
                    self.restart_active();
                }
            }
            Hit::DragBar => {
                if button == MouseButton::Left {
                    let now = Instant::now();
                    let double = self
                        .last_drag_click
                        .map(|t| now.duration_since(t) < MULTI_CLICK_INTERVAL)
                        .unwrap_or(false);
                    self.last_drag_click = Some(now);
                    if double {
                        self.last_drag_click = None;
                        self.toggle_maximized();
                    } else if let Some(rt) = &self.runtime {
                        let _ = rt.window.drag_window();
                    }
                }
            }
            Hit::Scrollbar => {
                if button != MouseButton::Left {
                    return;
                }
                let Some(tab) = self.tabs.get_mut(self.active) else {
                    return;
                };
                let emu = tab.terminal.emulator();
                let total = if emu.alt_screen() {
                    emu.rows()
                } else {
                    emu.scrollback_len() + emu.rows()
                };
                let Some(thumb) = ui::scrollbar_thumb(layout, total, tab.scroll_offset) else {
                    return;
                };
                let grab = if y >= thumb[1] && y <= thumb[1] + thumb[3] {
                    y - thumb[1]
                } else {
                    thumb[3] * 0.5
                };
                self.scrollbar_drag = Some(grab);
                let offset = ui::offset_from_scrollbar(layout, total, y, grab);
                tab.scroll_offset = offset;
                self.request_redraw();
            }
            Hit::Grid => match button {
                MouseButton::Left => self.begin_left_grid_press(layout, x, y),
                MouseButton::Middle | MouseButton::Right
                    if self.mouse_reporting() && !self.mods.shift_key() =>
                {
                    self.report_mouse_press(layout, x, y, button);
                }
                _ => {}
            },
            Hit::None => {}
        }
    }

    fn report_mouse_press(&mut self, layout: &Layout, x: f32, y: f32, button: MouseButton) {
        let Some(button_code) = mouse_button_code(button) else {
            return;
        };
        let Some((row, col)) = ui::cell_at(layout, x, y) else {
            return;
        };
        let bytes = input::mouse_report(button_code, col, row, self.mods, self.mouse_sgr());
        self.mouse_down = Some(button);
        self.last_mouse_cell = Some((col, row));
        self.write_active(&bytes);
        self.request_redraw();
    }

    fn begin_left_grid_press(&mut self, layout: &Layout, x: f32, y: f32) {
        if self.mouse_reporting() && !self.mods.shift_key() {
            self.report_mouse_press(layout, x, y, MouseButton::Left);
            return;
        }
        let Some((row, col)) = ui::cell_at(layout, x, y) else {
            return;
        };
        let Some((alt, sb_len)) = self.tabs.get(self.active).map(|t| {
            let emu = t.terminal.emulator();
            (emu.alt_screen(), emu.scrollback_len())
        }) else {
            return;
        };
        let stored_offset = self.tabs[self.active].scroll_offset;
        let offset = if alt { 0 } else { stored_offset.min(sb_len) };
        let view_top = if alt {
            0
        } else {
            sb_len.saturating_sub(offset)
        };
        let global_line = view_top + row;

        let now = Instant::now();
        let count = match self.last_click {
            Some((t, r, c))
                if now.duration_since(t) < MULTI_CLICK_INTERVAL && r == row && c == col =>
            {
                (self.click_count % 3) + 1
            }
            _ => 1,
        };
        self.last_click = Some((now, row, col));
        self.click_count = count;

        let tab = &mut self.tabs[self.active];
        tab.scroll_offset = offset;
        match count {
            2 => {
                let selection = Selection::word_at(tab.terminal.emulator(), global_line, col);
                tab.selection = selection;
                self.selecting = false;
            }
            3 => {
                let selection = Selection::line_at(tab.terminal.emulator(), global_line);
                tab.selection = selection;
                self.selecting = false;
            }
            _ => {
                let pos = CellPos {
                    line: global_line,
                    col,
                };
                tab.selection = Some(Selection::new(pos, pos));
                self.selecting = true;
            }
        }
        self.request_redraw();
    }

    fn write_active(&mut self, bytes: &[u8]) {
        if bytes.is_empty() {
            return;
        }
        let Some(tab) = self.tabs.get_mut(self.active) else {
            return;
        };
        if tab.exit.is_some() {
            return;
        }
        if let Some(pty) = &tab.pty {
            pty.write(bytes);
        }
    }

    fn on_mouse_release(&mut self, button: MouseButton, event_loop: &ActiveEventLoop) {
        let Some(layout) = self.layout.clone() else {
            return;
        };
        self.on_mouse_release_inner(&layout, button, event_loop);
    }

    fn on_mouse_release_inner(
        &mut self,
        layout: &Layout,
        button: MouseButton,
        _event_loop: &ActiveEventLoop,
    ) {
        if button == MouseButton::Left && self.scrollbar_drag.take().is_some() {
            self.request_redraw();
        }
        if self.mouse_down == Some(button) {
            self.mouse_down = None;
            let (x, y) = (self.cursor_pos.0 as f32, self.cursor_pos.1 as f32);
            let cell = ui::cell_at(layout, x, y).or(self.last_mouse_cell);
            if let Some((row, col)) = cell {
                let bytes = input::mouse_report(
                    input::MOUSE_RELEASE,
                    col,
                    row,
                    self.mods,
                    self.mouse_sgr(),
                );
                self.write_active(&bytes);
            }
            self.last_mouse_cell = None;
            self.request_redraw();
        }
        if button == MouseButton::Left && self.selecting {
            self.selecting = false;
            if let Some(tab) = self.tabs.get_mut(self.active) {
                if tab.selection.map(|s| s.is_caret()).unwrap_or(true) {
                    tab.selection = None;
                }
            }
            self.request_redraw();
        }
    }

    fn on_cursor_moved(&mut self, x: f64, y: f64) {
        self.cursor_pos = (x, y);
        let Some(layout) = self.layout.clone() else {
            return;
        };
        self.on_cursor_moved_inner(&layout, x as f32, y as f32);
    }

    fn on_cursor_moved_inner(&mut self, layout: &Layout, x: f32, y: f32) {
        let hover = if self.customize_open {
            ui::customize_hit(layout, x, y).unwrap_or(Hit::None)
        } else {
            ui::hit_test(layout, x, y)
        };
        if hover != self.hover {
            self.hover = hover;
            self.request_redraw();
        }
        let icon = match hover {
            Hit::Tab(_)
            | Hit::TabClose(_)
            | Hit::NewTab
            | Hit::WinMin
            | Hit::WinMax
            | Hit::WinClose
            | Hit::Customize
            | Hit::CustomizeClose
            | Hit::CustomizeTheme(_)
            | Hit::CustomizeGlass(_)
            | Hit::CustomizeIcon(_)
            | Hit::ExitRestart => CursorIcon::Pointer,
            Hit::Grid => CursorIcon::Text,
            _ => CursorIcon::Default,
        };
        if icon != self.cursor_icon {
            self.cursor_icon = icon;
            if let Some(rt) = &self.runtime {
                rt.window.set_cursor(icon);
            }
        }

        // Scrollbar thumb dragging.
        if let Some(grab) = self.scrollbar_drag {
            if let Some(tab) = self.tabs.get_mut(self.active) {
                let emu = tab.terminal.emulator();
                let total = if emu.alt_screen() {
                    emu.rows()
                } else {
                    emu.scrollback_len() + emu.rows()
                };
                let offset = ui::offset_from_scrollbar(layout, total, y, grab);
                if offset != tab.scroll_offset {
                    tab.scroll_offset = offset;
                    self.request_redraw();
                }
            }
            return;
        }

        // Local text selection drag.
        if self.selecting {
            let (row, col) = ui::cell_at_clamped(layout, x, y);
            if let Some(tab) = self.tabs.get_mut(self.active) {
                let emu = tab.terminal.emulator();
                let alt = emu.alt_screen();
                let sb_len = emu.scrollback_len();
                let offset = if alt {
                    0
                } else {
                    tab.scroll_offset.min(sb_len)
                };
                let view_top = if alt {
                    0
                } else {
                    sb_len.saturating_sub(offset)
                };
                let head = CellPos {
                    line: view_top + row,
                    col,
                };
                if let Some(sel) = tab.selection.as_mut() {
                    if sel.head != head {
                        sel.head = head;
                        self.request_redraw();
                    }
                }
            }
            return;
        }

        // Mouse reporting motion (drag or hover tracking).
        if self.mouse_reporting() {
            let mouse_motion = self
                .tabs
                .get(self.active)
                .map(|t| t.terminal.emulator().mouse_motion)
                .unwrap_or(false);
            let report = match self.mouse_down {
                Some(_) => self.mouse_motion_enabled(),
                None => mouse_motion,
            };
            if report {
                if let Some((row, col)) = ui::cell_at(layout, x, y) {
                    if self.last_mouse_cell != Some((col, row)) {
                        let code = match self.mouse_down {
                            Some(button) => {
                                mouse_button_code(button).unwrap_or(input::MOUSE_LEFT)
                                    + input::MOUSE_DRAG
                            }
                            None => input::MOUSE_RELEASE + input::MOUSE_DRAG,
                        };
                        let bytes =
                            input::mouse_report(code, col, row, self.mods, self.mouse_sgr());
                        self.last_mouse_cell = Some((col, row));
                        self.write_active(&bytes);
                    }
                }
            }
        }
    }

    fn on_cursor_left(&mut self) {
        if self.hover != Hit::None {
            self.hover = Hit::None;
            self.request_redraw();
        }
    }

    fn on_mouse_wheel(&mut self, delta: MouseScrollDelta) {
        let Some(layout) = self.layout.clone() else {
            return;
        };
        self.on_mouse_wheel_inner(&layout, delta);
    }

    fn on_mouse_wheel_inner(&mut self, layout: &Layout, delta: MouseScrollDelta) {
        let dy = match delta {
            MouseScrollDelta::LineDelta(_, y) => y * 3.0,
            MouseScrollDelta::PixelDelta(p) => (p.y / (layout.cell_h.max(1.0) * 1.5) as f64) as f32,
        };
        if dy == 0.0 {
            return;
        }
        let (x, y) = (self.cursor_pos.0 as f32, self.cursor_pos.1 as f32);
        if ui::hit_test(layout, x, y) == Hit::Grid {
            if self.mouse_reporting() && !self.mods.shift_key() {
                let Some((row, col)) = ui::cell_at(layout, x, y) else {
                    return;
                };
                let button = if dy > 0.0 {
                    input::MOUSE_WHEEL_UP
                } else {
                    input::MOUSE_WHEEL_DOWN
                };
                let repeats = ((dy.abs() / 3.0).ceil() as usize).clamp(1, 8);
                let sgr = self.mouse_sgr();
                for _ in 0..repeats {
                    let bytes = input::mouse_report(button, col, row, self.mods, sgr);
                    self.write_active(&bytes);
                }
            } else {
                let mut lines = dy.round() as isize;
                if lines == 0 {
                    lines = if dy > 0.0 { 1 } else { -1 };
                }
                self.scroll_active(lines);
            }
        } else if y < layout.chrome_h {
            // Wheel over the tab strip cycles through tabs.
            if dy > 0.0 {
                self.switch_tab_relative(-1);
            } else {
                self.switch_tab_relative(1);
            }
        }
    }
}

fn digit_index(code: KeyCode) -> Option<usize> {
    Some(match code {
        KeyCode::Digit1 => 0,
        KeyCode::Digit2 => 1,
        KeyCode::Digit3 => 2,
        KeyCode::Digit4 => 3,
        KeyCode::Digit5 => 4,
        KeyCode::Digit6 => 5,
        KeyCode::Digit7 => 6,
        KeyCode::Digit8 => 7,
        KeyCode::Digit9 => 8,
        _ => return None,
    })
}

fn mouse_button_code(button: MouseButton) -> Option<u16> {
    match button {
        MouseButton::Left => Some(input::MOUSE_LEFT),
        MouseButton::Middle => Some(input::MOUSE_MIDDLE),
        MouseButton::Right => Some(input::MOUSE_RIGHT),
        _ => None,
    }
}

fn resize_direction(layout: &Layout, x: f32, y: f32) -> Option<ResizeDirection> {
    let margin = (6.0 * layout.scale).max(4.0);
    let w = layout.width as f32;
    let h = layout.height as f32;
    if x < 0.0 || y < 0.0 || x >= w || y >= h {
        return None;
    }
    let left = x < margin;
    let right = x >= w - margin;
    let bottom = y >= h - margin;
    // The top edge is reserved for the custom title bar; only the outer
    // corners start a resize from the top.
    let corner_x = 10.0 * layout.scale;
    let top = y < margin && (x < corner_x || x >= w - corner_x);
    match (left, right, top, bottom) {
        (true, _, true, _) => Some(ResizeDirection::NorthWest),
        (_, true, true, _) => Some(ResizeDirection::NorthEast),
        (true, _, _, true) => Some(ResizeDirection::SouthWest),
        (_, true, _, true) => Some(ResizeDirection::SouthEast),
        (true, _, _, _) => Some(ResizeDirection::West),
        (_, true, _, _) => Some(ResizeDirection::East),
        (_, _, _, true) => Some(ResizeDirection::South),
        _ => None,
    }
}

/// Set both the Wayland app-id and the X11 WM_CLASS (instance + class) so
/// desktop launchers and window managers associate the window with
/// `com.openware.Infinitty.desktop`.
#[cfg(target_os = "linux")]
fn apply_app_id(attributes: WindowAttributes, app_id: &str) -> WindowAttributes {
    use winit::platform::x11::WindowAttributesExtX11;
    attributes.with_name(app_id, "Infinitty")
}

#[cfg(not(target_os = "linux"))]
fn apply_app_id(attributes: WindowAttributes, _app_id: &str) -> WindowAttributes {
    attributes
}

/// Window icon for the selected app icon; `Classic` draws the Arch-blue glyph.
fn make_icon(icon: AppIcon) -> Option<Icon> {
    if icon.atlas_index().is_some() {
        let size = 128u32;
        let rgba = theme::decode_icon_rgba(icon, size).ok()?;
        return Icon::from_rgba(rgba, size, size).ok();
    }
    make_classic_icon()
}

/// Draw a small Arch-blue rounded-square terminal icon in memory.
fn make_classic_icon() -> Option<Icon> {
    const N: usize = 64;
    let mut rgba = vec![0u8; N * N * 4];
    let seg = |px: f32, py: f32, x0: f32, y0: f32, x1: f32, y1: f32, w: f32| -> bool {
        let vx = x1 - x0;
        let vy = y1 - y0;
        let t = (((px - x0) * vx + (py - y0) * vy) / (vx * vx + vy * vy)).clamp(0.0, 1.0);
        let qx = x0 + t * vx;
        let qy = y0 + t * vy;
        ((px - qx).powi(2) + (py - qy).powi(2)).sqrt() <= w * 0.5
    };
    for y in 0..N {
        for x in 0..N {
            let fx = x as f32 + 0.5;
            let fy = y as f32 + 0.5;
            // Rounded square (inset 5, radius 13, antialiased edge).
            let half = 32.0 - 5.0 - 13.0;
            let dx = ((fx - 32.0).abs() - half).max(0.0);
            let dy = ((fy - 32.0).abs() - half).max(0.0);
            let dist = (dx * dx + dy * dy).sqrt() - 13.0;
            let inside = ((fx - 32.0).abs() <= 27.0 + 13.0) && ((fy - 32.0).abs() <= 27.0 + 13.0);
            let cov = if inside {
                (0.5 - dist).clamp(0.0, 1.0)
            } else {
                0.0
            };
            if cov <= 0.0 {
                continue;
            }
            let mut rgb = [0x17u8, 0x93, 0xd1];
            let white = seg(fx, fy, 16.0, 18.0, 32.0, 32.0, 5.8)
                || seg(fx, fy, 32.0, 32.0, 16.0, 46.0, 5.8)
                || ((32.0..=49.0).contains(&fx) && (41.0..=46.5).contains(&fy));
            if white {
                rgb = [0xf7, 0xfb, 0xff];
            }
            let i = (y * N + x) * 4;
            rgba[i] = rgb[0];
            rgba[i + 1] = rgb[1];
            rgba[i + 2] = rgb[2];
            rgba[i + 3] = (cov * 255.0).round() as u8;
        }
    }
    Icon::from_rgba(rgba, N as u32, N as u32).ok()
}

// ---------------------------------------------------------------------------
// ApplicationHandler

impl ApplicationHandler<UserEvent> for App {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.runtime.is_some() {
            return;
        }
        match self.init_runtime(event_loop) {
            Ok(runtime) => {
                self.runtime = Some(runtime);
                self.focused = true;
                self.reset_blink();
                self.relayout();
                self.open_initial_tab(event_loop);
            }
            Err(err) => {
                eprintln!("Infinitty: {err}");
                event_loop.exit();
            }
        }
    }

    fn window_event(
        &mut self,
        event_loop: &ActiveEventLoop,
        _window_id: WindowId,
        event: WindowEvent,
    ) {
        if self.runtime.is_none() {
            return;
        }
        match event {
            WindowEvent::CloseRequested => self.request_close(event_loop),
            WindowEvent::Resized(size) => {
                if size.width > 0 && size.height > 0 {
                    self.relayout();
                }
            }
            WindowEvent::ScaleFactorChanged { .. } => {
                self.relayout();
            }
            WindowEvent::RedrawRequested => self.draw_frame(),
            WindowEvent::ModifiersChanged(modifiers) => {
                self.mods = modifiers.state();
            }
            WindowEvent::KeyboardInput {
                event,
                is_synthetic: false,
                ..
            } => self.on_key(event, event_loop),
            WindowEvent::Ime(Ime::Preedit(text, _)) => self.on_ime_preedit(text),
            WindowEvent::Ime(Ime::Commit(text)) => self.on_ime_commit(text),
            WindowEvent::Focused(focused) => {
                self.focused = focused;
                self.reset_blink();
                if !focused {
                    self.selecting = false;
                    self.scrollbar_drag = None;
                    self.mouse_down = None;
                    self.last_mouse_cell = None;
                }
                if let Some(tab) = self.tabs.get_mut(self.active) {
                    if tab.exit.is_none() && tab.terminal.emulator().focus_events {
                        let bytes: &[u8] = if focused { b"\x1b[I" } else { b"\x1b[O" };
                        if let Some(pty) = &tab.pty {
                            pty.write(bytes);
                        }
                    }
                }
                self.request_redraw();
            }
            WindowEvent::CursorMoved { position, .. } => {
                self.on_cursor_moved(position.x, position.y);
            }
            WindowEvent::CursorLeft { .. } => self.on_cursor_left(),
            WindowEvent::MouseInput { state, button, .. } => match state {
                ElementState::Pressed => self.on_mouse_press(button, event_loop),
                ElementState::Released => self.on_mouse_release(button, event_loop),
            },
            WindowEvent::MouseWheel { delta, .. } => self.on_mouse_wheel(delta),
            _ => {}
        }
    }

    fn user_event(&mut self, event_loop: &ActiveEventLoop, event: UserEvent) {
        match event {
            UserEvent::Pty { tab_id, event } => match event {
                PtyEvent::Data(bytes) => self.on_pty_data(tab_id, bytes),
                PtyEvent::Exit { code, signal } => {
                    self.on_pty_exit(event_loop, tab_id, code, signal)
                }
            },
        }
    }

    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        if self.runtime.is_none() {
            return;
        }
        let active_running = self
            .tabs
            .get(self.active)
            .map(|t| t.exit.is_none())
            .unwrap_or(false);
        if self.focused && active_running {
            let now = Instant::now();
            if now >= self.cursor_blink_deadline {
                self.cursor_blink_on = !self.cursor_blink_on;
                self.cursor_blink_deadline = now + BLINK_INTERVAL;
                self.request_redraw();
            }
            event_loop.set_control_flow(ControlFlow::WaitUntil(self.cursor_blink_deadline));
        } else {
            event_loop.set_control_flow(ControlFlow::Wait);
        }
    }

    fn exiting(&mut self, _event_loop: &ActiveEventLoop) {
        self.cleanup_sessions();
        // Drop GPU resources in a safe order (surface before window).
        self.runtime = None;
    }
}

// Keep the mouse mode enum referenced for documentation purposes.
#[allow(dead_code)]
fn _mouse_mode_name(mode: MouseMode) -> &'static str {
    match mode {
        MouseMode::None => "none",
        MouseMode::Click => "click",
        MouseMode::Drag => "drag",
        MouseMode::Move => "move",
    }
}
