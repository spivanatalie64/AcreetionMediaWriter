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

#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

// Release data + download handling for the GTK frontend. Mirrors the Qt
// ReleaseManager/DownloadManager behaviour (manifest -> listing -> SHA256SUMS
// fallback, SHA256 + isomd5 verification) but on GLib/libsoup.
class Releases
{
public:
    struct Impl;
    enum Status {
        PREPARING = 0,
        DOWNLOADING,
        DOWNLOAD_VERIFYING,
        READY,
        WRITING_NOT_POSSIBLE,
        WRITING,
        WRITE_VERIFYING,
        FINISHED,
        FAILED_VERIFICATION,
        FAILED_DOWNLOAD,
        FAILED,
    };

    enum Source { PRODUCT = 0, LOCAL = 1, SPINS = 2, LABS = 3, EMERGING = 4, OTHER = 5 };

    struct Variant {
        std::string name;
        std::string arch;
        std::string url;
        std::string sha256;
        int64_t size = 0;
        std::string iso;
        std::string temporaryPath;
        Status status = PREPARING;
        std::string errorString;
        double progressValue = 0.0;
        double progressTo = 0.0;
        int type = 0; // 0 live, 1 netinstall, 2 full, 3 atomic

        std::string fullName() const;
    };

    struct Version {
        int number = 0;
        std::string name;
        std::string status;
        // deque: appending an architecture during a manifest update must not
        // invalidate Variant pointers held by active downloads/writes.
        std::deque<Variant> variants;
        int selectedVariant = 0;

        Variant *selectedVariantPtr();
        Variant *variantAt(int index);
    };

    struct Release {
        int index = 0;
        std::string name;
        std::string summary;
        std::string description;
        std::string subvariant;
        std::string category;
        Source source = OTHER;
        bool isLocal = false;
        std::string icon;
        std::vector<Version> versions;
        int selectedVersion = 0;
        bool versionDefaultApplied = false;

        Version *selectedVersionPtr();
        std::string sourceString() const;
    };

    std::vector<Release> releases;
    int selectedIndex = 0;
    int filterSource = PRODUCT;
    bool eraseAfterFlash = false;

    std::string releasesDir = "https://iso.acreetionos.org/acreetion/";
    std::string releasesUrl;
    bool noUserAgent = false;

    std::function<void()> changed; // any status/progress change
    std::function<void()> dataChanged; // release list or drives list changed
    std::function<void()> downloadFinished;

    Releases();
    ~Releases();

    void init();
    void fetchReleases();
    void selectLocalFile(const std::string &path);
    void clearLocalFile();

    Release *selected();
    Release *localRelease();
    Version *version();
    Variant *variant();
    Variant *localVariant();

    void download(Variant *v);
    void cancelDownload();
    bool isDownloaded(const Variant *v) const;
    void erase(Variant *v);
    void resetStatus(Variant *v);

    std::string statusString(const Variant *v) const;
    static std::string statusStringFor(Status status);
    std::vector<int> filteredIndices() const;
    static std::string downloadDir();
    std::string userAgent() const;

private:
    Impl *d;

    void processJson(const std::string &text);
    void processHtmlListing(const std::string &html);
    void parseSha256Sums(const std::string &text);
    void addUrl(const std::string &release, int version, const std::string &status, const std::string &category, const std::string &architecture, const std::string &url, const std::string &sha256, int64_t size);
    Release *findOrCreateRelease(const std::string &release, const std::string &category);
};
