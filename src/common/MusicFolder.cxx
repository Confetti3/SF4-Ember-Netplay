#include "MusicFolder.hxx"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

namespace sf4e { namespace music {
namespace {
namespace fs = std::filesystem;
std::string Utf8(const fs::path& path) {
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}
// One frame's text as UTF-8: Latin-1 (0), UTF-16 with a byte order mark (1),
// UTF-16 big endian (2) or UTF-8 (3), up to its first nul.
std::string FrameText(const std::uint8_t* data, std::size_t size) {
    if (!size) return {};
    const std::uint8_t encoding = data[0];
    std::string out;
    auto put = [&](std::uint32_t c) {
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xc0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { out += static_cast<char>(0xe0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3f)); out += static_cast<char>(0x80 | (c & 0x3f)); }
        else { out += static_cast<char>(0xf0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3f)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3f)); out += static_cast<char>(0x80 | (c & 0x3f)); }
    };
    if (encoding == 1 || encoding == 2) {
        bool big = encoding == 2;
        std::size_t at = 1;
        if (encoding == 1 && size >= 3) { big = data[1] == 0xfe && data[2] == 0xff; at = 3; }
        for (; at + 1 < size; at += 2) {
            std::uint32_t c = big ? (data[at] << 8 | data[at + 1]) : (data[at + 1] << 8 | data[at]);
            if (!c) break;
            if (c >= 0xd800 && c < 0xdc00 && at + 3 < size) {
                const std::uint32_t low = big ? (data[at + 2] << 8 | data[at + 3]) : (data[at + 3] << 8 | data[at + 2]);
                c = 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
                at += 2;
            }
            put(c);
        }
        return out;
    }
    for (std::size_t at = 1; at < size && data[at]; ++at) {
        if (encoding == 3) out += static_cast<char>(data[at]);
        else put(data[at]);
    }
    return out;
}
std::string Trimmed(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\0')) text.pop_back();
    return text;
}
// A tag's sizes are the file's own word: each is read as 32 bits and compared
// against what is left of the buffer, never added to a place in it first, so
// no size can wrap past the end or bring the walk back to where it was.
std::uint32_t Syncsafe(const std::uint8_t* bytes) {
    return (bytes[0] & 0x7fu) << 21 | (bytes[1] & 0x7fu) << 14 | (bytes[2] & 0x7fu) << 7 | (bytes[3] & 0x7fu);
}
std::uint32_t BigEndian(const std::uint8_t* bytes) {
    return static_cast<std::uint32_t>(bytes[0]) << 24 | static_cast<std::uint32_t>(bytes[1]) << 16 | static_cast<std::uint32_t>(bytes[2]) << 8 | bytes[3];
}
std::string Joined(const std::string& title, const std::string& artist) {
    if (title.empty()) return artist;
    return artist.empty() ? title : title + " \xc2\xb7 " + artist;
}
}

TrackId OwnId(const fs::path& relative) { return OwnTrack(Utf8(relative)); }

std::string TagTitle(const std::vector<std::uint8_t>& head, const std::vector<std::uint8_t>& tail) {
    std::string title, artist;
    if (head.size() >= 10 && head[0] == 'I' && head[1] == 'D' && head[2] == '3' && (head[3] == 3 || head[3] == 4)) {
        const bool syncsafe = head[3] == 4;
        const std::size_t end = (std::min)(head.size(), static_cast<std::size_t>(Syncsafe(&head[6])) + 10);
        // `at` never passes `end`, so what is left is `end - at`.
        std::size_t at = 10;
        // An extended header is skipped by its size, which in 2.4 counts its own four bytes and in 2.3 does not.
        if (head[5] & 0x40 && end - at >= 4) {
            const std::uint64_t extended = syncsafe ? Syncsafe(&head[at]) : std::uint64_t{BigEndian(&head[at])} + 4;
            at = extended > end - at ? end : at + static_cast<std::size_t>(extended);
        }
        while (end - at >= 10 && head[at]) {
            const std::uint8_t* frame = head.data() + at;
            const std::uint32_t length = syncsafe ? Syncsafe(frame + 4) : BigEndian(frame + 4);
            if (length > end - at - 10) break;
            const std::string id(reinterpret_cast<const char*>(frame), 4);
            if (id == "TIT2") title = FrameText(frame + 10, length);
            else if (id == "TPE1") artist = FrameText(frame + 10, length);
            at += 10 + length;
        }
    }
    if (title.empty() && artist.empty() && tail.size() >= 128) {
        const std::uint8_t* tag = tail.data() + tail.size() - 128;
        if (tag[0] == 'T' && tag[1] == 'A' && tag[2] == 'G') {
            std::vector<std::uint8_t> field(1, 0);
            field.insert(field.end(), tag + 3, tag + 33);
            title = Trimmed(FrameText(field.data(), field.size()));
            field.assign(1, 0);
            field.insert(field.end(), tag + 33, tag + 63);
            artist = Trimmed(FrameText(field.data(), field.size()));
        }
    }
    return Joined(Trimmed(title), Trimmed(artist));
}

std::vector<OwnFile> ScanFolder(const fs::path& folder) {
    std::vector<OwnFile> files;
    std::error_code error;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end;
    for (; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) { error.clear(); continue; }
        std::string extension = Utf8(it->path().extension());
        std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (extension != ".mp3") continue;
        OwnFile file;
        file.id = OwnId(it->path().lexically_relative(folder));
        if (!file.id.IsOwn()) continue;
        file.path = Utf8(it->path());
        // The tags are in the file's first 256 KB (a tag with a large picture
        // may hold its title after that) or its last 128 bytes.
        std::ifstream in(it->path(), std::ios::binary);
        std::vector<std::uint8_t> head(256 * 1024), tail(128);
        in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<std::size_t>(in.gcount()));
        in.clear();
        in.seekg(-128, std::ios::end);
        in.read(reinterpret_cast<char*>(tail.data()), 128);
        tail.resize(static_cast<std::size_t>(in.gcount()));
        file.title = TagTitle(head, tail);
        if (file.title.empty()) file.title = Utf8(it->path().stem());
        files.push_back(std::move(file));
    }
    std::sort(files.begin(), files.end(), [](const OwnFile& a, const OwnFile& b) { return a.id.own < b.id.own; });
    return files;
}

} }
