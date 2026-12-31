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

#ifndef JOB_H
#define JOB_H

#include <glib-unix.h>
#include <glib.h>
#include <sys/types.h>

#include <cstddef>
#include <string>
#include <vector>

// why: the helper runs as root via pkexec/Flatpak. Keeping it on GLib/GIO
// instead of Qt means the whole Linux stack is GTK/GLib and ships cleanly in
// the org.gnome.Platform Flatpak runtime without pulling in Qt.
struct AlignedBuffer {
    void *raw = nullptr;
    char *data = nullptr;
    std::size_t size = 0;

    AlignedBuffer();
    ~AlignedBuffer();
    AlignedBuffer(const AlignedBuffer &) = delete;
    AlignedBuffer &operator=(const AlignedBuffer &) = delete;
};

AlignedBuffer makeAlignedBuffer(std::size_t pages = 1024);

void helperOut(const char *fmt, ...) G_GNUC_PRINTF(1, 2);
void helperErr(const char *fmt, ...) G_GNUC_PRINTF(1, 2);

// UDisks2 helpers (all synchronous; the helper is a short-lived process).
gchar *udisksBlockGetDrive(const char *blockPath);
GVariant *udisksGetManagedObjects(GError **error);
void udisksUnmountDrivePartitions(const char *blockPath);
int udisksOpenDevice(const char *blockPath, GError **error);
bool udisksFormat(const char *objectPath, const char *type, bool updatePartitionType, GError **error);
gchar *udisksCreatePartition(const char *blockPath, GError **error);

// Spawn a command synchronously. Returns true on exit code 0.
bool runCommand(const std::vector<std::string> &args, std::string *stdoutOut = nullptr, bool inheritOutput = false);

#endif // JOB_H
