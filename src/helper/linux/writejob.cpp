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

#include "writejob.h"
#include "job.h"

#include "isomd5/libcheckisomd5.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <lzma.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>

namespace
{

int mediaCheckCb(void *, long long offset, long long)
{
    helperOut("%lld\n", offset);
    return 0;
}

bool writePlain(int fd, const char *path)
{
    GError *err = nullptr;
    GIOChannel *channel = g_io_channel_new_file(path, "r", &err);
    if (!channel) {
        helperErr("Source image is not readable: %s\n", err ? err->message : path);
        g_clear_error(&err);
        return false;
    }
    g_io_channel_set_encoding(channel, nullptr, nullptr);

    AlignedBuffer buffer;
    if (!buffer.data) {
        helperErr("Failed to allocate write buffer\n");
        g_io_channel_unref(channel);
        return false;
    }

    gint64 total = 0;
    while (true) {
        gsize len = 0;
        GIOStatus status = g_io_channel_read_chars(channel, buffer.data, buffer.size, &len, &err);
        if (status == G_IO_STATUS_EOF)
            break;
        if (status != G_IO_STATUS_NORMAL) {
            helperErr("Source image is not readable: %s\n", err ? err->message : "read error");
            g_clear_error(&err);
            g_io_channel_unref(channel);
            return false;
        }
        gsize written = 0;
        while (written < len) {
            const ssize_t n = ::write(fd, buffer.data + written, len - written);
            if (n <= 0) {
                if (n < 0 && errno == EINTR)
                    continue;
                helperErr("Destination drive is not writable\n");
                g_io_channel_unref(channel);
                return false;
            }
            written += static_cast<gsize>(n);
        }
        total += static_cast<gint64>(len);
        helperOut("%lld\n", static_cast<long long>(total));
    }

    g_io_channel_unref(channel);
    return true;
}

bool writeCompressed(int fd, const char *path)
{
    gint fdSrc = g_open(path, O_RDONLY, 0);
    if (fdSrc < 0) {
        helperErr("Source image is not readable\n");
        return false;
    }

    lzma_stream strm = LZMA_STREAM_INIT;
    lzma_ret ret = lzma_stream_decoder(&strm, MEDIAWRITER_LZMA_LIMIT, LZMA_CONCATENATED);
    if (ret != LZMA_OK) {
        helperErr("Failed to start decompressing.\n");
        g_close(fdSrc, nullptr);
        return false;
    }

    AlignedBuffer inBuf;
    AlignedBuffer outBuf;
    if (!inBuf.data || !outBuf.data) {
        helperErr("Failed to allocate write buffers\n");
        lzma_end(&strm);
        g_close(fdSrc, nullptr);
        return false;
    }

    strm.next_in = reinterpret_cast<uint8_t *>(inBuf.data);
    strm.avail_in = 0;
    strm.next_out = reinterpret_cast<uint8_t *>(outBuf.data);
    strm.avail_out = outBuf.size;

    gint64 totalRead = 0;
    while (true) {
        if (strm.avail_in == 0) {
            const ssize_t len = ::read(fdSrc, inBuf.data, inBuf.size);
            if (len < 0) {
                if (errno == EINTR)
                    continue;
                helperErr("Source image is not readable\n");
                lzma_end(&strm);
                g_close(fdSrc, nullptr);
                return false;
            }
            totalRead += len;
            strm.next_in = reinterpret_cast<uint8_t *>(inBuf.data);
            strm.avail_in = static_cast<size_t>(len);
            helperOut("%lld\n", static_cast<long long>(totalRead));
        }

        ret = lzma_code(&strm, strm.avail_in == 0 ? LZMA_FINISH : LZMA_RUN);
        if (ret == LZMA_STREAM_END) {
            const size_t pending = outBuf.size - strm.avail_out;
            if (pending > 0) {
                size_t written = 0;
                while (written < pending) {
                    const ssize_t n = ::write(fd, outBuf.data + written, pending - written);
                    if (n <= 0)
                        break;
                    written += static_cast<size_t>(n);
                }
                if (written != pending) {
                    helperErr("Destination drive is not writable\n");
                    lzma_end(&strm);
                    g_close(fdSrc, nullptr);
                    return false;
                }
            }
            lzma_end(&strm);
            g_close(fdSrc, nullptr);
            return true;
        }
        if (ret != LZMA_OK) {
            switch (ret) {
            case LZMA_MEM_ERROR:
                helperErr("There is not enough memory to decompress the file.\n");
                break;
            case LZMA_FORMAT_ERROR:
            case LZMA_DATA_ERROR:
            case LZMA_BUF_ERROR:
                helperErr("The downloaded compressed file is corrupted.\n");
                break;
            case LZMA_OPTIONS_ERROR:
                helperErr("Unsupported compression options.\n");
                break;
            default:
                helperErr("Unknown decompression error.\n");
                break;
            }
            lzma_end(&strm);
            g_close(fdSrc, nullptr);
            return false;
        }

        if (strm.avail_out == 0) {
            size_t written = 0;
            while (written < outBuf.size) {
                const ssize_t n = ::write(fd, outBuf.data + written, outBuf.size - written);
                if (n <= 0) {
                    if (n < 0 && errno == EINTR)
                        continue;
                    helperErr("Destination drive is not writable\n");
                    lzma_end(&strm);
                    g_close(fdSrc, nullptr);
                    return false;
                }
                written += static_cast<size_t>(n);
            }
            strm.next_out = reinterpret_cast<uint8_t *>(outBuf.data);
            strm.avail_out = outBuf.size;
        }
    }
}

int checkWrittenMedia(int fd)
{
    helperOut("CHECK\n");
    switch (mediaCheckFD(fd, mediaCheckCb, nullptr)) {
    case ISOMD5SUM_CHECK_NOT_FOUND:
    case ISOMD5SUM_CHECK_PASSED:
        helperOut("DONE\n");
        helperErr("OK\n");
        return 0;
    case ISOMD5SUM_CHECK_FAILED:
        helperErr("Your drive is probably damaged.\n");
        return 1;
    default:
        helperErr("Unexpected error occurred during media check.\n");
        return 1;
    }
}

bool endsWith(const char *s, const char *suffix)
{
    const size_t sl = strlen(s);
    const size_t xl = strlen(suffix);
    return sl >= xl && strcmp(s + sl - xl, suffix) == 0;
}

} // namespace

int runWriteJob(const char *whatIn, const char *where)
{
    std::string what(whatIn);

    // Unmount any mounted filesystems before opening the raw device, so
    // cached writes cannot race with the image data.
    udisksUnmountDrivePartitions(where);

    GError *err = nullptr;
    int fd = udisksOpenDevice(where, &err);
    if (fd < 0) {
        helperErr("Failed to open device: %s\n", err ? err->message : "unknown error");
        g_clear_error(&err);
        return 2;
    }

    if (endsWith(what.c_str(), ".part")) {
        const std::string finalPath = what.substr(0, what.size() - 5);
        // The caller may start the helper while the download is still running;
        // wait for the finished file, same as the old Qt helper did.
        while (!g_file_test(finalPath.c_str(), G_FILE_TEST_EXISTS)) {
            if (!g_file_test(what.c_str(), G_FILE_TEST_EXISTS)) {
                // The rename may have landed between the two checks.
                if (g_file_test(finalPath.c_str(), G_FILE_TEST_EXISTS))
                    break;
                helperErr("Downloaded image disappeared before writing started\n");
                close(fd);
                return 4;
            }
            g_usleep(200 * 1000);
        }
        what = finalPath;
        helperOut("WRITE\n");
        helperOut("1\n");
    }

    const bool ok = endsWith(what.c_str(), ".xz") ? writeCompressed(fd, what.c_str()) : writePlain(fd, what.c_str());
    if (!ok) {
        close(fd);
        return 4;
    }

    sync();
    const int rc = checkWrittenMedia(fd);
    close(fd);
    return rc;
}
