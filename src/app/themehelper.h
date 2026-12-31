/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 */

#pragma once

#include <QColor>
#include <QObject>
#include <QPalette>
#include <QString>
#include <QTimer>

#ifdef Q_OS_LINUX
#include <QDBusVariant>
#endif

class QFileSystemWatcher;
class QEvent;

// why: the QML theme used to only know "dark or light" from SystemPalette,
// which throws away the actual Cinnamon/GTK colours. This class resolves the
// real system palette once, in one place, so the whole app (QML + Qt Widgets)
// can adopt whatever theme the user picked — GTK3, GTK4, libadwaita, or the
// xdg-desktop-portal settings used inside Flatpak.
class ThemeHelper : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool isDark READ isDark NOTIFY themeChanged)
    Q_PROPERTY(bool isFlatpak READ isFlatpak CONSTANT)
    Q_PROPERTY(bool isSnap READ isSnap CONSTANT)
    Q_PROPERTY(QString platformTheme READ platformTheme NOTIFY themeChanged)
    Q_PROPERTY(QString gtkTheme READ gtkTheme NOTIFY themeChanged)
    Q_PROPERTY(QString source READ source NOTIFY themeChanged)
    Q_PROPERTY(bool accentFromSystem READ accentFromSystem NOTIFY themeChanged)

    Q_PROPERTY(QColor accent READ accentColor NOTIFY themeChanged)
    Q_PROPERTY(QColor successColor READ successColor NOTIFY themeChanged)
    Q_PROPERTY(QColor warningColor READ warningColor NOTIFY themeChanged)
    Q_PROPERTY(QColor errorColor READ errorColor NOTIFY themeChanged)
    Q_PROPERTY(QColor linkColor READ linkColor NOTIFY themeChanged)

    // why: expose every palette role the QML layer needs instead of making
    // it guess from window colour. Roles follow whatever platform theme is
    // active (gtk3, xdgdesktopportal, kde, qt6ct, native Windows/macOS) and
    // are overridden by GTK CSS when the platform theme is a generic one.
    Q_PROPERTY(QColor windowColor READ windowColor NOTIFY themeChanged)
    Q_PROPERTY(QColor windowTextColor READ windowTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor baseColor READ baseColor NOTIFY themeChanged)
    Q_PROPERTY(QColor alternateBaseColor READ alternateBaseColor NOTIFY themeChanged)
    Q_PROPERTY(QColor textColor READ textColor NOTIFY themeChanged)
    Q_PROPERTY(QColor buttonColor READ buttonColor NOTIFY themeChanged)
    Q_PROPERTY(QColor buttonTextColor READ buttonTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor brightTextColor READ brightTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor highlightColor READ highlightColor NOTIFY themeChanged)
    Q_PROPERTY(QColor highlightedTextColor READ highlightedTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor midColor READ midColor NOTIFY themeChanged)
    Q_PROPERTY(QColor midlightColor READ midlightColor NOTIFY themeChanged)
    Q_PROPERTY(QColor lightColor READ lightColor NOTIFY themeChanged)
    Q_PROPERTY(QColor darkColor READ darkColor NOTIFY themeChanged)
    Q_PROPERTY(QColor shadowColor READ shadowColor NOTIFY themeChanged)
    Q_PROPERTY(QColor toolTipBaseColor READ toolTipBaseColor NOTIFY themeChanged)
    Q_PROPERTY(QColor toolTipTextColor READ toolTipTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor placeholderTextColor READ placeholderTextColor NOTIFY themeChanged)
    Q_PROPERTY(QColor linkPaletteColor READ linkPaletteColor NOTIFY themeChanged)

public:
    explicit ThemeHelper(QObject *parent = nullptr);
    static bool detectFlatpak();

    // why: only push our derived palette into QApplication when Qt has no
    // platform-theme plugin of its own. If the user overrode the theme (via
    // QT_QPA_PLATFORMTHEME or a Flatpak override) we must not stomp on it.
    void applyToApplication();

    bool isDark() const
    {
        return m_dark;
    }
    bool isFlatpak() const
    {
        return m_flatpak;
    }
    bool isSnap() const
    {
        return m_snap;
    }
    QString platformTheme() const
    {
        return m_platformTheme;
    }
    QString gtkTheme() const
    {
        return m_gtkTheme;
    }
    QString source() const
    {
        return m_source;
    }
    bool accentFromSystem() const
    {
        return m_accentFromSystem;
    }

    QColor accentColor() const
    {
        return m_highlight;
    }
    QColor successColor() const
    {
        return m_success;
    }
    QColor warningColor() const
    {
        return m_warning;
    }
    QColor errorColor() const
    {
        return m_error;
    }
    QColor linkColor() const
    {
        return m_link;
    }

    QColor windowColor() const
    {
        return m_window;
    }
    QColor windowTextColor() const
    {
        return m_windowText;
    }
    QColor baseColor() const
    {
        return m_base;
    }
    QColor alternateBaseColor() const
    {
        return m_alternateBase;
    }
    QColor textColor() const
    {
        return m_text;
    }
    QColor buttonColor() const
    {
        return m_button;
    }
    QColor buttonTextColor() const
    {
        return m_buttonText;
    }
    QColor brightTextColor() const
    {
        return m_brightText;
    }
    QColor highlightColor() const
    {
        return m_highlight;
    }
    QColor highlightedTextColor() const
    {
        return m_highlightedText;
    }
    QColor midColor() const
    {
        return m_mid;
    }
    QColor midlightColor() const
    {
        return m_midlight;
    }
    QColor lightColor() const
    {
        return m_light;
    }
    QColor darkColor() const
    {
        return m_darkColor;
    }
    QColor shadowColor() const
    {
        return m_shadow;
    }
    QColor toolTipBaseColor() const
    {
        return m_toolTipBase;
    }
    QColor toolTipTextColor() const
    {
        return m_toolTipText;
    }
    QColor placeholderTextColor() const
    {
        return m_placeholderText;
    }
    QColor linkPaletteColor() const
    {
        return m_linkPalette;
    }

    QPalette builtPalette() const;

signals:
    void themeChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void scheduleRefresh();
#ifdef Q_OS_LINUX
    void onPortalSettingChanged(const QString &nameSpace, const QString &key, const QDBusVariant &value);
#endif

private:
    void refresh();
#ifdef Q_OS_LINUX
    void refreshPortal();
#endif
    void watchPath(const QString &path);
    void resolveThemeFiles(const QString &themeName);
    void parseGtkCss();
    void applyPalette();

    bool m_dark = false;
    bool m_flatpak = false;
    bool m_snap = false;
    bool m_accentFromSystem = false;
    bool m_applyingPalette = false;

    QString m_platformTheme;
    QString m_gtkTheme;
    QString m_source;
    QColor m_portalAccent;
    int m_portalColorScheme = 0; // 0 = unknown, 1 = dark, 2 = light
    QString m_portalGtkTheme;

    QHash<QString, QString> m_rawCssDefs;
    QHash<QString, QColor> m_cssColors;

    QColor m_success;
    QColor m_warning;
    QColor m_error;
    QColor m_link;

    QColor m_window;
    QColor m_windowText;
    QColor m_base;
    QColor m_alternateBase;
    QColor m_text;
    QColor m_button;
    QColor m_buttonText;
    QColor m_brightText;
    QColor m_highlight;
    QColor m_highlightedText;
    QColor m_mid;
    QColor m_midlight;
    QColor m_light;
    QColor m_darkColor;
    QColor m_shadow;
    QColor m_toolTipBase;
    QColor m_toolTipText;
    QColor m_placeholderText;
    QColor m_linkPalette;

    QTimer m_refreshTimer;
    QFileSystemWatcher *m_watcher = nullptr;
};
