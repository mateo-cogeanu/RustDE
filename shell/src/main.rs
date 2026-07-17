use std::{cell::RefCell, process::Command, rc::Rc};

use chrono::Local;
use gtk::{
    Align, Application, ApplicationWindow, Box as GtkBox, Button, CssProvider, FlowBox, Image,
    Label, MenuButton, Orientation, ScrolledWindow, SearchEntry, gio, glib, prelude::*,
};
use gtk4_layer_shell::{Edge, KeyboardMode, Layer, LayerShell};

const APP_ID: &str = "dev.rustde.Shell";
const PANEL_HEIGHT: i32 = 44;

#[derive(Clone)]
struct DesktopShell {
    launcher: ApplicationWindow,
    search: SearchEntry,
}

impl DesktopShell {
    fn show_launcher(&self) {
        self.search.set_text("");
        self.launcher.present();
        self.search.grab_focus();
    }
}

fn main() -> glib::ExitCode {
    let application = Application::builder().application_id(APP_ID).build();
    let shell: Rc<RefCell<Option<DesktopShell>>> = Rc::new(RefCell::new(None));

    application.connect_activate({
        let shell = shell.clone();
        move |app| {
            if let Some(shell) = shell.borrow().as_ref() {
                // A second `rustde-shell` invocation is the compositor shortcut.
                shell.show_launcher();
                return;
            }

            install_css();
            let built = build_desktop(app);
            *shell.borrow_mut() = Some(built);
        }
    });

    application.run()
}

fn build_desktop(app: &Application) -> DesktopShell {
    build_wallpaper(app);
    let (launcher, search) = build_launcher(app);
    build_panel(app, &launcher, &search);

    DesktopShell { launcher, search }
}

fn build_wallpaper(app: &Application) {
    let wallpaper = ApplicationWindow::builder()
        .application(app)
        .title("RustDE Desktop")
        .decorated(false)
        .build();
    wallpaper.init_layer_shell();
    wallpaper.set_namespace(Some("rustde-wallpaper"));
    wallpaper.set_layer(Layer::Background);
    wallpaper.set_keyboard_mode(KeyboardMode::None);
    for edge in [Edge::Top, Edge::Right, Edge::Bottom, Edge::Left] {
        wallpaper.set_anchor(edge, true);
    }

    let surface = GtkBox::new(Orientation::Vertical, 0);
    surface.add_css_class("wallpaper");
    wallpaper.set_child(Some(&surface));
    wallpaper.present();
}

fn build_panel(app: &Application, launcher: &ApplicationWindow, search: &SearchEntry) {
    let panel = ApplicationWindow::builder()
        .application(app)
        .title("RustDE Panel")
        .decorated(false)
        .default_height(PANEL_HEIGHT)
        .build();
    panel.init_layer_shell();
    panel.set_namespace(Some("rustde-panel"));
    panel.set_layer(Layer::Top);
    panel.set_keyboard_mode(KeyboardMode::None);
    panel.set_anchor(Edge::Top, true);
    panel.set_anchor(Edge::Left, true);
    panel.set_anchor(Edge::Right, true);
    panel.set_exclusive_zone(PANEL_HEIGHT);

    let bar = GtkBox::new(Orientation::Horizontal, 8);
    bar.add_css_class("panel");
    bar.set_height_request(PANEL_HEIGHT);

    let launcher_button = Button::with_label("◈  Applications");
    launcher_button.add_css_class("launcher-button");
    launcher_button.connect_clicked({
        let launcher = launcher.clone();
        let search = search.clone();
        move |_| {
            launcher.present();
            search.grab_focus();
        }
    });
    bar.append(&launcher_button);

    let files = panel_button("folder-symbolic", "Files");
    files.connect_clicked(|_| {
        let home = std::env::var_os("HOME").unwrap_or_else(|| "/".into());
        let uri = gio::File::for_path(home).uri();
        let _ = gio::AppInfo::launch_default_for_uri(&uri, None::<&gio::AppLaunchContext>);
    });
    bar.append(&files);

    let browser = panel_button("web-browser-symbolic", "Web browser");
    browser.connect_clicked(|_| launch_matching(&["browser", "firefox", "chromium", "chrome"]));
    bar.append(&browser);

    let terminal = panel_button("utilities-terminal-symbolic", "Terminal");
    terminal.connect_clicked(|_| {
        launch_matching(&["terminal", "foot", "kitty", "alacritty", "konsole"])
    });
    bar.append(&terminal);

    let spacer = GtkBox::new(Orientation::Horizontal, 0);
    spacer.set_hexpand(true);
    bar.append(&spacer);

    let session = MenuButton::builder()
        .icon_name("system-shutdown-symbolic")
        .tooltip_text("Session")
        .build();
    session.add_css_class("panel-icon");
    let menu = gio::Menu::new();
    menu.append(Some("Log out"), Some("app.logout"));
    menu.append(Some("Power off"), Some("app.poweroff"));
    session.set_menu_model(Some(&menu));
    install_session_actions(app);
    bar.append(&session);

    let clock = Label::new(None);
    clock.add_css_class("clock");
    clock.set_width_chars(18);
    update_clock(&clock);
    glib::timeout_add_seconds_local(1, {
        let clock = clock.clone();
        move || {
            update_clock(&clock);
            glib::ControlFlow::Continue
        }
    });
    bar.append(&clock);

    panel.set_child(Some(&bar));
    panel.present();
}

fn build_launcher(app: &Application) -> (ApplicationWindow, SearchEntry) {
    let launcher = ApplicationWindow::builder()
        .application(app)
        .title("Applications")
        .decorated(false)
        .default_width(760)
        .default_height(560)
        .build();
    launcher.init_layer_shell();
    launcher.set_namespace(Some("rustde-launcher"));
    launcher.set_layer(Layer::Overlay);
    launcher.set_keyboard_mode(KeyboardMode::Exclusive);

    let card = GtkBox::new(Orientation::Vertical, 14);
    card.add_css_class("launcher");

    let heading = Label::new(Some("Applications"));
    heading.add_css_class("launcher-title");
    heading.set_halign(Align::Start);
    card.append(&heading);

    let search = SearchEntry::builder()
        .placeholder_text("Search installed applications…")
        .build();
    card.append(&search);

    let flow = FlowBox::builder()
        .column_spacing(10)
        .row_spacing(10)
        .max_children_per_line(5)
        .selection_mode(gtk::SelectionMode::None)
        .build();

    let mut applications = gio::AppInfo::all()
        .into_iter()
        .filter(|application| application.should_show())
        .collect::<Vec<_>>();
    applications.sort_by_key(|application| application.display_name().to_lowercase());

    for application in applications {
        let name = application.display_name().to_string();
        let tile = Button::new();
        tile.add_css_class("app-tile");
        tile.set_tooltip_text(Some(&name.to_lowercase()));

        let contents = GtkBox::new(Orientation::Vertical, 7);
        contents.set_halign(Align::Center);
        if let Some(icon) = application.icon() {
            let image = Image::from_gicon(&icon);
            image.set_pixel_size(42);
            contents.append(&image);
        }
        let label = Label::new(Some(&name));
        label.set_ellipsize(gtk::pango::EllipsizeMode::End);
        label.set_max_width_chars(13);
        contents.append(&label);
        tile.set_child(Some(&contents));

        tile.connect_clicked({
            let application = application.clone();
            let launcher = launcher.clone();
            move |_| {
                if let Err(error) = application.launch(&[], None::<&gio::AppLaunchContext>) {
                    eprintln!("Could not launch {}: {error}", application.display_name());
                } else {
                    launcher.set_visible(false);
                }
            }
        });
        flow.insert(&tile, -1);
    }

    flow.set_filter_func({
        let search = search.clone();
        move |child| {
            let needle = search.text().to_lowercase();
            needle.is_empty()
                || child
                    .child()
                    .and_then(|widget| widget.tooltip_text())
                    .is_some_and(|name| name.contains(&needle))
        }
    });
    search.connect_search_changed({
        let flow = flow.clone();
        move |_| flow.invalidate_filter()
    });
    search.connect_stop_search({
        let launcher = launcher.clone();
        move |_| launcher.set_visible(false)
    });

    let scroll = ScrolledWindow::builder()
        .vexpand(true)
        .hscrollbar_policy(gtk::PolicyType::Never)
        .child(&flow)
        .build();
    card.append(&scroll);
    launcher.set_child(Some(&card));
    launcher.set_visible(false);

    (launcher, search)
}

fn panel_button(icon: &str, tooltip: &str) -> Button {
    let button = Button::builder()
        .icon_name(icon)
        .tooltip_text(tooltip)
        .build();
    button.add_css_class("panel-icon");
    button
}

fn launch_matching(needles: &[&str]) {
    let application = gio::AppInfo::all().into_iter().find(|application| {
        let haystack = format!(
            "{} {}",
            application.display_name(),
            application.id().unwrap_or_default()
        )
        .to_lowercase();
        application.should_show() && needles.iter().any(|needle| haystack.contains(needle))
    });

    if let Some(application) = application {
        if let Err(error) = application.launch(&[], None::<&gio::AppLaunchContext>) {
            eprintln!("Could not launch {}: {error}", application.display_name());
        }
    }
}

fn install_session_actions(app: &Application) {
    let logout = gio::SimpleAction::new("logout", None);
    logout.connect_activate(|_, _| {
        if let Ok(session) = std::env::var("XDG_SESSION_ID") {
            spawn("loginctl", &["terminate-session", &session]);
        }
    });
    app.add_action(&logout);

    let poweroff = gio::SimpleAction::new("poweroff", None);
    poweroff.connect_activate(|_, _| spawn("systemctl", &["poweroff"]));
    app.add_action(&poweroff);
}

fn spawn(program: &str, arguments: &[&str]) {
    if let Err(error) = Command::new(program).args(arguments).spawn() {
        eprintln!("Could not start {program}: {error}");
    }
}

fn update_clock(clock: &Label) {
    clock.set_text(&Local::now().format("%a %d %b  %H:%M").to_string());
}

fn install_css() {
    let provider = CssProvider::new();
    provider.load_from_data(
        r#"
        * { font-family: Inter, Cantarell, sans-serif; }
        .wallpaper {
            background-image: linear-gradient(135deg, #101827 0%, #162d45 46%, #155e75 100%);
        }
        .panel {
            padding: 4px 10px;
            background: alpha(#09111f, 0.90);
            border-bottom: 1px solid alpha(#d7f5ff, 0.14);
            color: #edf8ff;
        }
        .launcher-button, .panel-icon, .clock {
            border-radius: 9px;
            background: transparent;
            color: #edf8ff;
            box-shadow: none;
        }
        .launcher-button:hover, .panel-icon:hover {
            background: alpha(#67e8f9, 0.16);
        }
        .launcher-button { font-weight: 700; padding: 4px 14px; }
        .panel-icon { min-width: 34px; min-height: 30px; }
        .clock { font-weight: 650; padding: 0 9px; }
        .launcher {
            padding: 26px;
            border-radius: 22px;
            background: alpha(#0b1423, 0.97);
            border: 1px solid alpha(#b9efff, 0.20);
            color: #f4fbff;
            box-shadow: 0 18px 50px alpha(#000000, 0.55);
        }
        .launcher-title { font-size: 26px; font-weight: 800; }
        .launcher searchentry { min-height: 42px; border-radius: 12px; }
        .app-tile {
            min-width: 112px;
            min-height: 92px;
            padding: 12px 8px;
            border-radius: 14px;
            background: alpha(#ffffff, 0.045);
            color: #f4fbff;
            box-shadow: none;
        }
        .app-tile:hover { background: alpha(#67e8f9, 0.17); }
        "#,
    );

    if let Some(display) = gtk::gdk::Display::default() {
        gtk::style_context_add_provider_for_display(
            &display,
            &provider,
            gtk::STYLE_PROVIDER_PRIORITY_APPLICATION,
        );
    }
}
