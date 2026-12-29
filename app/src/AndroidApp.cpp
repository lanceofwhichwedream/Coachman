// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AndroidApp.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {
AndroidApp parseLauncher(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return AndroidApp();
    AndroidApp app;
    bool entry = false;
    const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1Char('[')))
            entry = line == QLatin1String("[Desktop Entry]");
        const int eq = line.indexOf(QLatin1Char('='));
        if (!entry || eq < 0)
            continue;
        const QString key = line.left(eq).trimmed(), value = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Exec"))
            app.exec = value;
        else if (key == QLatin1String("Name"))
            app.name = value;
        else if (key == QLatin1String("X-apkd-packageName"))
            app.package = value;
    }
    if (app.installed())
        app.exec.remove(QRegularExpression(QStringLiteral("\\s%[a-zA-Z]\\b"))); // places for files to open
    return app;
}
} // namespace

QStringList AndroidApp::launcherDirs()
{
    return {QDir::homePath() + QStringLiteral("/.local/share/applications"), QStringLiteral("/usr/share/applications")};
}

AndroidApp AndroidApp::find(const QString &package, const QStringList &dirs)
{
    if (package.isEmpty())
        return AndroidApp();
    for (const QString &dir : dirs) {
        const QStringList files = QDir(dir).entryList({QStringLiteral("apkd_launcher_*.desktop")}, QDir::Files);
        for (const QString &file : files) {
            const AndroidApp app = parseLauncher(dir + QLatin1Char('/') + file);
            if (app.package == package && app.installed())
                return app;
        }
    }
    return AndroidApp();
}

QVector<AndroidApp> AndroidApp::listAll(const QStringList &dirs)
{
    QVector<AndroidApp> out;
    QSet<QString> seen;
    for (const QString &dir : dirs) {
        const QStringList files = QDir(dir).entryList({QStringLiteral("apkd_launcher_*.desktop")}, QDir::Files);
        for (const QString &file : files) {
            const AndroidApp app = parseLauncher(dir + QLatin1Char('/') + file);
            if (!app.installed() || app.package.isEmpty() || seen.contains(app.package))
                continue;
            seen.insert(app.package);
            out.append(app);
        }
    }
    std::sort(out.begin(), out.end(), [](const AndroidApp &a, const AndroidApp &b) {
        const int cmp = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a.package < b.package;
    });
    return out;
}

bool AndroidApp::start() const
{
    return installed() && QProcess::startDetached(exec);
}
