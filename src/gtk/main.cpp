/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 * Copyright (C) 2016 Martin Bříza <mbriza@redhat.com>
 *
 * Native GTK frontend entry point for Linux.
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

#include "window.h"

#include <gtk/gtk.h>
#include <libintl.h>
#include <locale.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifndef MEDIAWRITER_VERSION
#define MEDIAWRITER_VERSION "5.4.1"
#endif

namespace
{

void printHelp()
{
    std::printf("AcreetionOS Media Writer %s\n\n", MEDIAWRITER_VERSION);
    std::printf("mediawriter [--no-user-agent] [--releasesUrl <json-url>] [--releasesDir <dir-url>] [--logging|-l] [--verbose|-v]\n\n");
    std::printf("  --releasesUrl <json-url>  URL of the releases.json manifest\n");
    std::printf("  --releasesDir <dir-url>   Base URL hosting the release artifacts\n");
    std::printf("  --no-user-agent           Do not send the AcreetionOS Media Writer user agent\n");
    std::printf("  --logging, -l             Write debug output to ~/Documents/AcreetionOSMediaWriter.log\n");
    std::printf("  --verbose, -v             Verbose debug output to stderr\n");
    std::printf("  --help                    Show this help\n");
}

// Returns -1 to continue, 0 for --help, 1 for an argument error.
int parseOptions(int argc, char **argv, AppOptions &opts)
{
    bool help = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--verbose" || arg == "-v") {
            opts.verbose = true;
        } else if (arg == "--logging" || arg == "-l") {
            opts.logging = true;
        } else if (arg == "--no-user-agent") {
            opts.noUserAgent = true;
        } else if (arg == "--releasesUrl") {
            if (i + 1 >= argc) {
                printHelp();
                return 1;
            }
            opts.releasesUrl = argv[++i];
        } else if (arg == "--releasesDir") {
            if (i + 1 >= argc) {
                printHelp();
                return 1;
            }
            opts.releasesDir = argv[++i];
            if (opts.releasesUrl.empty())
                opts.releasesUrl = opts.releasesDir + "releases.json";
        } else if (arg == "--help" || arg == "-h") {
            help = true;
        }
    }
    if (help) {
        printHelp();
        return 0;
    }
    if (opts.releasesDir.empty() || opts.releasesDir.back() != '/')
        opts.releasesDir += "/";
    if (opts.releasesUrl.empty())
        opts.releasesUrl = opts.releasesDir + "releases.json";
    return -1;
}

struct LogState {
    FILE *file = nullptr;
    bool verbose = false;
};

LogState g_logState;

void logHandler(const gchar *domain, GLogLevelFlags level, const gchar *message, gpointer)
{
    const char *prefix = "INFO";
    if (level & G_LOG_LEVEL_ERROR)
        prefix = "ERROR";
    else if (level & G_LOG_LEVEL_CRITICAL)
        prefix = "CRITICAL";
    else if (level & G_LOG_LEVEL_WARNING)
        prefix = "WARNING";
    else if (level & G_LOG_LEVEL_DEBUG)
        prefix = "DEBUG";

    if (g_logState.file) {
        fprintf(g_logState.file, "%s: %s%s%s\n", prefix, domain ? domain : "", domain ? ": " : "", message);
        fflush(g_logState.file);
    }
    if (g_logState.verbose || !g_logState.file) {
        if (g_logState.verbose || (level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING)))
            fprintf(stderr, "%s: %s%s%s\n", prefix, domain ? domain : "", domain ? ": " : "", message);
    }
    if (level & G_LOG_FLAG_FATAL)
        abort();
}

void setupLogging(const AppOptions &opts)
{
    if (!opts.logging && !opts.verbose)
        return;

    g_logState.verbose = opts.verbose;
    if (opts.logging) {
        const gchar *docs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
        if (!docs || !*docs)
            docs = g_get_home_dir();
        const std::string path = std::string(docs ? docs : ".") + "/AcreetionOSMediaWriter.log";
        g_logState.file = fopen(path.c_str(), "w");
    }
    g_log_set_handler(nullptr, static_cast<GLogLevelFlags>(G_LOG_LEVEL_MASK | G_LOG_FLAG_FATAL), logHandler, nullptr);
    if (opts.verbose)
        g_setenv("G_MESSAGES_DEBUG", "all", TRUE);
}

struct MainCtx {
    AppOptions options;
    AppWindow *window = nullptr;
};

void onActivate(GtkApplication *app, gpointer userData)
{
    auto *ctx = static_cast<MainCtx *>(userData);
    if (!ctx->window)
        ctx->window = app_window_new(app, ctx->options);
    app_window_present(ctx->window);
}

} // namespace

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    bindtextdomain("mediawriter", LOCALEDIR);
    bind_textdomain_codeset("mediawriter", "UTF-8");
    textdomain("mediawriter");

    MainCtx ctx;
    const int parseResult = parseOptions(argc, argv, ctx.options);
    if (parseResult >= 0)
        return parseResult;

    setupLogging(ctx.options);

    GtkApplication *app = gtk_application_new("org.acreetionos.MediaWriter", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(onActivate), &ctx);
    // Options were already parsed above; only hand argv[0] to GApplication.
    const int status = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    return status;
}
