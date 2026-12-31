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

#include "job.h"

#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{

GDBusConnection *systemBus()
{
    static GDBusConnection *bus = nullptr;
    if (!bus) {
        GError *err = nullptr;
        bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
        if (!bus) {
            helperErr("Could not connect to the system bus: %s\n", err ? err->message : "unknown error");
            g_clear_error(&err);
        }
    }
    return bus;
}

GVariant *unwrapVariant(GVariant *value)
{
    GVariant *v = g_variant_ref(value);
    while (g_variant_is_of_type(v, G_VARIANT_TYPE_VARIANT)) {
        GVariant *inner = g_variant_get_variant(v);
        g_variant_unref(v);
        v = inner;
    }
    return v;
}

GVariant *callSync(const char *objectPath, const char *interfaceName, const char *method, GVariant *params, const GVariantType *replyType, GError **error)
{
    GDBusConnection *bus = systemBus();
    if (!bus) {
        if (error)
            *error = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, "No system bus");
        return nullptr;
    }
    return g_dbus_connection_call_sync(bus, "org.freedesktop.UDisks2", objectPath, interfaceName, method, params, replyType, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, error);
}

GVariantBuilder *buildOptions(std::initializer_list<std::pair<const char *, GVariant *>> entries)
{
    GVariantBuilder *builder = g_variant_builder_new(G_VARIANT_TYPE_VARDICT);
    for (const auto &e : entries)
        g_variant_builder_add(builder, "{sv}", e.first, e.second);
    return builder;
}

} // namespace

AlignedBuffer::AlignedBuffer()
{
    const std::size_t pagesize = static_cast<std::size_t>(getpagesize());
    size = 1024 * pagesize;
    if (posix_memalign(&raw, pagesize, size) != 0) {
        raw = nullptr;
        data = nullptr;
        size = 0;
    } else {
        data = static_cast<char *>(raw);
    }
}

AlignedBuffer::~AlignedBuffer()
{
    free(raw);
}

AlignedBuffer makeAlignedBuffer(std::size_t pages)
{
    (void)pages;
    return AlignedBuffer();
}

void helperOut(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fflush(stdout);
}

void helperErr(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}

gchar *udisksBlockGetDrive(const char *blockPath)
{
    GError *err = nullptr;
    GVariant *reply = callSync(blockPath, "org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", "org.freedesktop.UDisks2.Block", "Drive"), G_VARIANT_TYPE("(v)"), &err);
    if (!reply) {
        if (err) {
            helperErr("Could not read Drive property: %s\n", err->message);
            g_error_free(err);
        }
        return nullptr;
    }
    GVariant *value = g_variant_get_child_value(reply, 0);
    GVariant *unwrapped = unwrapVariant(value);
    gchar *path = nullptr;
    if (g_variant_is_of_type(unwrapped, G_VARIANT_TYPE_OBJECT_PATH))
        path = g_variant_dup_string(unwrapped, nullptr);
    g_variant_unref(unwrapped);
    g_variant_unref(value);
    g_variant_unref(reply);
    return path;
}

GVariant *udisksGetManagedObjects(GError **error)
{
    return callSync("/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, G_VARIANT_TYPE("(a{oa{sa{sv}}})"), error);
}

void udisksUnmountDrivePartitions(const char *blockPath)
{
    gchar *drivePath = udisksBlockGetDrive(blockPath);
    if (!drivePath)
        return;

    GError *err = nullptr;
    GVariant *reply = udisksGetManagedObjects(&err);
    if (!reply) {
        if (err) {
            helperErr("GetManagedObjects failed: %s\n", err->message);
            g_error_free(err);
        }
        g_free(drivePath);
        return;
    }

    GVariant *objects = g_variant_get_child_value(reply, 0);
    GVariantIter iter;
    g_variant_iter_init(&iter, objects);
    const gchar *objectPath = nullptr;
    GVariant *interfaces = nullptr;

    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &objectPath, &interfaces)) {
        GVariant *fs = g_variant_lookup_value(interfaces, "org.freedesktop.UDisks2.Filesystem", G_VARIANT_TYPE("a{sv}"));
        if (fs) {
            GVariant *block = g_variant_lookup_value(interfaces, "org.freedesktop.UDisks2.Block", G_VARIANT_TYPE("a{sv}"));
            if (block) {
                GVariant *drive = g_variant_lookup_value(block, "Drive", G_VARIANT_TYPE_OBJECT_PATH);
                if (drive) {
                    if (g_strcmp0(g_variant_get_string(drive, nullptr), drivePath) == 0) {
                        GVariantBuilder *opts = buildOptions({{"force", g_variant_new_boolean(TRUE)}});
                        GVariant *res = callSync(objectPath, "org.freedesktop.UDisks2.Filesystem", "Unmount", g_variant_new("(@a{sv})", g_variant_builder_end(opts)), G_VARIANT_TYPE("()"), nullptr);
                        g_variant_builder_unref(opts);
                        if (res)
                            g_variant_unref(res);
                    }
                    g_variant_unref(drive);
                }
                g_variant_unref(block);
            }
            g_variant_unref(fs);
        }
        g_variant_unref(interfaces);
    }

    g_variant_unref(objects);
    g_variant_unref(reply);
    g_free(drivePath);
}

int udisksOpenDevice(const char *blockPath, GError **error)
{
    GDBusConnection *bus = systemBus();
    if (!bus)
        return -1;

    GVariantBuilder *opts = buildOptions({{"flags", g_variant_new_int32(O_DIRECT | O_SYNC | O_CLOEXEC)}});
    GVariant *params = g_variant_new("(s@a{sv})", "rw", g_variant_builder_end(opts));
    g_variant_builder_unref(opts);

    GUnixFDList *outList = nullptr;
    GVariant *reply =
        g_dbus_connection_call_with_unix_fd_list_sync(bus, "org.freedesktop.UDisks2", blockPath, "org.freedesktop.UDisks2.Block", "OpenDevice", params, G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &outList, nullptr, error);
    if (!reply) {
        if (outList)
            g_object_unref(outList);
        return -1;
    }

    gint32 fdIndex = -1;
    g_variant_get(reply, "(h)", &fdIndex);
    int fd = -1;
    if (outList)
        fd = g_unix_fd_list_get(outList, fdIndex, error);
    else if (error)
        *error = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, "OpenDevice returned no file descriptor");

    g_variant_unref(reply);
    if (outList)
        g_object_unref(outList);
    return fd;
}

bool udisksFormat(const char *objectPath, const char *type, bool updatePartitionType, GError **error)
{
    GVariantBuilder *opts = g_variant_builder_new(G_VARIANT_TYPE_VARDICT);
    if (updatePartitionType)
        g_variant_builder_add(opts, "{sv}", "update-partition-type", g_variant_new_boolean(TRUE));

    GVariant *reply = callSync(objectPath, "org.freedesktop.UDisks2.Block", "Format", g_variant_new("(s@a{sv})", type, g_variant_builder_end(opts)), G_VARIANT_TYPE("()"), error);
    g_variant_builder_unref(opts);
    if (!reply)
        return false;
    g_variant_unref(reply);
    return true;
}

gchar *udisksCreatePartition(const char *blockPath, GError **error)
{
    GVariantBuilder *opts = g_variant_builder_new(G_VARIANT_TYPE_VARDICT);
    GVariant *reply = callSync(blockPath, "org.freedesktop.UDisks2.PartitionTable", "CreatePartition", g_variant_new("(ttss@a{sv})", (guint64)1, (guint64)0, "", "", g_variant_builder_end(opts)), G_VARIANT_TYPE("(o)"), error);
    g_variant_builder_unref(opts);
    if (!reply)
        return nullptr;
    gchar *path = nullptr;
    g_variant_get(reply, "(o)", &path);
    g_variant_unref(reply);
    return path;
}

bool runCommand(const std::vector<std::string> &args, std::string *stdoutOut, bool inheritOutput)
{
    if (args.empty())
        return false;

    std::vector<gchar *> argv;
    argv.reserve(args.size() + 1);
    for (const auto &a : args)
        argv.push_back(const_cast<gchar *>(a.c_str()));
    argv.push_back(nullptr);

    gchar *outBuf = nullptr;
    gchar *errBuf = nullptr;
    gint status = 0;
    GError *err = nullptr;
    GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_DEFAULT);
    // Only discard stdout when it is neither captured nor inherited.
    if (!inheritOutput && !stdoutOut)
        flags = static_cast<GSpawnFlags>(flags | G_SPAWN_STDOUT_TO_DEV_NULL);

    const gboolean ok = g_spawn_sync(nullptr, argv.data(), nullptr, flags, nullptr, nullptr, stdoutOut ? &outBuf : nullptr, nullptr, &status, &err);
    bool success = false;
    if (!ok) {
        helperErr("Failed to run %s: %s\n", args.front().c_str(), err ? err->message : "unknown error");
        g_clear_error(&err);
    } else if (g_spawn_check_wait_status(status, &err)) {
        success = true;
        if (stdoutOut && outBuf)
            stdoutOut->assign(outBuf);
    } else {
        if (err) {
            helperErr("%s failed: %s\n", args.front().c_str(), err->message);
            g_error_free(err);
        }
    }
    g_free(outBuf);
    g_free(errBuf);
    return success;
}
