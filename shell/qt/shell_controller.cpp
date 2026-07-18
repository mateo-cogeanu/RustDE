#include "shell_controller.h"
#include "embedded_qml.h"

#include <QByteArray>
#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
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
#include <QTimer>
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
        QIcon icon = m_cache.value(id);
        if (QFileInfo(id).isAbsolute()) {
            icon = QIcon(id);
        } else if (icon.isNull()) {
            icon = QIcon::fromTheme(id);
        }
        QStringList candidates{id};
        if (id == QStringLiteral("utilities-terminal")) {
            candidates.prepend(QStringLiteral("qterminal"));
        } else if (id == QStringLiteral("applications-system")) {
            candidates.prepend(QStringLiteral("view-grid-symbolic"));
        }
        if (icon.isNull()) {
            for (const QString &root : QIcon::themeSearchPaths()) {
                for (const QString &candidate : candidates) {
                    QDirIterator iterator(root,
                                          {candidate + QStringLiteral(".svg"),
                                           candidate + QStringLiteral(".svgz"),
                                           candidate + QStringLiteral(".png")},
                                          QDir::Files,
                                          QDirIterator::Subdirectories);
                    if (iterator.hasNext()) {
                        icon = QIcon(iterator.next());
                        break;
                    }
                }
                if (!icon.isNull()) {
                    break;
                }
            }
        }
        if (icon.isNull()) {
            icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        }
        m_cache.insert(id, icon);
        const QPixmap pixmap = icon.pixmap(target);
        if (size) {
            *size = pixmap.size();
        }
        return pixmap;
    }

private:
    QHash<QString, QIcon> m_cache;
};

static QVariantMap readMenuNode(const QDBusArgument &argument)
{
    int id = 0;
    QVariantMap properties;
    QVariantList children;

    argument.beginStructure();
    argument >> id >> properties;
    argument.beginArray();
    while (!argument.atEnd()) {
        QDBusVariant childVariant;
        argument >> childVariant;
        const QDBusArgument childArgument = qvariant_cast<QDBusArgument>(childVariant.variant());
        if (childArgument.currentType() == QDBusArgument::StructureType) {
            children.append(readMenuNode(childArgument));
        }
    }
    argument.endArray();
    argument.endStructure();

    QVariantMap node;
    node.insert(QStringLiteral("id"), id);
    node.insert(QStringLiteral("label"), properties.value(QStringLiteral("label")).toString().remove(QLatin1Char('_')));
    node.insert(QStringLiteral("enabled"), properties.value(QStringLiteral("enabled"), true));
    const QString type = properties.value(QStringLiteral("type")).toString();
    node.insert(QStringLiteral("visible"),
                properties.value(QStringLiteral("visible"), true).toBool()
                    && type != QStringLiteral("separator"));
    node.insert(QStringLiteral("type"), type);
    node.insert(QStringLiteral("children"), children);
    return node;
}

GlobalMenuBridge::GlobalMenuBridge(QObject *parent)
    : QObject(parent)
{
    m_menuRefreshTimer.setSingleShot(true);
    m_menuRefreshTimer.setInterval(45);
    QObject::connect(&m_menuRefreshTimer, &QTimer::timeout, this, &GlobalMenuBridge::refreshMenus);
}

QVariantList GlobalMenuBridge::menus() const
{
    return m_menus;
}

QVariantList GlobalMenuBridge::menuItems() const
{
    return m_menuItems;
}

QList<quint32> GlobalMenuBridge::registeredWindows() const
{
    return m_registrations.keys();
}

const GlobalMenuBridge::Registration *GlobalMenuBridge::activeRegistration() const
{
    auto active = m_registrations.constFind(m_activeWindow);
    if (active != m_registrations.cend()) {
        return &active.value();
    }
    if (m_activeProcess != 0) {
        for (auto registration = m_registrations.cbegin(); registration != m_registrations.cend(); ++registration) {
            if (registration->processId == m_activeProcess) {
                return &registration.value();
            }
        }
    }
    auto latest = m_registrations.constFind(m_latestWindow);
    return latest == m_registrations.cend() ? nullptr : &latest.value();
}

void GlobalMenuBridge::setActiveWindow(quint32 windowId)
{
    if (m_activeWindow == windowId) {
        return;
    }
    m_activeWindow = windowId;
    refreshMenus();
}

void GlobalMenuBridge::setActiveProcess(quint32 processId)
{
    if (m_activeProcess == processId) {
        return;
    }
    m_activeProcess = processId;
    refreshMenus();
}

void GlobalMenuBridge::RegisterWindow(quint32 windowId, const QDBusObjectPath &menuObjectPath)
{
    const QString service = calledFromDBus() ? message().service() : QString();
    if (service.isEmpty() || menuObjectPath.path().isEmpty()) {
        return;
    }
    const auto previous = m_registrations.constFind(windowId);
    if (previous != m_registrations.cend()) {
        QDBusConnection::sessionBus().disconnect(previous->service,
                                                 previous->path.path(),
                                                 QStringLiteral("com.canonical.dbusmenu"),
                                                 QStringLiteral("LayoutUpdated"),
                                                 this,
                                                 SLOT(scheduleMenuRefresh()));
    }
    m_registrations.insert(windowId, Registration{service, menuObjectPath, 0});
    m_latestWindow = windowId;
    QDBusConnection::sessionBus().connect(service,
                                          menuObjectPath.path(),
                                          QStringLiteral("com.canonical.dbusmenu"),
                                          QStringLiteral("LayoutUpdated"),
                                          this,
                                          SLOT(scheduleMenuRefresh()));
    Q_EMIT WindowRegistered(windowId, service, menuObjectPath);

    QDBusMessage pidRequest = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetConnectionUnixProcessID"));
    pidRequest.setArguments({service});
    auto *pidWatcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(pidRequest), this);
    QObject::connect(pidWatcher, &QDBusPendingCallWatcher::finished, this,
                     [this, windowId, service, pidWatcher]() {
        const QDBusMessage reply = pidWatcher->reply();
        pidWatcher->deleteLater();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
            return;
        }
        auto registration = m_registrations.find(windowId);
        if (registration != m_registrations.end() && registration->service == service) {
            registration->processId = reply.arguments().constFirst().toUInt();
            if (registration->processId == m_activeProcess) {
                scheduleMenuRefresh();
            }
        }
    });
    QTimer::singleShot(250, this, &GlobalMenuBridge::refreshMenus);
}

void GlobalMenuBridge::UnregisterWindow(quint32 windowId)
{
    const auto registration = m_registrations.constFind(windowId);
    if (registration != m_registrations.cend()) {
        QDBusConnection::sessionBus().disconnect(registration->service,
                                                 registration->path.path(),
                                                 QStringLiteral("com.canonical.dbusmenu"),
                                                 QStringLiteral("LayoutUpdated"),
                                                 this,
                                                 SLOT(scheduleMenuRefresh()));
        m_registrations.erase(registration);
        if (m_latestWindow == windowId) {
            m_latestWindow = m_registrations.isEmpty() ? 0 : m_registrations.constBegin().key();
        }
        Q_EMIT WindowUnregistered(windowId);
    }
    QTimer::singleShot(100, this, &GlobalMenuBridge::refreshMenus);
}

void GlobalMenuBridge::scheduleMenuRefresh()
{
    m_menuRefreshTimer.start();
}

void GlobalMenuBridge::GetMenuForWindow(quint32 windowId, QString &service, QDBusObjectPath &menuObjectPath)
{
    const auto registration = m_registrations.constFind(windowId);
    if (registration == m_registrations.cend()) {
        service.clear();
        menuObjectPath = QDBusObjectPath(QStringLiteral("/"));
        return;
    }
    service = registration->service;
    menuObjectPath = registration->path;
}

void GlobalMenuBridge::refreshMenus()
{
    const quint64 generation = ++m_menuRequestGeneration;
    const Registration *registration = activeRegistration();
    if (!registration) {
        if (!m_menus.isEmpty()) {
            m_menus.clear();
            Q_EMIT menusChanged();
        }
        return;
    }

    QDBusMessage layoutRequest = QDBusMessage::createMethodCall(
        registration->service,
        registration->path.path(),
        QStringLiteral("com.canonical.dbusmenu"),
        QStringLiteral("GetLayout"));
    layoutRequest.setArguments({0,
                                2,
                                QStringList{QStringLiteral("label"),
                                            QStringLiteral("enabled"),
                                            QStringLiteral("visible"),
                                            QStringLiteral("type")}});
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(layoutRequest),
        this);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation, watcher]() {
        QVariantList menus;
        const QDBusMessage reply = watcher->reply();
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= 2) {
            const QDBusArgument layout = qvariant_cast<QDBusArgument>(reply.arguments().at(1));
            if (layout.currentType() == QDBusArgument::StructureType) {
                const QVariantMap root = readMenuNode(layout);
                const QVariantList candidates = root.value(QStringLiteral("children")).toList();
                for (const QVariant &candidate : candidates) {
                    const QVariantMap item = candidate.toMap();
                    if (item.value(QStringLiteral("visible"), true).toBool()
                        && !item.value(QStringLiteral("label")).toString().isEmpty()) {
                        menus.append(item);
                    }
                }
            }
        }
        watcher->deleteLater();
        if (generation == m_menuRequestGeneration && menus != m_menus) {
            m_menus = menus;
            Q_EMIT menusChanged();
        }
    });
}

void GlobalMenuBridge::activateMenuItem(int itemId)
{
    if (itemId < 0) {
        Q_EMIT sessionActionRequested(itemId);
        closeMenu();
        return;
    }
    const Registration *registration = activeRegistration();
    if (!registration) {
        return;
    }
    QDBusMessage eventRequest = QDBusMessage::createMethodCall(
        registration->service,
        registration->path.path(),
        QStringLiteral("com.canonical.dbusmenu"),
        QStringLiteral("Event"));
    eventRequest.setArguments({itemId,
                               QStringLiteral("clicked"),
                               QVariant::fromValue(QDBusVariant(QVariant(0))),
                               static_cast<uint>(QDateTime::currentMSecsSinceEpoch())});
    QDBusConnection::sessionBus().asyncCall(eventRequest);
    closeMenu();
}

void GlobalMenuBridge::openMenu(const QVariantMap &menu, int screenX)
{
    QVariantList items;
    for (const QVariant &entry : menu.value(QStringLiteral("children")).toList()) {
        const QVariantMap item = entry.toMap();
        if (item.value(QStringLiteral("visible"), true).toBool()
            && !item.value(QStringLiteral("label")).toString().isEmpty()) {
            items.append(item);
        }
    }
    if (items.isEmpty()) {
        closeMenu();
        return;
    }
    if (items != m_menuItems) {
        m_menuItems = items;
        Q_EMIT menuItemsChanged();
    }
    Q_EMIT menuRequested(screenX, items.size());
}

void GlobalMenuBridge::openSessionMenu(int screenX)
{
    m_menuItems = {
        QVariantMap{{QStringLiteral("id"), -1},
                    {QStringLiteral("label"), QStringLiteral("Log out")},
                    {QStringLiteral("enabled"), true}},
        QVariantMap{{QStringLiteral("id"), -2},
                    {QStringLiteral("label"), QStringLiteral("Power off")},
                    {QStringLiteral("enabled"), true}},
    };
    Q_EMIT menuItemsChanged();
    Q_EMIT menuRequested(screenX, m_menuItems.size());
}

void GlobalMenuBridge::closeMenu()
{
    Q_EMIT menuCloseRequested();
}

ShellController::ShellController(QObject *parent)
    : QObject(parent)
{
    discoverApplications();
    loadPinnedApplications();
    refreshRuntimeState();
}

QVariantList ShellController::applications() const
{
    return m_applications;
}

QVariantList ShellController::pinnedApplications() const
{
    return m_pinnedApplications;
}

QString ShellController::activeAppName() const
{
    return m_activeAppName;
}

QString ShellController::activeAppIcon() const
{
    return m_activeAppIcon;
}

quint32 ShellController::activeWindowId() const
{
    return m_activeWindowId;
}

quint32 ShellController::activeProcessId() const
{
    return m_activeProcessId;
}

QString ShellController::networkText() const
{
    return m_networkText;
}

QString ShellController::batteryText() const
{
    return m_batteryText;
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

void ShellController::launchApplication(const QVariantMap &application) const
{
    launch(application.value(QStringLiteral("exec")).toString());
}

bool ShellController::isPinned(const QString &desktopId) const
{
    return std::any_of(m_pinnedApplications.cbegin(), m_pinnedApplications.cend(), [&](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("desktopId")).toString() == desktopId;
    });
}

void ShellController::pinApplication(const QVariantMap &application)
{
    const QString desktopId = application.value(QStringLiteral("desktopId")).toString();
    if (desktopId.isEmpty() || isPinned(desktopId)) {
        return;
    }
    m_pinnedApplications.append(application);
    savePinnedApplications();
    Q_EMIT pinnedApplicationsChanged();
}

void ShellController::pinDesktopId(const QString &desktopId)
{
    const QVariantMap application = applicationForId(desktopId);
    if (!application.isEmpty()) {
        pinApplication(application);
    }
}

void ShellController::unpinApplication(const QString &desktopId)
{
    for (qsizetype index = 0; index < m_pinnedApplications.size(); ++index) {
        if (m_pinnedApplications.at(index).toMap().value(QStringLiteral("desktopId")).toString() == desktopId) {
            m_pinnedApplications.removeAt(index);
            savePinnedApplications();
            Q_EMIT pinnedApplicationsChanged();
            return;
        }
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
            app.insert(QStringLiteral("desktopId"), desktopId);
            app.insert(QStringLiteral("name"), name);
            QString iconName = desktop.value(QStringLiteral("Icon")).toString();
            QStringList executableParts = QProcess::splitCommand(exec);
            const QString executableName = executableParts.isEmpty()
                ? QString()
                : QFileInfo(executableParts.constFirst()).fileName();
            if ((!QIcon::hasThemeIcon(iconName) || iconName == QStringLiteral("utilities-terminal"))
                && QIcon::hasThemeIcon(executableName)) {
                iconName = executableName;
            }
            app.insert(QStringLiteral("icon"), iconName);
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

QVariantMap ShellController::applicationForId(const QString &desktopIdOrAppId) const
{
    const QString needle = desktopIdOrAppId.trimmed();
    const QString normalized = needle.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)
        ? needle.left(needle.size() - 8)
        : needle;
    for (const QVariant &entry : m_applications) {
        const QVariantMap app = entry.toMap();
        const QString desktopId = app.value(QStringLiteral("desktopId")).toString();
        const QString desktopBase = desktopId.endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)
            ? desktopId.left(desktopId.size() - 8)
            : desktopId;
        if (desktopId.compare(needle, Qt::CaseInsensitive) == 0
            || desktopBase.compare(normalized, Qt::CaseInsensitive) == 0
            || app.value(QStringLiteral("search")).toString().contains(normalized, Qt::CaseInsensitive)) {
            return app;
        }
    }
    return {};
}

void ShellController::loadPinnedApplications()
{
    QSettings settings(QStringLiteral("RustDE"), QStringLiteral("RustDE Shell"));
    QStringList desktopIds = settings.value(QStringLiteral("dock/pinnedDesktopIds")).toStringList();
    if (!settings.value(QStringLiteral("dock/initialized"), false).toBool()) {
        for (const QString &preferred : {QStringLiteral("pcmanfm-qt"), QStringLiteral("dolphin"),
                                         QStringLiteral("falkon"), QStringLiteral("qterminal"),
                                         QStringLiteral("konsole")}) {
            const QVariantMap app = applicationForId(preferred);
            if (!app.isEmpty()) {
                const QString desktopId = app.value(QStringLiteral("desktopId")).toString();
                if (!desktopIds.contains(desktopId)) {
                    desktopIds.append(desktopId);
                }
            }
        }
        settings.setValue(QStringLiteral("dock/initialized"), true);
        settings.setValue(QStringLiteral("dock/pinnedDesktopIds"), desktopIds);
    }
    for (const QString &desktopId : desktopIds) {
        const QVariantMap app = applicationForId(desktopId);
        if (!app.isEmpty()) {
            m_pinnedApplications.append(app);
        }
    }
}

void ShellController::savePinnedApplications() const
{
    QStringList desktopIds;
    for (const QVariant &entry : m_pinnedApplications) {
        desktopIds.append(entry.toMap().value(QStringLiteral("desktopId")).toString());
    }
    QSettings settings(QStringLiteral("RustDE"), QStringLiteral("RustDE Shell"));
    settings.setValue(QStringLiteral("dock/initialized"), true);
    settings.setValue(QStringLiteral("dock/pinnedDesktopIds"), desktopIds);
}

void ShellController::updateActiveWindow()
{
    const QString runtimeDirectory = qEnvironmentVariable("XDG_RUNTIME_DIR");
    QFile stateFile(QDir(runtimeDirectory).filePath(QStringLiteral("rustde-active-window")));
    if (!stateFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }
    const QList<QByteArray> fields = stateFile.readLine().trimmed().split('\t');
    if (fields.size() < 3) {
        return;
    }
    const QString title = QString::fromUtf8(fields.at(0));
    const QString appId = QString::fromUtf8(fields.at(1));
    bool validWindowId = false;
    const quint32 windowId = fields.at(2).toUInt(&validWindowId);
    bool validProcessId = false;
    const quint32 processId = fields.size() >= 4 ? fields.at(3).toUInt(&validProcessId) : 0;
    const QVariantMap application = applicationForId(appId);
    const QString appName = !application.isEmpty()
        ? application.value(QStringLiteral("name")).toString()
        : (!title.isEmpty() ? title : (!appId.isEmpty() ? appId : QStringLiteral("RustDE")));
    const QString icon = !application.isEmpty()
        ? application.value(QStringLiteral("icon")).toString()
        : QStringLiteral("application-x-executable");
    const quint32 resolvedWindowId = validWindowId ? windowId : 0;
    const quint32 resolvedProcessId = validProcessId ? processId : 0;
    if (appName != m_activeAppName || icon != m_activeAppIcon || resolvedWindowId != m_activeWindowId
        || resolvedProcessId != m_activeProcessId) {
        m_activeAppName = appName;
        m_activeAppIcon = icon;
        m_activeWindowId = resolvedWindowId;
        m_activeProcessId = resolvedProcessId;
        Q_EMIT activeWindowChanged();
    }
}

void ShellController::updateSystemStatus()
{
    QString network;
    const QDir interfaces(QStringLiteral("/sys/class/net"));
    for (const QString &name : interfaces.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!QFileInfo(interfaces.filePath(name + QStringLiteral("/wireless"))).isDir()) {
            continue;
        }
        QFile state(interfaces.filePath(name + QStringLiteral("/operstate")));
        if (state.open(QIODevice::ReadOnly | QIODevice::Text)) {
            network = state.readAll().trimmed() == QByteArrayLiteral("up")
                ? QStringLiteral("Wi-Fi")
                : QStringLiteral("Wi-Fi off");
        }
        break;
    }

    QString battery;
    const QDir power(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : power.entryList({QStringLiteral("BAT*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile capacity(power.filePath(name + QStringLiteral("/capacity")));
        if (capacity.open(QIODevice::ReadOnly | QIODevice::Text)) {
            battery = QString::fromLatin1(capacity.readAll().trimmed()) + QLatin1Char('%');
        }
        break;
    }

    if (network != m_networkText || battery != m_batteryText) {
        m_networkText = network;
        m_batteryText = battery;
        Q_EMIT systemStatusChanged();
    }
}

void ShellController::refreshRuntimeState()
{
    updateActiveWindow();
    updateSystemStatus();
}

int rustde_qt_main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("RustDE Shell"));
    QGuiApplication::setOrganizationName(QStringLiteral("RustDE"));
    QStringList iconSearchPaths = QIcon::themeSearchPaths();
    if (!iconSearchPaths.contains(QStringLiteral("/usr/share/icons"))) {
        iconSearchPaths.append(QStringLiteral("/usr/share/icons"));
        QIcon::setThemeSearchPaths(iconSearchPaths);
    }
    if (QIcon::themeName().isEmpty()) {
        for (const QString &theme : {QStringLiteral("breeze-dark"), QStringLiteral("Papirus-Dark"),
                                     QStringLiteral("breeze"), QStringLiteral("Adwaita"),
                                     QStringLiteral("hicolor")}) {
            QIcon::setThemeName(theme);
            if (QIcon::hasThemeIcon(QStringLiteral("view-grid-symbolic"))) {
                break;
            }
        }
    }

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
    GlobalMenuBridge globalMenu;
    QDBusConnection sessionBus = QDBusConnection::sessionBus();
    if (sessionBus.isConnected()) {
        if (!sessionBus.registerService(QStringLiteral("com.canonical.AppMenu.Registrar"))) {
            qWarning("RustDE could not own the global-menu registrar: %s",
                     qPrintable(sessionBus.lastError().message()));
        } else if (!sessionBus.registerObject(QStringLiteral("/com/canonical/AppMenu/Registrar"),
                                              &globalMenu,
                                              QDBusConnection::ExportAllSlots
                                                  | QDBusConnection::ExportAllSignals
                                                  | QDBusConnection::ExportAllProperties)) {
            qWarning("RustDE could not export the global-menu registrar: %s",
                     qPrintable(sessionBus.lastError().message()));
        }
    }
    QObject::connect(&controller, &ShellController::activeWindowChanged, &globalMenu, [&]() {
        globalMenu.setActiveWindow(controller.activeWindowId());
        globalMenu.setActiveProcess(controller.activeProcessId());
        globalMenu.closeMenu();
    });
    QObject::connect(&globalMenu, &GlobalMenuBridge::sessionActionRequested, &controller,
                     [&controller](int actionId) {
        if (actionId == -1) {
            controller.logout();
        } else if (actionId == -2) {
            controller.powerOff();
        }
    });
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
    engine.rootContext()->setContextProperty(QStringLiteral("globalMenu"), &globalMenu);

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
    QQuickView appMenu(&engine, nullptr);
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
    configureWindow(appMenu,
                    "rustde-app-menu",
                    LayerWindow::LayerOverlay,
                    LayerWindow::Anchors{LayerWindow::AnchorTop, LayerWindow::AnchorLeft},
                    0,
                    LayerWindow::KeyboardInteractivityOnDemand);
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
        || !installContent(appMenu, "appmenu")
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
    const auto resizeDock = [&dock, &controller, &screenSize]() {
        const int desiredWidth = 104 + controller.pinnedApplications().size() * 71;
        dock.resize(std::min(std::max(250, desiredWidth), screenSize.width() - 32), 82);
    };
    resizeDock();
    QObject::connect(&controller, &ShellController::pinnedApplicationsChanged, &dock, resizeDock);

    appMenu.setTitle(QStringLiteral("Application Menu"));
    appMenu.setColor(Qt::transparent);
    appMenu.setFlags(Qt::FramelessWindowHint);
    appMenu.resize(292, 200);
    QObject::connect(&globalMenu, &GlobalMenuBridge::menuRequested, &appMenu,
                     [&appMenu, &screenSize](int screenX, int itemCount) {
        const int width = 292;
        const int left = std::clamp(screenX, 8, std::max(8, screenSize.width() - width - 8));
        const int height = std::min(16 + itemCount * 36, screenSize.height() - panelHeight - 16);
        LayerWindow::get(&appMenu)->setMargins(QMargins(left, panelHeight + 2, 0, 0));
        appMenu.resize(width, height);
        appMenu.show();
        appMenu.raise();
    });
    QObject::connect(&globalMenu, &GlobalMenuBridge::menuCloseRequested, &appMenu, [&appMenu]() {
        appMenu.hide();
    });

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

    QTimer runtimeTimer;
    runtimeTimer.setInterval(750);
    QObject::connect(&runtimeTimer, &QTimer::timeout, &controller, &ShellController::refreshRuntimeState);
    runtimeTimer.start();

    wallpaper.show();
    panel.show();
    dock.show();

    return application.exec();
}
