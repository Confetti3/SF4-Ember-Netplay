#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// MP3 decoding through the vendored minimp3 (src/third_party/minimp3), not
// Windows Media Foundation, which is unreliable under Proton on the Steam
// Deck. The music player's own voice (sf4e__MusicVoice) reads its files with it.
namespace sf4e { namespace music {
// Decodes a whole MP3 held in memory a piece at a time, as 16-bit samples
// interleaved at the first frame's rate and channels. A later frame with
// other channels is brought to those; one with another rate is skipped.
class Mp3Reader {
public:
    explicit Mp3Reader(std::vector<std::uint8_t> file);
    ~Mp3Reader();
    // Appends at least `frames` sample frames to `out` where the file has
    // them, fewer at its end; the number added, 0 once it ended.
    std::size_t Read(std::vector<std::int16_t>& out, std::size_t frames);
    // From the file's start again.
    void Rewind();
    // Of the first frame; 0 when the file holds none.
    int Rate() const { return rate_; }
    int Channels() const { return channels_; }
private:
    struct Decoder;
    std::vector<std::uint8_t> file_;
    std::unique_ptr<Decoder> decoder_;
    std::size_t at_ = 0;
    int rate_ = 0, channels_ = 0;
};
} }
