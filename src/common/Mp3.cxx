#include "Mp3.hxx"

#include <algorithm>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define MINIMP3_IMPLEMENTATION
#include "../third_party/minimp3/minimp3.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace sf4e { namespace music {
struct Mp3Reader::Decoder {
    mp3dec_t state;
    mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
};

Mp3Reader::Mp3Reader(std::vector<std::uint8_t> file) : file_(std::move(file)), decoder_(new Decoder) {
    Rewind();
    // The first frame names the rate and channels; the reader starts again after it.
    std::vector<std::int16_t> first;
    Read(first, 1);
    Rewind();
}

Mp3Reader::~Mp3Reader() = default;

void Mp3Reader::Rewind() {
    mp3dec_init(&decoder_->state);
    at_ = 0;
}

std::size_t Mp3Reader::Read(std::vector<std::int16_t>& out, std::size_t frames) {
    std::size_t added = 0;
    while (added < frames && at_ < file_.size()) {
        mp3dec_frame_info_t info{};
        const int remaining = static_cast<int>((std::min)(file_.size() - at_, std::size_t(1) << 20));
        const int samples = mp3dec_decode_frame(&decoder_->state, file_.data() + at_, remaining, decoder_->pcm, &info);
        if (info.frame_bytes <= 0) { at_ = file_.size(); break; }
        at_ += static_cast<std::size_t>(info.frame_bytes);
        if (samples <= 0) continue;
        if (!rate_) { rate_ = info.hz; channels_ = info.channels; }
        if (info.hz != rate_) continue;
        const mp3d_sample_t* pcm = decoder_->pcm;
        for (int i = 0; i < samples; ++i) {
            if (info.channels == channels_) out.insert(out.end(), pcm + i * channels_, pcm + (i + 1) * channels_);
            else if (channels_ == 1) out.push_back(static_cast<std::int16_t>((pcm[2 * i] + pcm[2 * i + 1]) / 2));
            else out.insert(out.end(), 2, pcm[i]);
        }
        added += static_cast<std::size_t>(samples);
    }
    return added;
}
} }
