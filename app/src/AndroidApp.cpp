// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AndroidApp.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {
const QString kDesktopPrefix = QStringLiteral("desktop:");

AndroidApp parseLauncher(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return AndroidApp();
    AndroidApp app;
    QString type;
    bool hidden = false;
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
        else if (key == QLatin1String("Type"))
            type = value;
        else if ((key == QLatin1String("NoDisplay") || key == QLatin1String("Hidden"))
                 && value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
            hidden = true;
    }
    if (hidden || (!type.isEmpty() && type != QLatin1String("Application")))
        return AndroidApp();
    const QString fileName = QFileInfo(path).fileName();
    if (app.package.isEmpty()) {
        if (fileName.startsWith(QLatin1String("apkd_launcher_")) || !fileName.endsWith(QLatin1String(".desktop")))
            return AndroidApp();
        const QString base = fileName.left(fileName.size() - 8);
        if (base.isEmpty() || base == QLatin1String("harbour-coachman"))
            return AndroidApp();
        app.package = kDesktopPrefix + base;
        if (app.name.isEmpty())
            app.name = base;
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
    if (package.startsWith(kDesktopPrefix)) {
        const QString file = package.mid(kDesktopPrefix.size()) + QStringLiteral(".desktop");
        for (const QString &dir : dirs) {
            const QString path = dir + QLatin1Char('/') + file;
            if (!QFileInfo::exists(path))
                continue;
            const AndroidApp app = parseLauncher(path);
            return (app.package == package && app.installed()) ? app : AndroidApp();
        }
        return AndroidApp();
    }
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
    QSet<QString> seenFiles;
    QSet<QString> seenPackages;
    for (const QString &dir : dirs) {
        const QStringList files = QDir(dir).entryList({QStringLiteral("*.desktop")}, QDir::Files);
        for (const QString &file : files) {
            if (seenFiles.contains(file))
                continue;
            seenFiles.insert(file);
            const AndroidApp app = parseLauncher(dir + QLatin1Char('/') + file);
            if (!app.installed() || app.package.isEmpty() || app.name.isEmpty() || seenPackages.contains(app.package))
                continue;
            seenPackages.insert(app.package);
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
