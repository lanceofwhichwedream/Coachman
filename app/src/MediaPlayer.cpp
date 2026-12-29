// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MediaPlayer.h"

#include <QBuffer>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QFile>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace {
const QString kPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString kRootIf = QStringLiteral("org.mpris.MediaPlayer2");
const QString kPlayerIf = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString kPropsIf = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kAndroid = QStringLiteral("AppSupport.");
constexpr int kOpenMs = 60000; // AppSupport itself may have to start first
constexpr qint64 kMaxArtBytes = 8 * 1024 * 1024;

QVariantMap toMap(const QVariant &v)
{
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QVariantMap map;
        v.value<QDBusArgument>() >> map;
        return map;
    }
    return v.toMap();
}

QString toText(const QVariant &v) // a string or a list of them
{
    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QStringList list;
        v.value<QDBusArgument>() >> list;
        return list.join(QStringLiteral(", "));
    }
    return v.type() == QVariant::StringList ? v.toStringList().join(QStringLiteral(", ")) : v.toString();
}

// Reads the picture no larger than the car can use.
QImage readArt(QIODevice *device)
{
    QImageReader reader(device);
    const QSize size = reader.size();
    if (size.width() > 600 || size.height() > 600)
        reader.setScaledSize(size.scaled(600, 600, Qt::KeepAspectRatio));
    return reader.read();
}
} // namespace

MediaPlayer::MediaPlayer(const QDBusConnection &bus, QNetworkAccessManager *net, const QString &preferredPackage,
                         QObject *parent)
    : QObject(parent), m_bus(bus), m_net(net), m_package(preferredPackage)
{
    findPreferred();
    m_bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                  QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"), this,
                  SLOT(onOwnerChanged(QString, QString, QString)));
    // Without a service name, these match every player; servicesOfSender() tells which.
    m_bus.connect(QString(), kPath, kPropsIf, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    m_bus.connect(QString(), kPath, kPlayerIf, QStringLiteral("Seeked"), this, SLOT(onSeeked(qlonglong)));

    if (!m_bus.isConnected())
        return;
    const QStringList names = m_bus.interface()->registeredServiceNames();
    for (const QString &name : names)
        if (name.startsWith(kPrefix))
            add(name, m_bus.interface()->serviceOwner(name));
}

void MediaPlayer::setLauncherDirs(const QStringList &dirs)
{
    m_launcherDirs = dirs;
    findPreferred();
}

void MediaPlayer::setPreferredPackage(const QString &package)
{
    if (package == m_package)
        return;
    m_package = package;
    m_opening = false;
    m_openingPackage.clear();
    findPreferred();
    choose();
}

void MediaPlayer::setMusicApps(const QStringList &packages)
{
    if (packages == m_musicApps)
        return;
    m_musicApps = packages;
    publish();
}

QVariantList MediaPlayer::activePlayers() const
{
    QStringList services = m_players.keys();
    std::sort(services.begin(), services.end(), [this](const QString &a, const QString &b) {
        const int cmp = QString::compare(m_players[a].identity, m_players[b].identity, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a < b;
    });
    QVariantList out;
    for (const QString &service : services) {
        const Player &p = m_players[service];
        QVariantMap item;
        item.insert(QStringLiteral("service"), service);
        item.insert(QStringLiteral("identity"), p.identity);
        item.insert(QStringLiteral("playing"), p.props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing"));
        item.insert(QStringLiteral("current"), service == m_current);
        out.append(item);
    }
    return out;
}

void MediaPlayer::selectService(const QString &service)
{
    if (service.isEmpty() || !m_players.contains(service)) {
        m_selected.clear();
    } else {
        m_selected = service;
    }
    choose();
    emit playersChanged();
}

bool MediaPlayer::matchesNative(const QString &service, const Player &p, const QString &desktopBase,
                                const QString &appName) const
{
    if (service.startsWith(kPrefix + kAndroid))
        return false;
    const auto norm = [](QString s) {
        if (s.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
            s.chop(8);
        return s;
    };
    const QString base = norm(desktopBase);
    if (!p.desktopEntry.isEmpty())
        return norm(p.desktopEntry).compare(base, Qt::CaseInsensitive) == 0;
    QString suffix = service.mid(kPrefix.size());
    const int inst = suffix.indexOf(QLatin1String(".instance"));
    if (inst > 0)
        suffix = suffix.left(inst);
    if (suffix.compare(base, Qt::CaseInsensitive) == 0)
        return true;
    if (base.startsWith(QLatin1String("harbour-"), Qt::CaseInsensitive)
        && suffix.compare(base.mid(8), Qt::CaseInsensitive) == 0)
        return true;
    return !appName.isEmpty() && p.identity.compare(appName, Qt::CaseInsensitive) == 0;
}

void MediaPlayer::activateChoice(const QString &id)
{
    if (id.isEmpty())
        return;
    const auto pauseOthers = [this](const QString &keep) {
        m_pausedServices.clear();
        for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
            if (it.key() == keep)
                continue;
            if (it.value().props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing"))
                call(it.key(), QStringLiteral("Pause"));
        }
    };
    if (id.startsWith(QLatin1String("pkg:"))) {
        const QString pkg = id.mid(4);
        QString service;
        if (pkg.startsWith(QLatin1String("desktop:"))) {
            const QString base = pkg.mid(8);
            const AndroidApp app = AndroidApp::find(pkg, m_launcherDirs);
            for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
                if (matchesNative(it.key(), it.value(), base, app.name)) {
                    service = it.key();
                    break;
                }
            }
        } else {
            service = kPrefix + kAndroid + pkg;
        }
        if (!service.isEmpty() && m_players.contains(service)) {
            m_opening = false;
            m_openingPackage.clear();
            if (service != m_current) {
                pauseOthers(service);
                m_selected = service;
                choose();
                emit playersChanged();
            } else {
                publish();
            }
            if (!m_shown.playing)
                call(service, QStringLiteral("Play"));
            return;
        }
        pauseOthers(QString());
        m_selected = pkg.startsWith(QLatin1String("desktop:")) ? QString() : service;
        openPackage(pkg);
        return;
    }
    if (!m_players.contains(id))
        return;
    m_opening = false;
    m_openingPackage.clear();
    if (id != m_current) {
        pauseOthers(id);
        m_selected = id;
        choose();
        emit playersChanged();
    } else {
        publish();
    }
    if (!m_shown.playing)
        call(id, QStringLiteral("Play"));
}

void MediaPlayer::nextPlayer()
{
    if (m_players.size() < 2)
        return;
    QStringList services = m_players.keys();
    std::sort(services.begin(), services.end(), [this](const QString &a, const QString &b) {
        const int cmp = QString::compare(m_players[a].identity, m_players[b].identity, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a < b;
    });
    const int idx = services.indexOf(m_current);
    selectService(services.at((idx + 1) % services.size()));
}

void MediaPlayer::findPreferred()
{
    m_preferred = m_package.isEmpty() ? AndroidApp() : AndroidApp::find(m_package, m_launcherDirs);
    publish();
}

void MediaPlayer::onOwnerChanged(const QString &name, const QString &, const QString &after)
{
    if (!name.startsWith(kPrefix))
        return;
    remove(name);
    if (!after.isEmpty())
        add(name, after);
}

void MediaPlayer::add(const QString &service, const QString &owner)
{
    Player p;
    p.owner = owner;
    p.identity = service.mid(kPrefix.size());
    if (p.identity.startsWith(kAndroid)) {
        const AndroidApp app = AndroidApp::find(p.identity.mid(kAndroid.size()), m_launcherDirs);
        p.identity = app.name.isEmpty() ? p.identity.mid(kAndroid.size()) : app.name;
    }
    m_players.insert(service, p);
    if (m_opening && m_openingPackage.startsWith(QLatin1String("desktop:"))
        && matchesNative(service, p, m_openingPackage.mid(8), m_openingApp.name))
        m_selected = service;
    emit playersChanged();
    if (service.startsWith(kPrefix + kAndroid)) { // named by its launcher, as on the phone
        fetch(service);
        return;
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("GetAll"));
    msg << kRootIf;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> r = *w;
        if (r.isError() || !m_players.contains(service))
            return;
        const QVariantMap root = r.value();
        const QString identity = root.value(QStringLiteral("Identity")).toString();
        const QString desktopEntry = root.value(QStringLiteral("DesktopEntry")).toString();
        bool changedAny = false;
        if (!identity.isEmpty() && m_players[service].identity != identity) {
            m_players[service].identity = identity;
            changedAny = true;
        }
        if (!desktopEntry.isEmpty() && m_players[service].desktopEntry != desktopEntry) {
            m_players[service].desktopEntry = desktopEntry;
            changedAny = true;
        }
        if (m_opening && m_openingPackage.startsWith(QLatin1String("desktop:"))
            && matchesNative(service, m_players[service], m_openingPackage.mid(8), m_openingApp.name)) {
            m_selected = service;
            choose();
            playIfOpened();
        }
        if (changedAny) {
            emit playersChanged();
            publish();
        }
    });
    fetch(service);
}

void MediaPlayer::remove(const QString &service)
{
    if (m_players.remove(service)) {
        if (m_selected == service)
            m_selected.clear();
        choose();
        emit playersChanged();
    }
}

void MediaPlayer::fetch(const QString &service)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("GetAll"));
    msg << kPlayerIf;
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> r = *w;
        if (r.isError())
            emit logLine(QStringLiteral("Music: %1 does not answer: %2").arg(service, r.error().message()));
        else
            apply(service, r.value());
    });
}

QStringList MediaPlayer::servicesOfSender() const
{
    const QString owner = message().service();
    QStringList out;
    for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it)
        if (it->owner == owner)
            out.append(it.key());
    return out;
}

void MediaPlayer::onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &gone)
{
    const QStringList services = servicesOfSender();
    if (interface != kPlayerIf)
        return;
    // One program may speak for several players (Android ones, say): ask each what is new.
    // Do the same for properties said to have changed without the new value.
    if (services.size() > 1 || !gone.isEmpty())
        for (const QString &s : services)
            fetch(s);
    if (services.size() == 1)
        apply(services.first(), changed);
}

void MediaPlayer::onSeeked(qlonglong positionUs)
{
    const QStringList services = servicesOfSender();
    if (services.size() != 1) {
        refreshPosition();
        return;
    }
    m_players[services.first()].positionMs = positionUs / 1000;
    publish();
}

void MediaPlayer::apply(const QString &service, const QVariantMap &changed)
{
    const auto it = m_players.find(service);
    if (it == m_players.end())
        return;
    const QString before = toMap(it->props.value(QStringLiteral("Metadata"))).value(QStringLiteral("xesam:title")).toString();
    const bool wasPlaying = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
    for (auto c = changed.constBegin(); c != changed.constEnd(); ++c) {
        // Converted once: reading a QDBusArgument uses it up.
        it->props.insert(c.key(), c.key() == QLatin1String("Metadata") ? QVariant(toMap(c.value())) : c.value());
    }
    const QVariantMap meta = it->props.value(QStringLiteral("Metadata")).toMap();
    if (meta.value(QStringLiteral("xesam:title")).toString() != before)
        it->positionMs = -1;
    const bool playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
    if (playing && !wasPlaying)
        it->lastPlayed = ++m_order;
    choose();
    if (service == m_current)
        refreshPosition();
    playIfOpened();
}

void MediaPlayer::choose()
{
    QString best;
    if (!m_selected.isEmpty() && m_players.contains(m_selected)) {
        best = m_selected;
    } else {
        const QString preferred = m_package.isEmpty() ? QString() : kPrefix + kAndroid + m_package;
        bool bestPlaying = false;
        qint64 bestOrder = -1;
        for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
            const bool playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
            const qint64 order = !preferred.isEmpty() && it.key() == preferred ? m_order + 1 : it->lastPlayed;
            if (best.isEmpty() || (playing && !bestPlaying) || (playing == bestPlaying && order > bestOrder)) {
                best = it.key();
                bestPlaying = playing;
                bestOrder = order;
            }
        }
    }
    if (best != m_current) {
        m_current = best;
        emit logLine(best.isEmpty() ? QStringLiteral("Music: no player running")
                                    : QStringLiteral("Music: following %1").arg(m_players[best].identity));
        emit playersChanged();
        refreshPosition();
    }
    publish();
}

void MediaPlayer::publish()
{
    NowPlaying np;
    QString artUrl;
    np.player = (m_opening && !m_openingApp.name.isEmpty()) ? m_openingApp.name : m_preferred.name;
    np.canOpen = m_preferred.installed();
    np.opening = m_opening;
    np.playerCount = m_players.size();

    QStringList services = m_players.keys();
    std::sort(services.begin(), services.end(), [this](const QString &a, const QString &b) {
        const int cmp = QString::compare(m_players[a].identity, m_players[b].identity, Qt::CaseInsensitive);
        return cmp != 0 ? cmp < 0 : a < b;
    });
    QStringList seenPackages;
    for (const QString &service : services) {
        const Player &p = m_players[service];
        MusicChoice c;
        c.id = service;
        c.label = p.identity;
        c.active = (service == m_current);
        c.running = true;
        c.playing = p.props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
        np.choices.append(c);
        const QString androidPrefix = kPrefix + kAndroid;
        if (service.startsWith(androidPrefix))
            seenPackages.append(service.mid(androidPrefix.size()));
    }
    for (const QString &pkg : m_musicApps) {
        if (pkg.isEmpty() || seenPackages.contains(pkg))
            continue;
        const AndroidApp app = AndroidApp::find(pkg, m_launcherDirs);
        if (!app.installed())
            continue;
        if (pkg.startsWith(QLatin1String("desktop:"))) {
            const QString base = pkg.mid(8);
            bool alreadyRunning = false;
            for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
                if (matchesNative(it.key(), it.value(), base, app.name)) {
                    alreadyRunning = true;
                    break;
                }
            }
            if (alreadyRunning)
                continue;
        }
        seenPackages.append(pkg);
        MusicChoice c;
        c.id = QStringLiteral("pkg:") + pkg;
        c.label = app.name.isEmpty() ? pkg : app.name;
        c.active = (m_opening && m_openingPackage == pkg);
        c.running = false;
        c.playing = false;
        np.choices.append(c);
    }

    const auto it = m_players.constFind(m_current);
    if (it != m_players.constEnd()) {
        const QVariantMap meta = it->props.value(QStringLiteral("Metadata")).toMap();
        np.available = true;
        np.playing = it->props.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
        np.canNext = it->props.value(QStringLiteral("CanGoNext"), true).toBool();
        np.canPrevious = it->props.value(QStringLiteral("CanGoPrevious"), true).toBool();
        np.player = it->identity;
        np.title = toText(meta.value(QStringLiteral("xesam:title")));
        np.artist = toText(meta.value(QStringLiteral("xesam:artist")));
        if (np.artist.isEmpty())
            np.artist = toText(meta.value(QStringLiteral("xesam:albumArtist")));
        np.album = toText(meta.value(QStringLiteral("xesam:album")));
        np.lengthMs = qMax<qint64>(0, meta.value(QStringLiteral("mpris:length")).toLongLong() / 1000);
        np.positionMs = it->positionMs;
        artUrl = meta.value(QStringLiteral("mpris:artUrl")).toString();
    }
    if (np != m_shown) {
        m_shown = np;
        emit changed(np);
    }
    loadArt(artUrl, np.title);
}

void MediaPlayer::refreshPosition()
{
    if (m_current.isEmpty())
        return;
    const QString service = m_current;
    QDBusMessage msg = QDBusMessage::createMethodCall(service, kPath, kPropsIf, QStringLiteral("Get"));
    msg << kPlayerIf << QStringLiteral("Position");
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 3000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusVariant> r = *w;
        const auto it = m_players.find(service);
        if (r.isError() || it == m_players.end())
            return;
        const qint64 ms = r.value().variant().toLongLong() / 1000;
        // Some players leave it at 0 all the time: then it is unknown.
        it->positionMs = ms > 0 ? ms : -1;
        publish();
    });
}

void MediaPlayer::loadArtFile(const QString &path, int tries)
{
    QFile file(path);
    const QImage art = file.open(QIODevice::ReadOnly) ? readArt(&file) : QImage();
    emit artChanged(art);
    if (tries <= 0)
        return;
    // The title may arrive before its picture is written, and the file name may stay the same.
    const int request = m_artRequest;
    QTimer::singleShot(1000, this, [this, path, tries, request] {
        if (request == m_artRequest)
            loadArtFile(path, tries - 1);
    });
}

void MediaPlayer::loadArt(const QString &url, const QString &title)
{
    const QUrl u(url);
    const bool local = u.isLocalFile() || url.startsWith(QLatin1Char('/'));
    if (url == m_artUrl && (!local || title == m_artTitle))
        return;
    m_artUrl = url;
    m_artTitle = title;
    ++m_artRequest;
    if (local) {
        loadArtFile(u.isLocalFile() ? u.toLocalFile() : url, 2);
        return;
    }
    emit artChanged(QImage());
    if (!m_net || (u.scheme() != QLatin1String("https") && u.scheme() != QLatin1String("http")))
        return;
    QNetworkRequest req(u);
    req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxArtBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        if (url != m_artUrl || reply->error() != QNetworkReply::NoError)
            return; // another song by now, or no picture
        QByteArray data = reply->readAll();
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        const QImage art = readArt(&buffer);
        if (!art.isNull())
            emit artChanged(art);
    });
}

void MediaPlayer::call(const QString &method)
{
    call(m_current, method);
}

void MediaPlayer::call(const QString &service, const QString &method)
{
    if (service.isEmpty())
        return;
    auto *w = new QDBusPendingCallWatcher(
        m_bus.asyncCall(QDBusMessage::createMethodCall(service, kPath, kPlayerIf, method), 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, method](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError())
            emit logLine(QStringLiteral("Music: %1 failed: %2").arg(method, w->error().message()));
    });
}

void MediaPlayer::playPause()
{
    m_pausedServices.clear();
    if (m_current.isEmpty())
        open();
    else
        call(m_shown.playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
}

bool MediaPlayer::pause()
{
    m_pausedServices.clear();
    for (auto it = m_players.constBegin(); it != m_players.constEnd(); ++it) {
        if (it.value().props.value(QStringLiteral("PlaybackStatus")).toString() != QLatin1String("Playing"))
            continue;
        call(it.key(), QStringLiteral("Pause"));
        m_pausedServices.append(it.key());
    }
    return !m_pausedServices.isEmpty();
}

void MediaPlayer::play()
{
    if (!m_pausedServices.isEmpty()) {
        const QStringList toResume = m_pausedServices;
        m_pausedServices.clear();
        for (const QString &service : toResume) {
            const auto it = m_players.constFind(service);
            if (it != m_players.constEnd()
                && it.value().props.value(QStringLiteral("PlaybackStatus")).toString() != QLatin1String("Playing"))
                call(service, QStringLiteral("Play"));
        }
        return;
    }
    if (!m_shown.playing)
        call(QStringLiteral("Play"));
}

void MediaPlayer::open()
{
    openPackage(m_package);
}

void MediaPlayer::openPackage(const QString &package)
{
    if (package.isEmpty())
        return;
    if (m_opening && m_openingPackage == package)
        return;
    const AndroidApp app = (package == m_package)
                               ? (findPreferred(), m_preferred)
                               : AndroidApp::find(package, m_launcherDirs);
    if (!app.installed()) {
        emit logLine(QStringLiteral("Music: %1 is not installed").arg(package));
        return;
    }
    emit logLine(QStringLiteral("Music: opening %1").arg(app.name));
    if (!app.start()) {
        emit logLine(QStringLiteral("Music: could not run ") + app.exec);
        return;
    }
    m_opening = true;
    m_openingPackage = package;
    m_openingApp = app;
    m_openedAt.start();
    publish();
    const QString targetPkg = package;
    const QString targetName = app.name;
    QTimer::singleShot(kOpenMs, this, [this, targetPkg, targetName] {
        if (!m_opening || m_openingPackage != targetPkg || m_openedAt.elapsed() < kOpenMs - 1000)
            return;
        m_opening = false;
        m_openingPackage.clear();
        emit logLine(QStringLiteral("Music: %1 has nothing to play yet; choose a song on the phone").arg(targetName));
        publish();
    });
}

void MediaPlayer::playIfOpened()
{
    if (!m_opening || m_current.isEmpty())
        return;
    bool matched = false;
    if (m_openingPackage.startsWith(QLatin1String("desktop:"))) {
        const auto it = m_players.constFind(m_current);
        matched = (it != m_players.constEnd())
                  && matchesNative(m_current, it.value(), m_openingPackage.mid(8), m_openingApp.name);
    } else {
        matched = (m_current == kPrefix + kAndroid + m_openingPackage);
    }
    if (!matched)
        return;
    m_opening = false;
    m_openingPackage.clear();
    if (!m_shown.playing)
        call(QStringLiteral("Play"));
    publish();
}

void MediaPlayer::next()
{
    call(QStringLiteral("Next"));
}

void MediaPlayer::previous()
{
    call(QStringLiteral("Previous"));
}
