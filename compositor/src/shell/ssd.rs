use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            ImportMem, Renderer, Texture,
            element::{
                AsRenderElements, Kind,
                memory::{MemoryRenderBuffer, MemoryRenderBufferRenderElement},
                render_elements,
                solid::{SolidColorBuffer, SolidColorRenderElement},
            },
        },
    },
    desktop::WindowSurface,
    input::Seat,
    utils::{Logical, Physical, Point, Scale, Serial, Transform},
    wayland::shell::xdg::XdgShellHandler,
};

use std::cell::{RefCell, RefMut};

use crate::{RustDEState, state::Backend};

use super::WindowElement;

pub struct WindowState {
    pub is_ssd: bool,
    pub header_bar: HeaderBar,
}

#[derive(Debug, Clone)]
pub struct HeaderBar {
    pub pointer_loc: Option<Point<f64, Logical>>,
    pub width: u32,
    pub background: MemoryRenderBuffer,
    pub bottom_border: SolidColorBuffer,
    pub close_button: MemoryRenderBuffer,
    pub close_button_hover: MemoryRenderBuffer,
    pub minimize_button: MemoryRenderBuffer,
    pub minimize_button_hover: MemoryRenderBuffer,
    pub maximize_button: MemoryRenderBuffer,
    pub maximize_button_hover: MemoryRenderBuffer,
}

const BG_COLOR: [f32; 4] = [0.055, 0.063, 0.082, 0.965];
const BORDER_COLOR: [f32; 4] = [0.18, 0.20, 0.24, 0.92];
const CLOSE_RGB: [u8; 3] = [255, 95, 87];
const MINIMIZE_RGB: [u8; 3] = [254, 188, 46];
const MAXIMIZE_RGB: [u8; 3] = [40, 200, 64];

pub const HEADER_BAR_HEIGHT: i32 = 38;
const BUTTON_SIZE: i32 = 16;
const BUTTON_TOP: i32 = (HEADER_BAR_HEIGHT - BUTTON_SIZE) / 2;
const CLOSE_LEFT: i32 = 12;
const MINIMIZE_LEFT: i32 = 36;
const MAXIMIZE_LEFT: i32 = 60;
const HIT_PADDING: f64 = 4.0;
const WINDOW_CORNER_RADIUS: i32 = 13;

#[derive(Clone, Copy)]
enum ButtonKind {
    Close,
    Minimize,
    Maximize,
}

fn button_at(location: Point<f64, Logical>) -> Option<ButtonKind> {
    if location.y < 0.0 || location.y > HEADER_BAR_HEIGHT as f64 {
        return None;
    }
    let hit = |left: i32| {
        location.x >= left as f64 - HIT_PADDING
            && location.x <= (left + BUTTON_SIZE) as f64 + HIT_PADDING
    };
    if hit(CLOSE_LEFT) {
        Some(ButtonKind::Close)
    } else if hit(MINIMIZE_LEFT) {
        Some(ButtonKind::Minimize)
    } else if hit(MAXIMIZE_LEFT) {
        Some(ButtonKind::Maximize)
    } else {
        None
    }
}

fn traffic_light(rgb: [u8; 3], kind: ButtonKind, show_symbol: bool) -> MemoryRenderBuffer {
    // Draw at 2x and expose it as a scale-2 buffer. The analytic edge alpha
    // keeps the traffic lights smooth on both integer and fractional outputs.
    const SCALE: i32 = 2;
    const SIZE: i32 = BUTTON_SIZE * SCALE;
    let mut pixels = vec![0u8; (SIZE * SIZE * 4) as usize];
    let center = (SIZE as f64 - 1.0) / 2.0;
    let radius = SIZE as f64 / 2.0 - 1.0;

    for y in 0..SIZE {
        for x in 0..SIZE {
            let dx = x as f64 - center;
            let dy = y as f64 - center;
            let distance = (dx * dx + dy * dy).sqrt();
            let coverage = (radius + 0.75 - distance).clamp(0.0, 1.0);
            let channel = |value: u8| (value as f64 * coverage) as u8;
            let offset = ((y * SIZE + x) * 4) as usize;
            // Fourcc::Argb8888 is BGRA byte order on little-endian machines.
            // Smithay expects premultiplied color channels for alpha blending.
            pixels[offset] = channel(rgb[2]);
            pixels[offset + 1] = channel(rgb[1]);
            pixels[offset + 2] = channel(rgb[0]);
            pixels[offset + 3] = (coverage * 255.0) as u8;
        }
    }

    if show_symbol {
        let dark = [37u8, 41u8, 46u8, 235u8];
        let mut paint = |x: i32, y: i32| {
            if x >= 0 && y >= 0 && x < SIZE && y < SIZE {
                let offset = ((y * SIZE + x) * 4) as usize;
                pixels[offset..offset + 4].copy_from_slice(&dark);
            }
        };
        match kind {
            ButtonKind::Close => {
                for d in 10..22 {
                    for thickness in -1..=1 {
                        paint(d, d + thickness);
                        paint(SIZE - 1 - d, d + thickness);
                    }
                }
            }
            ButtonKind::Minimize => {
                for y in 15..18 {
                    for x in 9..23 {
                        paint(x, y);
                    }
                }
            }
            ButtonKind::Maximize => {
                for d in 0..7 {
                    for thickness in 0..=1 {
                        paint(10 + d, 10 + thickness);
                        paint(10 + thickness, 10 + d);
                        paint(21 - d, 21 - thickness);
                        paint(21 - thickness, 21 - d);
                    }
                }
            }
        }
    }

    MemoryRenderBuffer::from_slice(
        &pixels,
        Fourcc::Argb8888,
        (SIZE, SIZE),
        SCALE,
        Transform::Normal,
        None,
    )
}

fn rounded_header(width: u32) -> MemoryRenderBuffer {
    const SCALE: i32 = 2;
    let pixel_width = width as i32 * SCALE;
    let pixel_height = HEADER_BAR_HEIGHT * SCALE;
    let radius = WINDOW_CORNER_RADIUS * SCALE;
    let mut pixels = vec![0u8; (pixel_width * pixel_height * 4).max(0) as usize];

    for y in 0..pixel_height {
        for x in 0..pixel_width {
            let corner_coverage = if y < radius && x < radius {
                let dx = x as f64 - radius as f64;
                let dy = y as f64 - radius as f64;
                (radius as f64 + 0.75 - (dx * dx + dy * dy).sqrt()).clamp(0.0, 1.0)
            } else if y < radius && x >= pixel_width - radius {
                let dx = x as f64 - (pixel_width - radius - 1) as f64;
                let dy = y as f64 - radius as f64;
                (radius as f64 + 0.75 - (dx * dx + dy * dy).sqrt()).clamp(0.0, 1.0)
            } else {
                1.0
            };
            let highlight = 1.0 - (y as f64 / pixel_height as f64) * 0.12;
            let alpha = BG_COLOR[3] as f64 * corner_coverage;
            let channel = |value: f32| (value as f64 * highlight * alpha * 255.0) as u8;
            let offset = ((y * pixel_width + x) * 4) as usize;
            pixels[offset] = channel(BG_COLOR[2]);
            pixels[offset + 1] = channel(BG_COLOR[1]);
            pixels[offset + 2] = channel(BG_COLOR[0]);
            pixels[offset + 3] = (alpha * 255.0) as u8;
        }
    }

    MemoryRenderBuffer::from_slice(
        &pixels,
        Fourcc::Argb8888,
        (pixel_width, pixel_height),
        SCALE,
        Transform::Normal,
        None,
    )
}

impl HeaderBar {
    pub fn pointer_enter(&mut self, loc: Point<f64, Logical>) {
        self.pointer_loc = Some(loc);
    }

    pub fn pointer_leave(&mut self) {
        self.pointer_loc = None;
    }

    fn activate_button<BackendData: Backend>(
        &self,
        state: &mut RustDEState<BackendData>,
        window: &WindowElement,
        button: ButtonKind,
    ) {
        match button {
            ButtonKind::Close => match window.0.underlying_surface() {
                WindowSurface::Wayland(surface) => surface.send_close(),
                #[cfg(feature = "xwayland")]
                WindowSurface::X11(surface) => {
                    let _ = surface.close();
                }
            },
            // Lowering is recoverable through normal focus selection and is a
            // safer interim minimize behavior than unmapping a window before
            // the dock has a per-window restore model.
            ButtonKind::Minimize => state.space.lower_element(window),
            ButtonKind::Maximize => match window.0.underlying_surface() {
                WindowSurface::Wayland(surface) => {
                    let maximized = surface.with_pending_state(|pending| {
                        pending
                            .states
                            .contains(smithay::reexports::wayland_protocols::xdg::shell::server::xdg_toplevel::State::Maximized)
                    });
                    if maximized {
                        state.unmaximize_request(surface.clone());
                    } else {
                        state.maximize_request(surface.clone());
                    }
                }
                #[cfg(feature = "xwayland")]
                WindowSurface::X11(surface) => {
                    let surface = surface.clone();
                    state.handle.insert_idle(move |data| {
                        if surface.is_maximized() {
                            data.unmaximize_request_x11(&surface);
                        } else {
                            data.maximize_request_x11(&surface);
                        }
                    });
                }
            },
        }
    }

    pub fn clicked<BackendData: Backend>(
        &mut self,
        seat: &Seat<RustDEState<BackendData>>,
        state: &mut RustDEState<BackendData>,
        window: &WindowElement,
        serial: Serial,
    ) {
        if let Some(location) = self.pointer_loc {
            if let Some(button) = button_at(location) {
                self.activate_button(state, window, button);
                return;
            }
        }

        match window.0.underlying_surface() {
            WindowSurface::Wayland(surface) => {
                let seat = seat.clone();
                let surface = surface.clone();
                state
                    .handle
                    .insert_idle(move |data| data.move_request_xdg(&surface, &seat, serial));
            }
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(surface) => {
                let surface = surface.clone();
                state
                    .handle
                    .insert_idle(move |data| data.move_request_x11(&surface));
            }
        }
    }

    pub fn touch_down<BackendData: Backend>(
        &mut self,
        seat: &Seat<RustDEState<BackendData>>,
        state: &mut RustDEState<BackendData>,
        window: &WindowElement,
        serial: Serial,
    ) {
        if self.pointer_loc.and_then(button_at).is_none() {
            self.clicked(seat, state, window, serial);
        }
    }

    pub fn touch_up<BackendData: Backend>(
        &mut self,
        _seat: &Seat<RustDEState<BackendData>>,
        state: &mut RustDEState<BackendData>,
        window: &WindowElement,
        _serial: Serial,
    ) {
        if let Some(button) = self.pointer_loc.and_then(button_at) {
            self.activate_button(state, window, button);
        }
    }

    pub fn redraw(&mut self, width: u32) {
        if width == 0 {
            self.width = 0;
            return;
        }
        if width != self.width {
            self.width = width;
            self.background = rounded_header(width);
            self.bottom_border.update((width as i32, 1), BORDER_COLOR);
        }
    }
}

render_elements! {
    pub HeaderBarRenderElement<R> where R: ImportMem;
    Solid=SolidColorRenderElement,
    Control=MemoryRenderBufferRenderElement<R>,
}

impl<R> AsRenderElements<R> for HeaderBar
where
    R: Renderer + ImportMem,
    R::TextureId: Send + Clone + Texture + 'static,
{
    type RenderElement = HeaderBarRenderElement<R>;

    fn render_elements<C: From<Self::RenderElement>>(
        &self,
        renderer: &mut R,
        location: Point<i32, Physical>,
        scale: Scale<f64>,
        alpha: f32,
    ) -> Vec<C> {
        let hovered = self.pointer_loc.and_then(button_at);
        let controls = [
            (
                CLOSE_LEFT,
                if matches!(hovered, Some(ButtonKind::Close)) {
                    &self.close_button_hover
                } else {
                    &self.close_button
                },
            ),
            (
                MINIMIZE_LEFT,
                if matches!(hovered, Some(ButtonKind::Minimize)) {
                    &self.minimize_button_hover
                } else {
                    &self.minimize_button
                },
            ),
            (
                MAXIMIZE_LEFT,
                if matches!(hovered, Some(ButtonKind::Maximize)) {
                    &self.maximize_button_hover
                } else {
                    &self.maximize_button
                },
            ),
        ];

        let mut elements = controls
            .into_iter()
            .filter_map(|(x, buffer)| {
                let offset: Point<i32, Logical> = (x, BUTTON_TOP).into();
                MemoryRenderBufferRenderElement::from_buffer(
                    renderer,
                    (location + offset.to_physical_precise_round(scale)).to_f64(),
                    buffer,
                    Some(alpha),
                    None,
                    None,
                    Kind::Unspecified,
                )
                .ok()
                .map(HeaderBarRenderElement::Control)
                .map(C::from)
            })
            .collect::<Vec<_>>();

        let border_offset: Point<i32, Logical> = (0, HEADER_BAR_HEIGHT - 1).into();
        elements.push(
            HeaderBarRenderElement::Solid(SolidColorRenderElement::from_buffer(
                &self.bottom_border,
                location + border_offset.to_physical_precise_round(scale),
                scale,
                alpha,
                Kind::Unspecified,
            ))
            .into(),
        );
        if let Ok(background) = MemoryRenderBufferRenderElement::from_buffer(
            renderer,
            location.to_f64(),
            &self.background,
            Some(alpha),
            None,
            None,
            Kind::Unspecified,
        ) {
            elements.push(HeaderBarRenderElement::Control(background).into());
        }
        elements
    }
}

impl WindowElement {
    pub fn decoration_state(&self) -> RefMut<'_, WindowState> {
        self.user_data().insert_if_missing(|| {
            RefCell::new(WindowState {
                is_ssd: false,
                header_bar: HeaderBar {
                    pointer_loc: None,
                    width: 0,
                    background: MemoryRenderBuffer::default(),
                    bottom_border: SolidColorBuffer::default(),
                    close_button: traffic_light(CLOSE_RGB, ButtonKind::Close, false),
                    close_button_hover: traffic_light(CLOSE_RGB, ButtonKind::Close, true),
                    minimize_button: traffic_light(MINIMIZE_RGB, ButtonKind::Minimize, false),
                    minimize_button_hover: traffic_light(MINIMIZE_RGB, ButtonKind::Minimize, true),
                    maximize_button: traffic_light(MAXIMIZE_RGB, ButtonKind::Maximize, false),
                    maximize_button_hover: traffic_light(MAXIMIZE_RGB, ButtonKind::Maximize, true),
                },
            })
        });

        self.user_data()
            .get::<RefCell<WindowState>>()
            .unwrap()
            .borrow_mut()
    }

    pub fn set_ssd(&self, ssd: bool) {
        self.decoration_state().is_ssd = ssd;
    }
}
