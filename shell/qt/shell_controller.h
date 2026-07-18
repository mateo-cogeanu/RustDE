#pragma once

#include <QObject>
#include <QVariantList>

class ShellController final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList applications READ applications CONSTANT)

public:
    explicit ShellController(QObject *parent = nullptr);

    QVariantList applications() const;

    Q_INVOKABLE QVariantList filteredApplications(const QString &query) const;
    Q_INVOKABLE void launch(const QString &command) const;
    Q_INVOKABLE void openHome() const;
    Q_INVOKABLE void openBrowser() const;
    Q_INVOKABLE void openTerminal() const;
    Q_INVOKABLE void toggleLauncherWindow();
    Q_INVOKABLE void logout() const;
    Q_INVOKABLE void powerOff() const;

Q_SIGNALS:
    void toggleLauncher();

private:
    QVariantList m_applications;

    void discoverApplications();
    bool launchMatching(const QStringList &needles) const;
};

extern "C" int rustde_qt_main(int argc, char **argv);
