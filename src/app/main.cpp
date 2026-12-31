/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 * Copyright (C) 2024 Jan Grulich <jgrulichredhat.com>
 * Copyright (C) 2016 Martin Bříza <mbriza@redhat.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <cstdlib>

#include <QApplication>
#include <QFileInfo>
#include <QHash>
#include <QLibraryInfo>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QStyleHints>
#include <QTranslator>
#ifdef Q_OS_LINUX
#include <QGuiApplication>
#endif

#include "crashhandler.h"
#include "drivemanager.h"
#include "portalfiledialog.h"
#include "releasemanager.h"
#include "themehelper.h"

#ifdef Q_OS_LINUX
namespace
{

// why: asking for a platform theme Qt doesn't have installed makes Qt warn
// and fall back anyway; check first so we only set a value we can honour.
bool platformThemeAvailable(const QString &name)
{
    static const QHash<QString, QStringList> pluginNames = {
        {QStringLiteral("gtk3"), {QStringLiteral("libqgtk3.so")}},
        {QStringLiteral("gtk4"), {QStringLiteral("libqgtk4.so")}},
        {QStringLiteral("xdgdesktopportal"), {QStringLiteral("libqxdgdesktopportal.so")}},
        {QStringLiteral("kde"), {QStringLiteral("KDEPlasmaPlatformTheme6.so")}},
        {QStringLiteral("qt6ct"), {QStringLiteral("libqt6ct.so")}},
    };
    const QStringList candidates = pluginNames.value(name);
    if (candidates.isEmpty())
        return false;

    QStringList dirs;
    const QStringList libraryPaths = QCoreApplication::libraryPaths();
    for (const QString &p : libraryPaths)
        dirs << p + QStringLiteral("/platformthemes");
    dirs << QLibraryInfo::path(QLibraryInfo::PluginsPath) + QStringLiteral("/platformthemes");
    dirs.removeDuplicates();

    for (const QString &dir : dirs) {
        for (const QString &file : candidates) {
            if (QFileInfo::exists(dir + QLatin1Char('/') + file))
                return true;
        }
    }
    return false;
}

} // namespace
#endif

int main(int argc, char **argv)
{
    MessageHandler::install();
    CrashHandler::install();

#ifdef __linux
    // Detect desktop environment for optimal configuration
    const QString desktopEnv = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toUpper();
    const QString sessionType = qEnvironmentVariable("XDG_SESSION_TYPE").toLower();
    const bool isCinnamon = desktopEnv.contains("CINNAMON");
    const bool inFlatpak = ThemeHelper::detectFlatpak();
    const bool inSnap = qEnvironmentVariableIsSet("SNAP");

    // why: never clobber a theme override the user (or `flatpak override
    // --env=QT_QPA_PLATFORMTHEME=...`) already set. Only choose a default
    // when it is empty. Inside Flatpak/Snap the XDG settings portal is the
    // sanctioned channel to the host theme; on GTK desktops (Cinnamon, GNOME,
    // XFCE, MATE, Budgie, ...) the gtk3 platform theme hands Qt the real GTK
    // palette, fonts and dark/light state. KDE/LXQt keep their native theme.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) {
        QString preferred;
        if (inFlatpak || inSnap) {
            preferred = QStringLiteral("xdgdesktopportal");
            if (!platformThemeAvailable(preferred))
                preferred = QStringLiteral("gtk3");
        } else if (desktopEnv.contains("KDE") || desktopEnv.contains("LXQT")) {
            preferred = QStringLiteral("kde");
        } else {
            preferred = QStringLiteral("gtk3");
        }

        if (platformThemeAvailable(preferred)) {
            qputenv("QT_QPA_PLATFORMTHEME", preferred.toUtf8());
            qInfo().noquote() << "[Sprungles] QT_QPA_PLATFORMTHEME=" + preferred << "enabled for native theming";
        } else {
            qInfo().noquote() << "[Sprungles] No platform theme plugin for" << preferred << "- using GTK CSS palette fallback";
        }
    } else {
        qInfo().noquote() << "[Sprungles] Keeping user override QT_QPA_PLATFORMTHEME=" << qEnvironmentVariable("QT_QPA_PLATFORMTHEME");
    }

    // Wayland support for Cinnamon on Wayland sessions
    if (sessionType == "wayland") {
        if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", "wayland;xcb");
        }
    }

    // Use threaded renderer for smoother animations on modern hardware
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP")) {
        if (isCinnamon) {
            // Cinnamon's Muffin compositor works well with threaded rendering
            qputenv("QSG_RENDER_LOOP", "threaded");
        }
    }

    // Force Qt Quick to use the RHI backend (hardware-accelerated) when possible
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) {
        qputenv("QT_QUICK_BACKEND", "rhi");
    }

    // Log system info for debugging
    qInfo().noquote() << "[Sprungles] Desktop integration:" << (isCinnamon ? "Cinnamon" : desktopEnv);
    qInfo().noquote() << "[Sprungles] Session type:" << sessionType;
#endif

    // Respect system dark mode preference via GTK3 theme integration

    QApplication::setOrganizationDomain("acreetionos.org");
    QApplication::setOrganizationName("acreetionos.org");
    QApplication::setApplicationName("AcreetionMediaWriter");

    QApplication app(argc, argv);
    const int parseResult = options.parse(app.arguments());
    if (parseResult >= 0) {
        return parseResult;
    }

    mDebug() << "Application constructed";

    QTranslator translator;
    QLocale locale(QLocale::system().language(), QLocale::system().script(), QLocale::system().territory());
    if (translator.load(locale, QLatin1String(), QLatin1String(), ":/translations")) {
        mDebug() << "Localization " << locale;
        app.installTranslator(&translator);
    }

    QGuiApplication::setDesktopFileName("org.acreetionos.MediaWriter");

    // why: resolve the system theme once and share it with both Qt Widgets
    // (palette) and QML (context property) so every layer matches GTK.
    ThemeHelper *themeHelper = new ThemeHelper(&app);
    themeHelper->applyToApplication();
    mDebug() << "System theme:" << themeHelper->source() << (themeHelper->isDark() ? "(dark)" : "(light)");

    mDebug() << "Injecting QML context properties";
    QQmlApplicationEngine engine;

    engine.rootContext()->setContextProperty("systemTheme", themeHelper);
    engine.rootContext()->setContextProperty("downloadManager", DownloadManager::instance());
    engine.rootContext()->setContextProperty("drives", DriveManager::instance());
    engine.rootContext()->setContextProperty("portalFileDialog", new PortalFileDialog(&app));
    engine.rootContext()->setContextProperty("mediawriterVersion", MEDIAWRITER_VERSION);
    engine.rootContext()->setContextProperty("releases", new ReleaseManager());

    mDebug() << "Loading the QML source code";

    engine.load(QUrl(QStringLiteral("qrc:/qml/main.qml")));

    mDebug() << "Starting the application";
    int status = app.exec();
    mDebug() << "Quitting with status" << status;

    return status;
}
