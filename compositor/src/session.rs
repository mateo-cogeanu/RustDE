use std::{fs, path::PathBuf, process::Command};

use smithay::{
    desktop::WindowSurface,
    reexports::wayland_server::Resource,
    wayland::{compositor::with_states, shell::xdg::XdgToplevelSurfaceData},
};

use tracing::{error, info};

use crate::{
    shell::WindowElement,
    state::{Backend, RustDEState},
};

impl<BackendData: Backend + 'static> RustDEState<BackendData> {
    /// Publish the focused application's identity for the Qt menu bar. The
    /// runtime file is private to the logged-in session and intentionally
    /// tiny, so the shell can recover cleanly if it is restarted.
    pub fn publish_active_window(&self, window: &WindowElement) {
        let (title, app_id, native_id, process_id) = match window.0.underlying_surface() {
            WindowSurface::Wayland(surface) => {
                let (title, app_id) = with_states(surface.wl_surface(), |states| {
                    states
                        .data_map
                        .get::<XdgToplevelSurfaceData>()
                        .map(|attributes| {
                            let attributes = attributes.lock().unwrap();
                            (
                                attributes.title.clone().unwrap_or_default(),
                                attributes.app_id.clone().unwrap_or_default(),
                            )
                        })
                        .unwrap_or_default()
                });
                let process_id = surface
                    .wl_surface()
                    .client()
                    .and_then(|client| client.get_credentials(&self.display_handle).ok())
                    .map(|credentials| credentials.pid as u32)
                    .unwrap_or(0);
                (title, app_id, 0, process_id)
            }
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(surface) => {
                (surface.title(), surface.class(), surface.window_id(), 0)
            }
        };

        let sanitize = |value: String| value.replace(['\t', '\n', '\r'], " ");
        let Some(runtime_directory) = std::env::var_os("XDG_RUNTIME_DIR") else {
            return;
        };
        let path = PathBuf::from(runtime_directory).join("rustde-active-window");
        let record = format!(
            "{}\t{}\t{}\t{}\n",
            sanitize(title),
            sanitize(app_id),
            native_id,
            process_id
        );
        if let Err(error) = fs::write(path, record) {
            tracing::debug!(%error, "Could not publish active-window metadata");
        }
    }

    /// Starts the graphical desktop surface after the Wayland socket and outputs exist.
    pub fn start_desktop_shell(&self) {
        if std::env::var_os("RUSTDE_NO_SHELL").is_some() {
            info!("RUSTDE_NO_SHELL is set; not starting the desktop shell");
            return;
        }

        let shell = std::env::var_os("RUSTDE_SHELL")
            .map(PathBuf::from)
            .or_else(|| {
                std::env::current_exe()
                    .ok()
                    .and_then(|path| path.parent().map(|parent| parent.join("rustde-shell")))
                    .filter(|path| path.exists())
            })
            .unwrap_or_else(|| PathBuf::from("rustde-shell"));

        let mut command = Command::new(&shell);
        if let Some(socket) = &self.socket_name {
            command.env("WAYLAND_DISPLAY", socket);
        }
        // A bare TTY does not advertise itself as a Wayland session, and
        // XWayland may already have populated DISPLAY. Force the desktop shell
        // to use our Wayland socket so its layer-shell roles are honored.
        command
            .env("XDG_SESSION_TYPE", "wayland")
            .env("QT_QPA_PLATFORM", "wayland");
        #[cfg(feature = "xwayland")]
        if let Some(display) = self.xdisplay {
            command.env("DISPLAY", format!(":{display}"));
        }

        match command.spawn() {
            Ok(child) => info!(pid = child.id(), shell = %shell.display(), "Started RustDE shell"),
            Err(error) => error!(shell = %shell.display(), %error, "Could not start RustDE shell"),
        }
    }
}
