/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 *
 * GTK3/GTK4 compatibility shims so the Linux frontend builds against either
 * toolkit. GTK3 is the default because Cinnamon is GTK3; -DMW_GTK4=ON
 * builds the GTK4 variant for GTK4 desktops.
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

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gtk/gtk.h>

#if GTK_MAJOR_VERSION >= 4
#define MW_GTK4 1
#else
#define MW_GTK3 1
#endif

static inline bool ui_is_gtk4()
{
#if defined(MW_GTK4)
    return true;
#else
    return false;
#endif
}

static inline void ui_add_class(GtkWidget *widget, const char *cls)
{
#if defined(MW_GTK4)
    gtk_widget_add_css_class(widget, cls);
#else
    gtk_style_context_add_class(gtk_widget_get_style_context(widget), cls);
#endif
}

static inline void ui_remove_class(GtkWidget *widget, const char *cls)
{
#if defined(MW_GTK4)
    gtk_widget_remove_css_class(widget, cls);
#else
    gtk_style_context_remove_class(gtk_widget_get_style_context(widget), cls);
#endif
}

static inline void ui_box_append(GtkWidget *box, GtkWidget *child)
{
#if defined(MW_GTK4)
    gtk_box_append(GTK_BOX(box), child);
#else
    gtk_box_pack_start(GTK_BOX(box), child, FALSE, FALSE, 0);
#endif
}

static inline void ui_box_prepend(GtkWidget *box, GtkWidget *child)
{
#if defined(MW_GTK4)
    gtk_box_prepend(GTK_BOX(box), child);
#else
    gtk_box_pack_start(GTK_BOX(box), child, FALSE, FALSE, 0);
#endif
}

static inline void ui_window_set_child(GtkWindow *window, GtkWidget *child)
{
#if defined(MW_GTK4)
    gtk_window_set_child(window, child);
#else
    gtk_container_add(GTK_CONTAINER(window), child);
#endif
}

static inline void ui_scrolled_set_child(GtkWidget *scrolled, GtkWidget *child)
{
#if defined(MW_GTK4)
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), child);
#else
    gtk_container_add(GTK_CONTAINER(scrolled), child);
#endif
}

static inline GtkWidget *ui_scrolled_window_new()
{
#if defined(MW_GTK4)
    return gtk_scrolled_window_new();
#else
    return gtk_scrolled_window_new(nullptr, nullptr);
#endif
}

static inline void ui_show_all(GtkWidget *widget)
{
#if defined(MW_GTK3)
    gtk_widget_show_all(widget);
#else
    (void)widget;
#endif
}

static inline GtkWidget *ui_radio_new(GtkWidget *group, const char *label)
{
#if defined(MW_GTK4)
    GtkWidget *w = gtk_check_button_new_with_label(label);
    if (group)
        gtk_check_button_set_group(GTK_CHECK_BUTTON(w), GTK_CHECK_BUTTON(group));
    return w;
#else
    return gtk_radio_button_new_with_label_from_widget(group ? GTK_RADIO_BUTTON(group) : nullptr, label);
#endif
}

static inline GtkWidget *ui_check_new(const char *label)
{
    return gtk_check_button_new_with_label(label);
}

static inline gboolean ui_toggle_active(GtkWidget *widget)
{
#if defined(MW_GTK4)
    return gtk_check_button_get_active(GTK_CHECK_BUTTON(widget));
#else
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(widget));
#endif
}

static inline void ui_toggle_set_active(GtkWidget *widget, gboolean active)
{
#if defined(MW_GTK4)
    gtk_check_button_set_active(GTK_CHECK_BUTTON(widget), active);
#else
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget), active);
#endif
}

static inline void ui_toggle_set_label(GtkWidget *widget, const char *label)
{
#if defined(MW_GTK4)
    gtk_check_button_set_label(GTK_CHECK_BUTTON(widget), label);
#else
    gtk_button_set_label(GTK_BUTTON(widget), label);
#endif
}

static inline void ui_window_destroy(GtkWindow *window)
{
#if defined(MW_GTK4)
    gtk_window_destroy(window);
#else
    gtk_widget_destroy(GTK_WIDGET(window));
#endif
}

static inline GtkWidget *ui_image_new_from_resource(const char *resource)
{
#if defined(MW_GTK4)
    return gtk_image_new_from_resource(resource);
#else
    return gtk_image_new_from_resource(resource);
#endif
}

// The app logo is 1284x816; scale it down for the page so it does not force
// the window wider than the screen (GtkImage::pixel-size only affects icons).
static inline GtkWidget *ui_image_new_from_resource_width(const char *resource, int width)
{
    GdkPixbuf *pixbuf = gdk_pixbuf_new_from_resource_at_scale(resource, width, -1, TRUE, nullptr);
    if (!pixbuf)
        return gtk_image_new_from_resource(resource);
    GtkWidget *image = gtk_image_new_from_pixbuf(pixbuf);
    g_object_unref(pixbuf);
    return image;
}

static inline void ui_label_set_heading(GtkWidget *label, const char *text)
{
    // Escape markup then wrap in a large bold span; GTK theme colour applies.
    gchar *escaped = g_markup_escape_text(text ? text : "", -1);
    gchar *markup = g_strdup_printf("<span size=\"x-large\" weight=\"bold\">%s</span>", escaped);
    gtk_label_set_markup(GTK_LABEL(label), markup);
    g_free(markup);
    g_free(escaped);
}

static inline void ui_label_set_heading_markup(GtkWidget *label, const char *markup)
{
    gchar *wrapped = g_strdup_printf("<span size=\"x-large\" weight=\"bold\">%s</span>", markup ? markup : "");
    gtk_label_set_markup(GTK_LABEL(label), wrapped);
    g_free(wrapped);
}

static inline void ui_label_set_wrap(GtkWidget *label, gboolean wrap)
{
#if defined(MW_GTK4)
    gtk_label_set_wrap(GTK_LABEL(label), wrap);
#else
    gtk_label_set_line_wrap(GTK_LABEL(label), wrap);
#endif
}

static inline void ui_header_bar_set_title(GtkWidget *header, const char *title)
{
#if defined(MW_GTK4)
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(header), gtk_label_new(title));
#else
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), title);
#endif
}

static inline void ui_header_bar_set_show_close_button(GtkWidget *header, gboolean show)
{
#if defined(MW_GTK3)
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), show);
#else
    (void)header;
    (void)show;
#endif
}

static inline void ui_widget_margin(GtkWidget *widget, int margin)
{
    gtk_widget_set_margin_start(widget, margin);
    gtk_widget_set_margin_end(widget, margin);
    gtk_widget_set_margin_top(widget, margin);
    gtk_widget_set_margin_bottom(widget, margin);
}
