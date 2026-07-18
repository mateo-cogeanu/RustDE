#pragma once

#include <QDBusContext>
#include <QDBusObjectPath>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

class GlobalMenuBridge final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.canonical.AppMenu.Registrar")
    Q_PROPERTY(QVariantList menus READ menus NOTIFY menusChanged)
    Q_PROPERTY(QVariantList menuItems READ menuItems NOTIFY menuItemsChanged)
    Q_PROPERTY(QList<quint32> RegisteredWindows READ registeredWindows)

public:
    explicit GlobalMenuBridge(QObject *parent = nullptr);

    QVariantList menus() const;
    QVariantList menuItems() const;
    QList<quint32> registeredWindows() const;
    void setActiveWindow(quint32 windowId);
    void setActiveProcess(quint32 processId);

    Q_INVOKABLE void activateMenuItem(int itemId);
    Q_INVOKABLE void openMenu(const QVariantMap &menu, int screenX);
    Q_INVOKABLE void openSessionMenu(int screenX);
    Q_INVOKABLE void closeMenu();

public Q_SLOTS:
    void RegisterWindow(quint32 windowId, const QDBusObjectPath &menuObjectPath);
    void UnregisterWindow(quint32 windowId);
    void GetMenuForWindow(quint32 windowId, QString &service, QDBusObjectPath &menuObjectPath);
    void scheduleMenuRefresh();
    void refreshMenus();

Q_SIGNALS:
    void WindowRegistered(quint32 windowId, const QString &service, const QDBusObjectPath &menuObjectPath);
    void WindowUnregistered(quint32 windowId);
    void menusChanged();
    void menuItemsChanged();
    void menuRequested(int screenX, int itemCount);
    void menuCloseRequested();
    void sessionActionRequested(int actionId);

private:
    struct Registration {
        QString service;
        QDBusObjectPath path;
        quint32 processId = 0;
    };

    QHash<quint32, Registration> m_registrations;
    quint32 m_activeWindow = 0;
    quint32 m_activeProcess = 0;
    quint32 m_latestWindow = 0;
    quint64 m_menuRequestGeneration = 0;
    QVariantList m_menus;
    QVariantList m_menuItems;
    QTimer m_menuRefreshTimer;

    const Registration *activeRegistration() const;
};

class ShellController final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList applications READ applications CONSTANT)
    Q_PROPERTY(QVariantList pinnedApplications READ pinnedApplications NOTIFY pinnedApplicationsChanged)
    Q_PROPERTY(QString activeAppName READ activeAppName NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeAppIcon READ activeAppIcon NOTIFY activeWindowChanged)
    Q_PROPERTY(quint32 activeWindowId READ activeWindowId NOTIFY activeWindowChanged)
    Q_PROPERTY(QString networkText READ networkText NOTIFY systemStatusChanged)
    Q_PROPERTY(QString batteryText READ batteryText NOTIFY systemStatusChanged)

public:
    explicit ShellController(QObject *parent = nullptr);

    QVariantList applications() const;
    QVariantList pinnedApplications() const;
    QString activeAppName() const;
    QString activeAppIcon() const;
    quint32 activeWindowId() const;
    quint32 activeProcessId() const;
    QString networkText() const;
    QString batteryText() const;

    Q_INVOKABLE QVariantList filteredApplications(const QString &query) const;
    Q_INVOKABLE void launch(const QString &command) const;
    Q_INVOKABLE void launchApplication(const QVariantMap &application) const;
    Q_INVOKABLE void pinApplication(const QVariantMap &application);
    Q_INVOKABLE void pinDesktopId(const QString &desktopId);
    Q_INVOKABLE void unpinApplication(const QString &desktopId);
    Q_INVOKABLE bool isPinned(const QString &desktopId) const;
    Q_INVOKABLE void openHome() const;
    Q_INVOKABLE void openBrowser() const;
    Q_INVOKABLE void openTerminal() const;
    Q_INVOKABLE void toggleLauncherWindow();
    Q_INVOKABLE void logout() const;
    Q_INVOKABLE void powerOff() const;

    void refreshRuntimeState();

Q_SIGNALS:
    void toggleLauncher();
    void pinnedApplicationsChanged();
    void activeWindowChanged();
    void systemStatusChanged();

private:
    QVariantList m_applications;
    QVariantList m_pinnedApplications;
    QString m_activeAppName = QStringLiteral("RustDE");
    QString m_activeAppIcon = QStringLiteral("applications-system");
    quint32 m_activeWindowId = 0;
    quint32 m_activeProcessId = 0;
    QString m_networkText;
    QString m_batteryText;

    void discoverApplications();
    void loadPinnedApplications();
    void savePinnedApplications() const;
    void updateActiveWindow();
    void updateSystemStatus();
    QVariantMap applicationForId(const QString &desktopIdOrAppId) const;
    bool launchMatching(const QStringList &needles) const;
};

extern "C" int rustde_qt_main(int argc, char **argv);
