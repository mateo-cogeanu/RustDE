#include "shell_controller.h"
#include "embedded_qml.h"

#include <QByteArray>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QProcess>
#include <QQuickImageProvider>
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
    QDesktopServices::openUrl(QUrl::fromLocalFile(QDir::homePath()));
}

void ShellController::openBrowser() const
{
    if (!launchMatching({QStringLiteral("browser"), QStringLiteral("firefox"), QStringLiteral("chromium"), QStringLiteral("chrome")})) {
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
    for (const QString &candidate : {QStringLiteral("foot"), QStringLiteral("kitty"), QStringLiteral("alacritty"),
                                     QStringLiteral("wezterm"), QStringLiteral("konsole"), QStringLiteral("xterm")}) {
        const QString executable = QStandardPaths::findExecutable(candidate);
        if (!executable.isEmpty() && QProcess::startDetached(executable, QStringList{})) {
            return;
        }
    }
    qWarning("RustDE could not find a terminal; set RUSTDE_TERMINAL");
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
    for (const QVariant &entry : m_applications) {
        const QVariantMap app = entry.toMap();
        const QString searchable = app.value(QStringLiteral("search")).toString();
        for (const QString &needle : needles) {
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

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("theme"), new ThemeIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    engine.loadData(QByteArray(reinterpret_cast<const char *>(RUSTDE_QML), RUSTDE_QML_LEN),
                    QUrl(QStringLiteral("qrc:/rustde/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    // The shell's windows have their layer roles now. Do not leak this setting
    // into ordinary Qt applications launched from the panel or app grid.
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    return application.exec();
}
