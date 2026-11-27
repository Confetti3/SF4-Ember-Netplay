#include "sf4e__MusicVoice.hxx"

#include <windows.h>
#include <mmreg.h>
#include <objbase.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "spdlog/spdlog.h"

#include "../Dimps/Dimps__Sound.hxx"
#include "../common/Mp3.hxx"
#include "sf4e__BackgroundPlay.hxx"

namespace sf4e { namespace MusicVoice {
namespace {
// XAudio2 2.7 (DirectX SDK, June 2010), the version SSFIV.exe makes its
// engine from (its CLSID and IID are in the exe). The Windows SDK's
// xaudio2.h is 2.8 and later, whose IXAudio2 lacks GetDeviceCount,
// GetDeviceDetails and Initialize, so the 2.7 order is written out here, as
// far as this file calls it.
#pragma pack(push, 1)
struct Buffer {
    UINT32 flags, bytes;
    const BYTE* data;
    UINT32 playBegin, playLength, loopBegin, loopLength, loopCount;
    void* context;
};
struct VoiceState {
    void* context;
    UINT32 queued;
    UINT64 played;
};
#pragma pack(pop)
struct Voice {
    virtual void STDMETHODCALLTYPE GetVoiceDetails(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEffectChain(const void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE EnableEffect(UINT32, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE DisableEffect(UINT32, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetEffectState(UINT32, BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32, const void*, UINT32, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32, void*, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetFilterParameters(const void*, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetFilterParameters(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(Voice*, const void*, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetOutputFilterParameters(Voice*, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVolume(float, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetVolume(float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32, const float*, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetChannelVolumes(UINT32, float*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(Voice*, UINT32, UINT32, const float*, UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetOutputMatrix(Voice*, UINT32, UINT32, float*) = 0;
    virtual void STDMETHODCALLTYPE DestroyVoice() = 0;
};
struct SourceVoice : Voice {
    virtual HRESULT STDMETHODCALLTYPE Start(UINT32, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop(UINT32, UINT32) = 0;
    virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const Buffer*, const void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
    virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
    virtual HRESULT STDMETHODCALLTYPE ExitLoop(UINT32) = 0;
    virtual void STDMETHODCALLTYPE GetState(VoiceState*) = 0;
};
struct Engine : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceDetails(UINT32, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32 flags, UINT32 processor) = 0;
    virtual HRESULT STDMETHODCALLTYPE RegisterForCallbacks(void*) = 0;
    virtual void STDMETHODCALLTYPE UnregisterForCallbacks(void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(SourceVoice**, const WAVEFORMATEX*, UINT32 flags, float maxRatio, void* callback,
        const void* sends, const void* effects) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(Voice**, UINT32, UINT32, UINT32, UINT32, const void*, const void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(Voice**, UINT32 channels, UINT32 rate, UINT32 flags, UINT32 device, const void* effects) = 0;
    virtual HRESULT STDMETHODCALLTYPE StartEngine() = 0;
};
// {5a508685-a254-4fba-9b82-9a24b00306af} and {8bcf1f58-9fe7-4583-8ac6-e2adc465c8bb}.
const CLSID EngineClass = {0x5a508685, 0xa254, 0x4fba, {0x9b, 0x82, 0x9a, 0x24, 0xb0, 0x03, 0x06, 0xaf}};
const IID EngineInterface = {0x8bcf1f58, 0x9fe7, 0x4583, {0x8a, 0xc6, 0xe2, 0xad, 0xc4, 0x65, 0xc8, 0xbb}};
const UINT32 AnyProcessor = 0xffffffff;

// What the callers asked, read by the voice's thread.
std::mutex lock;
std::condition_variable woken;
std::function<std::vector<std::uint8_t>()> asked;
// Each Play and Stop counts one: the thread follows the last.
unsigned asks = 0;
bool started = false;
std::atomic<bool> paused{false}, failed{false};

// Four buffers of a quarter second, at most three queued: the one filled
// next has always been played.
const int Buffers = 4;
struct Playing {
    std::unique_ptr<music::Mp3Reader> reader;
    SourceVoice* voice = nullptr;
    std::vector<std::int16_t> pcm[Buffers];
    int next = 0;
    float volume = -1.f;
    bool running = false;
};

bool Fail(const char* why) {
    spdlog::warn("Music: a file could not be played on Ember's voice: {}", why);
    failed = true;
    return false;
}

void Close(Playing& now) {
    if (now.voice) { now.voice->Stop(0, 0); now.voice->FlushSourceBuffers(); now.voice->DestroyVoice(); }
    now = Playing{};
}

bool Open(Engine*& engine, Playing& now, std::vector<std::uint8_t> file) {
    if (!engine) {
        Voice* master = nullptr;
        if (FAILED(CoCreateInstance(EngineClass, nullptr, CLSCTX_INPROC_SERVER, EngineInterface, reinterpret_cast<void**>(&engine))) || !engine)
            return Fail("XAudio2_7.dll gave no engine");
        if (FAILED(engine->Initialize(0, AnyProcessor)) || FAILED(engine->CreateMasteringVoice(&master, 0, 0, 0, 0, nullptr))) {
            engine->Release();
            engine = nullptr;
            return Fail("the engine did not start");
        }
    }
    if (file.empty()) return Fail("nothing to read");
    now.reader.reset(new music::Mp3Reader(std::move(file)));
    if (!now.reader->Rate()) return Fail("no MP3 frame in it");
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = static_cast<WORD>(now.reader->Channels());
    format.nSamplesPerSec = static_cast<DWORD>(now.reader->Rate());
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * 2);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    if (FAILED(engine->CreateSourceVoice(&now.voice, &format, 0, 2.f, nullptr, nullptr, nullptr)) || !now.voice) {
        now.voice = nullptr;
        return Fail("no voice for its format");
    }
    return true;
}

// Keeps three buffers queued, from the file's start again at its end.
bool Feed(Playing& now) {
    VoiceState state{};
    now.voice->GetState(&state);
    for (UINT32 queued = state.queued; queued + 1 < Buffers; ++queued) {
        auto& pcm = now.pcm[now.next];
        pcm.clear();
        const std::size_t frames = static_cast<std::size_t>(now.reader->Rate() / 4);
        if (!now.reader->Read(pcm, frames)) {
            now.reader->Rewind();
            if (!now.reader->Read(pcm, frames)) return Fail("no sound in it");
        }
        Buffer buffer{};
        buffer.bytes = static_cast<UINT32>(pcm.size() * sizeof(std::int16_t));
        buffer.data = reinterpret_cast<const BYTE*>(pcm.data());
        if (FAILED(now.voice->SubmitSourceBuffer(&buffer, nullptr))) return Fail("the voice took no sound");
        now.next = (now.next + 1) % Buffers;
    }
    return true;
}

// The game's music volume, and nothing where the game's own sound is not heard.
void Follow(Playing& now) {
    const float volume = BackgroundPlay::SoundHeard() ? Dimps::Sound::MusicVolume() : 0.f;
    if (volume != now.volume) { now.voice->SetVolume(volume, 0); now.volume = volume; }
    const bool run = !paused;
    if (run != now.running) { run ? now.voice->Start(0, 0) : now.voice->Stop(0, 0); now.running = run; }
}

void Run() {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    Engine* engine = nullptr;
    Playing now;
    unsigned played = 0;
    for (;;) {
        std::function<std::vector<std::uint8_t>()> load;
        bool changed = false;
        {
            std::unique_lock<std::mutex> hold(lock);
            woken.wait_for(hold, std::chrono::milliseconds(40), [&] { return asks != played; });
            changed = asks != played;
            played = asks;
            load = std::move(asked);
            asked = nullptr;
        }
        if (changed) Close(now);
        if (load && !com) Fail("COM did not start on its thread");
        else if (load && !Open(engine, now, load())) Close(now);
        if (now.voice && !Feed(now)) Close(now);
        if (now.voice) Follow(now);
    }
}
}

void Play(std::function<std::vector<std::uint8_t>()> load) {
    std::lock_guard<std::mutex> hold(lock);
    asked = std::move(load);
    ++asks;
    failed = false;
    paused = false;
    if (!started) { std::thread(Run).detach(); started = true; }
    woken.notify_one();
}

void Stop() {
    std::lock_guard<std::mutex> hold(lock);
    asked = nullptr;
    ++asks;
    woken.notify_one();
}

void Pause(bool pause) { paused = pause; }

bool Failed() { return failed; }
} }
