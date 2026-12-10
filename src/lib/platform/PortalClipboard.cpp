/*
 * barrier -- mouse and keyboard sharing utility
 * Copyright (C) 2026 Barrier contributors
 * Adapted from Deskflow (SPDX-FileCopyrightText: (C) 2026 Synergy App Ltd)
 *
 * This package is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * found in the file LICENSE that should have accompanied this file.
 *
 * This package is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "platform/PortalClipboard.h"

#include "base/Log.h"
#include "platform/EiClipboard.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <poll.h>
#include <set>
#include <unistd.h>
#include <utility>
#include <vector>

#include <glib.h>

namespace {

constexpr std::size_t kBmpFileHeaderSize = 14;
constexpr std::uint32_t kMinDibHeaderSize = 12;

std::uint32_t readLittleEndian32(const char* ptr)
{
    const auto* b = reinterpret_cast<const unsigned char*>(ptr);
    return static_cast<std::uint32_t>(b[0]) |
           (static_cast<std::uint32_t>(b[1]) << 8) |
           (static_cast<std::uint32_t>(b[2]) << 16) |
           (static_cast<std::uint32_t>(b[3]) << 24);
}

void appendLittleEndian32(std::string& out, std::uint32_t value)
{
    out.push_back(static_cast<char>(value & 0xFFu));
    out.push_back(static_cast<char>((value >> 8) & 0xFFu));
    out.push_back(static_cast<char>((value >> 16) & 0xFFu));
    out.push_back(static_cast<char>((value >> 24) & 0xFFu));
}

#if HAVE_LIBPORTAL_CLIPBOARD
struct ScopedFd {
    int fd;
    explicit ScopedFd(int f) : fd(f) {}
    ~ScopedFd()
    {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;
};

void normalizeLineEndings(std::string& text)
{
    while (!text.empty() && text.back() == '\0') {
        text.pop_back();
    }

    std::size_t pos = 0;
    while ((pos = text.find("\r\n", pos)) != std::string::npos) {
        text.erase(pos, 1);
    }
}
#endif

} // namespace

constexpr PortalClipboard::SupportedMime PortalClipboard::kSupportedMimes[];

std::string PortalClipboard::formatMimeTypes(const char* const* mimeTypes)
{
    if (!mimeTypes || !mimeTypes[0]) {
        return "(none)";
    }

    std::string result;
    for (std::size_t i = 0; mimeTypes[i] != nullptr; ++i) {
        if (i > 0) {
            result += ", ";
        }
        result += mimeTypes[i];
    }
    return result;
}

const PortalClipboard::SupportedMime* PortalClipboard::findSupportedMime(const char* mime)
{
    if (!mime) {
        return nullptr;
    }

    for (const auto& entry : kSupportedMimes) {
        if (g_strcmp0(mime, entry.mime) == 0) {
            return &entry;
        }
    }

    return nullptr;
}

const PortalClipboard::SupportedMime* PortalClipboard::pickSupportedMime(const char* const* available)
{
    if (!available) {
        return nullptr;
    }

    for (const auto& entry : kSupportedMimes) {
        if (g_strv_contains(available, entry.mime)) {
            return &entry;
        }
    }

    return nullptr;
}

std::string PortalClipboard::dibToBmp(const std::string& dib)
{
    if (dib.size() < sizeof(std::uint32_t)) {
        return {};
    }

    const std::uint32_t headerSize = readLittleEndian32(dib.data());
    if (headerSize < kMinDibHeaderSize || headerSize > dib.size()) {
        return {};
    }

    if (dib.size() > static_cast<std::size_t>(UINT32_MAX) - kBmpFileHeaderSize) {
        return {};
    }

    const auto fileSize = static_cast<std::uint32_t>(kBmpFileHeaderSize + dib.size());
    const auto pixelOffset = static_cast<std::uint32_t>(kBmpFileHeaderSize + headerSize);

    std::string bmp;
    bmp.reserve(fileSize);
    bmp.push_back('B');
    bmp.push_back('M');
    appendLittleEndian32(bmp, fileSize);
    appendLittleEndian32(bmp, 0u);
    appendLittleEndian32(bmp, pixelOffset);
    bmp.append(dib);
    return bmp;
}

std::string PortalClipboard::bmpToDib(const std::string& bmp)
{
    if (bmp.size() < kBmpFileHeaderSize + kMinDibHeaderSize) {
        return {};
    }

    if (bmp[0] != 'B' || bmp[1] != 'M') {
        return {};
    }

    return bmp.substr(kBmpFileHeaderSize);
}

std::string PortalClipboard::encodeFormat(IClipboard::EFormat format, const std::string& data)
{
    if (data.empty()) {
        return {};
    }

    if (format == IClipboard::kBitmap) {
        std::string bmp = dibToBmp(data);
        if (bmp.empty()) {
            LOG((CLOG_WARN "clipboard bitmap data is malformed"));
        }
        return bmp;
    }

    return data;
}

std::string PortalClipboard::decodeFormat(IClipboard::EFormat format, const std::string& bytes)
{
    if (bytes.empty()) {
        return {};
    }

    if (format == IClipboard::kBitmap) {
        std::string dib = bmpToDib(bytes);
        if (dib.empty()) {
            LOG((CLOG_WARN "clipboard bmp data is malformed"));
        }
        return dib;
    }

    return bytes;
}

#if HAVE_LIBPORTAL_CLIPBOARD

std::string PortalClipboard::readSelectionBytes(XdpSession* session, const char* mime, std::size_t maxBytes)
{
    const int fd = xdp_session_selection_read(session, mime);
    if (fd < 0) {
        LOG((CLOG_ERR "failed to read clipboard selection: invalid fd"));
        return {};
    }

    ScopedFd scoped(fd);

    std::string contents;
    contents.reserve(std::min(maxBytes, kChunkBytes));
    std::vector<char> buffer(kChunkBytes);

    while (contents.size() < maxBytes) {
        pollfd pfd{fd, POLLIN, 0};
        const int pollRc = ::poll(&pfd, 1, kReadTimeoutMs);
        if (pollRc < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG((CLOG_WARN "clipboard selection poll failed: %s", std::strerror(errno)));
            break;
        }
        if (pollRc == 0) {
            break;
        }

        const std::size_t toRead = std::min(buffer.size(), maxBytes - contents.size());
        const ssize_t n = ::read(fd, buffer.data(), toRead);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG((CLOG_WARN "clipboard selection read failed: %s", std::strerror(errno)));
            break;
        }
        if (n == 0) {
            break;
        }

        contents.append(buffer.data(), static_cast<std::size_t>(n));
    }

    return contents;
}

void PortalClipboard::claimOwnership(EiClipboard* cache, XdpSession* session)
{
    if (!cache || !session) {
        return;
    }

    std::vector<const char*> mimeTypes;
    cache->open(0);
    for (const auto& entry : kSupportedMimes) {
        if (cache->has(entry.format)) {
            mimeTypes.push_back(entry.mime);
        }
    }
    cache->close();

    if (mimeTypes.empty()) {
        LOG((CLOG_DEBUG "clipboard cache empty, nothing to claim"));
        return;
    }
    mimeTypes.push_back(nullptr);

    LOG((CLOG_DEBUG "claiming clipboard, mimes: %s", formatMimeTypes(mimeTypes.data()).c_str()));
    xdp_session_set_selection(session, mimeTypes.data());
}

void PortalClipboard::serveSelectionTransfer(EiClipboard* cache, XdpSession* session,
                                             const char* mime, std::uint32_t serial)
{
    LOG((CLOG_DEBUG "clipboard selection transfer requested, mime: %s, serial: %u",
         mime ? mime : "(null)", serial));

    const auto* requested = findSupportedMime(mime);
    if (!requested || !cache) {
        LOG((CLOG_DEBUG "rejecting clipboard selection, unsupported mime: %s",
             mime ? mime : "(null)"));
        xdp_session_selection_write_done(session, serial, FALSE);
        return;
    }

    std::string raw;
    cache->open(0);
    if (cache->has(requested->format)) {
        raw = cache->get(requested->format);
    }
    cache->close();

    const std::string data = encodeFormat(requested->format, raw);
    if (data.empty()) {
        LOG((CLOG_DEBUG "clipboard has no data for mime: %s", mime));
        xdp_session_selection_write_done(session, serial, FALSE);
        return;
    }

    const int fd = xdp_session_selection_write(session, serial);
    if (fd < 0) {
        LOG((CLOG_WARN "failed to open clipboard selection write fd"));
        xdp_session_selection_write_done(session, serial, FALSE);
        return;
    }

    ScopedFd scoped(fd);

    const char* buf = data.data();
    const std::size_t total = data.size();
    std::size_t written = 0;

    while (written < total) {
        pollfd pfd{fd, POLLOUT, 0};
        const int pollRc = ::poll(&pfd, 1, kWriteTimeoutMs);
        if (pollRc < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG((CLOG_ERR "clipboard selection poll failed while writing: %s", std::strerror(errno)));
            xdp_session_selection_write_done(session, serial, FALSE);
            return;
        }
        if (pollRc == 0) {
            LOG((CLOG_ERR "timed out writing clipboard selection"));
            xdp_session_selection_write_done(session, serial, FALSE);
            return;
        }

        const ssize_t n = ::write(fd, buf + written, total - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            LOG((CLOG_ERR "clipboard pipe write failed: %s", std::strerror(errno)));
            xdp_session_selection_write_done(session, serial, FALSE);
            return;
        }
        if (n == 0) {
            LOG((CLOG_ERR "clipboard pipe write returned 0"));
            xdp_session_selection_write_done(session, serial, FALSE);
            return;
        }
        written += static_cast<std::size_t>(n);
    }

    xdp_session_selection_write_done(session, serial, TRUE);
    LOG((CLOG_DEBUG "clipboard selection transfer complete, bytes: %zu", written));
}

bool PortalClipboard::readSelectionIntoCache(EiClipboard* cache, XdpSession* session,
                                             const char* const* mimeTypes, std::size_t maxBytes)
{
    if (!cache || !session || !mimeTypes || !mimeTypes[0]) {
        return false;
    }

    if (!pickSupportedMime(mimeTypes)) {
        LOG((CLOG_DEBUG "clipboard no supported mime types: %s", formatMimeTypes(mimeTypes).c_str()));
        return false;
    }

    std::vector<std::pair<IClipboard::EFormat, std::string>> reads;
    std::set<IClipboard::EFormat> seen;

    for (const auto& entry : kSupportedMimes) {
        if (seen.count(entry.format) != 0) {
            continue;
        }
        if (!g_strv_contains(mimeTypes, entry.mime)) {
            continue;
        }

        std::string bytes = readSelectionBytes(session, entry.mime, maxBytes);
        if (bytes.empty()) {
            LOG((CLOG_DEBUG "clipboard read returned no data for mime: %s", entry.mime));
            continue;
        }

        if (entry.format != IClipboard::kBitmap) {
            normalizeLineEndings(bytes);
        }

        std::string data = decodeFormat(entry.format, bytes);
        if (data.empty()) {
            continue;
        }

        reads.emplace_back(entry.format, std::move(data));
        seen.insert(entry.format);
    }

    if (reads.empty()) {
        LOG((CLOG_DEBUG "clipboard read produced no data, leaving existing clipboard intact"));
        return false;
    }

    cache->open(0);
    cache->empty();
    for (const auto& item : reads) {
        cache->add(item.first, item.second);
    }
    cache->close();

    LOG((CLOG_DEBUG "clipboard read local selection, formats: %zu", reads.size()));
    return true;
}

#endif // HAVE_LIBPORTAL_CLIPBOARD
