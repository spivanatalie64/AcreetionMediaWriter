/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 * Copyright (C) 2024 Jan Grulich <jgrulich@redhat.com>
 * Copyright (C) 2016 Martin Bříza <mbriza@redhat.com>
 *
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

#include <gio/gio.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "releases.h"

// UDisks2 drive enumeration + helper process control for the GTK frontend.
class Drives
{
public:
    enum RestoreStatus { CLEAN = 0, CONTAINS_LIVE, RESTORING, RESTORE_ERROR, RESTORED };

    struct Drive {
        std::string name; // "Vendor Model (12.3 GB)"
        std::string baseName; // "Vendor Model"
        std::string identifier; // UDisks2 block device object path
        std::string serial;
        guint64 size = 0;
        bool live = false;
        RestoreStatus restoreStatus = CLEAN;
        double progress = 0.0;
        double progressTo = 100.0;
        Releases::Variant *image = nullptr;

        bool isBusy() const
        {
            return procActive;
        }
        bool procActive = false;
        std::string procKind; // "write", "ventoy", "restore"
    };

    struct HelperProc {
        Drives *self = nullptr;
        std::string identifier;
        std::string kind;
        GSubprocess *proc = nullptr;
        GDataInputStream *out = nullptr;
        GDataInputStream *errOut = nullptr;
        GCancellable *cancel = nullptr;
        Releases::Variant *variant = nullptr;
        std::string stderrText;
        int refCount = 1;
        bool outEof = false;
        bool errEof = false;
        bool exited = false;
        bool finished = false;
        bool cancelled = false;
        int exitCode = 0;

        void ref()
        {
            ++refCount;
        }
        void unref()
        {
            if (--refCount == 0) {
                if (out)
                    g_object_unref(out);
                if (errOut)
                    g_object_unref(errOut);
                if (proc)
                    g_object_unref(proc);
                if (cancel)
                    g_object_unref(cancel);
                delete this;
            }
        }
    };

    std::vector<Drive> drives;
    int selectedIndex = 0;
    GApplication *app = nullptr;

    std::function<void()> drivesChanged;
    std::function<void()> progressChanged;

    Drives();
    ~Drives();

    void init(GApplication *application);
    Drive *selected();
    Drive *at(int index);
    Drive *findByIdentifier(const std::string &identifier);
    std::vector<Drive *> restoreableDrives();
    void setSelectedIndex(int index);

    void write(Drive *drive, Releases::Variant *variant, bool ventoy, const std::string &partitionMode);
    void restore(Drive *drive);
    void cancel(Drive *drive);
    void setRestoreStatus(Drive *drive, RestoreStatus status);
    void notify(const std::string &title, const std::string &body);

    std::string readableSize(guint64 bytes) const;
    void refresh();

private:
    GDBusConnection *bus = nullptr;
    guint refreshSource = 0;
    std::unordered_map<std::string, HelperProc *> active;
    std::string helperPath();

    void scheduleRefresh();
    void startHelper(Drive *drive, const std::vector<std::string> &args, const std::string &kind, Releases::Variant *variant, bool ventoy);
    void readNextLine(HelperProc *hp);
    void readNextErrLine(HelperProc *hp);
    void handleLine(HelperProc *hp, const std::string &line);
    void onProcessExited(HelperProc *hp, bool exited, int status);
    void finishProc(HelperProc *hp, const std::string &error);

    static void onSignal(GDBusConnection *connection, const gchar *senderName, const gchar *objectPath, const gchar *interfaceName, const gchar *signalName, GVariant *parameters, gpointer userData);
    static gboolean onRefreshTimeout(gpointer userData);
    static void onWaitReady(GObject *source, GAsyncResult *res, gpointer userData);
    static void onReadReady(GObject *source, GAsyncResult *res, gpointer userData);
    static void onErrReady(GObject *source, GAsyncResult *res, gpointer userData);
};
