#include "MovieFrames.hxx"
#include "MenuBackdropRules.hxx"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

namespace sf4e { namespace movie_frames {

int Find(const std::vector<Frame>& frames, std::string_view movie, std::uint32_t ms) {
    for (std::size_t i = 0; i < frames.size(); ++i)
        if (frames[i].ms == ms && movie == frames[i].movie) return static_cast<int>(i);
    return -1;
}

namespace {

// The path's names, split at '/'.
std::vector<std::string_view> Names(std::string_view path) {
    std::vector<std::string_view> names;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t slash = (std::min)(path.find('/', start), path.size());
        names.push_back(path.substr(start, slash - start));
        start = slash + 1;
    }
    return names;
}

bool NameChar(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

constexpr std::string_view kExtension = ".wmv";
// The folders a package's movies sit under, a name below them: dlc/<pack>/, stream/<region>/.
constexpr std::string_view kPackageRoots[] = {"dlc", "stream"};

bool EndsWith(std::string_view text, std::string_view end) {
    return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

} // namespace

bool PathSafe(std::string_view movie) {
    if (movie.empty() || movie.size() > kLongestPath || !EndsWith(movie, kExtension)) return false;
    const auto names = Names(movie);
    for (std::size_t i = 0; i < names.size(); ++i) {
        std::string_view name = names[i];
        // The last name's ".wmv" is the only '.' a path holds.
        if (i + 1 == names.size()) name.remove_suffix(kExtension.size());
        if (name.empty()) return false;
        for (const char c : name)
            if (!NameChar(c)) return false;
    }
    return true;
}

MovieKind KindOf(std::string_view movie) {
    if (!PathSafe(movie)) return MovieKind::Other;
    auto names = Names(movie);
    // A package's movies sit under its folder as the game's own do at the
    // top: SF4's packs under dlc/<pack>/, Street Fighter X Tekken's streamed
    // data under stream/<region>/.
    std::size_t at = 0;
    if (names.size() == 5 && std::find(std::begin(kPackageRoots), std::end(kPackageRoots), names[0]) != std::end(kPackageRoots)) at = 2;
    if (names.size() - at != 3 || names[at] != "movie") return MovieKind::Other;
    if (names[at + 1] == "prologue") return MovieKind::Prologue;
    if (names[at + 1] == "opening") return MovieKind::Opening;
    return MovieKind::Other;
}

bool ListValid(const std::vector<Frame>& frames, std::string& why) {
    if (frames.empty()) return why = "the list is empty", false;
    std::set<std::pair<std::string, std::uint32_t>> seen;
    for (const auto& frame : frames) {
        const std::string movie = frame.movie ? frame.movie : "";
        if (!PathSafe(movie)) return why = movie + " is not a movie's path", false;
        if (KindOf(movie) == MovieKind::Other) return why = movie + " is neither a prologue nor an opening", false;
        if (frame.ms == 0 || frame.ms > 10 * 60 * 1000) return why = movie + " at " + std::to_string(frame.ms) + " ms is not within its first ten minutes", false;
        if (!seen.insert({movie, frame.ms}).second) return why = movie + " at " + std::to_string(frame.ms) + " ms is listed twice", false;
    }
    why.clear();
    return true;
}

namespace {

// A still's name keeps to a movie path's rules, with `extension` in place of ".wmv".
bool NamedWith(const std::string& name, std::string_view extension) {
    return EndsWith(name, extension) && PathSafe(name.substr(0, name.size() - extension.size()) + std::string(kExtension));
}

} // namespace

bool CatalogValid(const Catalog& catalog, std::string& why) {
    if (catalog.stills.empty()) return why = "the catalog has no still", false;
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto& still : catalog.stills) {
        const std::string archive = still.archive ? still.archive : "", entry = still.entry ? still.entry : "";
        if (!NamedWith(archive, ".emz") && !NamedWith(archive, ".emb")) return why = archive + " is not an archive's path", false;
        if (!NamedWith(entry, ".dds") || entry.find('/') != std::string::npos) return why = entry + " is not a picture's name", false;
        if (!(still.paintedWidth > 0 && still.paintedWidth <= 1 && still.paintedHeight > 0 && still.paintedHeight <= 1))
            return why = archive + " has a painted share outside 0 to 1", false;
        if (!seen.insert({archive, entry}).second) return why = archive + " " + entry + " is listed twice", false;
    }
    return ListValid(catalog.frames, why);
}

int EntryCount(const Catalog& catalog) {
    return static_cast<int>(catalog.stills.size() + catalog.frames.size());
}

int StillOf(const Catalog& catalog, int entry) {
    return entry >= 0 && entry < static_cast<int>(catalog.stills.size()) ? entry : -1;
}

int FrameOf(const Catalog& catalog, int entry) {
    const int stills = static_cast<int>(catalog.stills.size());
    return entry >= stills && entry < EntryCount(catalog) ? entry - stills : -1;
}

void DropFrames(const Catalog& catalog, backdrop::Cycle& cycle) {
    for (int entry = static_cast<int>(catalog.stills.size()); entry < EntryCount(catalog); ++entry) cycle.Drop(entry);
}

std::string FileName(const Frame& frame) {
    std::string name(frame.movie ? frame.movie : "");
    if (EndsWith(name, kExtension)) name.resize(name.size() - kExtension.size());
    for (char& c : name)
        if (c == '/') c = '_';
    return name + "_" + std::to_string(frame.ms) + ".jpg";
}

void FitWithin(int width, int height, int& fittedWidth, int& fittedHeight) {
    fittedWidth = width > 0 ? width : 0;
    fittedHeight = height > 0 ? height : 0;
    if (fittedWidth <= kMostWidth && fittedHeight <= kMostHeight) return;
    // The smaller of the two shares keeps both within the most.
    const double share = (std::min)(double(kMostWidth) / fittedWidth, double(kMostHeight) / fittedHeight);
    fittedWidth = (std::max)(1, static_cast<int>(fittedWidth * share + .5));
    fittedHeight = (std::max)(1, static_cast<int>(fittedHeight * share + .5));
    fittedWidth = (std::min)(fittedWidth, kMostWidth);
    fittedHeight = (std::min)(fittedHeight, kMostHeight);
}

} }
