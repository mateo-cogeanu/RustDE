use std::{path::PathBuf, process::Command};

use tracing::{error, info};

use crate::state::{Backend, RustDEState};

impl<BackendData: Backend + 'static> RustDEState<BackendData> {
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
            .env("QT_QPA_PLATFORM", "wayland")
            .env("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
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
