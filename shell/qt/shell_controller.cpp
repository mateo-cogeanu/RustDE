#include "shell_controller.h"
#include "embedded_qml.h"

#include <QByteArray>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <LayerShellQt/Window>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMargins>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QProcess>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <unistd.h>

class ThemeIconProvider final : public QQuickImageProvider
{
public:
    ThemeIconProvider()
        : QQuickImageProvider(QQuickImageProvider::Pixmap)
    {
    }

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        const QSize target = requestedSize.isValid() ? requestedSize : QSize(48, 48);
        const QPixmap pixmap = QIcon::fromTheme(id).pixmap(target);
        if (size) {
            *size = pixmap.size();
        }
        return pixmap;
    }
};

ShellController::ShellController(QObject *parent)
    : QObject(parent)
{
    discoverApplications();
}

QVariantList ShellController::applications() const
{
    return m_applications;
}

QVariantList ShellController::filteredApplications(const QString &query) const
{
    const QString needle = query.trimmed();
    if (needle.isEmpty()) {
        return m_applications;
    }

    QVariantList matches;
    for (const QVariant &entry : m_applications) {
        const QVariantMap app = entry.toMap();
        const QString searchable = app.value(QStringLiteral("search")).toString();
        if (searchable.contains(needle, Qt::CaseInsensitive)) {
            matches.append(entry);
        }
    }
    return matches;
}

void ShellController::launch(const QString &command) const
{
    QStringList parts = QProcess::splitCommand(command);
    if (parts.isEmpty()) {
        return;
    }

    static const QRegularExpression fieldCode(QStringLiteral("%[fFuUdDnNickvm]"));
    for (QString &part : parts) {
        part.remove(fieldCode);
    }
    parts.removeAll(QString());
    if (parts.isEmpty()) {
        return;
    }

    const QString program = parts.takeFirst();
    if (!QProcess::startDetached(program, parts)) {
        qWarning("RustDE could not launch %s", qPrintable(program));
    }
}

void ShellController::openHome() const
{
    if (!launchMatching({QStringLiteral("pcmanfm-qt"), QStringLiteral("dolphin"), QStringLiteral("qtfm")})) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::homePath()));
    }
}

void ShellController::openBrowser() const
{
    if (!launchMatching({QStringLiteral("falkon"), QStringLiteral("qutebrowser"), QStringLiteral("browser"),
                         QStringLiteral("firefox"), QStringLiteral("chromium"), QStringLiteral("chrome")})) {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://duckduckgo.com")));
    }
}

void ShellController::openTerminal() const
{
    const QString configured = qEnvironmentVariable("RUSTDE_TERMINAL");
    if (!configured.isEmpty()) {
        launch(configured);
        return;
    }
    for (const QString &candidate : {QStringLiteral("qterminal"), QStringLiteral("konsole"), QStringLiteral("cool-retro-term"),
                                     QStringLiteral("foot"), QStringLiteral("kitty"), QStringLiteral("alacritty"),
                                     QStringLiteral("wezterm"), QStringLiteral("xterm")}) {
        const QString executable = QStandardPaths::findExecutable(candidate);
        if (!executable.isEmpty() && QProcess::startDetached(executable, QStringList{})) {
            return;
        }
    }
    qWarning("RustDE could not find a terminal; set RUSTDE_TERMINAL");
}

void ShellController::toggleLauncherWindow()
{
    Q_EMIT toggleLauncher();
}

void ShellController::logout() const
{
    const QString session = qEnvironmentVariable("XDG_SESSION_ID");
    if (!session.isEmpty()) {
        QProcess::startDetached(QStringLiteral("loginctl"), {QStringLiteral("terminate-session"), session});
    }
}

void ShellController::powerOff() const
{
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
}

bool ShellController::launchMatching(const QStringList &needles) const
{
    // Candidate order matters: keep the Qt-native choices before fallbacks.
    for (const QString &needle : needles) {
        for (const QVariant &entry : m_applications) {
            const QVariantMap app = entry.toMap();
            const QString searchable = app.value(QStringLiteral("search")).toString();
            if (searchable.contains(needle, Qt::CaseInsensitive)) {
                launch(app.value(QStringLiteral("exec")).toString());
                return true;
            }
        }
    }
    return false;
}

void ShellController::discoverApplications()
{
    QSet<QString> seenFiles;
    const QStringList roots = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation,
        QStringLiteral("applications"),
        QStandardPaths::LocateDirectory);

    for (const QString &root : roots) {
        QDirIterator iterator(root, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString path = iterator.next();
            const QString desktopId = QFileInfo(path).fileName();
            if (seenFiles.contains(desktopId)) {
                continue;
            }
            seenFiles.insert(desktopId);

            QSettings desktop(path, QSettings::IniFormat);
            desktop.beginGroup(QStringLiteral("Desktop Entry"));
            if (desktop.value(QStringLiteral("Type")).toString() != QStringLiteral("Application")
                || desktop.value(QStringLiteral("Hidden"), false).toBool()
                || desktop.value(QStringLiteral("NoDisplay"), false).toBool()) {
                continue;
            }

            const QString name = desktop.value(QStringLiteral("Name")).toString();
            const QString exec = desktop.value(QStringLiteral("Exec")).toString();
            if (name.isEmpty() || exec.isEmpty()) {
                continue;
            }

            QVariantMap app;
            app.insert(QStringLiteral("name"), name);
            app.insert(QStringLiteral("icon"), desktop.value(QStringLiteral("Icon")).toString());
            app.insert(QStringLiteral("exec"), exec);
            app.insert(QStringLiteral("search"), QStringLiteral("%1 %2 %3").arg(name, desktopId, exec));
            m_applications.append(app);
        }
    }

    std::sort(m_applications.begin(), m_applications.end(), [](const QVariant &left, const QVariant &right) {
        return left.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(
                   right.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
}

int rustde_qt_main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("RustDE Shell"));
    QGuiApplication::setOrganizationName(QStringLiteral("RustDE"));

    const QString serverName = QStringLiteral("rustde-shell-%1").arg(getuid());
    QLocalSocket existing;
    existing.connectToServer(serverName);
    if (existing.waitForConnected(150)) {
        existing.write("toggle\n");
        existing.waitForBytesWritten(150);
        return 0;
    }

    QLocalServer::removeServer(serverName);
    QLocalServer server;
    if (!server.listen(serverName)) {
        qCritical("RustDE shell IPC failed: %s", qPrintable(server.errorString()));
        return 1;
    }

    ShellController controller;
    QObject::connect(&server, &QLocalServer::newConnection, &controller, [&server, &controller]() {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            const auto processMessage = [socket, &controller]() {
                if (socket->readAll().contains("toggle")) {
                    Q_EMIT controller.toggleLauncher();
                }
                socket->disconnectFromServer();
                socket->deleteLater();
            };
            QObject::connect(socket, &QLocalSocket::readyRead, &controller, processMessage);
            if (socket->bytesAvailable() > 0) {
                processMessage();
            }
        }
    });

    QQmlEngine engine;
    engine.addImageProvider(QStringLiteral("theme"), new ThemeIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);

    QQmlComponent component(&engine);
    component.setData(QByteArray(reinterpret_cast<const char *>(RUSTDE_QML), RUSTDE_QML_LEN),
                      QUrl(QStringLiteral("qrc:/rustde/Main.qml")));
    if (component.isError()) {
        qCritical("RustDE could not load its Qt shell: %s", qPrintable(component.errorString()));
        return 1;
    }

    using LayerWindow = LayerShellQt::Window;
    constexpr int panelHeight = 36;
    QQuickView wallpaper(&engine, nullptr);
    QQuickView panel(&engine, nullptr);
    QQuickView dock(&engine, nullptr);
    QQuickView launcher(&engine, nullptr);

    const auto configureWindow = [](QQuickView &window,
                                    const char *scope,
                                    LayerWindow::Layer layer,
                                    LayerWindow::Anchors anchors,
                                    int exclusionZone,
                                    LayerWindow::KeyboardInteractivity keyboard) {
        // This is intentionally the first operation on the QQuickView. The
        // layer role must exist before Qt creates the native Wayland window.
        LayerWindow *surface = LayerWindow::get(&window);
        surface->setScope(QString::fromLatin1(scope));
        surface->setLayer(layer);
        surface->setAnchors(anchors);
        surface->setExclusiveZone(exclusionZone);
        surface->setKeyboardInteractivity(keyboard);
    };

    configureWindow(wallpaper,
                    "rustde-wallpaper",
                    LayerWindow::LayerBackground,
                    LayerWindow::Anchors{LayerWindow::AnchorTop,
                                         LayerWindow::AnchorRight,
                                         LayerWindow::AnchorBottom,
                                         LayerWindow::AnchorLeft},
                    -1,
                    LayerWindow::KeyboardInteractivityNone);
    configureWindow(panel,
                    "rustde-panel",
                    LayerWindow::LayerTop,
                    LayerWindow::Anchors{LayerWindow::AnchorTop,
                                         LayerWindow::AnchorLeft,
                                         LayerWindow::AnchorRight},
                    panelHeight,
                    LayerWindow::KeyboardInteractivityNone);
    configureWindow(dock,
                    "rustde-dock",
                    LayerWindow::LayerTop,
                    LayerWindow::Anchors{LayerWindow::AnchorBottom},
                    0,
                    LayerWindow::KeyboardInteractivityNone);
    LayerWindow::get(&dock)->setMargins(QMargins(0, 0, 0, 12));
    configureWindow(launcher,
                    "rustde-launcher",
                    LayerWindow::LayerOverlay,
                    {},
                    0,
                    LayerWindow::KeyboardInteractivityExclusive);

    const QUrl qmlUrl(QStringLiteral("qrc:/rustde/Main.qml"));
    const auto installContent = [&component, &engine, &qmlUrl](QQuickView &view, const char *kind) {
        QVariantMap properties;
        properties.insert(QStringLiteral("surfaceKind"), QString::fromLatin1(kind));
        QObject *content = component.createWithInitialProperties(properties, engine.rootContext());
        if (!content) {
            qCritical("RustDE could not create its %s UI: %s", kind, qPrintable(component.errorString()));
            return false;
        }
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setContent(qmlUrl, &component, content);
        return true;
    };

    if (!installContent(wallpaper, "wallpaper") || !installContent(panel, "panel")
        || !installContent(dock, "dock")
        || !installContent(launcher, "launcher")) {
        return 1;
    }

    const QSize screenSize = application.primaryScreen() ? application.primaryScreen()->geometry().size() : QSize(1280, 720);
    wallpaper.setTitle(QStringLiteral("RustDE Desktop"));
    wallpaper.setColor(Qt::transparent);
    wallpaper.setFlags(Qt::FramelessWindowHint);
    wallpaper.resize(screenSize);

    panel.setTitle(QStringLiteral("RustDE Panel"));
    panel.setColor(Qt::transparent);
    panel.setFlags(Qt::FramelessWindowHint);
    panel.resize(screenSize.width(), panelHeight);

    dock.setTitle(QStringLiteral("RustDE Dock"));
    dock.setColor(Qt::transparent);
    dock.setFlags(Qt::FramelessWindowHint);
    dock.resize(std::min(470, screenSize.width() - 32), 82);

    launcher.setTitle(QStringLiteral("Applications"));
    launcher.setColor(Qt::transparent);
    launcher.setFlags(Qt::FramelessWindowHint);
    launcher.resize(std::min(820, screenSize.width() - 48), std::min(600, screenSize.height() - 96));

    QObject::connect(&controller, &ShellController::toggleLauncher, &launcher, [&launcher]() {
        const bool show = !launcher.isVisible();
        launcher.setVisible(show);
        if (show && launcher.rootObject()) {
            QMetaObject::invokeMethod(launcher.rootObject(), "prepareLauncher", Qt::QueuedConnection);
        }
    });

    wallpaper.show();
    panel.show();
    dock.show();

    return application.exec();
}
