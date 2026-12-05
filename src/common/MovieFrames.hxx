#pragma once

// The pictures behind Ember's menu (ui/MenuBackdrop.hxx): the game's own
// painted stills, read from its archives, and frames of its story movies,
// chosen by hand and decoded from the player's install at run time, never
// shipped. Each game names its own in a Catalog (SF4's: Sf4MovieFrames.hxx;
// Street Fighter X Tekken's is its repository's), and this file holds what
// every catalog keeps to. Kate's rules (MENU_BACKDROP_DESIGN): prologue and
// opening movies only, never an ending (they show how each story ends), and
// never a video decoder inside the 32-bit game: Ember's launcher, which runs
// beside the game for the whole session, decodes one frame at a time into a
// cache file the game then reads (platform/MovieFrameMailbox.hxx). Pure, no
// Windows: the launcher and the game both read the catalog, and the tests
// check it.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sf4e { namespace backdrop { class Cycle; } }

namespace sf4e { namespace movie_frames {

// One still: a movie under the game's folder ('/' between names) and the
// time of the frame in it.
struct Frame {
    const char* movie;
    std::uint32_t ms;
};

// One of the game's painted pictures: the DDS `entry` inside the EMZ or EMB
// `archive` under the game's folder ('/' between names). The painting fills
// `paintedWidth` by `paintedHeight` of it, as shares from its top left: a
// picture laid out in a larger power-of-two texture leaves the rest black
// (Street Fighter X Tekken's stage paintings fill 1024 by 960 of 1024 by 1024).
struct Still {
    const char* archive;
    const char* entry;
    float paintedWidth = 1, paintedHeight = 1;
};

// A game's pictures, in the order they were chosen (the cycle shuffles
// them): its stills, the fallback, and its movie frames. Each game's lives
// for the whole process.
struct Catalog {
    std::vector<Still> stills;
    std::vector<Frame> frames;
};

// The frame of `movie` at `ms` in `frames`, or -1. The launcher decodes only
// what this finds in its game's list: anything else in a request is refused.
int Find(const std::vector<Frame>& frames, std::string_view movie, std::uint32_t ms);

// What a movie is by its folder: a fighter's prologue (movie/prologue/X.wmv),
// an opening (movie/opening/X.wmv), each also under a package's folder
// (SF4's dlc/<pack>/, Street Fighter X Tekken's stream/<region>/), or
// anything else: an ending, the credits, a logo clip, a path that is not a
// movie's.
enum class MovieKind { Prologue, Opening, Other };
MovieKind KindOf(std::string_view movie);
// Letters, digits, '_' and '-' in names joined by '/', ending in ".wmv", at
// most kLongestPath characters; no empty name, no "." or ".." name.
constexpr std::size_t kLongestPath = 96;
bool PathSafe(std::string_view movie);
// Every frame a prologue's or an opening's (KindOf), its path safe, its time
// within the first ten minutes and no pair twice; false and why otherwise.
bool ListValid(const std::vector<Frame>& frames, std::string& why);
// At least one still, each named as PathSafe names a movie (an archive ending
// in ".emz" or ".emb", an entry in ".dds") and painted over a share above 0
// and at most 1 each way, no still twice; and the frames ListValid. False and
// why otherwise: the backdrop then shows Ember's own art.
bool CatalogValid(const Catalog& catalog, std::string& why);

// The cache file's name for a frame, in Ember's cache folder: the movie's
// path with '/' as '_', without ".wmv", and the time:
// "movie_prologue_RYU_18000.jpg".
std::string FileName(const Frame& frame);

// The backdrop's cycle (MenuBackdropRules.hxx) has the stills first, from
// entry 0, read in the game like its other pictures, then each frame.
int EntryCount(const Catalog& catalog);
// The still of a cycle's entry, or -1 for a frame (or none).
int StillOf(const Catalog& catalog, int entry);
// The frame of a cycle's entry, or -1 for a still (or none).
int FrameOf(const Catalog& catalog, int entry);

// The fallback order. While the frames' source holds, the cycle has the
// stills and every frame; once it is given up, the frames are dropped from
// the cycle (DropFrames) and the stills hold the screen alone; with the
// stills failing too the cycle is exhausted and Ember's own art shows, as
// with the setting off. Never an error the player sees. Given up for the
// session when the launcher says no frame can be decoded here, or there is
// no launcher to ask, or after kFailuresInARow frames in a row failed with
// none decoded between them (a decoder that fails each frame without
// saying so, as under Wine without its WMV codec).
class SourceHealth {
public:
    static constexpr int kFailuresInARow = 3;
    void Decoded() { inARow_ = 0; }
    void Failed() { if (++inARow_ >= kFailuresInARow) givenUp_ = true; }
    void Unavailable() { givenUp_ = true; }
    bool GivenUp() const { return givenUp_; }

private:
    int inARow_ = 0;
    bool givenUp_ = false;
};

// A decoded frame is at most this size; SF4's movies are 1280x720, and a
// larger one (Street Fighter X Tekken's 1920x1080 opening) is fitted to it.
constexpr int kMostWidth = 1280, kMostHeight = 720;
// The largest picture size that fits `width` by `height` within the most,
// at the same shape (never larger than it was).
void FitWithin(int width, int height, int& fittedWidth, int& fittedHeight);

// Every frame's entry dropped from `cycle` (Cycle::Drop): the source was given up.
void DropFrames(const Catalog& catalog, backdrop::Cycle& cycle);

} }
