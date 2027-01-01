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

#include "drives.h"

#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

#ifndef LIBEXECDIR
#define LIBEXECDIR "/usr/libexec/mediawriter"
#endif

namespace
{

const char *UDISKS_SERVICE = "org.freedesktop.UDisks2";
const char *UDISKS_MANAGER_PATH = "/org/freedesktop/UDisks2";

std::string baseName(const std::string &path)
{
    const size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string dictString(GVariant *dict, const char *key)
{
    if (!dict)
        return "";
    GVariant *v = g_variant_lookup_value(dict, key, G_VARIANT_TYPE_STRING);
    if (!v)
        return "";
    std::string out = g_variant_get_string(v, nullptr);
    g_variant_unref(v);
    return out;
}

std::string dictObjectPath(GVariant *dict, const char *key)
{
    if (!dict)
        return "";
    GVariant *v = g_variant_lookup_value(dict, key, G_VARIANT_TYPE_OBJECT_PATH);
    if (!v)
        return "";
    std::string out = g_variant_get_string(v, nullptr);
    g_variant_unref(v);
    return out;
}

bool dictBool(GVariant *dict, const char *key)
{
    if (!dict)
        return false;
    gboolean b = FALSE;
    g_variant_lookup(dict, key, "b", &b);
    return b != FALSE;
}

guint64 dictUint64(GVariant *dict, const char *key)
{
    if (!dict)
        return 0;
    guint64 v = 0;
    g_variant_lookup(dict, key, "t", &v);
    return v;
}

std::string dictBytesAsString(GVariant *dict, const char *key)
{
    if (!dict)
        return "";
    GVariant *v = g_variant_lookup_value(dict, key, G_VARIANT_TYPE("ay"));
    if (!v)
        return "";
    gsize len = 0;
    const char *data = static_cast<const char *>(g_variant_get_fixed_array(v, &len, 1));
    std::string out(data ? data : "", len);
    g_variant_unref(v);
    return out;
}

std::string trimWhitespace(const std::string &s)
{
    size_t a = 0, b = s.size();
    while (a < b && g_ascii_isspace(s[a]))
        ++a;
    while (b > a && g_ascii_isspace(s[b - 1]))
        --b;
    return s.substr(a, b - a);
}

bool isPartitionPath(const std::string &path)
{
    const std::string leaf = baseName(path);
    if (leaf.empty())
        return false;
    const bool endsDigit = g_ascii_isdigit(leaf.back()) != 0;
    const bool mmc = leaf.rfind("mmcblk", 0) == 0;
    const bool pDigit = leaf.size() >= 2 && leaf[leaf.size() - 2] == 'p' && g_ascii_isdigit(leaf.back()) != 0;
    return (endsDigit && !mmc) || pDigit;
}

} // namespace

struct DriveProps {
    bool present = false;
    bool removable = false;
    bool optical = false;
    bool media = false;
    std::string connectionBus;
    std::string vendor;
    std::string model;
    std::string serial;
    guint64 size = 0;
};

Drives::Drives() = default;

Drives::~Drives()
{
    if (refreshSource)
        g_source_remove(refreshSource);
    if (bus)
        g_object_unref(bus);
}

std::string Drives::readableSize(guint64 bytes) const
{
    char buf[64];
    if (bytes < 1000ULL) {
        g_snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1000000ULL) {
        g_snprintf(buf, sizeof(buf), "%.1f KB", bytes / 1000.0);
    } else if (bytes < 1000000000ULL) {
        g_snprintf(buf, sizeof(buf), "%.1f MB", bytes / 1000000.0);
    } else if (bytes < 1000000000000ULL) {
        g_snprintf(buf, sizeof(buf), "%.1f GB", bytes / 1000000000.0);
    } else if (bytes < 1000000000000000ULL) {
        g_snprintf(buf, sizeof(buf), "%.1f TB", bytes / 1000000000000.0);
    } else {
        g_snprintf(buf, sizeof(buf), "%.1f EB", bytes / 1000000000000000.0);
    }
    return buf;
}

void Drives::init(GApplication *application)
{
    app = application;

    GError *err = nullptr;
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
    if (!bus) {
        g_warning("Could not connect to the system bus: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        return;
    }

    // Watch UDisks2 for device changes; refresh is debounced.
    g_dbus_connection_signal_subscribe(bus, UDISKS_SERVICE, "org.freedesktop.DBus.Properties", "PropertiesChanged", nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &Drives::onSignal, this, nullptr);
    g_dbus_connection_signal_subscribe(bus, UDISKS_SERVICE, "org.freedesktop.DBus.ObjectManager", "InterfacesAdded", nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &Drives::onSignal, this, nullptr);
    g_dbus_connection_signal_subscribe(bus, UDISKS_SERVICE, "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved", nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, &Drives::onSignal, this, nullptr);

    refresh();
}

void Drives::onSignal(GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *, GVariant *, gpointer userData)
{
    static_cast<Drives *>(userData)->scheduleRefresh();
}

void Drives::scheduleRefresh()
{
    if (refreshSource)
        return;
    refreshSource = g_timeout_add(150, &Drives::onRefreshTimeout, this);
}

gboolean Drives::onRefreshTimeout(gpointer userData)
{
    auto *self = static_cast<Drives *>(userData);
    self->refreshSource = 0;
    self->refresh();
    return G_SOURCE_REMOVE;
}

std::string Drives::helperPath()
{
    // Development tree: <build>/src/gtk/mediawriter -> <build>/src/helper/linux/helper
    gchar *exe = g_file_read_link("/proc/self/exe", nullptr);
    if (exe) {
        gchar *dir = g_path_get_dirname(exe);
        const std::vector<std::string> candidates = {
            std::string(dir) + "/../helper/linux/helper",
            std::string(dir) + "/helper",
            std::string(dir) + "/../helper/helper",
            // LIBEXECDIR is already the mediawriter directory
            // (${CMAKE_INSTALL_FULL_LIBEXECDIR}/mediawriter).
            std::string(LIBEXECDIR) + "/helper",
            "/usr/libexec/mediawriter/helper",
            "/usr/lib/mediawriter/helper",
        };
        g_free(dir);
        g_free(exe);
        for (const auto &c : candidates) {
            if (g_file_test(c.c_str(), G_FILE_TEST_IS_EXECUTABLE))
                return c;
        }
    }
    return "";
}

Drives::Drive *Drives::at(int index)
{
    if (index >= 0 && index < static_cast<int>(drives.size()))
        return &drives[static_cast<size_t>(index)];
    return nullptr;
}

Drives::Drive *Drives::selected()
{
    return at(selectedIndex);
}

Drives::Drive *Drives::findByIdentifier(const std::string &identifier)
{
    for (auto &d : drives)
        if (d.identifier == identifier)
            return &d;
    return nullptr;
}

std::vector<Drives::Drive *> Drives::restoreableDrives()
{
    std::vector<Drive *> out;
    for (auto &d : drives)
        if (d.restoreStatus == CONTAINS_LIVE)
            out.push_back(&d);
    return out;
}

void Drives::setSelectedIndex(int index)
{
    if (selected() && selected()->isBusy())
        return;
    if (index >= 0 && index < static_cast<int>(drives.size()) && index != selectedIndex) {
        selectedIndex = index;
        if (drivesChanged)
            drivesChanged();
    }
}

void Drives::notify(const std::string &title, const std::string &body)
{
    if (!app)
        return;
    GNotification *n = g_notification_new(title.c_str());
    g_notification_set_body(n, body.c_str());
    g_application_send_notification(app, "mediawriter", n);
    g_object_unref(n);
}

void Drives::refresh()
{
    if (!bus)
        return;

    GError *err = nullptr;
    GVariant *reply = g_dbus_connection_call_sync(bus, UDISKS_SERVICE, UDISKS_MANAGER_PATH, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects", nullptr, G_VARIANT_TYPE("(a{oa{sa{sv}}})"), G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
    if (!reply) {
        g_warning("Could not read drives from UDisks: %s", err ? err->message : "unknown");
        g_clear_error(&err);
        return;
    }

    struct BlockInfo {
        std::string path;
        std::string drivePath;
        std::string idType;
        std::string device;
    };
    std::vector<BlockInfo> blocks;
    std::unordered_map<std::string, DriveProps> driveProps;
    std::unordered_map<std::string, std::string> liveDrives;

    GVariant *objects = g_variant_get_child_value(reply, 0);
    GVariantIter iter;
    g_variant_iter_init(&iter, objects);
    const gchar *opath = nullptr;
    GVariant *ifaces = nullptr;

    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &opath, &ifaces)) {
        GVariant *driveDict = g_variant_lookup_value(ifaces, "org.freedesktop.UDisks2.Drive", G_VARIANT_TYPE("a{sv}"));
        if (driveDict) {
            DriveProps p;
            p.present = true;
            p.removable = dictBool(driveDict, "Removable");
            p.optical = dictBool(driveDict, "Optical");
            p.media = dictBool(driveDict, "MediaAvailable");
            p.connectionBus = dictString(driveDict, "ConnectionBus");
            p.vendor = dictString(driveDict, "Vendor");
            p.model = dictString(driveDict, "Model");
            p.serial = dictString(driveDict, "Serial");
            p.size = dictUint64(driveDict, "Size");
            driveProps[opath] = p;
            g_variant_unref(driveDict);
        }
        GVariant *blockDict = g_variant_lookup_value(ifaces, "org.freedesktop.UDisks2.Block", G_VARIANT_TYPE("a{sv}"));
        if (blockDict) {
            BlockInfo b;
            b.path = opath;
            b.drivePath = dictObjectPath(blockDict, "Drive");
            b.idType = dictString(blockDict, "IdType");
            b.device = dictBytesAsString(blockDict, "Device");
            blocks.push_back(b);
            g_variant_unref(blockDict);
        }
        g_variant_unref(ifaces);
    }
    g_variant_unref(objects);
    g_variant_unref(reply);

    // Partitions carrying an ISO9660 filesystem mark the whole drive as live.
    for (const auto &b : blocks) {
        if (isPartitionPath(b.path) && b.idType == "iso9660" && !b.drivePath.empty())
            liveDrives[b.drivePath] = "1";
    }

    std::sort(blocks.begin(), blocks.end(), [](const BlockInfo &a, const BlockInfo &b) {
        return a.path < b.path;
    });

    std::vector<Drive> updated;
    for (const auto &b : blocks) {
        if (b.path.find("/org/freedesktop/UDisks2/block_devices") != 0)
            continue;
        if (isPartitionPath(b.path))
            continue;
        if (b.drivePath.empty() || b.drivePath == "/")
            continue;

        const auto dpIt = driveProps.find(b.drivePath);
        if (dpIt == driveProps.end())
            continue;
        const DriveProps &p = dpIt->second;

        const std::string busName = p.connectionBus;
        std::string busLower = busName;
        for (auto &c : busLower)
            c = static_cast<char>(g_ascii_tolower(c));
        const bool valid = p.media && !p.optical && (p.removable || busLower == "usb");
        if (!valid)
            continue;

        std::string base;
        if (p.vendor.empty()) {
            base = p.model.empty() ? b.device : p.model;
        } else if (p.model.empty()) {
            base = p.vendor;
        } else {
            base = p.vendor + " " + p.model;
        }

        Drive d;
        d.identifier = b.path;
        d.baseName = base;
        d.serial = p.serial;
        d.size = p.size;
        d.live = (b.idType == "iso9660") || liveDrives.count(b.drivePath) > 0;
        d.name = base + " (" + readableSize(d.size) + ")";

        Drive *old = findByIdentifier(d.identifier);
        if (old) {
            d.restoreStatus = old->restoreStatus;
            d.progress = old->progress;
            d.progressTo = old->progressTo;
            d.image = old->image;
            d.procActive = old->procActive;
            d.procKind = old->procKind;
            if (d.restoreStatus == CLEAN || d.restoreStatus == CONTAINS_LIVE)
                d.restoreStatus = d.live ? CONTAINS_LIVE : CLEAN;
        } else {
            d.restoreStatus = d.live ? CONTAINS_LIVE : CLEAN;
        }
        updated.push_back(std::move(d));
    }

    // Drives that disappeared while a helper was running: fail the operation.
    for (auto it = active.begin(); it != active.end();) {
        bool found = false;
        for (const auto &d : updated)
            if (d.identifier == it->first)
                found = true;
        if (!found) {
            HelperProc *hp = it->second;
            if (hp->variant) {
                hp->variant->errorString = "The drive was removed while it was written to.";
                hp->variant->status = Releases::FAILED;
                hp->variant = nullptr;
            }
            if (hp->proc)
                g_subprocess_force_exit(hp->proc);
            if (hp->cancel)
                g_cancellable_cancel(hp->cancel);
            ++it; // wait/read callbacks still own refs and will clean up
        } else {
            ++it;
        }
    }

    drives = std::move(updated);
    if (selectedIndex >= static_cast<int>(drives.size()))
        selectedIndex = drives.empty() ? 0 : static_cast<int>(drives.size()) - 1;
    if (selectedIndex < 0)
        selectedIndex = 0;

    if (drivesChanged)
        drivesChanged();
}

void Drives::setRestoreStatus(Drive *drive, RestoreStatus status)
{
    if (!drive)
        return;
    drive->restoreStatus = status;
    if (drivesChanged)
        drivesChanged();
}

void Drives::write(Drive *drive, Releases::Variant *variant, bool ventoy, const std::string &partitionMode)
{
    if (!drive || !variant || drive->procActive)
        return;

    const std::string path = helperPath();
    if (path.empty()) {
        variant->errorString = "Could not find the helper binary. Check your installation.";
        variant->status = Releases::FAILED;
        if (drivesChanged)
            drivesChanged();
        return;
    }

    if (variant->size > 0 && drive->size > 0 && static_cast<guint64>(variant->size) > drive->size) {
        variant->errorString = ventoy ? "This drive is not large enough for Ventoy." : "This drive is not large enough.";
        if (drivesChanged)
            drivesChanged();
        return;
    }

    std::string source;
    if (ventoy) {
        // Ventoy installs without an ISO while the download is still running;
        // it only copies the image once it is actually on disk.
        const bool imageReady = variant->status == Releases::READY || variant->status == Releases::FINISHED || !variant->iso.empty();
        if (imageReady)
            source = variant->iso;
    } else {
        source = !variant->iso.empty() ? variant->iso : variant->temporaryPath;
    }

    std::vector<std::string> args;
    if (ventoy) {
        args = {path, "ventoy-install", drive->identifier};
        if (!source.empty()) {
            args.push_back(source);
            args.push_back(partitionMode.empty() ? "gpt" : partitionMode);
        } else {
            args.push_back(partitionMode.empty() ? "gpt" : partitionMode);
        }
        variant->status = Releases::WRITING;
    } else {
        args = {path, "write", source, drive->identifier};
        if (variant->status != Releases::DOWNLOADING && variant->status != Releases::DOWNLOAD_VERIFYING)
            variant->status = Releases::WRITING;
    }

    startHelper(drive, args, ventoy ? "ventoy" : "write", variant, ventoy);
    if (drivesChanged)
        drivesChanged();
}

void Drives::restore(Drive *drive)
{
    if (!drive || drive->procActive)
        return;
    const std::string path = helperPath();
    if (path.empty()) {
        drive->restoreStatus = RESTORE_ERROR;
        if (drivesChanged)
            drivesChanged();
        return;
    }

    drive->restoreStatus = RESTORING;
    drive->progress = 0;
    drive->progressTo = 100;
    startHelper(drive, {path, "restore", drive->identifier}, "restore", nullptr, false);
    if (drivesChanged)
        drivesChanged();
}

void Drives::startHelper(Drive *drive, const std::vector<std::string> &args, const std::string &kind, Releases::Variant *variant, bool ventoy)
{
    GError *err = nullptr;
    std::vector<const gchar *> argv;
    argv.reserve(args.size() + 1);
    for (const auto &a : args)
        argv.push_back(a.c_str());
    argv.push_back(nullptr);

    GSubprocess *proc = g_subprocess_newv(argv.data(), static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE), &err);
    if (!proc) {
        const std::string message = err ? err->message : "Failed to start helper";
        g_clear_error(&err);
        if (variant) {
            variant->errorString = message;
            variant->status = Releases::FAILED;
        } else if (kind == "restore") {
            drive->restoreStatus = RESTORE_ERROR;
        }
        if (drivesChanged)
            drivesChanged();
        return;
    }

    auto *hp = new HelperProc;
    hp->self = this;
    hp->identifier = drive->identifier;
    hp->kind = kind;
    hp->proc = proc;
    hp->cancel = g_cancellable_new();
    hp->out = g_data_input_stream_new(g_subprocess_get_stdout_pipe(proc));
    hp->errOut = g_data_input_stream_new(g_subprocess_get_stderr_pipe(proc));
    hp->variant = variant;

    active[hp->identifier] = hp;
    drive->procActive = true;
    drive->procKind = kind;
    drive->image = variant;
    drive->progress = 0;
    drive->progressTo = (kind == "restore") ? 100.0 : static_cast<double>(variant ? variant->size : 0);

    hp->ref(); // stdout read callback ownership
    readNextLine(hp);
    hp->ref(); // stderr read callback ownership
    readNextErrLine(hp);
    hp->ref(); // wait callback ownership
    g_subprocess_wait_async(proc, hp->cancel, &Drives::onWaitReady, hp);
    (void)ventoy;
}

void Drives::readNextLine(HelperProc *hp)
{
    g_data_input_stream_read_line_async(hp->out, G_PRIORITY_DEFAULT, hp->cancel, &Drives::onReadReady, hp);
}

void Drives::readNextErrLine(HelperProc *hp)
{
    g_data_input_stream_read_line_async(hp->errOut, G_PRIORITY_DEFAULT, hp->cancel, &Drives::onErrReady, hp);
}

void Drives::onReadReady(GObject *source, GAsyncResult *res, gpointer userData)
{
    auto *hp = static_cast<HelperProc *>(userData);
    GError *err = nullptr;
    gsize len = 0;
    gchar *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(source), res, &len, &err);
    if (line) {
        hp->self->handleLine(hp, std::string(line, len));
        g_free(line);
        g_clear_error(&err);
        hp->ref(); // replacement read callback ownership
        hp->self->readNextLine(hp);
    } else {
        hp->outEof = true;
        g_clear_error(&err);
        if (hp->exited && hp->errEof)
            hp->self->finishProc(hp, trimWhitespace(hp->stderrText));
    }
    hp->unref();
}

void Drives::onErrReady(GObject *source, GAsyncResult *res, gpointer userData)
{
    auto *hp = static_cast<HelperProc *>(userData);
    GError *err = nullptr;
    gsize len = 0;
    gchar *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(source), res, &len, &err);
    if (line) {
        hp->stderrText += std::string(line, len);
        hp->stderrText += "\n";
        g_free(line);
        g_clear_error(&err);
        hp->ref(); // replacement read callback ownership
        hp->self->readNextErrLine(hp);
    } else {
        hp->errEof = true;
        g_clear_error(&err);
        if (hp->exited && hp->outEof)
            hp->self->finishProc(hp, trimWhitespace(hp->stderrText));
    }
    hp->unref();
}

void Drives::onWaitReady(GObject *source, GAsyncResult *res, gpointer userData)
{
    auto *hp = static_cast<HelperProc *>(userData);
    GError *err = nullptr;
    g_subprocess_wait_finish(G_SUBPROCESS(source), res, &err);
    hp->exited = true;
    int status = 0;
    if (hp->proc) {
        if (g_subprocess_get_if_exited(hp->proc))
            status = g_subprocess_get_exit_status(hp->proc);
        else
            status = 1;
    }
    hp->exitCode = status;
    g_clear_error(&err);
    if (hp->outEof && hp->errEof)
        hp->self->finishProc(hp, trimWhitespace(hp->stderrText));
    hp->unref();
}

void Drives::handleLine(HelperProc *hp, const std::string &lineIn)
{
    const std::string line = lineIn;
    Drive *drive = findByIdentifier(hp->identifier);
    if (!drive)
        return;

    if (hp->kind == "restore") {
        gint64 value = 0;
        if (g_ascii_string_to_signed(line.c_str(), 10, 0, G_MAXINT64, &value, nullptr)) {
            drive->progress = static_cast<double>(value);
            drive->progressTo = 100;
            if (progressChanged)
                progressChanged();
        }
        return;
    }

    Releases::Variant *v = drive->image;
    if (!v)
        return;

    if (line == "WRITE") {
        drive->progress = 0;
        v->status = Releases::WRITING;
    } else if (line == "CHECK") {
        drive->progress = 0;
        v->status = Releases::WRITE_VERIFYING;
    } else if (line == "DONE") {
        drive->progress = drive->progressTo;
        v->status = Releases::FINISHED;
        notify("Finished!", "Writing was successful");
    } else if (line == "VENTOY_DOWNLOAD") {
        v->status = Releases::DOWNLOADING;
    } else if (line == "VENTOY_INSTALLING") {
        v->status = Releases::WRITING;
    } else if (line == "VENTOY_COPYING_ISO") {
        v->status = Releases::DOWNLOAD_VERIFYING;
    } else if (line == "VENTOY_ISO_COPIED" || line == "VENTOY_DONE") {
        v->status = Releases::FINISHED;
        notify("Ventoy Installed!", "Ventoy installed on " + drive->baseName + " successfully");
    } else if (line == "VENTOY_START") {
        drive->progress = 0;
    } else {
        gint64 bytes = 0;
        if (g_ascii_string_to_signed(line.c_str(), 10, 0, G_MAXINT64, &bytes, nullptr)) {
            drive->progress = static_cast<double>(bytes);
            if (v->size > 0)
                drive->progressTo = static_cast<double>(v->size);
            if (progressChanged)
                progressChanged();
            return;
        }
    }
    if (drivesChanged)
        drivesChanged();
}

void Drives::finishProc(HelperProc *hp, const std::string &error)
{
    if (hp->finished)
        return;
    hp->finished = true;

    Drive *drive = findByIdentifier(hp->identifier);
    if (hp->kind == "restore") {
        if (drive) {
            drive->procActive = false;
            drive->procKind.clear();
            drive->restoreStatus = (hp->exitCode == 0 && !hp->cancelled) ? RESTORED : RESTORE_ERROR;
            if (progressChanged)
                progressChanged();
        }
    } else {
        Releases::Variant *v = hp->variant;
        if (drive) {
            drive->procActive = false;
            drive->procKind.clear();
            drive->image = nullptr;
        }
        hp->variant = nullptr;
        if (v) {
            if (hp->cancelled) {
                if (v->status == Releases::WRITE_VERIFYING)
                    v->status = Releases::FINISHED;
                else {
                    v->errorString = "Stopped before writing has finished.";
                    v->status = Releases::FAILED;
                }
            } else if (hp->exitCode == 0) {
                if (v->status != Releases::FINISHED)
                    v->status = Releases::FINISHED;
            } else {
                v->errorString = error.empty() ? ("Writing failed (exit code " + std::to_string(hp->exitCode) + ")") : error;
                v->status = Releases::FAILED;
                notify("Error", "Writing failed");
            }
        }
    }

    active.erase(hp->identifier);
    if (drivesChanged)
        drivesChanged();
    hp->unref();
}

void Drives::cancel(Drive *drive)
{
    if (!drive)
        return;
    auto it = active.find(drive->identifier);
    if (it == active.end())
        return;
    HelperProc *hp = it->second;
    hp->cancelled = true;
    if (hp->proc)
        g_subprocess_force_exit(hp->proc);
    if (hp->cancel)
        g_cancellable_cancel(hp->cancel);
    finishProc(hp, "");
}
