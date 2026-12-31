/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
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

#include "releases.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>
#include <sys/stat.h>
#include <unistd.h>

#include "isomd5/libcheckisomd5.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace
{

std::string lower(std::string s)
{
    for (auto &c : s)
        c = static_cast<char>(g_ascii_tolower(c));
    return s;
}

std::string trim(const std::string &s)
{
    size_t a = 0, b = s.size();
    while (a < b && g_ascii_isspace(s[a]))
        ++a;
    while (b > a && g_ascii_isspace(s[b - 1]))
        --b;
    return s.substr(a, b - a);
}

std::string baseName(const std::string &path)
{
    const size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string archDescription(const std::string &abbr)
{
    const std::string a = lower(abbr);
    if (a == "x86_64" || a == "amd64")
        return "Intel/AMD 64bit";
    if (a == "x86" || a == "i386" || a == "i686")
        return "Intel/AMD 32bit";
    if (a == "armv7hl" || a == "armhfp")
        return "ARM v7";
    if (a == "aarch64" || a == "arm64")
        return "AArch64";
    return abbr;
}

bool isKnownArch(const std::string &abbr)
{
    const std::string a = lower(abbr);
    return a == "x86_64" || a == "x86" || a == "i386" || a == "i686" || a == "armv7hl" || a == "armhfp" || a == "aarch64" || a == "arm64";
}

std::string statusTextFor(Releases::Status status)
{
    switch (status) {
    case Releases::PREPARING:
        return "Preparing";
    case Releases::DOWNLOADING:
        return "Downloading";
    case Releases::DOWNLOAD_VERIFYING:
        return "Checking the download";
    case Releases::READY:
        return "Ready to write";
    case Releases::WRITING_NOT_POSSIBLE:
        return "Image file was saved to your downloads folder. Writing is not possible";
    case Releases::WRITING:
        return "Writing";
    case Releases::WRITE_VERIFYING:
        return "Checking the written data";
    case Releases::FINISHED:
        return "Finished!";
    case Releases::FAILED_VERIFICATION:
        return "The written data is corrupted";
    case Releases::FAILED_DOWNLOAD:
        return "Download failed";
    case Releases::FAILED:
        return "Error";
    }
    return "";
}

} // namespace

struct Releases::Impl {
    Releases *q = nullptr;
    SoupSession *session = nullptr;

    // fetch state
    enum FetchStage { NONE, MANIFEST, LISTING, SUMS } stage = NONE;
    std::string pendingHtml;
    std::unordered_map<std::string, std::string> shaSums;
    SoupMessage *fetchMsg = nullptr;

    // download state
    GCancellable *dlCancel = nullptr;
    Variant *dlVariant = nullptr;
    SoupMessage *dlMsg = nullptr;
    GInputStream *dlStream = nullptr;
    int dlFd = -1;
    GChecksum *dlHash = nullptr;
    int64_t dlOffset = 0;
    int64_t dlTotal = 0;
    bool dlCancelled = false;
    bool verifyCancelled = false;
    guint64 dlGen = 0;

    struct DlCallbackCtx {
        Impl *impl = nullptr;
        guint64 gen = 0;
    };

    void fetchPage(const std::string &url, std::function<void(bool, const std::string &)> cb);
    void cleanupDownload();
    void startDownloadRequest();
    void onSendReady(GAsyncResult *res);
    void startReadLoop();
    void onRead(GObject *source, GAsyncResult *res);
    void finishDownload();
    void failDownload(const std::string &message);

    static void sendReadyCb(GObject *source, GAsyncResult *res, gpointer data);
    static void readReadyCb(GObject *source, GAsyncResult *res, gpointer data);
};

// ── Version / Release helpers ────────────────────────────────────────────

Releases::Variant *Releases::Version::selectedVariantPtr()
{
    if (selectedVariant >= 0 && selectedVariant < static_cast<int>(variants.size()))
        return &variants[static_cast<size_t>(selectedVariant)];
    return nullptr;
}

Releases::Variant *Releases::Version::variantAt(int index)
{
    if (index >= 0 && index < static_cast<int>(variants.size()))
        return &variants[static_cast<size_t>(index)];
    return nullptr;
}

Releases::Version *Releases::Release::selectedVersionPtr()
{
    if (selectedVersion >= 0 && selectedVersion < static_cast<int>(versions.size()))
        return &versions[static_cast<size_t>(selectedVersion)];
    return nullptr;
}

std::string Releases::Release::sourceString() const
{
    switch (source) {
    case SPINS:
    case LABS:
    case EMERGING:
        return "Community Editions";
    case OTHER:
        return "Other";
    default:
        return "";
    }
}

std::string Releases::Variant::fullName() const
{
    return name;
}

// ── Construction / metadata ──────────────────────────────────────────────

Releases::Releases()
    : d(new Impl)
{
    d->q = this;
    d->session = soup_session_new();
}

Releases::~Releases()
{
    cancelDownload();
    if (d->dlStream)
        g_object_unref(d->dlStream);
    if (d->dlHash)
        g_checksum_free(d->dlHash);
    if (d->dlCancel)
        g_object_unref(d->dlCancel);
    if (d->session)
        g_object_unref(d->session);
    delete d;
}

std::string Releases::downloadDir()
{
    const gchar *downloads = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (downloads && *downloads)
        return std::string(downloads);
    const gchar *home = g_get_home_dir();
    return std::string(home ? home : ".") + "/Downloads";
}

std::string Releases::userAgent() const
{
    std::string ua = "AcreetionOSMediaWriter/" MEDIAWRITER_VERSION " (";
    const gchar *pretty = g_get_prgname();
    if (pretty)
        ua += pretty;
    ua += "); Linux";
    return ua;
}

void Releases::init()
{
    // Metadata (display names, summaries, community entries).
    GError *err = nullptr;
    GBytes *metaBytes = g_resources_lookup_data("/org/acreetionos/MediaWriter/metadata.json", G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
    if (metaBytes) {
        gsize len = 0;
        const char *data = static_cast<const char *>(g_bytes_get_data(metaBytes, &len));
        JsonParser *parser = json_parser_new();
        if (json_parser_load_from_data(parser, data, static_cast<gssize>(len), nullptr)) {
            JsonNode *root = json_parser_get_root(parser);
            if (root && JSON_NODE_HOLDS_ARRAY(root)) {
                JsonArray *arr = json_node_get_array(root);
                const guint n = json_array_get_length(arr);
                for (guint i = 0; i < n; ++i) {
                    JsonObject *obj = json_array_get_object_element(arr, i);
                    if (!obj)
                        continue;
                    Release r;
                    r.index = static_cast<int>(releases.size());
                    auto str = [&](const char *key) -> std::string {
                        if (!json_object_has_member(obj, key))
                            return "";
                        const gchar *v = json_object_get_string_member(obj, key);
                        return v ? v : "";
                    };
                    r.subvariant = str("subvariant");
                    r.name = str("name");
                    r.summary = str("summary");
                    r.category = str("category");
                    r.icon = str("icon");
                    const std::string cat = lower(r.category);
                    r.source = cat == "product" ? PRODUCT : cat == "spins" ? SPINS : cat == "labs" ? LABS : cat == "emerging" ? EMERGING : OTHER;
                    if (json_object_has_member(obj, "description")) {
                        JsonArray *desc = json_object_get_array_member(obj, "description");
                        for (guint j = 0; desc && j < json_array_get_length(desc); ++j) {
                            const gchar *part = json_array_get_string_element(desc, j);
                            if (part)
                                r.description += part;
                        }
                    }
                    releases.push_back(std::move(r));
                }
            }
        }
        g_object_unref(parser);
        g_bytes_unref(metaBytes);
    }
    g_clear_error(&err);

    // Local file pseudo-release.
    {
        Release local;
        local.index = static_cast<int>(releases.size());
        local.name = "Custom image";
        local.summary = "Pick a file from your drive(s)";
        local.description =
            "<p>Here you can choose a OS image from your hard drive to be written to your flash disk</p>"
            "<p>Currently it is only supported to write raw disk images (.iso or .bin)</p>";
        local.subvariant = "Other";
        local.category = "local";
        local.source = LOCAL;
        local.isLocal = true;
        local.icon = "folder";
        Version v;
        v.number = 0;
        v.status = "";
        Variant var;
        var.name = "Intel/AMD 64bit";
        var.arch = "x86_64";
        var.status = READY;
        v.variants.push_back(var);
        local.versions.push_back(v);
        releases.push_back(std::move(local));
    }

    // Embedded manifest fallback so the app works offline.
    GBytes *relBytes = g_resources_lookup_data("/org/acreetionos/MediaWriter/releases.json", G_RESOURCE_LOOKUP_FLAGS_NONE, nullptr);
    if (relBytes) {
        gsize len = 0;
        const char *data = static_cast<const char *>(g_bytes_get_data(relBytes, &len));
        processJson(std::string(data, len));
        g_bytes_unref(relBytes);
    }

    if (releasesUrl.empty())
        releasesUrl = releasesDir + "releases.json";
    if (dataChanged)
        dataChanged();
    // Same as the Qt frontend: refresh the release list from the server in
    // the background after the embedded data is shown.
    fetchReleases();
}

Releases::Release *Releases::findOrCreateRelease(const std::string &releaseName, const std::string &category)
{
    const std::string relLower = lower(releaseName);
    const std::string catLower = lower(category);
    for (auto &r : releases) {
        if (r.isLocal)
            continue;
        // Match the metadata subvariant against either the release name or
        // the category (same rule the Qt model used). Matching r.category
        // directly would send every "product" ISO to the first edition.
        if (lower(r.subvariant) == relLower || lower(r.subvariant) == catLower)
            return &r;
    }
    for (auto &r : releases) {
        if (r.isLocal)
            continue;
        if (lower(r.subvariant).find(relLower) != std::string::npos || lower(r.name).find(relLower) != std::string::npos)
            return &r;
    }
    // Dynamically discovered edition (directory-listing fallback).
    Release r;
    r.index = static_cast<int>(releases.size());
    r.subvariant = releaseName;
    r.name = releaseName;
    r.summary = "";
    r.category = category;
    r.source = catLower == "spins" ? SPINS : PRODUCT;
    // Insert before the local release so local stays last.
    releases.insert(releases.end() - 1, std::move(r));
    for (size_t i = 0; i < releases.size(); ++i)
        releases[i].index = static_cast<int>(i);
    return &releases[releases.size() - 2];
}

void Releases::addUrl(const std::string &release, int versionNumber, const std::string &status, const std::string &category, const std::string &architecture, const std::string &url, const std::string &sha256, int64_t size)
{
    if (!isKnownArch(architecture))
        return;
    Release *r = findOrCreateRelease(release, category);
    if (!r)
        return;

    Version *ver = nullptr;
    for (auto &v : r->versions) {
        if (v.number == versionNumber) {
            ver = &v;
            break;
        }
    }
    auto setVersionName = [](Version &v, const std::string &st) {
        const std::string s = lower(st);
        if (s == "alpha")
            v.name = std::to_string(v.number) + " Alpha";
        else if (s == "beta")
            v.name = std::to_string(v.number) + " Beta";
        else if (s == "rc" || s == "candidate")
            v.name = std::to_string(v.number) + " Release Candidate";
        else
            v.name = std::to_string(v.number);
    };
    if (ver && !status.empty()) {
        // Same precedence as the Qt model: FINAL beats RC beats BETA beats
        // ALPHA. Promotion updates the name; a downgrade is ignored.
        auto rank = [](const std::string &s) {
            const std::string l = lower(s);
            if (l == "alpha")
                return 3;
            if (l == "beta")
                return 2;
            if (l == "rc" || l == "candidate")
                return 1;
            return 0;
        };
        if (rank(status) <= rank(ver->status)) {
            ver->status = lower(status);
            setVersionName(*ver, ver->status);
        }
    }
    if (!ver) {
        Version v;
        v.number = versionNumber;
        v.status = lower(status);
        setVersionName(v, v.status);
        // Newest version first, same as the Qt model.
        auto pos = std::find_if(r->versions.begin(), r->versions.end(), [&](const Version &x) {
            return x.number < versionNumber;
        });
        auto it = r->versions.insert(pos, std::move(v));
        ver = &*it;
        // Keep selectedVersion pointing at the first (newest) entry when possible.
        r->selectedVersion = 0;
    }

    Variant *existing = nullptr;
    for (auto &var : ver->variants) {
        if (lower(var.arch) == lower(architecture)) {
            existing = &var;
            break;
        }
    }
    if (existing) {
        if (!url.empty())
            existing->url = url;
        if (!sha256.empty())
            existing->sha256 = sha256;
        if (size > 0)
            existing->size = size;
    } else {
        Variant var;
        var.arch = architecture;
        var.name = archDescription(architecture);
        var.url = url;
        var.sha256 = sha256;
        var.size = size;
        var.status = PREPARING;
        ver->variants.push_back(std::move(var));
    }
}

void Releases::processJson(const std::string &text)
{
    JsonParser *parser = json_parser_new();
    if (!json_parser_load_from_data(parser, text.c_str(), static_cast<gssize>(text.size()), nullptr)) {
        g_object_unref(parser);
        return;
    }
    JsonNode *root = json_parser_get_root(parser);
    if (!root || !JSON_NODE_HOLDS_ARRAY(root)) {
        g_object_unref(parser);
        return;
    }

    JsonArray *arr = json_node_get_array(root);
    const guint n = json_array_get_length(arr);
    for (guint i = 0; i < n; ++i) {
        JsonObject *obj = json_array_get_object_element(arr, i);
        if (!obj)
            continue;
        auto str = [&](const char *key) -> std::string {
            if (!json_object_has_member(obj, key))
                return "";
            const gchar *v = json_object_get_string_member(obj, key);
            return v ? v : "";
        };
        std::string arch = lower(str("arch"));
        std::string url = str("link");
        std::string category = lower(str("variant"));
        std::string release = lower(str("subvariant"));
        std::string versionWithStatus = lower(str("version"));
        std::string sha256 = str("sha256");
        std::string sizeStr = str("size");

        if (release == "cloud" || release == "cloud_base" || release == "everything" || release == "minimal" || release == "docker" || release == "docker_base")
            continue;
        if (url.size() < 3 || url.substr(url.size() - 3) != "iso")
            continue;
        if (url.find("-osb-") != std::string::npos || url.find("-provisioner-") != std::string::npos)
            continue;

        GRegex *re = g_regex_new("(\\d+)\\s*(\\S+)?", static_cast<GRegexCompileFlags>(0), static_cast<GRegexMatchFlags>(0), nullptr);
        GMatchInfo *match = nullptr;
        if (!g_regex_match(re, versionWithStatus.c_str(), static_cast<GRegexMatchFlags>(0), &match)) {
            g_match_info_free(match);
            g_regex_unref(re);
            continue;
        }
        gchar *num = g_match_info_fetch(match, 1);
        gchar *st = g_match_info_fetch(match, 2);
        const int version = num ? atoi(num) : 0;
        std::string status = st ? st : "";
        g_free(num);
        g_free(st);
        g_match_info_free(match);
        g_regex_unref(re);

        const int64_t size = sizeStr.empty() ? 0 : g_ascii_strtoll(sizeStr.c_str(), nullptr, 10);
        if (!release.empty() && !url.empty() && !arch.empty())
            addUrl(release, version, status, category, arch, url, sha256, size);
    }
    g_object_unref(parser);
}

void Releases::parseSha256Sums(const std::string &text)
{
    d->shaSums.clear();
    gchar **lines = g_strsplit(text.c_str(), "\n", -1);
    for (int i = 0; lines[i]; ++i) {
        const std::string line = trim(lines[i]);
        if (line.empty() || line[0] == '#')
            continue;
        gchar **parts = g_strsplit_set(line.c_str(), " \t", -1);
        std::vector<std::string> tokens;
        for (int k = 0; parts[k]; ++k) {
            if (parts[k][0])
                tokens.emplace_back(parts[k]);
        }
        g_strfreev(parts);
        if (tokens.size() < 2)
            continue;
        std::string hash = tokens[0];
        std::string name = tokens[1];
        auto isHex = [](const std::string &s) {
            if (s.size() != 64)
                return false;
            for (char c : s)
                if (!g_ascii_isxdigit(c))
                    return false;
            return true;
        };
        if (!isHex(hash) && isHex(name))
            std::swap(hash, name);
        if (!isHex(hash))
            continue;
        d->shaSums[baseName(name)] = lower(hash);
    }
    g_strfreev(lines);
}

void Releases::processHtmlListing(const std::string &html)
{
    GRegex *isoRe = g_regex_new("<a\\s+href=\"([^\"]+\\.iso)\"[^>]*>", static_cast<GRegexCompileFlags>(0), static_cast<GRegexMatchFlags>(0), nullptr);
    GRegex *fileRe = g_regex_new("^(.+?)[-_]([\\d.]+)-([\\w_]+)\\.iso$", static_cast<GRegexCompileFlags>(0), static_cast<GRegexMatchFlags>(0), nullptr);
    GMatchInfo *match = nullptr;
    g_regex_match(isoRe, html.c_str(), static_cast<GRegexMatchFlags>(0), &match);
    while (g_match_info_matches(match)) {
        gchar *filenameC = g_match_info_fetch(match, 1);
        std::string filename = filenameC ? filenameC : "";
        g_free(filenameC);
        g_match_info_next(match, nullptr);
        if (filename.empty() || filename.find('/') != std::string::npos)
            continue;

        GMatchInfo *fm = nullptr;
        if (!g_regex_match(fileRe, filename.c_str(), static_cast<GRegexMatchFlags>(0), &fm)) {
            g_match_info_free(fm);
            continue;
        }
        gchar *relC = g_match_info_fetch(fm, 1);
        gchar *verC = g_match_info_fetch(fm, 2);
        gchar *archC = g_match_info_fetch(fm, 3);
        std::string release = lower(relC ? relC : "");
        std::string versionStr = verC ? verC : "";
        std::string arch = lower(archC ? archC : "");
        g_free(relC);
        g_free(verC);
        g_free(archC);
        g_match_info_free(fm);

        int version = 0;
        const size_t dot = versionStr.find('.');
        if (dot != std::string::npos)
            version = atoi(versionStr.substr(0, dot).c_str());
        else
            version = atoi(versionStr.c_str());

        std::string category = "product";
        if (release.find("_kde") != std::string::npos || release.find("_xfce") != std::string::npos || release.find("_gnome") != std::string::npos || release.find("_spin") != std::string::npos
            || release.find("_community") != std::string::npos || release.find("_lxqt") != std::string::npos || release.find("_mate") != std::string::npos || release.find("_budgie") != std::string::npos
            || release.find("_sway") != std::string::npos)
            category = "spins";

        std::string sha;
        const auto found = d->shaSums.find(filename);
        if (found != d->shaSums.end())
            sha = found->second;

        addUrl(release, version, "", category, arch, releasesDir + filename, sha, 0);
    }
    g_match_info_free(match);
    g_regex_unref(isoRe);
    g_regex_unref(fileRe);
}

// ── Async fetch ──────────────────────────────────────────────────────────

namespace
{
struct FetchCtx {
    std::function<void(bool, const std::string &)> cb;
    SoupMessage *msg = nullptr;
};
} // namespace

static void onPageRead(GObject *source, GAsyncResult *res, gpointer userData)
{
    auto *ctx = static_cast<FetchCtx *>(userData);
    GError *err = nullptr;
    GBytes *bytes = soup_session_send_and_read_finish(SOUP_SESSION(source), res, &err);
    if (!bytes) {
        std::string msg = err ? err->message : "request failed";
        g_clear_error(&err);
        if (ctx->msg)
            g_object_unref(ctx->msg);
        ctx->cb(false, msg);
        delete ctx;
        return;
    }
    const guint status = soup_message_get_status(ctx->msg);
    gsize len = 0;
    const char *data = static_cast<const char *>(g_bytes_get_data(bytes, &len));
    std::string body = (status >= 200 && status < 300) ? std::string(data ? data : "", len) : "";
    bool ok = status >= 200 && status < 300;
    std::string errorText = ok ? "" : ("HTTP " + std::to_string(status));
    g_bytes_unref(bytes);
    g_object_unref(ctx->msg);
    ctx->cb(ok, ok ? body : errorText);
    delete ctx;
}

void Releases::Impl::fetchPage(const std::string &url, std::function<void(bool, const std::string &)> cb)
{
    SoupMessage *msg = soup_message_new("GET", url.c_str());
    if (!msg) {
        cb(false, "Invalid URL");
        return;
    }
    if (q->noUserAgent) {
        soup_message_headers_remove(soup_message_get_request_headers(msg), "User-Agent");
    } else {
        const std::string ua = q->userAgent();
        soup_message_headers_replace(soup_message_get_request_headers(msg), "User-Agent", ua.c_str());
    }
    auto *ctx = new FetchCtx{std::move(cb), msg};
    soup_session_send_and_read_async(session, msg, G_PRIORITY_DEFAULT, nullptr, onPageRead, ctx);
}

void Releases::fetchReleases()
{
    d->stage = Impl::MANIFEST;
    const std::string manifestUrl = releasesUrl;
    d->fetchPage(manifestUrl, [this, manifestUrl](bool ok, const std::string &body) {
        if (ok) {
            // A JSON array is the structured manifest.
            gsize start = 0;
            while (start < body.size() && g_ascii_isspace(body[start]))
                ++start;
            if (start < body.size() && body[start] == '[') {
                processJson(body);
                d->stage = Impl::NONE;
                if (dataChanged)
                    dataChanged();
                if (changed)
                    changed();
                return;
            }
        }
        // Fall back to the HTML directory listing, then SHA256SUMS.
        d->stage = Impl::LISTING;
        d->fetchPage(releasesDir, [this](bool ok2, const std::string &html) {
            if (!ok2) {
                d->stage = Impl::NONE;
                if (dataChanged)
                    dataChanged();
                return;
            }
            d->pendingHtml = html;
            d->stage = Impl::SUMS;
            d->fetchPage(releasesDir + "SHA256SUMS", [this](bool ok3, const std::string &sums) {
                if (ok3)
                    parseSha256Sums(sums);
                processHtmlListing(d->pendingHtml);
                d->pendingHtml.clear();
                d->shaSums.clear();
                d->stage = Impl::NONE;
                if (dataChanged)
                    dataChanged();
                if (changed)
                    changed();
            });
        });
    });
}

// ── Selection / local file ───────────────────────────────────────────────

Releases::Release *Releases::selected()
{
    if (selectedIndex >= 0 && selectedIndex < static_cast<int>(releases.size()))
        return &releases[static_cast<size_t>(selectedIndex)];
    return nullptr;
}

Releases::Release *Releases::localRelease()
{
    for (auto &r : releases)
        if (r.isLocal)
            return &r;
    return nullptr;
}

Releases::Version *Releases::version()
{
    Release *r = selected();
    return r ? r->selectedVersionPtr() : nullptr;
}

Releases::Variant *Releases::variant()
{
    Version *v = version();
    return v ? v->selectedVariantPtr() : nullptr;
}

Releases::Variant *Releases::localVariant()
{
    Release *r = localRelease();
    if (!r || r->versions.empty())
        return nullptr;
    return r->versions[0].variantAt(0);
}

std::vector<int> Releases::filteredIndices() const
{
    std::vector<int> out;
    for (size_t i = 0; i < releases.size(); ++i) {
        const Release &r = releases[i];
        if (r.isLocal)
            continue;
        if (filterSource == PRODUCT && r.source == PRODUCT)
            out.push_back(static_cast<int>(i));
        else if (filterSource == SPINS && r.source != PRODUCT && r.source != LOCAL)
            out.push_back(static_cast<int>(i));
        else if (filterSource != PRODUCT && filterSource != SPINS && static_cast<int>(r.source) == filterSource)
            out.push_back(static_cast<int>(i));
    }
    return out;
}

void Releases::selectLocalFile(const std::string &path)
{
    Release *local = localRelease();
    if (!local)
        return;

    Variant *v = localVariant();
    if (!v)
        return;

    if (path.empty()) {
        v->iso.clear();
        v->size = 0;
        v->status = PREPARING;
        v->errorString.clear();
        v->progressValue = 0;
        v->progressTo = 0;
    } else {
        GStatBuf st;
        if (g_stat(path.c_str(), &st) != 0)
            return;
        if (!g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR))
            return;
        v->iso = path;
        v->size = st.st_size;
        v->status = READY;
        v->errorString.clear();
        v->url.clear();
        v->sha256.clear();
        v->name = baseName(path);
    }
    if (changed)
        changed();
}

void Releases::clearLocalFile()
{
    selectLocalFile("");
}

// ── Download ─────────────────────────────────────────────────────────────

std::string Releases::statusString(const Variant *v) const
{
    if (!v)
        return "";
    if (v->status == READY && !v->errorString.empty()) {
        // error text shown separately; status stays Ready
    }
    return statusTextFor(v->status);
}

std::string Releases::statusStringFor(Status status)
{
    return statusTextFor(status);
}

bool Releases::isDownloaded(const Variant *v) const
{
    if (!v)
        return false;
    if (!v->iso.empty() && g_file_test(v->iso.c_str(), G_FILE_TEST_EXISTS))
        return true;
    if (v->url.empty())
        return false;
    const std::string path = downloadDir() + "/" + baseName(v->url);
    return g_file_test(path.c_str(), G_FILE_TEST_EXISTS);
}

void Releases::resetStatus(Variant *v)
{
    if (!v)
        return;
    if (!v->iso.empty() && v->status != DOWNLOADING && v->status != DOWNLOAD_VERIFYING) {
        v->status = READY;
    } else if (v->status != DOWNLOADING && v->status != DOWNLOAD_VERIFYING) {
        v->status = PREPARING;
        v->progressValue = 0;
    }
    v->errorString.clear();
    if (changed)
        changed();
}

void Releases::erase(Variant *v)
{
    if (!v || v->iso.empty())
        return;
    if (g_unlink(v->iso.c_str()) == 0) {
        v->iso.clear();
        if (changed)
            changed();
    }
}

void Releases::Impl::cleanupDownload()
{
    if (dlFd >= 0) {
        close(dlFd);
        dlFd = -1;
    }
    if (dlStream) {
        g_object_unref(dlStream);
        dlStream = nullptr;
    }
    if (dlHash) {
        g_checksum_free(dlHash);
        dlHash = nullptr;
    }
    if (dlMsg) {
        g_object_unref(dlMsg);
        dlMsg = nullptr;
    }
    if (dlCancel) {
        g_object_unref(dlCancel);
        dlCancel = nullptr;
    }
    dlVariant = nullptr;
    dlOffset = 0;
    dlTotal = 0;
}

void Releases::cancelDownload()
{
    d->verifyCancelled = true;
    d->dlGen++; // invalidate any pending send/read callbacks from this op
    Variant *v = d->dlVariant;
    if (v && (v->status == DOWNLOADING || v->status == DOWNLOAD_VERIFYING)) {
        // Leave a resumable state (the .part file stays) instead of leaving
        // the variant stuck in an active status.
        v->status = PREPARING;
        v->progressValue = 0;
        if (changed)
            changed();
    }
    if (!d->dlVariant && !d->dlStream && !d->dlCancel && d->dlFd < 0)
        return;
    d->dlCancelled = true;
    if (d->dlCancel)
        g_cancellable_cancel(d->dlCancel);
    d->cleanupDownload();
    d->dlCancelled = false;
}

static int verifyProgressCb(void *data, long long offset, long long total)
{
    auto *impl = static_cast<Releases::Impl *>(data);
    if (impl->dlCancelled || impl->verifyCancelled)
        return 1;
    if (impl->dlVariant) {
        impl->dlVariant->progressValue = static_cast<double>(offset);
        impl->dlVariant->progressTo = static_cast<double>(total > 0 ? total : 1);
        if (impl->q->changed)
            impl->q->changed();
    }
    while (g_main_context_iteration(nullptr, FALSE)) { }
    return 0;
}

void Releases::download(Variant *v)
{
    if (!v)
        return;

    if (v->url.empty() && !v->iso.empty()) {
        v->status = READY;
        if (changed)
            changed();
        return;
    }

    const std::string finalPath = downloadDir() + "/" + baseName(v->url);
    if (g_file_test(finalPath.c_str(), G_FILE_TEST_EXISTS)) {
        v->iso = finalPath;
        v->temporaryPath.clear();
        v->status = READY;
        GStatBuf st;
        if (g_stat(finalPath.c_str(), &st) == 0)
            v->size = st.st_size;
        v->errorString.clear();
        if (changed)
            changed();
        if (downloadFinished)
            downloadFinished();
        return;
    }

    cancelDownload();

    g_mkdir_with_parents(downloadDir().c_str(), 0755);

    v->errorString.clear();
    v->status = DOWNLOADING;
    v->progressValue = 0;
    v->progressTo = static_cast<double>(v->size);
    v->temporaryPath = finalPath + ".part";

    // Create the .part path now, before any helper is pointed at it: a write
    // can start while the download is still fetching headers.
    {
        int tfd = g_open(v->temporaryPath.c_str(), O_WRONLY | O_CREAT, 0644);
        if (tfd >= 0)
            close(tfd);
    }

    d->dlGen++;
    d->dlVariant = v;
    d->dlCancelled = false;
    d->verifyCancelled = false;
    d->dlCancel = g_cancellable_new();
    d->dlFd = -1;
    d->dlHash = g_checksum_new(G_CHECKSUM_SHA256);
    d->dlOffset = 0;
    d->dlTotal = v->size;

    // Resume a partial download when possible.
    GStatBuf st;
    if (g_stat(v->temporaryPath.c_str(), &st) == 0 && st.st_size > 0) {
        d->dlOffset = st.st_size;
        int rfd = g_open(v->temporaryPath.c_str(), O_RDONLY, 0);
        if (rfd >= 0) {
            char buf[65536];
            ssize_t n;
            while ((n = read(rfd, buf, sizeof(buf))) > 0)
                g_checksum_update(d->dlHash, reinterpret_cast<const guchar *>(buf), n);
            close(rfd);
        }
    }

    d->startDownloadRequest();
    if (changed)
        changed();
}

void Releases::Impl::startDownloadRequest()
{
    if (!dlVariant)
        return;
    std::string url = dlVariant->url;
    dlMsg = soup_message_new("GET", url.c_str());
    if (!dlMsg) {
        failDownload("Invalid URL");
        return;
    }
    if (q->noUserAgent) {
        soup_message_headers_remove(soup_message_get_request_headers(dlMsg), "User-Agent");
    } else {
        const std::string ua = q->userAgent();
        soup_message_headers_replace(soup_message_get_request_headers(dlMsg), "User-Agent", ua.c_str());
    }
    if (dlOffset > 0) {
        const std::string range = "bytes=" + std::to_string(dlOffset) + "-";
        soup_message_headers_replace(soup_message_get_request_headers(dlMsg), "Range", range.c_str());
    }

    auto *ctx = new DlCallbackCtx{this, dlGen};
    soup_session_send_async(session, dlMsg, G_PRIORITY_DEFAULT, dlCancel, sendReadyCb, ctx);
}

void Releases::Impl::sendReadyCb(GObject *, GAsyncResult *res, gpointer data)
{
    auto *ctx = static_cast<DlCallbackCtx *>(data);
    Impl *impl = ctx->impl;
    const guint64 gen = ctx->gen;
    delete ctx;
    if (gen != impl->dlGen)
        return; // stale callback from a cancelled/replaced download
    impl->onSendReady(res);
}

void Releases::Impl::onSendReady(GAsyncResult *res)
{
    GError *err = nullptr;
    GInputStream *stream = soup_session_send_finish(session, res, &err);
    if (!stream) {
        const std::string message = err ? err->message : "Download failed";
        g_clear_error(&err);
        failDownload(message);
        return;
    }
    if (dlCancelled || !dlVariant) {
        g_object_unref(stream);
        cleanupDownload();
        return;
    }

    const guint status = soup_message_get_status(dlMsg);
    if (status == 416 && dlOffset > 0) {
        // The server rejected our Range. If the temporary file is already the
        // full image, verify it; otherwise discard it and restart cleanly.
        g_object_unref(stream);
        gint64 total = -1;
        SoupMessageHeaders *headers = soup_message_get_response_headers(dlMsg);
        const char *cr = soup_message_headers_get_one(headers, "Content-Range");
        if (cr) {
            const char *slash = strchr(cr, '/');
            if (slash && strcmp(slash + 1, "*") != 0)
                total = g_ascii_strtoll(slash + 1, nullptr, 10);
        }
        if (total > 0 && total == dlOffset) {
            if (dlMsg) {
                g_object_unref(dlMsg);
                dlMsg = nullptr;
            }
            finishDownload();
            return;
        }
        g_unlink(dlVariant->temporaryPath.c_str());
        dlOffset = 0;
        if (dlHash) {
            g_checksum_free(dlHash);
            dlHash = g_checksum_new(G_CHECKSUM_SHA256);
        }
        if (dlMsg) {
            g_object_unref(dlMsg);
            dlMsg = nullptr;
        }
        if (dlCancel) {
            g_object_unref(dlCancel);
            dlCancel = nullptr;
        }
        dlCancel = g_cancellable_new();
        startDownloadRequest();
        return;
    }
    if (status >= 400) {
        g_object_unref(stream);
        failDownload("HTTP " + std::to_string(status));
        return;
    }
    dlStream = stream;

    if (dlOffset > 0 && status != 206) {
        // Server ignored Range; restart from the beginning.
        dlOffset = 0;
        g_checksum_free(dlHash);
        dlHash = g_checksum_new(G_CHECKSUM_SHA256);
    }

    const int flags = (dlOffset > 0) ? (O_WRONLY | O_APPEND) : (O_WRONLY | O_CREAT | O_TRUNC);
    dlFd = g_open(dlVariant->temporaryPath.c_str(), flags, 0644);
    if (dlFd < 0) {
        failDownload("The download file is not writable.");
        return;
    }

    gint64 contentLen = 0;
    SoupMessageHeaders *headers = soup_message_get_response_headers(dlMsg);
    const char *cl = soup_message_headers_get_one(headers, "Content-Length");
    if (cl)
        contentLen = g_ascii_strtoll(cl, nullptr, 10);
    if (contentLen > 0)
        dlTotal = dlOffset + contentLen;
    else if (dlVariant->size > 0)
        dlTotal = dlVariant->size;

    dlVariant->progressTo = static_cast<double>(dlTotal);
    dlVariant->progressValue = static_cast<double>(dlOffset);
    if (q->changed)
        q->changed();

    startReadLoop();
}

void Releases::Impl::startReadLoop()
{
    if (!dlStream)
        return;
    auto *ctx = new DlCallbackCtx{this, dlGen};
    g_input_stream_read_bytes_async(dlStream, 65536, G_PRIORITY_DEFAULT, dlCancel, readReadyCb, ctx);
}

void Releases::Impl::readReadyCb(GObject *source, GAsyncResult *res, gpointer data)
{
    auto *ctx = static_cast<DlCallbackCtx *>(data);
    Impl *impl = ctx->impl;
    const guint64 gen = ctx->gen;
    delete ctx;
    if (gen != impl->dlGen)
        return;
    impl->onRead(source, res);
}

void Releases::Impl::onRead(GObject *source, GAsyncResult *res)
{
    GError *err = nullptr;
    GBytes *bytes = g_input_stream_read_bytes_finish(G_INPUT_STREAM(source), res, &err);
    if (!bytes) {
        const std::string message = err ? err->message : "Download failed";
        g_clear_error(&err);
        failDownload(message);
        return;
    }
    if (dlCancelled || !dlVariant) {
        g_bytes_unref(bytes);
        return;
    }

    gsize len = 0;
    const char *data = static_cast<const char *>(g_bytes_get_data(bytes, &len));
    if (len == 0) {
        g_bytes_unref(bytes);
        finishDownload();
        return;
    }

    size_t written = 0;
    while (written < len) {
        const ssize_t n = ::write(dlFd, data + written, len - written);
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            g_bytes_unref(bytes);
            failDownload("The download file is not writable.");
            return;
        }
        written += static_cast<size_t>(n);
    }
    g_checksum_update(dlHash, reinterpret_cast<const guchar *>(data), static_cast<gssize>(len));
    dlOffset += static_cast<int64_t>(len);
    dlVariant->progressValue = static_cast<double>(dlOffset);
    if (dlTotal < dlOffset)
        dlTotal = dlOffset;
    dlVariant->progressTo = static_cast<double>(dlTotal);
    g_bytes_unref(bytes);

    if (q->changed)
        q->changed();

    if (!dlCancelled && dlStream)
        startReadLoop();
}

void Releases::Impl::finishDownload()
{
    if (!dlVariant)
        return;
    Variant *v = dlVariant;

    if (dlFd >= 0) {
        close(dlFd);
        dlFd = -1;
    }
    std::string hash;
    if (dlHash) {
        const gchar *s = g_checksum_get_string(dlHash);
        if (s)
            hash = lower(s);
        g_checksum_free(dlHash);
        dlHash = nullptr;
    }
    if (dlStream) {
        g_object_unref(dlStream);
        dlStream = nullptr;
    }
    if (dlMsg) {
        g_object_unref(dlMsg);
        dlMsg = nullptr;
    }
    if (dlCancel) {
        g_object_unref(dlCancel);
        dlCancel = nullptr;
    }
    dlVariant = nullptr;

    std::string partPath = v->temporaryPath;
    std::string finalPath = partPath;
    if (finalPath.size() > 5 && finalPath.substr(finalPath.size() - 5) == ".part")
        finalPath = finalPath.substr(0, finalPath.size() - 5);

    v->status = DOWNLOAD_VERIFYING;
    v->progressValue = 0;
    v->progressTo = 1;
    if (q->changed)
        q->changed();

    if (!v->sha256.empty() && lower(v->sha256) != hash) {
        g_unlink(partPath.c_str());
        v->errorString = "The downloaded image is corrupted";
        v->status = FAILED_DOWNLOAD;
        if (q->changed)
            q->changed();
        return;
    }

    // isomd5 media check. Callback pumps the main loop so the window stays
    // responsive while the image is verified.
    verifyCancelled = false;
    dlVariant = v;
    const int rc = mediaCheckFile(partPath.c_str(), verifyProgressCb, this);
    dlVariant = nullptr;
    if (verifyCancelled) {
        verifyCancelled = false;
        if (q->changed)
            q->changed();
        return;
    }

    if (rc == ISOMD5SUM_CHECK_FAILED) {
        g_unlink(partPath.c_str());
        v->errorString = "The downloaded image is corrupted";
        v->status = FAILED_DOWNLOAD;
    } else if (rc == ISOMD5SUM_FILE_NOT_FOUND) {
        v->errorString = "The downloaded file is not readable.";
        v->status = FAILED_DOWNLOAD;
    } else {
        if (g_rename(partPath.c_str(), finalPath.c_str()) != 0) {
            v->errorString = "Unable to rename the temporary file.";
            v->status = FAILED_DOWNLOAD;
        } else {
            v->iso = finalPath;
            v->temporaryPath.clear();
            v->status = READY;
            v->errorString.clear();
            GStatBuf st;
            if (g_stat(finalPath.c_str(), &st) == 0)
                v->size = st.st_size;
        }
    }

    if (q->changed)
        q->changed();
    if (v->status == READY && q->downloadFinished)
        q->downloadFinished();
}

void Releases::Impl::failDownload(const std::string &message)
{
    const bool cancelled = dlCancelled;
    Variant *v = dlVariant;
    cleanupDownload();
    if (v && !cancelled) {
        v->errorString = message;
        v->status = FAILED_DOWNLOAD;
        if (q->changed)
            q->changed();
    }
}
