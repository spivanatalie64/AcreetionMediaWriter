/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 *
 * Native GTK frontend for Linux. The whole look comes from the user's GTK
 * theme (Cinnamon's Mint-Y/Adwaita/Arc or any other GTK3/GTK4 theme), so
 * there is no Qt palette bridge or custom theme wrapper in this frontend.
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

#include "window.h"
#include "compat.h"

#include "drives.h"
#include "releases.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <libintl.h>

#include <algorithm>
#include <cstdarg>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#ifndef _
#define _(String) gettext(String)
#endif

#ifndef MEDIAWRITER_VERSION
#define MEDIAWRITER_VERSION "5.4.1"
#endif

namespace
{

enum Page { PAGE_MAIN = 0, PAGE_VERSION, PAGE_DRIVE, PAGE_DOWNLOAD, PAGE_RESTORE };
enum MainSelect { SELECT_DOWNLOAD = 0, SELECT_WRITE, SELECT_RESTORE };

std::string baseName(const std::string &path)
{
    const size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string strfmt(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    gchar *buf = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    std::string out = buf ? buf : "";
    g_free(buf);
    return out;
}

std::string formatBytes(double bytes)
{
    if (bytes < 1024)
        return std::to_string(static_cast<long long>(bytes));
    if (bytes < 1024 * 1024)
        return strfmt("%.1f", bytes / 1024.0);
    if (bytes < 1024.0 * 1024.0 * 1024.0)
        return strfmt("%.1f", bytes / 1024.0 / 1024.0);
    return strfmt("%.1f", bytes / 1024.0 / 1024.0 / 1024.0);
}

std::string formatSize(double bytes)
{
    const double kb = 1024.0, mb = kb * 1024.0, gb = mb * 1024.0;
    if (bytes >= gb)
        return strfmt("%.2f GB", bytes / gb);
    if (bytes >= mb)
        return strfmt("%.2f MB", bytes / mb);
    if (bytes >= kb)
        return strfmt("%.2f KB", bytes / kb);
    return strfmt("%.0f Bytes", bytes);
}

} // namespace

struct AppWindow {
    GtkApplication *gtkApp = nullptr;
    GtkWidget *window = nullptr;
    GtkWidget *stack = nullptr;
    GtkWidget *prevButton = nullptr;
    GtkWidget *nextButton = nullptr;

    // main page
    GtkWidget *radioDownload = nullptr;
    GtkWidget *radioWrite = nullptr;
    GtkWidget *radioRestore = nullptr;

    // version page
    GtkWidget *radioOfficial = nullptr;
    GtkWidget *radioCommunity = nullptr;
    GtkWidget *comboReleases = nullptr;
    GtkWidget *labelCommunityWip = nullptr;

    // drive page
    GtkWidget *boxVersion = nullptr;
    GtkWidget *comboVersion = nullptr;
    GtkWidget *boxArch = nullptr;
    GtkWidget *comboArch = nullptr;
    GtkWidget *boxFile = nullptr;
    GtkWidget *labelFile = nullptr;
    GtkWidget *boxDownload = nullptr;
    GtkWidget *checkErase = nullptr;
    GtkWidget *radioDirect = nullptr;
    GtkWidget *radioVentoy = nullptr;
    GtkWidget *boxAdvanced = nullptr;
    GtkWidget *comboPartition = nullptr;
    GtkWidget *comboDrive = nullptr;

    // download page
    GtkWidget *dlHeading = nullptr;
    GtkWidget *dlStatus = nullptr;
    GtkWidget *dlLeft = nullptr;
    GtkWidget *dlRight = nullptr;
    GtkWidget *dlProgress = nullptr;
    GtkWidget *dlInfo = nullptr;

    // restore page
    GtkWidget *rsHeading = nullptr;
    GtkWidget *rsSelectBox = nullptr;
    GtkWidget *rsCombo = nullptr;
    GtkWidget *rsWarning = nullptr;
    GtkWidget *rsProgressBox = nullptr;
    GtkWidget *rsProgress = nullptr;
    GtkWidget *rsRestored = nullptr;
    GtkWidget *rsError = nullptr;

    Releases releases;
    Drives drives;
    AppOptions options;

    int page = PAGE_MAIN;
    int mainSelect = SELECT_DOWNLOAD;
    bool eraseVariant = false;
    bool useVentoy = false;
    std::string ventoyMode = "gpt";
    bool updating = false;
    bool erasedThisRun = false;
    std::string restoreDriveId;
};

namespace
{

AppWindow *g_app = nullptr;

void refresh_all(AppWindow *app);
void set_page(AppWindow *app, int page);
void show_device_warning(AppWindow *app);
void show_cancel_dialog(AppWindow *app);
void show_about(AppWindow *app);

GtkWidget *page_box()
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 24);
    gtk_widget_set_margin_end(box, 24);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    return box;
}

GtkWidget *heading_label(const char *text)
{
    GtkWidget *label = gtk_label_new(nullptr);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    ui_label_set_heading(label, _(text));
    return label;
}

GtkWidget *section_label(const char *text)
{
    GtkWidget *label = gtk_label_new(nullptr);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gchar *escaped = g_markup_escape_text(_(text), -1);
    const std::string markup = strfmt("<b>%s</b>", escaped);
    gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
    g_free(escaped);
    return label;
}

GtkWidget *wrapping_label(const char *text = "")
{
    GtkWidget *label = gtk_label_new(_(text));
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    ui_label_set_wrap(label, TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 70);
    ui_add_class(label, "dim-label");
    return label;
}

GtkWidget *combo_new()
{
    GtkWidget *combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(combo, TRUE);
    return combo;
}

void combo_clear(GtkWidget *combo)
{
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(combo));
}

void set_visible(GtkWidget *widget, bool visible)
{
    if (widget)
        gtk_widget_set_visible(widget, visible ? TRUE : FALSE);
}

void set_markup_safe(GtkWidget *label, const std::string &markup)
{
    gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
}

void set_dim_none(GtkWidget *label, bool dim, const std::string &text)
{
    if (dim) {
        std::string markup = "<span foreground=\"gray\">" + text + "</span>";
        gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
    } else {
        gtk_label_set_text(GTK_LABEL(label), text.c_str());
    }
}

Releases::Variant *currentVariant(AppWindow *app)
{
    if (app->mainSelect == SELECT_WRITE)
        return app->releases.localVariant();
    return app->releases.variant();
}

Releases::Version *currentVersion(AppWindow *app)
{
    return app->releases.version();
}

Releases::Release *currentRelease(AppWindow *app)
{
    return app->releases.selected();
}

Drives::Drive *currentRestoreDrive(AppWindow *app)
{
    // Resolve the tracked identifier first so RESTORING/RESTORED/RESTORE_ERROR
    // drives stay selected after they leave the restoreable list.
    if (!app->restoreDriveId.empty()) {
        Drives::Drive *tracked = app->drives.findByIdentifier(app->restoreDriveId);
        if (tracked && (tracked->restoreStatus == Drives::CONTAINS_LIVE || tracked->restoreStatus == Drives::RESTORING || tracked->restoreStatus == Drives::RESTORED || tracked->restoreStatus == Drives::RESTORE_ERROR))
            return tracked;
    }
    std::vector<Drives::Drive *> list = app->drives.restoreableDrives();
    if (!list.empty()) {
        app->restoreDriveId = list[0]->identifier;
        return list[0];
    }
    return nullptr;
}

// ── About / confirmation dialogs ─────────────────────────────────────────

void show_about(AppWindow *app)
{
    GtkWidget *dialog = gtk_about_dialog_new();
    GtkAboutDialog *about = GTK_ABOUT_DIALOG(dialog);
    gtk_about_dialog_set_program_name(about, "AcreetionOS Media Writer");
    gtk_about_dialog_set_version(about, MEDIAWRITER_VERSION);
    gtk_about_dialog_set_comments(about, _("Write AcreetionOS images onto USB flash drives"));
    gtk_about_dialog_set_website(about, "https://github.com/spivanatalie64/AcreetionMediaWriter");
    gtk_about_dialog_set_website_label(about, "github.com/spivanatalie64/AcreetionMediaWriter");
    gtk_about_dialog_set_copyright(about, "Copyright © 2026 Natalie Spiva\nBased on Fedora Media Writer by the Fedora Project");
    gtk_about_dialog_set_license_type(about, GTK_LICENSE_GPL_2_0);
    gtk_about_dialog_set_logo_icon_name(about, "org.acreetionos.MediaWriter");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
    gtk_window_present(GTK_WINDOW(dialog));
}

struct ConfirmCtx {
    std::function<void()> onAccept;
};

void on_confirm_response(GtkDialog *dialog, int response, gpointer userData)
{
    auto *ctx = static_cast<ConfirmCtx *>(userData);
    const bool accept = (response == GTK_RESPONSE_ACCEPT);
    gtk_widget_set_visible(GTK_WIDGET(dialog), FALSE);
    ui_window_destroy(GTK_WINDOW(dialog));
    if (accept && ctx->onAccept)
        ctx->onAccept();
    delete ctx;
}

void on_error_response(GtkDialog *dialog, int, gpointer)
{
    ui_window_destroy(GTK_WINDOW(dialog));
}

void show_confirm(AppWindow *app, const std::string &title, const std::string &body, const std::string &acceptLabel, const std::string &cancelLabel, std::function<void()> onAccept)
{
    GtkWidget *dialog = gtk_message_dialog_new(GTK_WINDOW(app->window), static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT), GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", title.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", body.c_str());
    gtk_dialog_add_button(GTK_DIALOG(dialog), cancelLabel.c_str(), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), acceptLabel.c_str(), GTK_RESPONSE_ACCEPT);
    g_signal_connect(dialog, "response", G_CALLBACK(on_confirm_response), new ConfirmCtx{std::move(onAccept)});
    gtk_widget_set_visible(dialog, TRUE);
    gtk_window_present(GTK_WINDOW(dialog));
}

void start_flash(AppWindow *app, const std::string &confirmedDriveId)
{
    AppWindow *a = app;
    Drives::Drive *drive = nullptr;
    if (!confirmedDriveId.empty()) {
        drive = a->drives.findByIdentifier(confirmedDriveId);
        if (!drive) {
            GtkWidget *errDialog =
                gtk_message_dialog_new(GTK_WINDOW(a->window), static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT), GTK_MESSAGE_ERROR, GTK_BUTTONS_OK, "%s", _("The selected drive is no longer connected."));
            gtk_window_present(GTK_WINDOW(errDialog));
            g_signal_connect(errDialog, "response", G_CALLBACK(on_error_response), nullptr);
            refresh_all(a);
            return;
        }
    }

    Releases::Variant *variant = currentVariant(a);
    if (!variant)
        return;

    if (a->mainSelect != SELECT_WRITE) {
        if (variant->status != Releases::DOWNLOADING && variant->status != Releases::DOWNLOAD_VERIFYING && variant->status != Releases::READY) {
            a->releases.download(variant);
        }
    }

    if (drive) {
        a->drives.write(drive, variant, a->useVentoy, a->ventoyMode);
        set_page(a, PAGE_DOWNLOAD);
    } else {
        // Keep downloading (if needed) and let the user plug a drive in.
        set_page(a, PAGE_DOWNLOAD);
    }
    refresh_all(a);
}

void show_device_warning(AppWindow *app)
{
    Drives::Drive *drive = app->drives.selected();
    if (!drive)
        return;
    const std::string confirmedId = drive->identifier;
    const std::string sizeText = formatSize(static_cast<double>(drive->size));
    const std::string body = std::string(_("The entire device (all of ")) + sizeText + _(") will be erased and the selected image will be written to it. Do you want to continue?");

    Releases::Variant *variant = currentVariant(app);
    std::string accept;
    if (app->useVentoy)
        accept = _("Install Ventoy");
    else if (app->mainSelect == SELECT_WRITE || (variant && app->releases.isDownloaded(variant)))
        accept = _("Flash");
    else
        accept = _("Download & Flash");

    show_confirm(app, _("Erase confirmation"), body, accept, _("Cancel"), [app, confirmedId]() {
        start_flash(app, confirmedId);
    });
}

void show_cancel_dialog(AppWindow *app)
{
    Releases::Variant *variant = currentVariant(app);
    if (!variant)
        return;
    const Releases::Status status = variant->status;

    std::string title, body, cancelLabel;
    if (status == Releases::DOWNLOADING || status == Releases::DOWNLOAD_VERIFYING) {
        title = _("Cancel Download?");
        body = _("Download and media writing will be aborted. This process can be resumed any time later.");
        cancelLabel = _("Cancel Download");
    } else if (status == Releases::WRITING) {
        title = _("Cancel Writing?");
        body = _("Writing process will be aborted and your drive will have to be restored afterwards.");
        cancelLabel = _("Cancel Writing");
    } else {
        title = _("Cancel Verification?");
        body = _("This operation is safe to be cancelled.");
        cancelLabel = _("Cancel Verification");
    }

    show_confirm(app, title, body, cancelLabel, _("Continue"), [app]() {
        AppWindow *a = app;
        Drives::Drive *drive = a->drives.selected();
        Releases::Variant *v = currentVariant(a);
        const bool wasWriting = v && (v->status == Releases::WRITING || v->status == Releases::WRITE_VERIFYING);
        if (drive)
            a->drives.cancel(drive);
        if (a->page == PAGE_DOWNLOAD && wasWriting && drive)
            a->drives.setRestoreStatus(drive, Drives::CONTAINS_LIVE);
        if (v)
            a->releases.resetStatus(v);
        a->releases.cancelDownload();
        set_page(a, PAGE_MAIN);
    });
}

// ── UI construction ──────────────────────────────────────────────────────

void on_main_radio_toggled(GtkWidget *widget, AppWindow *app)
{
    if (app->updating || !ui_toggle_active(widget))
        return;
    if (widget == app->radioDownload)
        app->mainSelect = SELECT_DOWNLOAD;
    else if (widget == app->radioWrite)
        app->mainSelect = SELECT_WRITE;
    else
        app->mainSelect = SELECT_RESTORE;
    refresh_all(app);
}

void on_next_clicked(GtkButton *, AppWindow *app)
{
    if (app->page == PAGE_MAIN) {
        if (app->mainSelect == SELECT_WRITE)
            set_page(app, PAGE_DRIVE);
        else if (app->mainSelect == SELECT_RESTORE)
            set_page(app, PAGE_RESTORE);
        else
            set_page(app, PAGE_VERSION);
    } else if (app->page == PAGE_VERSION) {
        set_page(app, PAGE_DRIVE);
    } else if (app->page == PAGE_DRIVE) {
        Releases::Variant *variant = currentVariant(app);
        if (app->mainSelect == SELECT_WRITE) {
            if (!variant || variant->iso.empty())
                return;
            if (!app->drives.drives.empty())
                show_device_warning(app);
            else
                set_page(app, PAGE_DOWNLOAD);
            return;
        }
        if (!variant)
            return;
        // Start the download now; the drive page next step will confirm or
        // show the progress page when no drive is present.
        if (variant->status != Releases::DOWNLOADING && variant->status != Releases::DOWNLOAD_VERIFYING && variant->status != Releases::READY)
            app->releases.download(variant);
        if (!app->drives.drives.empty())
            show_device_warning(app);
        else
            set_page(app, PAGE_DOWNLOAD);
    } else if (app->page == PAGE_DOWNLOAD) {
        Releases::Variant *variant = currentVariant(app);
        Drives::Drive *drive = app->drives.selected();
        if (!variant)
            return;
        if (variant->status == Releases::FINISHED) {
            if (drive)
                app->drives.setRestoreStatus(drive, Drives::CONTAINS_LIVE);
            app->releases.resetStatus(variant);
            app->releases.cancelDownload();
            set_page(app, PAGE_MAIN);
        } else if (variant->status == Releases::READY || variant->status == Releases::FAILED || variant->status == Releases::FAILED_VERIFICATION || variant->status == Releases::FAILED_DOWNLOAD) {
            if (!drive)
                return;
            if (app->mainSelect != SELECT_WRITE && variant->status != Releases::READY)
                app->releases.download(variant);
            app->drives.write(drive, variant, app->useVentoy, app->ventoyMode);
            refresh_all(app);
        }
    } else if (app->page == PAGE_RESTORE) {
        Drives::Drive *drive = currentRestoreDrive(app);
        if (!drive)
            return;
        if (drive->restoreStatus == Drives::RESTORED || drive->restoreStatus == Drives::RESTORE_ERROR) {
            set_page(app, PAGE_MAIN);
        } else {
            app->drives.restore(drive);
            refresh_all(app);
        }
    }
}

void on_prev_clicked(GtkButton *, AppWindow *app)
{
    if (app->page == PAGE_MAIN) {
        show_about(app);
    } else if (app->page == PAGE_VERSION) {
        set_page(app, PAGE_MAIN);
    } else if (app->page == PAGE_DRIVE) {
        if (app->mainSelect == SELECT_WRITE)
            set_page(app, PAGE_MAIN);
        else
            set_page(app, PAGE_VERSION);
    } else if (app->page == PAGE_DOWNLOAD) {
        Releases::Variant *variant = currentVariant(app);
        if (!variant)
            return;
        if (variant->status == Releases::WRITING || variant->status == Releases::WRITE_VERIFYING || variant->status == Releases::DOWNLOADING || variant->status == Releases::DOWNLOAD_VERIFYING) {
            show_cancel_dialog(app);
        } else {
            if (Drives::Drive *drive = app->drives.selected()) {
                if (drive->isBusy())
                    app->drives.cancel(drive);
            }
            app->releases.resetStatus(variant);
            app->releases.cancelDownload();
            set_page(app, PAGE_MAIN);
        }
    } else if (app->page == PAGE_RESTORE) {
        set_page(app, PAGE_MAIN);
    }
}

void on_radio_source_toggled(GtkWidget *widget, AppWindow *app)
{
    if (app->updating || !ui_toggle_active(widget))
        return;
    app->releases.filterSource = (widget == app->radioOfficial) ? Releases::PRODUCT : Releases::SPINS;
    // Reset selection to the first release of the active filter.
    std::vector<int> idx = app->releases.filteredIndices();
    if (!idx.empty())
        app->releases.selectedIndex = idx[0];
    refresh_all(app);
}

void on_release_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    const int active = gtk_combo_box_get_active(combo);
    std::vector<int> idx = app->releases.filteredIndices();
    if (active >= 0 && active < static_cast<int>(idx.size()))
        app->releases.selectedIndex = idx[static_cast<size_t>(active)];
    refresh_all(app);
}

void on_version_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    Releases::Release *r = currentRelease(app);
    const int active = gtk_combo_box_get_active(combo);
    if (r && active >= 0 && active < static_cast<int>(r->versions.size())) {
        r->selectedVersion = active;
        r->versions[static_cast<size_t>(active)].selectedVariant = 0;
    }
    refresh_all(app);
}

void on_arch_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    Releases::Version *v = currentVersion(app);
    const int active = gtk_combo_box_get_active(combo);
    if (v && active >= 0 && active < static_cast<int>(v->variants.size()))
        v->selectedVariant = active;
    refresh_all(app);
}

void on_drive_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    const int active = gtk_combo_box_get_active(combo);
    if (active >= 0 && active < static_cast<int>(app->drives.drives.size())) {
        Drives::Drive *d = &app->drives.drives[static_cast<size_t>(active)];
        if (!d->isBusy() || active == app->drives.selectedIndex)
            app->drives.selectedIndex = active;
    }
    refresh_all(app);
}

void on_erase_toggled(GtkWidget *widget, AppWindow *app)
{
    if (app->updating)
        return;
    app->eraseVariant = ui_toggle_active(widget);
}

void on_method_toggled(GtkWidget *widget, AppWindow *app)
{
    if (app->updating || !ui_toggle_active(widget))
        return;
    app->useVentoy = (widget == app->radioVentoy);
    refresh_all(app);
}

void on_partition_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    app->ventoyMode = (gtk_combo_box_get_active(combo) == 1) ? "mbr" : "gpt";
}

struct FileDialogCtx {
    AppWindow *app;
    GtkFileChooserNative *native;
};

void on_file_response(GtkNativeDialog *native, int response, gpointer userData)
{
    auto *ctx = static_cast<FileDialogCtx *>(userData);
    AppWindow *app = ctx->app;
    if (response == GTK_RESPONSE_ACCEPT) {
        GFile *file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(native));
        if (file) {
            gchar *path = g_file_get_path(file);
            if (path)
                app->releases.selectLocalFile(path);
            g_free(path);
            g_object_unref(file);
        }
    }
    g_object_unref(ctx->native);
    delete ctx;
    refresh_all(app);
}

void on_select_file_clicked(GtkButton *, AppWindow *app)
{
    GtkFileChooserNative *native = gtk_file_chooser_native_new(_("Select an image file"), GTK_WINDOW(app->window), GTK_FILE_CHOOSER_ACTION_OPEN, _("_Open"), _("_Cancel"));

    GtkFileFilter *images = gtk_file_filter_new();
    gtk_file_filter_set_name(images, _("Image files"));
    gtk_file_filter_add_pattern(images, "*.iso");
    gtk_file_filter_add_pattern(images, "*.raw");
    gtk_file_filter_add_pattern(images, "*.xz");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), images);

    GtkFileFilter *all = gtk_file_filter_new();
    gtk_file_filter_set_name(all, _("All files"));
    gtk_file_filter_add_pattern(all, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), all);

    auto *ctx = new FileDialogCtx{app, native};
    g_signal_connect(native, "response", G_CALLBACK(on_file_response), ctx);
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(native));
}

void on_restore_changed(GtkComboBox *combo, AppWindow *app)
{
    if (app->updating)
        return;
    std::vector<Drives::Drive *> list = app->drives.restoreableDrives();
    const int active = gtk_combo_box_get_active(combo);
    if (active >= 0 && active < static_cast<int>(list.size()))
        app->restoreDriveId = list[static_cast<size_t>(active)]->identifier;
    refresh_all(app);
}

void build_ui(AppWindow *app)
{
    app->window = gtk_application_window_new(app->gtkApp);
    gtk_window_set_title(GTK_WINDOW(app->window), "AcreetionOS Media Writer");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 760, 620);
    gtk_window_set_icon_name(GTK_WINDOW(app->window), "org.acreetionos.MediaWriter");

    GtkWidget *header = gtk_header_bar_new();
    ui_header_bar_set_title(header, "AcreetionOS Media Writer");
    ui_header_bar_set_show_close_button(header, TRUE);
    gtk_window_set_titlebar(GTK_WINDOW(app->window), header);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    app->stack = gtk_stack_new();
    gtk_widget_set_vexpand(app->stack, TRUE);
    ui_box_append(root, app->stack);

    // ── Main page ─────────────────────────────────────────────────────
    GtkWidget *mainPage = page_box();
    GtkWidget *logo = ui_image_new_from_resource("/org/acreetionos/MediaWriter/logo.png");
    gtk_image_set_pixel_size(GTK_IMAGE(logo), 170);
    gtk_widget_set_halign(logo, GTK_ALIGN_CENTER);
    ui_box_append(mainPage, logo);
    ui_box_append(mainPage, heading_label("Select Image Source"));

    app->radioDownload = ui_radio_new(nullptr, _("Download automatically"));
    app->radioWrite = ui_radio_new(app->radioDownload, _("Select .iso file"));
    app->radioRestore = ui_radio_new(app->radioDownload, _("Restore a USB drive"));
    ui_toggle_set_active(app->radioDownload, TRUE);
    ui_box_append(mainPage, app->radioDownload);
    ui_box_append(mainPage, app->radioWrite);
    ui_box_append(mainPage, app->radioRestore);
    g_signal_connect(app->radioDownload, "toggled", G_CALLBACK(on_main_radio_toggled), app);
    g_signal_connect(app->radioWrite, "toggled", G_CALLBACK(on_main_radio_toggled), app);
    g_signal_connect(app->radioRestore, "toggled", G_CALLBACK(on_main_radio_toggled), app);

    // ── Version page ──────────────────────────────────────────────────
    GtkWidget *versionPage = page_box();
    ui_box_append(versionPage, heading_label("Select Release"));
    GtkWidget *selectFrom = gtk_label_new(_("Select from:"));
    gtk_label_set_xalign(GTK_LABEL(selectFrom), 0.0);
    ui_box_append(versionPage, selectFrom);
    app->radioOfficial = ui_radio_new(nullptr, _("Official Editions"));
    app->radioCommunity = ui_radio_new(app->radioOfficial, _("Community Editions"));
    ui_toggle_set_active(app->radioOfficial, TRUE);
    ui_box_append(versionPage, app->radioOfficial);
    ui_box_append(versionPage, app->radioCommunity);
    g_signal_connect(app->radioOfficial, "toggled", G_CALLBACK(on_radio_source_toggled), app);
    g_signal_connect(app->radioCommunity, "toggled", G_CALLBACK(on_radio_source_toggled), app);

    app->labelCommunityWip = wrapping_label("Community Editions are a work in progress. Check back soon!");
    ui_add_class(app->labelCommunityWip, "warning");
    ui_box_append(versionPage, app->labelCommunityWip);

    app->comboReleases = combo_new();
    ui_box_append(versionPage, app->comboReleases);
    g_signal_connect(app->comboReleases, "changed", G_CALLBACK(on_release_changed), app);

    // ── Drive page ────────────────────────────────────────────────────
    GtkWidget *drivePage = page_box();
    GtkWidget *driveScroll = ui_scrolled_window_new();
    gtk_widget_set_vexpand(driveScroll, TRUE);
    GtkWidget *driveContent = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    ui_scrolled_set_child(driveScroll, driveContent);

    ui_box_append(driveContent, heading_label("Flash Options"));

    app->boxVersion = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->boxVersion, section_label("Version"));
    app->comboVersion = combo_new();
    ui_box_append(app->boxVersion, app->comboVersion);
    g_signal_connect(app->comboVersion, "changed", G_CALLBACK(on_version_changed), app);
    ui_box_append(driveContent, app->boxVersion);

    app->boxArch = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->boxArch, section_label("Hardware Architecture"));
    app->comboArch = combo_new();
    ui_box_append(app->boxArch, app->comboArch);
    g_signal_connect(app->comboArch, "changed", G_CALLBACK(on_arch_changed), app);
    ui_box_append(driveContent, app->boxArch);

    app->boxFile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->boxFile, section_label("Selected file"));
    GtkWidget *fileRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->labelFile = gtk_label_new(_("None"));
    gtk_label_set_xalign(GTK_LABEL(app->labelFile), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(app->labelFile), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(app->labelFile, TRUE);
    ui_box_append(fileRow, app->labelFile);
    GtkWidget *selectButton = gtk_button_new_with_label(_("Select..."));
    g_signal_connect(selectButton, "clicked", G_CALLBACK(on_select_file_clicked), app);
    ui_box_append(fileRow, selectButton);
    ui_box_append(app->boxFile, fileRow);
    ui_box_append(driveContent, app->boxFile);

    GtkWidget *driveBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(driveBox, section_label("USB Drive"));
    app->comboDrive = combo_new();
    ui_box_append(driveBox, app->comboDrive);
    g_signal_connect(app->comboDrive, "changed", G_CALLBACK(on_drive_changed), app);
    ui_box_append(driveContent, driveBox);

    app->boxDownload = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->boxDownload, section_label("Download"));
    app->checkErase = ui_check_new(_("Delete download after flashing"));
    g_signal_connect(app->checkErase, "toggled", G_CALLBACK(on_erase_toggled), app);
    ui_box_append(app->boxDownload, app->checkErase);
    ui_box_append(driveContent, app->boxDownload);

    GtkWidget *methodBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(methodBox, section_label("Flash Method"));
    GtkWidget *methodRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    app->radioDirect = ui_radio_new(nullptr, _("Direct Flash"));
    app->radioVentoy = ui_radio_new(app->radioDirect, _("Ventoy"));
    gtk_widget_set_tooltip_text(app->radioDirect, _("Flash directly to the drive (dd-style)"));
    gtk_widget_set_tooltip_text(app->radioVentoy, _("Install Ventoy — multi-boot USB where you drop ISOs onto a partition"));
    ui_toggle_set_active(app->radioDirect, TRUE);
    g_signal_connect(app->radioDirect, "toggled", G_CALLBACK(on_method_toggled), app);
    g_signal_connect(app->radioVentoy, "toggled", G_CALLBACK(on_method_toggled), app);
    ui_box_append(methodRow, app->radioDirect);
    ui_box_append(methodRow, app->radioVentoy);
    ui_box_append(methodBox, methodRow);
    ui_box_append(driveContent, methodBox);

    app->boxAdvanced = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->boxAdvanced, section_label("Advanced"));
    app->comboPartition = combo_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboPartition), _("GPT (UEFI)"));
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboPartition), _("MBR (BIOS/Legacy)"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboPartition), 0);
    g_signal_connect(app->comboPartition, "changed", G_CALLBACK(on_partition_changed), app);
    ui_box_append(app->boxAdvanced, app->comboPartition);
    ui_box_append(driveContent, app->boxAdvanced);

    ui_box_append(drivePage, driveScroll);

    // ── Download page ─────────────────────────────────────────────────
    GtkWidget *downloadPage = page_box();
    app->dlHeading = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->dlHeading), 0.0);
    ui_label_set_wrap(app->dlHeading, TRUE);
    ui_box_append(downloadPage, app->dlHeading);
    app->dlStatus = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->dlStatus), 0.0);
    ui_label_set_wrap(app->dlStatus, TRUE);
    ui_add_class(app->dlStatus, "dim-label");
    ui_box_append(downloadPage, app->dlStatus);
    GtkWidget *sizeRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    app->dlLeft = gtk_label_new("");
    app->dlRight = gtk_label_new("");
    ui_box_append(sizeRow, app->dlLeft);
    ui_box_append(sizeRow, app->dlRight);
    ui_box_append(downloadPage, sizeRow);
    app->dlProgress = gtk_progress_bar_new();
    gtk_widget_set_hexpand(app->dlProgress, TRUE);
    ui_box_append(downloadPage, app->dlProgress);
    app->dlInfo = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->dlInfo), 0.0);
    ui_label_set_wrap(app->dlInfo, TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(app->dlInfo), 72);
    ui_box_append(downloadPage, app->dlInfo);

    // ── Restore page ──────────────────────────────────────────────────
    GtkWidget *restorePage = page_box();
    app->rsHeading = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->rsHeading), 0.0);
    ui_box_append(restorePage, app->rsHeading);

    app->rsSelectBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    ui_box_append(app->rsSelectBox, section_label("Select a drive to restore"));
    app->rsCombo = combo_new();
    ui_box_append(app->rsSelectBox, app->rsCombo);
    g_signal_connect(app->rsCombo, "changed", G_CALLBACK(on_restore_changed), app);
    ui_box_append(restorePage, app->rsSelectBox);

    app->rsWarning = wrapping_label();
    ui_box_append(restorePage, app->rsWarning);

    app->rsProgressBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *rsWait = wrapping_label("Please wait while AcreetionOS Media Writer restores your portable drive.");
    ui_box_append(app->rsProgressBox, rsWait);
    app->rsProgress = gtk_progress_bar_new();
    gtk_widget_set_hexpand(app->rsProgress, TRUE);
    ui_box_append(app->rsProgressBox, app->rsProgress);
    ui_box_append(restorePage, app->rsProgressBox);

    app->rsRestored = wrapping_label("Your drive was successfully restored!");
    ui_box_append(restorePage, app->rsRestored);
    app->rsError = wrapping_label("Unfortunately, an error occurred during the process. Please try restoring the drive using your system tools.");
    ui_box_append(restorePage, app->rsError);

    // ── Stack + bottom bar ────────────────────────────────────────────
    gtk_stack_add_named(GTK_STACK(app->stack), mainPage, "main");
    gtk_stack_add_named(GTK_STACK(app->stack), versionPage, "version");
    gtk_stack_add_named(GTK_STACK(app->stack), drivePage, "drive");
    gtk_stack_add_named(GTK_STACK(app->stack), downloadPage, "download");
    gtk_stack_add_named(GTK_STACK(app->stack), restorePage, "restore");

    GtkWidget *bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(bottom, 24);
    gtk_widget_set_margin_end(bottom, 24);
    gtk_widget_set_margin_top(bottom, 8);
    gtk_widget_set_margin_bottom(bottom, 16);
    app->prevButton = gtk_button_new_with_label(_("Previous"));
    app->nextButton = gtk_button_new_with_label(_("Next"));
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    ui_box_append(bottom, app->prevButton);
    ui_box_append(bottom, spacer);
    ui_box_append(bottom, app->nextButton);
    g_signal_connect(app->prevButton, "clicked", G_CALLBACK(on_prev_clicked), app);
    g_signal_connect(app->nextButton, "clicked", G_CALLBACK(on_next_clicked), app);
    ui_box_append(root, bottom);

    ui_window_set_child(GTK_WINDOW(app->window), root);
    ui_show_all(app->window);
}

// ── Per-page refresh ─────────────────────────────────────────────────────

void refresh_main(AppWindow *app)
{
    std::vector<Drives::Drive *> restoreable = app->drives.restoreableDrives();
    const bool hasRestore = !restoreable.empty();
    set_visible(app->radioRestore, hasRestore);
    std::string label;
    if (restoreable.size() == 1)
        label = std::string(_("Restore ")) + restoreable[0]->name;
    else if (restoreable.size() > 1)
        label = std::string(_("Restore a USB drive")) + " (" + std::to_string(restoreable.size()) + " " + _("available") + ")";
    else
        label = _("Restore a USB drive");
    ui_toggle_set_label(app->radioRestore, label.c_str());
    if (app->mainSelect == SELECT_RESTORE && !hasRestore)
        app->mainSelect = SELECT_DOWNLOAD;
}

void refresh_version(AppWindow *app)
{
    const int filter = app->releases.filterSource;
    combo_clear(app->comboReleases);
    std::vector<int> idx = app->releases.filteredIndices();
    int activePos = -1;
    for (size_t i = 0; i < idx.size(); ++i) {
        const auto &rel = app->releases.releases[static_cast<size_t>(idx[i])];
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboReleases), rel.name.c_str());
        if (idx[i] == app->releases.selectedIndex)
            activePos = static_cast<int>(i);
    }
    if (activePos < 0 && !idx.empty()) {
        activePos = 0;
        app->releases.selectedIndex = idx[0];
    }
    if (!idx.empty())
        gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboReleases), activePos);
    set_visible(app->labelCommunityWip, filter == Releases::SPINS && idx.empty());
}

void refresh_drive(AppWindow *app)
{
    set_visible(app->boxVersion, app->mainSelect != SELECT_WRITE);
    set_visible(app->boxArch, app->mainSelect != SELECT_WRITE);
    set_visible(app->boxFile, app->mainSelect == SELECT_WRITE);
    set_visible(app->boxDownload, app->mainSelect != SELECT_WRITE);
    set_visible(app->boxAdvanced, app->useVentoy);
    set_visible(app->checkErase, app->mainSelect != SELECT_WRITE);

    if (app->mainSelect != SELECT_WRITE) {
        Releases::Release *r = currentRelease(app);
        combo_clear(app->comboVersion);
        if (r && !r->versions.empty()) {
            for (const auto &v : r->versions)
                gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboVersion), v.name.c_str());
            if (r->selectedVersion >= static_cast<int>(r->versions.size()))
                r->selectedVersion = 0;
            // Skip a prerelease newest version when a final one exists, but
            // only for the initial default so the user can still pick it.
            if (!r->versionDefaultApplied) {
                r->versionDefaultApplied = true;
                if (r->versions.size() > 1 && r->selectedVersion == 0 && r->versions[0].status != "" && r->versions[0].status != "final") {
                    for (size_t i = 1; i < r->versions.size(); ++i) {
                        if (r->versions[i].status.empty() || r->versions[i].status == "final") {
                            r->selectedVersion = static_cast<int>(i);
                            break;
                        }
                    }
                }
            }
            gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboVersion), r->selectedVersion);
        }

        Releases::Version *ver = currentVersion(app);
        combo_clear(app->comboArch);
        if (ver && !ver->variants.empty()) {
            for (const auto &var : ver->variants)
                gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboArch), var.name.c_str());
            if (ver->selectedVariant >= static_cast<int>(ver->variants.size()))
                ver->selectedVariant = 0;
            gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboArch), ver->selectedVariant);
        }
    }

    if (app->mainSelect == SELECT_WRITE) {
        Releases::Variant *v = app->releases.localVariant();
        if (v && !v->iso.empty())
            set_dim_none(app->labelFile, false, baseName(v->iso));
        else
            set_dim_none(app->labelFile, true, _("None"));
    }

    combo_clear(app->comboDrive);
    if (app->drives.drives.empty()) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboDrive), _("There are no portable drives connected"));
        gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboDrive), 0);
        gtk_widget_set_sensitive(app->comboDrive, FALSE);
    } else {
        gtk_widget_set_sensitive(app->comboDrive, TRUE);
        for (const auto &d : app->drives.drives)
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->comboDrive), d.name.c_str());
        if (app->drives.selectedIndex >= static_cast<int>(app->drives.drives.size()))
            app->drives.selectedIndex = 0;
        gtk_combo_box_set_active(GTK_COMBO_BOX(app->comboDrive), app->drives.selectedIndex);
    }

    if (ui_toggle_active(app->checkErase) != app->eraseVariant)
        ui_toggle_set_active(app->checkErase, app->eraseVariant);
}

void refresh_download(AppWindow *app)
{
    Releases::Variant *variant = currentVariant(app);
    Drives::Drive *drive = app->drives.selected();
    if (!variant) {
        gtk_label_set_text(GTK_LABEL(app->dlHeading), "");
        gtk_label_set_text(GTK_LABEL(app->dlStatus), "");
        gtk_label_set_text(GTK_LABEL(app->dlInfo), "");
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->dlProgress), 0);
        return;
    }

    const bool local = app->mainSelect == SELECT_WRITE;
    std::string fileLabel;
    if (local) {
        fileLabel = !variant->iso.empty() ? baseName(variant->iso) : _("None");
    } else if (Releases::Release *r = currentRelease(app)) {
        Releases::Version *ver = currentVersion(app);
        fileLabel = r->name + " " + (ver ? ver->name : "");
    }

    std::string heading;
    const Releases::Status status = variant->status;
    if (status == Releases::FINISHED)
        heading = strfmt(_("%s Successfully Written"), fileLabel.c_str());
    else if (status == Releases::WRITING)
        heading = strfmt(_("Writing %s"), fileLabel.c_str());
    else if (status == Releases::DOWNLOADING)
        heading = strfmt(_("Downloading %s"), fileLabel.c_str());
    else if (status == Releases::PREPARING)
        heading = strfmt(_("Preparing %s"), fileLabel.c_str());
    else if (status == Releases::READY)
        heading = strfmt(_("Ready to write %s"), fileLabel.c_str());
    else if (status == Releases::FAILED_DOWNLOAD)
        heading = strfmt(_("Failed to download %s"), fileLabel.c_str());
    else
        heading = app->releases.statusString(variant);

    std::string statusStr = app->releases.statusString(variant);
    if ((status == Releases::FAILED_VERIFICATION || status == Releases::FAILED) && app->drives.drives.empty())
        statusStr = _("Your drive was unplugged during the process");

    const bool isDownloading = status == Releases::DOWNLOADING;
    const double left = variant->progressTo - variant->progressValue;
    std::string leftStr, rightStr;
    if (isDownloading && left > 0) {
        if (left < 1024.0) {
            leftStr = " (" + std::to_string(static_cast<long long>(left));
            rightStr = std::string(" ") + _("B left)");
        } else if (left < 1024.0 * 1024.0) {
            leftStr = strfmt(" (%.1f", left / 1024.0);
            rightStr = std::string(" ") + _("KB left)");
        } else if (left < 1024.0 * 1024.0 * 1024.0) {
            leftStr = strfmt(" (%.1f", left / 1024.0 / 1024.0);
            rightStr = std::string(" ") + _("MB left)");
        } else {
            leftStr = strfmt(" (%.1f", left / 1024.0 / 1024.0 / 1024.0);
            rightStr = std::string(" ") + _("GB left)");
        }
    }

    gchar *escapedHeading = g_markup_escape_text(heading.c_str(), -1);
    std::string headingMarkup = std::string("<span size=\"large\" weight=\"bold\">") + escapedHeading + "</span>";
    g_free(escapedHeading);
    gtk_label_set_markup(GTK_LABEL(app->dlHeading), headingMarkup.c_str());
    gtk_label_set_text(GTK_LABEL(app->dlStatus), statusStr.c_str());
    set_visible(app->dlStatus, statusStr != heading);
    gtk_label_set_text(GTK_LABEL(app->dlLeft), leftStr.c_str());
    gtk_label_set_text(GTK_LABEL(app->dlRight), rightStr.c_str());
    set_visible(app->dlLeft, isDownloading && left > 0);
    set_visible(app->dlRight, isDownloading && left > 0);

    double fraction = 0.0;
    if (status == Releases::DOWNLOADING || status == Releases::DOWNLOAD_VERIFYING) {
        fraction = variant->progressTo > 0 ? variant->progressValue / variant->progressTo : 0.0;
    } else if (status == Releases::WRITING || status == Releases::WRITE_VERIFYING) {
        fraction = (drive && drive->progressTo > 0) ? drive->progress / drive->progressTo : 0.0;
    } else if (status == Releases::FINISHED) {
        fraction = 1.0;
    }
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->dlProgress), CLAMP(fraction, 0.0, 1.0));

    std::vector<std::string> lines;
    if (status == Releases::DOWNLOADING || status == Releases::DOWNLOAD_VERIFYING)
        lines.push_back(_("Downloads are saved to the downloads folder."));
    if (!app->drives.drives.empty() && (status == Releases::FAILED || status == Releases::FAILED_VERIFICATION || status == Releases::READY))
        lines.push_back(strfmt(_("By writing, you will lose all of the data on %s."), drive ? drive->name.c_str() : ""));
    if (status == Releases::READY && app->drives.drives.empty())
        lines.push_back(_("Please insert an USB drive."));
    if (status == Releases::WRITE_VERIFYING || status == Releases::WRITING)
        lines.push_back(_("Your drive will be resized to a smaller capacity. You may resize it back to normal by using AcreetionOS Media Writer. This will remove installation media from your drive."));
    if (app->releases.selected() && app->releases.selected()->isLocal)
        lines.push_back(std::string(_("Selected: ")) + fileLabel);
    if (drive && !drive->isBusy() && drive->size > 160ULL * 1024 * 1024 * 1024 && status != Releases::WRITING && status != Releases::WRITE_VERIFYING && status != Releases::FINISHED)
        lines.push_back(strfmt(_("The selected drive's size is %s. It's possible you have selected an external drive by accident!"), app->drives.readableSize(drive->size).c_str()));
    if (status == Releases::FINISHED)
        lines.push_back(strfmt(_("Restart and boot from %s to start using %s."), drive ? drive->name.c_str() : "N/A", fileLabel.c_str()));
    if (!variant->errorString.empty())
        lines.push_back(variant->errorString);

    std::string info;
    for (const auto &l : lines) {
        if (!info.empty())
            info += "\n";
        info += l;
    }
    gtk_label_set_text(GTK_LABEL(app->dlInfo), info.c_str());

    // Only "downloaded" workflows may delete the image; never touch a local
    // file the user picked.
    if (status == Releases::FINISHED && app->eraseVariant && !app->erasedThisRun && app->mainSelect != SELECT_WRITE) {
        app->erasedThisRun = true;
        if (variant->iso.empty() || g_file_test(variant->iso.c_str(), G_FILE_TEST_EXISTS))
            app->releases.erase(variant);
    } else if (status != Releases::FINISHED) {
        app->erasedThisRun = false;
    }
}

void refresh_restore(AppWindow *app)
{
    std::vector<Drives::Drive *> list = app->drives.restoreableDrives();
    Drives::Drive *selected = currentRestoreDrive(app);

    set_visible(app->rsSelectBox, list.size() > 1);
    combo_clear(app->rsCombo);
    int active = -1;
    for (size_t i = 0; i < list.size(); ++i) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->rsCombo), list[i]->name.c_str());
        if (list[i] == selected)
            active = static_cast<int>(i);
    }
    if (active >= 0)
        gtk_combo_box_set_active(GTK_COMBO_BOX(app->rsCombo), active);

    std::string heading;
    if (selected) {
        gchar *esc = g_markup_escape_text(selected->name.c_str(), -1);
        heading = std::string(_("Restore Drive <b>")) + esc + "</b>";
        g_free(esc);
        ui_label_set_heading_markup(app->rsHeading, heading.c_str());
    } else {
        ui_label_set_heading(app->rsHeading, _("Restore Drive"));
    }

    const int st = selected ? selected->restoreStatus : Drives::CLEAN;
    set_visible(app->rsWarning, selected && st == Drives::CONTAINS_LIVE);
    gtk_label_set_text(GTK_LABEL(app->rsWarning),
                       _("To reclaim all space available on the drive, it has to be restored to its factory settings. The live system and all saved data will be deleted.\n\n"
                         "You don't need to restore the drive if you want to write another live system to it.\n\n"
                         "Do you want to restore it to factory settings?"));
    set_visible(app->rsProgressBox, selected && st == Drives::RESTORING);
    set_visible(app->rsRestored, selected && st == Drives::RESTORED);
    set_visible(app->rsError, selected && st == Drives::RESTORE_ERROR);
    if (selected) {
        const double f = selected->progressTo > 0 ? selected->progress / selected->progressTo : 0;
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->rsProgress), CLAMP(f, 0.0, 1.0));
    }

    // Leave the page once there is nothing to restore (same behaviour as the
    // Qt RestorePage); do it from idle so we never recurse into refresh_all.
    if (list.empty() && selected == nullptr && app->page == PAGE_RESTORE) {
        g_idle_add(
            [](gpointer data) -> gboolean {
                auto *a = static_cast<AppWindow *>(data);
                if (a->page == PAGE_RESTORE)
                    set_page(a, PAGE_MAIN);
                return G_SOURCE_REMOVE;
            },
            app);
    }
}

void refresh_buttons(AppWindow *app)
{
    bool prevVisible = true, nextVisible = true, nextEnabled = true;
    std::string prevText = _("Previous"), nextText = _("Next");

    if (app->page == PAGE_MAIN) {
        prevText = _("About");
        nextText = _("Next");
    } else if (app->page == PAGE_VERSION) {
        // defaults
    } else if (app->page == PAGE_DRIVE) {
        Releases::Variant *variant = currentVariant(app);
        nextEnabled = app->mainSelect != SELECT_WRITE || (variant && !variant->iso.empty());
        if (app->mainSelect == SELECT_WRITE || (variant && app->releases.isDownloaded(variant)))
            nextText = _("Flash");
        else
            nextText = _("Download & Flash");
    } else if (app->page == PAGE_DOWNLOAD) {
        Releases::Variant *variant = currentVariant(app);
        const Releases::Status status = variant ? variant->status : Releases::PREPARING;
        prevVisible = status != Releases::FINISHED;
        prevText = _("Cancel");
        nextVisible = false;
        if (status == Releases::FINISHED) {
            nextVisible = true;
            nextText = _("Finish");
        } else if (status == Releases::READY || status == Releases::FAILED_VERIFICATION || status == Releases::FAILED || status == Releases::FAILED_DOWNLOAD) {
            if (!app->drives.drives.empty()) {
                nextVisible = true;
                nextText = (status == Releases::READY) ? _("Write") : _("Retry");
            }
        }
        nextEnabled = nextVisible;
    } else if (app->page == PAGE_RESTORE) {
        Drives::Drive *drive = currentRestoreDrive(app);
        const int st = drive ? drive->restoreStatus : Drives::CLEAN;
        prevVisible = drive && st != Drives::RESTORED && st != Drives::RESTORING && st != Drives::RESTORE_ERROR;
        prevText = _("Previous");
        nextVisible = drive && st != Drives::RESTORING;
        nextEnabled = drive && (st == Drives::RESTORED || st == Drives::RESTORE_ERROR || st == Drives::CONTAINS_LIVE);
        nextText = (drive && (st == Drives::RESTORED || st == Drives::RESTORE_ERROR)) ? _("Finish") : _("Restore");
    }

    set_visible(app->prevButton, prevVisible);
    set_visible(app->nextButton, nextVisible);
    gtk_button_set_label(GTK_BUTTON(app->prevButton), prevText.c_str());
    gtk_button_set_label(GTK_BUTTON(app->nextButton), nextText.c_str());
    gtk_widget_set_sensitive(app->nextButton, nextEnabled);
}

void refresh_all(AppWindow *app)
{
    if (!app || app->updating)
        return;
    app->updating = true;
    refresh_main(app);
    if (app->page == PAGE_VERSION)
        refresh_version(app);
    else if (app->page == PAGE_DRIVE)
        refresh_drive(app);
    else if (app->page == PAGE_DOWNLOAD)
        refresh_download(app);
    else if (app->page == PAGE_RESTORE)
        refresh_restore(app);
    refresh_buttons(app);
    app->updating = false;
}

void set_page(AppWindow *app, int page)
{
    // Returning to the main page starts a fresh workflow; drop the
    // download-delete setting so it cannot follow the user to a local image.
    if (page == PAGE_MAIN)
        app->eraseVariant = false;
    app->page = page;
    static const char *names[] = {"main", "version", "drive", "download", "restore"};
    gtk_stack_set_visible_child_name(GTK_STACK(app->stack), names[page]);
    refresh_all(app);
}

void app_activate(GtkApplication *gtkApp, gpointer userData)
{
    AppWindow *app = static_cast<AppWindow *>(userData);
    app_window_present(app);
    (void)gtkApp;
}

} // namespace

AppWindow *app_window_new(GtkApplication *application, const AppOptions &options)
{
    auto *app = new AppWindow;
    app->gtkApp = application;
    app->options = options;
    g_app = app;

    app->releases.releasesDir = options.releasesDir;
    app->releases.releasesUrl = options.releasesUrl;
    app->releases.noUserAgent = options.noUserAgent;

    build_ui(app);

    app->releases.changed = [app]() {
        refresh_all(app);
    };
    app->releases.dataChanged = [app]() {
        refresh_all(app);
    };
    app->releases.downloadFinished = [app]() {
        refresh_all(app);
    };
    app->drives.drivesChanged = [app]() {
        refresh_all(app);
    };
    app->drives.progressChanged = [app]() {
        refresh_all(app);
    };

    app->releases.init();
    app->drives.init(G_APPLICATION(application));

    refresh_all(app);
    return app;
}

void app_window_present(AppWindow *appWindow)
{
    if (!appWindow || !appWindow->window)
        return;
    gtk_widget_set_visible(appWindow->window, TRUE);
    gtk_window_present(GTK_WINDOW(appWindow->window));
}
