# RustDE

RustDE is a real, hardware-accelerated Linux desktop environment written in Rust. It is a Wayland
compositor and desktop session—not a terminal UI, not a framebuffer demo, and not a window pretending
to be a desktop.

It can start on a bare TTY, take control of DRM/KMS outputs and libinput devices, and run ordinary
Wayland and X11 applications. The desktop shell uses Qt 6's hardware-accelerated scene graph, so
controls and type are anti-aliased and remain crisp under fractional scaling.

## What is here

- `rustde`: a Smithay-based compositor with native DRM/udev, libseat, libinput, EGL, Vulkan/GBM,
  multi-GPU, hardware cursor, clipboard, drag-and-drop, layer shell, fractional scaling, screen capture,
  XDG shell, server-side decorations and optional XWayland support.
- `rustde-shell`: a Qt Quick desktop shell with a translucent global application menu, animated and
  persistent application dock, live system status, session menu, and searchable glass-style launcher
  populated from the machine's installed desktop entries.
- A Wayland-session entry and launcher for display managers.
- A native nested mode for development without replacing the current session.

This is an early usable desktop foundation, not yet a replacement for the years of integration in
GNOME, KDE or COSMIC. Notifications, a settings daemon, network/audio applets, accessibility plumbing,
session restore and a lock screen are the next major subsystems.

## Linux dependencies

You need a current Rust toolchain and development packages for:

- Wayland, libxkbcommon, udev, libinput, libseat, libdrm, GBM and EGL
- Qt 6.5 or newer (`qt6-base` and `qt6-declarative`) and `layer-shell-qt`
- XWayland if X11 application compatibility is wanted
- `dbus-run-session`, `loginctl` and `systemctl` for the supplied session/session menu

On Arch Linux, the shell dependencies are `qt6-base`, `qt6-declarative`, and `layer-shell-qt`.
The exact package names differ on other distributions.

RustDE prefers Qt-native utilities for its dock actions when they are installed. A useful Arch set is:

```sh
sudo pacman -S --needed qterminal pcmanfm-qt falkon
```

RustDE cannot change the toolkit an independently installed program was compiled with; GTK programs
remain GTK programs. The compositor supplies consistent server-side window chrome, while the shell's
own UI and preferred file manager, browser and terminal paths are Qt-native.

## Build and try it safely

```sh
cargo build --release
RUSTDE_SHELL="$PWD/target/release/rustde-shell" \
  ./target/release/rustde --winit
```

`--winit` opens RustDE inside the current graphical session for development. It is the only mode that
is an app window; the native session below does not depend on an existing DE.

## Run as the actual desktop

From a Linux TTY with no graphical session running:

```sh
./target/release/rustde --tty-udev
```

With a working logind/libseat session this runs as the logged-in user. Without logind, seatd must be
configured to grant access to the seat. Do not run the desktop as root merely to bypass device
permissions.

For a normal installation:

```sh
./scripts/install.sh
```

The default prefix is `/usr/local`; use `PREFIX` and `DESTDIR` for packaging. After installation,
select **RustDE** in the display manager. You can also run `rustde-session` from a TTY.

## Controls

| Input | Action |
|---|---|
| Super + Space | Searchable graphical application launcher |
| Super + Enter | Start the first available terminal emulator |
| Super + 1…9 | Move focus to an output |
| Ctrl + Alt + Backspace | End the RustDE session |
| Ctrl + Alt + F1…F12 | Switch virtual terminal |

The dock displays each application's real desktop icon. Open the launcher, then drag an application
onto the dock to pin it; right-click a dock icon to open it or remove it. Pins persist between sessions.

The top bar follows the focused application and displays the real File/Edit/View-style menus exported
through the standard DBusMenu protocol. Applications that do not export a global menu keep their own
in-window menu instead of receiving fake actions. Managed windows have a draggable, rounded
server-side title bar with macOS-style traffic lights. Maximize and RustDE fullscreen stay below the
menu bar so the window controls remain visible.

## Configuration

- `RUSTDE_SHELL=/path/to/rustde-shell` selects the shell executable.
- `RUSTDE_NO_SHELL=1` runs only the compositor.
- `RUSTDE_TERMINAL=command` selects the terminal used by Super + Enter.
- `RUSTDE_DRM_DEVICE=/dev/dri/cardN` pins the native backend to one DRM device.
- `RUSTDE_DISABLE_10BIT=1` disables 10-bit output formats.
- `RUSTDE_DISABLE_DIRECT_SCANOUT=1` forces composition of every frame.
- `RUST_LOG=rustde_core=debug,smithay=info` enables diagnostic logging.

## Provenance

The compositor began from Smithay's MIT-licensed Anvil reference compositor, then was adapted into a
standalone desktop session and paired with the RustDE shell. The retained upstream license is in
[`compositor/SMITHAY-LICENSE.txt`](compositor/SMITHAY-LICENSE.txt).
