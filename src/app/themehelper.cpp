/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#include "themehelper.h"
#include "utilities.h"

#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>

#include <functional>

#ifdef Q_OS_LINUX
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#endif

namespace
{

QString gtkConfigDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
}

QVariant readIniValue(const QString &iniFile, const QString &key)
{
    if (!QFileInfo::exists(iniFile))
        return QVariant();

    QSettings s(iniFile, QSettings::IniFormat);
    // GTK settings.ini keeps everything under [Settings]. QSettings exposes
    // that as the group "Settings"; older/odd files may drop the section.
    const QString grouped = QStringLiteral("Settings/") + key;
    if (s.contains(grouped))
        return s.value(grouped);
    if (s.contains(key))
        return s.value(key);
    return QVariant();
}

QStringList themeSearchRoots()
{
    QStringList roots;
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!dataHome.isEmpty())
        roots << dataHome + QStringLiteral("/themes");
    roots << QDir::homePath() + QStringLiteral("/.themes");
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString &d : dataDirs)
        roots << d + QStringLiteral("/themes");
    roots.removeDuplicates();
    return roots;
}

bool fileExists(const QString &path)
{
    return QFileInfo(path).isFile();
}

// Split "rgba(0,0,0,0.5)" style argument lists on commas that are not inside
// a nested function (alpha(rgba(...), x) needs this).
QStringList splitTopLevelArgs(const QString &s)
{
    QStringList out;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        if (c == QLatin1Char('('))
            ++depth;
        else if (c == QLatin1Char(')'))
            --depth;
        else if (c == QLatin1Char(',') && depth == 0) {
            out << s.mid(start, i - start);
            start = i + 1;
        }
    }
    out << s.mid(start);
    return out;
}

QColor parseCssColor(QString raw, const QHash<QString, QColor> &resolved);

// why: GTK themes define colours with their own mini-CSS syntax, including
// rgba() with 0..1 alpha and alpha(@name, n). QColor::fromString() does not
// cover those forms, so we parse the handful GTK actually uses.
QColor parseCssColor(QString value, const QHash<QString, QColor> &resolved)
{
    value = value.trimmed();
    if (value.isEmpty())
        return QColor();

    // Strip trailing "!important" / whitespace if present.
    value.remove(QRegularExpression(QStringLiteral("\\s*!important\\s*$")));

    if (value.startsWith(QLatin1Char('@'))) {
        const QString ref = value.mid(1).trimmed();
        return resolved.value(ref);
    }

    if (value.compare(QStringLiteral("transparent"), Qt::CaseInsensitive) == 0)
        return QColor(0, 0, 0, 0);

    if (value.startsWith(QLatin1Char('#'))) {
        const QString h = value.mid(1);
        if (h.size() == 3 || h.size() == 4) {
            bool ok = false;
            const int r = QString(h.at(0)).toInt(&ok, 16) * 17;
            const int g = QString(h.at(1)).toInt(&ok, 16) * 17;
            const int b = QString(h.at(2)).toInt(&ok, 16) * 17;
            const int a = h.size() == 4 ? QString(h.at(3)).toInt(&ok, 16) * 17 : 255;
            return ok ? QColor(r, g, b, a) : QColor();
        }
        if (h.size() == 6 || h.size() == 8) {
            bool ok = false;
            const int r = QString(h.mid(0, 2)).toInt(&ok, 16);
            if (!ok)
                return QColor();
            const int g = QString(h.mid(2, 2)).toInt(&ok, 16);
            const int b = QString(h.mid(4, 2)).toInt(&ok, 16);
            // CSS order is #RRGGBBAA, not Qt's #AARRGGBB.
            const int a = h.size() == 8 ? QString(h.mid(6, 2)).toInt(&ok, 16) : 255;
            return ok ? QColor(r, g, b, a) : QColor();
        }
        return QColor();
    }

    if (value.startsWith(QStringLiteral("rgb("), Qt::CaseInsensitive) || value.startsWith(QStringLiteral("rgba("), Qt::CaseInsensitive)) {
        const int open = value.indexOf(QLatin1Char('('));
        const int close = value.lastIndexOf(QLatin1Char(')'));
        if (open < 0 || close <= open)
            return QColor();
        const QStringList args = splitTopLevelArgs(value.mid(open + 1, close - open - 1));
        if (args.size() < 3)
            return QColor();
        double channels[3] = {0, 0, 0};
        for (int i = 0; i < 3; ++i) {
            QString a = args.at(i).trimmed();
            const bool percent = a.endsWith(QLatin1Char('%'));
            if (percent)
                a.chop(1);
            bool ok = false;
            const double v = a.toDouble(&ok);
            if (!ok)
                return QColor();
            channels[i] = percent ? v * 2.55 : v;
        }
        double alpha = 1.0;
        if (args.size() >= 4) {
            QString a = args.at(3).trimmed();
            const bool percent = a.endsWith(QLatin1Char('%'));
            if (percent)
                a.chop(1);
            bool ok = false;
            const double v = a.toDouble(&ok);
            if (!ok)
                return QColor();
            if (percent)
                alpha = v / 100.0;
            else if (v > 1.0)
                alpha = v / 255.0; // some themes write 0..255 alpha
            else
                alpha = v;
        }
        return QColor::fromRgbF(qBound(0.0, channels[0] / 255.0, 1.0), qBound(0.0, channels[1] / 255.0, 1.0), qBound(0.0, channels[2] / 255.0, 1.0), qBound(0.0, alpha, 1.0));
    }

    if (value.startsWith(QStringLiteral("alpha("), Qt::CaseInsensitive)) {
        const int open = value.indexOf(QLatin1Char('('));
        const int close = value.lastIndexOf(QLatin1Char(')'));
        if (open < 0 || close <= open)
            return QColor();
        const QStringList args = splitTopLevelArgs(value.mid(open + 1, close - open - 1));
        if (args.size() != 2)
            return QColor();
        QColor base = parseCssColor(args.at(0), resolved);
        if (!base.isValid())
            return QColor();
        bool ok = false;
        double opacity = args.at(1).trimmed().toDouble(&ok);
        if (!ok)
            return QColor();
        base.setAlphaF(qBound(0.0, base.alphaF() * opacity, 1.0));
        return base;
    }

    const QColor named = QColor::fromString(value);
    return named.isValid() ? named : QColor();
}

#ifdef Q_OS_LINUX
QVariant unwrapPortalValue(QVariant v)
{
    // Portal Read() wraps the value in one (sometimes two) variants.
    for (int i = 0; i < 4; ++i) {
        if (v.userType() != qMetaTypeId<QDBusVariant>())
            break;
        const QVariant next = v.value<QDBusVariant>().variant();
        if (next.userType() == v.userType())
            break;
        v = next;
    }
    return v;
}

QColor portalAccentFromVariant(const QVariant &v)
{
    if (!v.isValid())
        return QColor();

    auto fromTriplet = [](double r, double g, double b) {
        return QColor::fromRgbF(qBound(0.0, r, 1.0), qBound(0.0, g, 1.0), qBound(0.0, b, 1.0));
    };

    if (v.userType() == qMetaTypeId<QDBusArgument>()) {
        QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentType() == QDBusArgument::StructureType) {
            arg.beginStructure();
            double r = 0, g = 0, b = 0;
            arg >> r >> g >> b;
            arg.endStructure();
            return fromTriplet(r, g, b);
        } else if (arg.currentType() == QDBusArgument::ArrayType) {
            arg.beginArray();
            QList<double> values;
            while (!arg.atEnd()) {
                double d = 0;
                arg >> d;
                values << d;
            }
            arg.endArray();
            if (values.size() >= 3)
                return fromTriplet(values.at(0), values.at(1), values.at(2));
        }
    }

    if (v.userType() == QMetaType::QVariantList) {
        const QVariantList list = v.toList();
        if (list.size() >= 3)
            return fromTriplet(list.at(0).toDouble(), list.at(1).toDouble(), list.at(2).toDouble());
    }

    // Some portal versions serialise the tuple as a string.
    const QString s = v.toString();
    const QRegularExpression rx(QStringLiteral("\\(?\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*\\)?"));
    const auto m = rx.match(s);
    if (m.hasMatch())
        return fromTriplet(m.captured(1).toDouble(), m.captured(2).toDouble(), m.captured(3).toDouble());

    return QColor();
}

QVariant portalRead(const QString &nameSpace, const QString &key)
{
    if (!QDBusConnection::sessionBus().isConnected())
        return QVariant();

    QDBusMessage msg = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"), QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
    msg << nameSpace << key;

    // why: a short timeout and silent failure so startup is never blocked on
    // a portal that isn't running (non-sandbox, minimal sessions, tests).
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg, QDBus::Block, 250);
    if (reply.type() != QDBusMessage::ReplyMessage)
        return QVariant();
    return unwrapPortalValue(reply.arguments().value(0));
}
#endif

} // namespace

bool ThemeHelper::detectFlatpak()
{
    // why: flatpak-info lives at /.flatpak-info inside the sandbox and in
    // $XDG_RUNTIME_DIR on the host; also honour FLATPAK_ID so tests and
    // launchers that only set the env var behave the same.
    if (qEnvironmentVariableIsSet("FLATPAK_ID"))
        return true;
    if (QFileInfo::exists(QStringLiteral("/.flatpak-info")))
        return true;
    return !QStandardPaths::locate(QStandardPaths::RuntimeLocation, QStringLiteral("flatpak-info")).isEmpty();
}

ThemeHelper::ThemeHelper(QObject *parent)
    : QObject(parent)
{
    m_flatpak = detectFlatpak();
    m_snap = qEnvironmentVariableIsSet("SNAP");
    m_platformTheme = qEnvironmentVariable("QT_QPA_PLATFORMTHEME");

    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &ThemeHelper::scheduleRefresh);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &ThemeHelper::scheduleRefresh);

    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(200);
    connect(&m_refreshTimer, &QTimer::timeout, this, &ThemeHelper::refresh);

#ifdef Q_OS_LINUX
    QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.portal.Desktop"),
                                          QStringLiteral("/org/freedesktop/portal/desktop"),
                                          QStringLiteral("org.freedesktop.portal.Settings"),
                                          QStringLiteral("SettingChanged"),
                                          this,
                                          SLOT(onPortalSettingChanged(QString, QString, QDBusVariant)));
    refreshPortal();
#endif

    if (qApp) {
        qApp->installEventFilter(this);
        watchPath(gtkConfigDir() + QStringLiteral("/gtk-3.0"));
        watchPath(gtkConfigDir() + QStringLiteral("/gtk-4.0"));
    }

    refresh();
}

void ThemeHelper::watchPath(const QString &path)
{
    if (!m_watcher || path.isEmpty())
        return;
    if (!QFileInfo::exists(path))
        return;
    const QStringList normalized = m_watcher->directories() + m_watcher->files();
    if (!normalized.contains(path) && m_watcher->addPath(path))
        return;
}

bool ThemeHelper::eventFilter(QObject *watched, QEvent *event)
{
    Q_UNUSED(watched)
    if (m_applyingPalette)
        return false;

    switch (event->type()) {
    case QEvent::ApplicationPaletteChange:
    case QEvent::PaletteChange:
    case QEvent::ThemeChange:
    case QEvent::StyleChange:
    case QEvent::ApplicationFontChange:
        // why: Cinnamon toggles the GTK theme live; refresh on the signal Qt
        // already gives us rather than forcing the user to restart the app.
        scheduleRefresh();
        break;
    default:
        break;
    }
    return false;
}

void ThemeHelper::scheduleRefresh()
{
    if (!m_refreshTimer.isActive())
        m_refreshTimer.start();
}

#ifdef Q_OS_LINUX
void ThemeHelper::onPortalSettingChanged(const QString &nameSpace, const QString &key, const QDBusVariant &value)
{
    Q_UNUSED(value)
    if (nameSpace == QStringLiteral("org.freedesktop.appearance") && (key == QStringLiteral("color-scheme") || key == QStringLiteral("accent-color"))) {
        refreshPortal();
        scheduleRefresh();
    } else if (nameSpace == QStringLiteral("org.gnome.desktop.interface") && key == QStringLiteral("gtk-theme")) {
        refreshPortal();
        scheduleRefresh();
    }
}

void ThemeHelper::refreshPortal()
{
    // why: inside Flatpak the host's gtk.css is usually not readable (or not
    // mounted), so the Settings portal is the sanctioned way to learn the
    // user's theme name, dark/light preference and accent colour.
    const QVariant scheme = portalRead(QStringLiteral("org.freedesktop.appearance"), QStringLiteral("color-scheme"));
    if (scheme.isValid()) {
        const uint v = scheme.toUInt();
        if (v == 1)
            m_portalColorScheme = 1; // prefer dark
        else if (v == 2)
            m_portalColorScheme = 2; // prefer light
        else
            m_portalColorScheme = 0;
    }

    const QVariant accent = portalRead(QStringLiteral("org.freedesktop.appearance"), QStringLiteral("accent-color"));
    if (accent.isValid()) {
        const QColor c = portalAccentFromVariant(accent);
        if (c.isValid())
            m_portalAccent = c;
    }

    const QVariant gtkTheme = portalRead(QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("gtk-theme"));
    if (gtkTheme.isValid()) {
        const QString s = gtkTheme.toString().trimmed();
        if (!s.isEmpty())
            m_portalGtkTheme = s;
    }
}
#endif

void ThemeHelper::resolveThemeFiles(const QString &themeName)
{
    m_rawCssDefs.clear();
    m_cssColors.clear();

    QStringList files;

    // Resolve the theme directory from all standard locations, including the
    // read-only host mounts a Flatpak manifest can grant.
    QString themeDir;
    if (!themeName.isEmpty()) {
        const QStringList roots = themeSearchRoots();
        for (const QString &root : roots) {
            const QString candidate = root + QLatin1Char('/') + themeName;
            if (QFileInfo(candidate).isDir()) {
                themeDir = candidate;
                break;
            }
        }
    }

    if (!themeDir.isEmpty()) {
        auto addVariant = [&](const QString &subdir) {
            const QString dir = themeDir + QLatin1Char('/') + subdir;
            if (m_dark && fileExists(dir + QStringLiteral("/gtk-dark.css")))
                files << dir + QStringLiteral("/gtk-dark.css");
            else if (fileExists(dir + QStringLiteral("/gtk.css")))
                files << dir + QStringLiteral("/gtk.css");
        };
        // GTK4 first, GTK3 last: Cinnamon is a GTK3 desktop, so when the two
        // disagree the GTK3 palette is what the user actually sees.
        addVariant(QStringLiteral("gtk-4.0"));
        addVariant(QStringLiteral("gtk-3.0"));
        watchPath(themeDir + QStringLiteral("/gtk-3.0"));
        watchPath(themeDir + QStringLiteral("/gtk-4.0"));
    }

    const QString config = gtkConfigDir();
    if (fileExists(config + QStringLiteral("/gtk-4.0/gtk.css")))
        files << config + QStringLiteral("/gtk-4.0/gtk.css");
    if (fileExists(config + QStringLiteral("/gtk-3.0/gtk.css")))
        files << config + QStringLiteral("/gtk-3.0/gtk.css");

    // why: parse @import chains too (libadwaita themes split colours across
    // defaults-light/dark.css and base.css). Later files win, matching GTK's
    // user-overrides-theme cascade.
    QSet<QString> visited;

    std::function<void(const QString &, int)> parseFile = [&](const QString &path, int depth) {
        if (depth > 16)
            return;
        const QFileInfo info(path);
        if (!info.isFile() || info.size() > 8 * 1024 * 1024)
            return;
        const QString canonical = info.canonicalFilePath();
        if (visited.contains(canonical))
            return;
        visited.insert(canonical);
        watchPath(canonical);

        QFile f(canonical);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            return;
        const QString text = QString::fromUtf8(f.readAll());
        f.close();

        static const QRegularExpression rx(
            QStringLiteral("@import\\s+(?:url\\s*\\(\\s*)?[\"']?([^\"')\\s]+)[\"']?\\s*\\)?\\s*;"
                           "|@define-color\\s+([\\w-]+)\\s+([^;]+);"));
        // Newlines inside a value are legal; scan line-wise tokens joined so
        // the regex still sees the trailing semicolon.
        auto it = rx.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString importRef = m.captured(1).trimmed();
            if (!importRef.isEmpty()) {
                if (importRef.startsWith(QStringLiteral("resource://")))
                    continue; // GResource files aren't on disk; skip quietly.
                QString resolved;
                if (importRef.startsWith(QStringLiteral("file://")))
                    resolved = QUrl(importRef).toLocalFile();
                else if (QDir::isAbsolutePath(importRef))
                    resolved = importRef;
                else
                    resolved = info.absoluteDir().absoluteFilePath(importRef);
                parseFile(resolved, depth + 1);
            } else if (!m.captured(2).isEmpty()) {
                m_rawCssDefs.insert(m.captured(2).trimmed(), m.captured(3).trimmed());
            }
        }
    };

    for (const QString &file : files)
        parseFile(file, 0);

    // Resolve @name references and alpha(@name, x) chains. A few passes is
    // enough for every real theme; unreferenced leftovers stay invalid.
    for (int pass = 0; pass < 8; ++pass) {
        bool changed = false;
        for (auto it = m_rawCssDefs.constBegin(); it != m_rawCssDefs.constEnd(); ++it) {
            const QColor c = parseCssColor(it.value(), m_cssColors);
            if (!c.isValid())
                continue;
            const auto existing = m_cssColors.constFind(it.key());
            if (existing == m_cssColors.constEnd() || existing.value() != c) {
                m_cssColors.insert(it.key(), c);
                changed = true;
            }
        }
        if (!changed)
            break;
    }
}

void ThemeHelper::refresh()
{
    m_platformTheme = qEnvironmentVariable("QT_QPA_PLATFORMTHEME");

    const QString config = gtkConfigDir();
    const QString gtk3Ini = config + QStringLiteral("/gtk-3.0/settings.ini");
    const QString gtk4Ini = config + QStringLiteral("/gtk-4.0/settings.ini");

    // ── Theme name (env > GTK settings > portal) ──────────────────────
    QString themeName;
    bool themeVariantKnown = false;
    bool themeVariantDark = false;

    const QString gtkThemeEnv = qEnvironmentVariable("GTK_THEME").trimmed();
    if (!gtkThemeEnv.isEmpty()) {
        QString base = gtkThemeEnv;
        const int colon = base.indexOf(QLatin1Char(':'));
        if (colon >= 0) {
            const QString variant = base.mid(colon + 1).trimmed().toLower();
            base = base.left(colon);
            if (variant == QStringLiteral("dark")) {
                themeVariantKnown = true;
                themeVariantDark = true;
            } else if (variant == QStringLiteral("light")) {
                themeVariantKnown = true;
                themeVariantDark = false;
            }
        }
        themeName = base;
    }
    if (themeName.isEmpty())
        themeName = readIniValue(gtk3Ini, QStringLiteral("gtk-theme-name")).toString().trimmed();
    if (themeName.isEmpty())
        themeName = readIniValue(gtk4Ini, QStringLiteral("gtk-theme-name")).toString().trimmed();
    if (themeName.isEmpty())
        themeName = m_portalGtkTheme;

    const QVariant preferDark3 = readIniValue(gtk3Ini, QStringLiteral("gtk-application-prefer-dark-theme"));
    const QVariant preferDark4 = readIniValue(gtk4Ini, QStringLiteral("gtk-application-prefer-dark-theme"));
    const QVariant preferDark = preferDark3.isValid() ? preferDark3 : preferDark4;

    // ── Dark / light decision ─────────────────────────────────────────
    bool dark = false;
    bool darkKnown = false;

    if (themeVariantKnown) {
        dark = themeVariantDark;
        darkKnown = true;
    }
    if (!darkKnown && themeName.contains(QStringLiteral("dark"), Qt::CaseInsensitive)) {
        dark = true;
        darkKnown = true;
    }
    if (!darkKnown && m_portalColorScheme != 0) {
        dark = (m_portalColorScheme == 1);
        darkKnown = true;
    }
    if (!darkKnown) {
        const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
        if (scheme == Qt::ColorScheme::Dark) {
            dark = true;
            darkKnown = true;
        } else if (scheme == Qt::ColorScheme::Light) {
            dark = false;
            darkKnown = true;
        }
    }
    if (!darkKnown && preferDark.isValid()) {
        const QString v = preferDark.toString().trimmed().toLower();
        dark = (v == QStringLiteral("1") || v == QStringLiteral("true"));
        darkKnown = true;
    }

    QPalette palette = QGuiApplication::palette();

    if (!darkKnown) {
        const QColor w = palette.color(QPalette::Active, QPalette::Window);
        const double lum = 0.299 * w.redF() + 0.587 * w.greenF() + 0.114 * w.blueF();
        dark = lum < 0.5;
    }

    m_dark = dark;
    m_gtkTheme = themeName;

    resolveThemeFiles(themeName);

    auto cssColor = [&](std::initializer_list<const char *> names) -> QColor {
        for (const char *n : names) {
            const auto it = m_cssColors.constFind(QString::fromLatin1(n));
            if (it != m_cssColors.constEnd() && it->isValid())
                return it.value();
        }
        return QColor();
    };

    // ── Start from the active Qt palette (native theme or platform theme) ──
    m_window = palette.color(QPalette::Active, QPalette::Window);
    m_windowText = palette.color(QPalette::Active, QPalette::WindowText);
    m_base = palette.color(QPalette::Active, QPalette::Base);
    m_alternateBase = palette.color(QPalette::Active, QPalette::AlternateBase);
    m_text = palette.color(QPalette::Active, QPalette::Text);
    m_button = palette.color(QPalette::Active, QPalette::Button);
    m_buttonText = palette.color(QPalette::Active, QPalette::ButtonText);
    m_brightText = palette.color(QPalette::Active, QPalette::BrightText);
    m_highlight = palette.color(QPalette::Active, QPalette::Highlight);
    m_highlightedText = palette.color(QPalette::Active, QPalette::HighlightedText);
    m_mid = palette.color(QPalette::Active, QPalette::Mid);
    m_midlight = palette.color(QPalette::Active, QPalette::Midlight);
    m_light = palette.color(QPalette::Active, QPalette::Light);
    m_darkColor = palette.color(QPalette::Active, QPalette::Dark);
    m_shadow = palette.color(QPalette::Active, QPalette::Shadow);
    m_toolTipBase = palette.color(QPalette::Active, QPalette::ToolTipBase);
    m_toolTipText = palette.color(QPalette::Active, QPalette::ToolTipText);
    m_placeholderText = palette.color(QPalette::Active, QPalette::PlaceholderText);
    m_linkPalette = palette.color(QPalette::Active, QPalette::Link);

    // ── GTK CSS overrides (covers platform themes that don't read GTK) ──
    QColor c;
    if ((c = cssColor({"theme_bg_color", "bg_color", "window_bg_color"})).isValid())
        m_window = c;
    if ((c = cssColor({"theme_fg_color", "fg_color", "window_fg_color"})).isValid())
        m_windowText = c;
    if ((c = cssColor({"theme_base_color", "base_color", "view_bg_color"})).isValid())
        m_base = c;
    if ((c = cssColor({"theme_text_color", "text_color", "view_fg_color"})).isValid())
        m_text = c;

    const QColor cssAccent = cssColor({"theme_selected_bg_color", "selected_bg_color", "accent_bg_color", "accent_color"});
    const QColor cssSelectedFg = cssColor({"theme_selected_fg_color", "selected_fg_color", "accent_fg_color"});
    const QColor cssLink = cssColor({"link_color"});

    const QString platform = m_platformTheme.toLower();
    const bool realThemeBridge = platform == QStringLiteral("gtk3") || platform == QStringLiteral("gtk4") || platform == QStringLiteral("kde") || platform == QStringLiteral("qt6ct");

    m_accentFromSystem = cssAccent.isValid() || m_portalAccent.isValid() || realThemeBridge;

    if (cssAccent.isValid())
        m_highlight = cssAccent;
    else if (m_portalAccent.isValid())
        m_highlight = m_portalAccent;

    if (cssSelectedFg.isValid())
        m_highlightedText = cssSelectedFg;
    else if (m_accentFromSystem) {
        // Pick black/white for text on the accent based on luminance.
        const double lum = 0.299 * m_highlight.redF() + 0.587 * m_highlight.greenF() + 0.114 * m_highlight.blueF();
        m_highlightedText = lum > 0.6 ? QColor(Qt::black) : QColor(Qt::white);
    }

    m_link = cssLink.isValid() ? cssLink : (m_accentFromSystem ? m_highlight : m_linkPalette);

    const QColor cssSuccess = cssColor({"success_color"});
    const QColor cssWarning = cssColor({"warning_color"});
    const QColor cssError = cssColor({"error_color"});
    m_success = cssSuccess.isValid() ? cssSuccess : QColor(dark ? QStringLiteral("#2ecc71") : QStringLiteral("#1e8449"));
    m_warning = cssWarning.isValid() ? cssWarning : QColor(QStringLiteral("#f39c12"));
    m_error = cssError.isValid() ? cssError : QColor(QStringLiteral("#e74c3c"));

    // ── Provenance string for logs / debugging ────────────────────────
    QStringList provenance;
    if (!m_platformTheme.isEmpty())
        provenance << QStringLiteral("platformtheme=%1").arg(m_platformTheme);
    if (!themeName.isEmpty())
        provenance << QStringLiteral("gtk=%1").arg(themeName);
    if (!m_cssColors.isEmpty())
        provenance << QStringLiteral("gtk-css");
    if (m_portalColorScheme != 0 || m_portalAccent.isValid())
        provenance << QStringLiteral("portal");
    if (m_flatpak)
        provenance << QStringLiteral("flatpak");
    m_source = provenance.join(QLatin1Char('+'));

    // Apply our derived palette to Qt Widgets only when there is no native
    // platform theme bridge doing it for us already.
    if (!realThemeBridge)
        applyPalette();

    mDebug() << "ThemeHelper:" << m_source << "dark=" << m_dark << "window=" << m_window.name(QColor::HexArgb) << "base=" << m_base.name(QColor::HexArgb) << "text=" << m_windowText.name(QColor::HexArgb)
             << "accent=" << m_highlight.name(QColor::HexArgb) << "accentFromSystem=" << m_accentFromSystem;

    Q_EMIT themeChanged();
}

QPalette ThemeHelper::builtPalette() const
{
    QPalette p;
    p.setColor(QPalette::Active, QPalette::Window, m_window);
    p.setColor(QPalette::Active, QPalette::WindowText, m_windowText);
    p.setColor(QPalette::Active, QPalette::Base, m_base);
    p.setColor(QPalette::Active, QPalette::AlternateBase, m_alternateBase);
    p.setColor(QPalette::Active, QPalette::Text, m_text);
    p.setColor(QPalette::Active, QPalette::Button, m_button);
    p.setColor(QPalette::Active, QPalette::ButtonText, m_buttonText);
    p.setColor(QPalette::Active, QPalette::BrightText, m_brightText);
    p.setColor(QPalette::Active, QPalette::Highlight, m_highlight);
    p.setColor(QPalette::Active, QPalette::HighlightedText, m_highlightedText);
    p.setColor(QPalette::Active, QPalette::Mid, m_mid);
    p.setColor(QPalette::Active, QPalette::Midlight, m_midlight);
    p.setColor(QPalette::Active, QPalette::Light, m_light);
    p.setColor(QPalette::Active, QPalette::Dark, m_darkColor);
    p.setColor(QPalette::Active, QPalette::Shadow, m_shadow);
    p.setColor(QPalette::Active, QPalette::ToolTipBase, m_toolTipBase);
    p.setColor(QPalette::Active, QPalette::ToolTipText, m_toolTipText);
    p.setColor(QPalette::Active, QPalette::PlaceholderText, m_placeholderText);
    p.setColor(QPalette::Active, QPalette::Link, m_link);
    p.setColor(QPalette::Inactive, QPalette::Window, m_window);
    p.setColor(QPalette::Inactive, QPalette::WindowText, m_windowText);
    p.setColor(QPalette::Inactive, QPalette::Base, m_base);
    p.setColor(QPalette::Inactive, QPalette::AlternateBase, m_alternateBase);
    p.setColor(QPalette::Inactive, QPalette::Text, m_text);
    p.setColor(QPalette::Inactive, QPalette::Button, m_button);
    p.setColor(QPalette::Inactive, QPalette::ButtonText, m_buttonText);
    p.setColor(QPalette::Inactive, QPalette::Highlight, m_highlight);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, m_highlightedText);
    p.setColor(QPalette::Inactive, QPalette::PlaceholderText, m_placeholderText);
    p.setColor(QPalette::Inactive, QPalette::Link, m_link);
    p.setColor(QPalette::Disabled, QPalette::Window, m_window);
    p.setColor(QPalette::Disabled, QPalette::WindowText, m_mid);
    p.setColor(QPalette::Disabled, QPalette::Base, m_base);
    p.setColor(QPalette::Disabled, QPalette::AlternateBase, m_alternateBase);
    p.setColor(QPalette::Disabled, QPalette::Text, m_mid);
    p.setColor(QPalette::Disabled, QPalette::Button, m_button);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, m_mid);
    p.setColor(QPalette::Disabled, QPalette::Highlight, m_highlight);
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, m_highlightedText);
    p.setColor(QPalette::Disabled, QPalette::PlaceholderText, m_mid);
    p.setColor(QPalette::Disabled, QPalette::Link, m_mid);
    return p;
}

void ThemeHelper::applyPalette()
{
    if (m_applyingPalette || !qApp)
        return;
    m_applyingPalette = true;
    QApplication::setPalette(builtPalette());
    m_applyingPalette = false;
}

void ThemeHelper::applyToApplication()
{
    // Only when Qt did not load a platform theme of its own. With gtk3/kde/
    // qt6ct the palette already came from the desktop, so touching it would
    // just fight the platform theme. xdgdesktopportal gives us dark/light but
    // not the GTK palette, so our parsed palette fills the gap there.
    const QString platform = m_platformTheme.toLower();
    const bool realThemeBridge = platform == QStringLiteral("gtk3") || platform == QStringLiteral("gtk4") || platform == QStringLiteral("kde") || platform == QStringLiteral("qt6ct");
    if (!realThemeBridge)
        applyPalette();
}
