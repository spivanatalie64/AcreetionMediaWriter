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

#include "restorejob.h"
#include "job.h"

#include <unistd.h>

#include <cstring>

int runRestoreJob(const char *where)
{
    helperOut("0\n");

    udisksUnmountDrivePartitions(where);
    helperOut("15\n");

    GError *err = nullptr;
    int fd = udisksOpenDevice(where, &err);
    if (fd < 0) {
        helperErr("Failed to open device for writing: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 1;
    }

    AlignedBuffer buffer;
    if (!buffer.data) {
        helperErr("Failed to allocate write buffer\n");
        close(fd);
        return 1;
    }
    memset(buffer.data, 0, buffer.size);

    // Wipe the first and last 128 blocks with zeroes so the old partition
    // table and any bootloader are gone.
    for (int i = 0; i < 128; ++i) {
        size_t written = 0;
        while (written < buffer.size) {
            const ssize_t n = ::write(fd, buffer.data + written, buffer.size - written);
            if (n <= 0) {
                helperErr("Destination drive is not writable\n");
                close(fd);
                return 1;
            }
            written += static_cast<size_t>(n);
        }
    }
    helperOut("35\n");

    off_t filesize = lseek(fd, 0, SEEK_END);
    if (filesize == static_cast<off_t>(-1)) {
        helperErr("Failed to get file size\n");
        close(fd);
        return 1;
    }
    off_t offset = filesize - static_cast<off_t>(128 * buffer.size);
    if (offset < 0) {
        helperErr("File size is smaller than 128 blocks\n");
        close(fd);
        return 1;
    }
    if (lseek(fd, offset, SEEK_SET) == static_cast<off_t>(-1)) {
        helperErr("Failed to move file pointer to the end region\n");
        close(fd);
        return 1;
    }
    for (int i = 0; i < 128; ++i) {
        size_t written = 0;
        while (written < buffer.size) {
            const ssize_t n = ::write(fd, buffer.data + written, buffer.size - written);
            if (n <= 0) {
                helperErr("Destination drive is not writable\n");
                close(fd);
                return 1;
            }
            written += static_cast<size_t>(n);
        }
    }
    if (fsync(fd) == -1) {
        helperErr("Failed to sync data to disk\n");
        close(fd);
        return 1;
    }
    helperOut("55\n");

    close(fd);

    if (!udisksFormat(where, "gpt", false, &err)) {
        helperErr("Failed to create partition table: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 1;
    }
    helperOut("75\n");

    gchar *partitionPath = udisksCreatePartition(where, &err);
    if (!partitionPath) {
        helperErr("Failed to create partition: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 2;
    }
    const bool formatted = udisksFormat(partitionPath, "exfat", true, &err);
    g_free(partitionPath);
    if (!formatted) {
        helperErr("Failed to format partition: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 3;
    }

    helperOut("100\n");
    return 0;
}
