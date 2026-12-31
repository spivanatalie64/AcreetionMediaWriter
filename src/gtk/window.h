/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 *
 * Native GTK frontend for Linux (Cinnamon / GTK3, optional GTK4 build).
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

#pragma once

#include <gtk/gtk.h>

#include <string>

struct AppOptions {
    std::string releasesDir = "https://iso.acreetionos.org/acreetion/";
    std::string releasesUrl;
    bool noUserAgent = false;
    bool verbose = false;
    bool logging = false;
};

struct AppWindow;

AppWindow *app_window_new(GtkApplication *application, const AppOptions &options);
void app_window_present(AppWindow *appWindow);
