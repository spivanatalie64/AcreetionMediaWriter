/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie Spiva <natalie@acreetionos.org>
 *
 * Based on Fedora Media Writer by the Fedora Project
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

#include "ventoyinstalljob.h"
#include "job.h"

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <unistd.h>

#include <string>
#include <vector>

namespace
{

const char *VENTOY_VERSION = "1.0.99";
const char *VENTOY_URL = "https://github.com/ventoy/Ventoy/releases/download/v1.0.99/ventoy-1.0.99-linux.tar.gz";

std::string baseName(const std::string &path)
{
    const size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

bool fileExists(const std::string &path)
{
    return g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
}

bool isDir(const std::string &path)
{
    return g_file_test(path.c_str(), G_FILE_TEST_IS_DIR);
}

void removeTree(const std::string &path)
{
    if (!g_file_test(path.c_str(), G_FILE_TEST_EXISTS))
        return;
    if (isDir(path)) {
        GDir *dir = g_dir_open(path.c_str(), 0, nullptr);
        if (dir) {
            const gchar *name = nullptr;
            while ((name = g_dir_read_name(dir)))
                removeTree(path + "/" + name);
            g_dir_close(dir);
        }
        g_rmdir(path.c_str());
    } else {
        g_unlink(path.c_str());
    }
}

std::vector<std::string> lsblkPartitions(const std::string &devicePath)
{
    std::string out;
    std::vector<std::string> parts;
    if (!runCommand({"lsblk", "-o", "NAME,LABEL,FSTYPE", "-l", "-n", devicePath}, &out, false))
        return parts;

    const std::string devName = baseName(devicePath);
    gchar **lines = g_strsplit(out.c_str(), "\n", -1);
    for (int i = 0; lines[i]; ++i) {
        if (!lines[i][0] || strstr(lines[i], "VTOYEFI"))
            continue;
        // skip line containing device name + "1" (Ventoy EFI partition)
        if (strstr(lines[i], (devName + "1").c_str()))
            continue;
        gchar **cols = g_strsplit_set(lines[i], " \t", -1);
        for (int c = 0; cols[c]; ++c) {
            std::string part = cols[c];
            if (part.empty())
                continue;
            if (part.find("\xe2\x94\x9c") == 0 || part.find("\xe2\x94\x94") == 0)
                part = part.substr(3); // drop tree glyph prefix
            // strip leading non-alnum tree characters
            size_t start = 0;
            while (start < part.size() && !g_ascii_isalnum(part[start]))
                ++start;
            part = part.substr(start);
            if (!part.empty() && part != devName) {
                parts.push_back("/dev/" + part);
                break;
            }
        }
        g_strfreev(cols);
    }
    g_strfreev(lines);
    return parts;
}

} // namespace

int runVentoyJob(const char *isoPath, const char *where, bool useGpt)
{
    helperOut("VENTOY_START\n");

    GError *err = nullptr;
    int fd = udisksOpenDevice(where, &err);
    if (fd < 0) {
        helperErr("Could not open device: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 2;
    }

    const std::string devName = baseName(where);
    const std::string devicePath = "/dev/" + devName;

    helperOut("VENTOY_DOWNLOAD\n");

    gchar *tempDirC = g_dir_make_tmp("acreetion-ventoy-XXXXXX", &err);
    if (!tempDirC) {
        helperErr("Could not create temp directory: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        close(fd);
        return 3;
    }
    const std::string tempDir(tempDirC);
    g_free(tempDirC);

    const std::string tarballPath = tempDir + "/ventoy.tar.gz";
    if (!runCommand({"curl", "-sL", "-o", tarballPath, VENTOY_URL}, nullptr, false)) {
        helperErr("Failed to download Ventoy\n");
        removeTree(tempDir);
        close(fd);
        return 4;
    }

    if (!runCommand({"tar", "-xzf", tarballPath, "-C", tempDir}, nullptr, false)) {
        helperErr("Failed to extract Ventoy\n");
        removeTree(tempDir);
        close(fd);
        return 5;
    }

    std::string ventoyScript = tempDir + "/ventoy-" + VENTOY_VERSION + "/Ventoy2Disk.sh";
    if (!fileExists(ventoyScript)) {
        GDir *dir = g_dir_open(tempDir.c_str(), 0, nullptr);
        if (dir) {
            const gchar *entry = nullptr;
            while ((entry = g_dir_read_name(dir))) {
                if (strstr(entry, "ventoy")) {
                    const std::string candidate = tempDir + "/" + entry + "/Ventoy2Disk.sh";
                    if (fileExists(candidate)) {
                        ventoyScript = candidate;
                        break;
                    }
                }
            }
            g_dir_close(dir);
        }
    }
    if (!fileExists(ventoyScript)) {
        helperErr("Could not find Ventoy2Disk.sh\n");
        removeTree(tempDir);
        close(fd);
        return 6;
    }

    g_chmod(ventoyScript.c_str(), 0755);

    // Unmount anything mounted on the device before installing.
    runCommand({"umount", devicePath + "*"}, nullptr, false);

    helperOut("VENTOY_INSTALLING\n");
    helperOut("VENTOY_MODE_%s\n", useGpt ? "GPT" : "MBR");

    std::vector<std::string> ventoyArgs = {"bash", ventoyScript, "-i"};
    if (useGpt)
        ventoyArgs.push_back("-g");
    ventoyArgs.push_back(devicePath);
    if (!runCommand(ventoyArgs, nullptr, true)) {
        helperErr("Ventoy installation failed\n");
        removeTree(tempDir);
        close(fd);
        return 7;
    }

    if (isoPath && isoPath[0]) {
        helperOut("VENTOY_COPYING_ISO\n");

        std::vector<std::string> parts = lsblkPartitions(devicePath);
        std::string ventoyPartition = parts.empty() ? devicePath + "2" : parts.back();

        const std::string mountPoint = tempDir + "/mnt";
        g_mkdir_with_parents(mountPoint.c_str(), 0755);

        if (runCommand({"mount", ventoyPartition, mountPoint}, nullptr, false)) {
            const std::string isoName = baseName(isoPath);
            const std::string destPath = mountPoint + "/" + isoName;
            g_unlink(destPath.c_str());

            GFile *src = g_file_new_for_path(isoPath);
            GFile *dst = g_file_new_for_path(destPath.c_str());
            GError *copyErr = nullptr;
            if (g_file_copy(src, dst, G_FILE_COPY_OVERWRITE, nullptr, nullptr, nullptr, &copyErr)) {
                helperOut("VENTOY_ISO_COPIED\n");
            } else {
                g_clear_error(&copyErr);
                runCommand({"dd", std::string("if=") + isoPath, std::string("of=") + destPath, "bs=1M", "status=progress"}, nullptr, true);
            }
            g_object_unref(src);
            g_object_unref(dst);
            runCommand({"umount", mountPoint}, nullptr, false);
        }
    }

    removeTree(tempDir);
    close(fd);
    helperOut("VENTOY_DONE\n");
    return 0;
}
