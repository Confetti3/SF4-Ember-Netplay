#include "SystemMedia.hxx"

#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <windows.media.control.h>
#include <windows.storage.streams.h>
#include <spdlog/spdlog.h>
#include <atomic>
#include <cwchar>
#include <mutex>
#include <thread>

#include "BgraImage.hxx"
#include "Utf8.hxx"

namespace sf4e { namespace platform { namespace system_media {
namespace {
using Microsoft::WRL::ComPtr;
namespace Control = ABI::Windows::Media::Control;
namespace Foundation = ABI::Windows::Foundation;
namespace Streams = ABI::Windows::Storage::Streams;

// A round every half second while a screen reads; none while no screen does.
constexpr ULONGLONG ReadRecently = 3000;
constexpr std::chrono::milliseconds RoundShown{500};
// A system call that has not answered in this long is given up for the round.
constexpr ULONGLONG AnswerWithin = 2000;
// A cover bigger than this is not a cover.
constexpr UINT64 MostCoverBytes = 8u << 20;

media::Media& Shared() { static media::Media state; return state; }
std::atomic<ULONGLONG> lastRead{0};
std::once_flag started;

// The Windows Runtime's own calls, looked up at run time and never imported,
// so the sidecar loads where combase.dll or shcore.dll lack them.
struct Runtime {
    HRESULT(WINAPI* activate)(HSTRING, REFIID, void**) = nullptr;
    HRESULT(WINAPI* create)(PCNZWCH, UINT32, HSTRING*) = nullptr;
    HRESULT(WINAPI* drop)(HSTRING) = nullptr;
    PCWSTR(WINAPI* raw)(HSTRING, UINT32*) = nullptr;
    // shcore.dll: a WinRT stream as a COM IStream, for WIC. Without it there are no covers.
    HRESULT(WINAPI* asStream)(IUnknown*, REFIID, void**) = nullptr;
    template <class F> static void Find(HMODULE module, const char* name, F& f) { f = module ? reinterpret_cast<F>(GetProcAddress(module, name)) : nullptr; }
    bool Load() {
        const HMODULE combase = LoadLibraryW(L"combase.dll"), shcore = LoadLibraryW(L"shcore.dll");
        Find(combase, "RoGetActivationFactory", activate);
        Find(combase, "WindowsCreateString", create);
        Find(combase, "WindowsDeleteString", drop);
        Find(combase, "WindowsGetStringRawBuffer", raw);
        Find(shcore, "CreateStreamOverRandomAccessStream", asStream);
        return activate && create && drop && raw;
    }
    // Takes the string and lets it go.
    std::string Text(HSTRING text) const {
        if (!text) return {};
        UINT32 length = 0;
        const wchar_t* chars = raw(text, &length);
        std::string out = chars ? WideToUtf8(std::wstring(chars, length)) : std::string();
        drop(text);
        return out;
    }
};

// Waits on this thread for an asynchronous call, polling it: no handler object, and the thread is the service's own.
template <class Operation, class Out>
bool Await(Operation* operation, Out* out) {
    ComPtr<Foundation::IAsyncInfo> info;
    if (!operation || FAILED(operation->QueryInterface(IID_PPV_ARGS(&info)))) return false;
    const ULONGLONG since = GetTickCount64();
    AsyncStatus status = AsyncStatus::Started;
    while (SUCCEEDED(info->get_Status(&status)) && status == AsyncStatus::Started) {
        if (GetTickCount64() - since > AnswerWithin) { info->Cancel(); return false; }
        Sleep(5);
    }
    return status == AsyncStatus::Completed && SUCCEEDED(operation->GetResults(out));
}

media::Playback PlaybackOf(Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus status) {
    switch (status) {
    case Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing: return media::Playback::Playing;
    case Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Paused: return media::Playback::Paused;
    case Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus_Changing: return media::Playback::Changing;
    default: return media::Playback::Stopped;
    }
}

// The current session of GlobalSystemMediaTransportControlsSessionManager. The media thread only.
class WindowsSession : public media::Session {
public:
    media::Why Open() {
        if (!runtime_.Load()) { spdlog::info("System media: this Windows has no Windows Runtime"); return media::Why::NoMediaControls; }
        const wchar_t* name = RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionManager;
        HSTRING id = nullptr;
        ComPtr<Control::IGlobalSystemMediaTransportControlsSessionManagerStatics> statics;
        HRESULT hr = runtime_.create(name, static_cast<UINT32>(std::wcslen(name)), &id);
        if (SUCCEEDED(hr)) { hr = runtime_.activate(id, IID_PPV_ARGS(&statics)); runtime_.drop(id); }
        ComPtr<Foundation::IAsyncOperation<Control::GlobalSystemMediaTransportControlsSessionManager*>> request;
        if (FAILED(hr) || FAILED(hr = statics->RequestAsync(&request)) || !Await(request.Get(), manager_.GetAddressOf()) || !manager_) {
            spdlog::info("System media: the Windows media controls are not there ({:08x})", static_cast<unsigned long>(hr));
            return media::Why::NoMediaControls;
        }
        if (!runtime_.asStream || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&images_))))
            spdlog::info("System media: covers cannot be read here");
        return media::Why::None;
    }
    bool Read(media::Reading& now) override {
        now = media::Reading{};
        session_.Reset();
        properties_.Reset();
        if (FAILED(manager_->GetCurrentSession(&session_))) return false;
        if (!session_) return true;
        now.session = true;
        HSTRING app = nullptr;
        if (SUCCEEDED(session_->get_SourceAppUserModelId(&app))) now.track.app = media::AppName(runtime_.Text(app));
        ComPtr<Foundation::IAsyncOperation<Control::GlobalSystemMediaTransportControlsSessionMediaProperties*>> asked;
        if (SUCCEEDED(session_->TryGetMediaPropertiesAsync(&asked)) && Await(asked.Get(), properties_.GetAddressOf()) && properties_) {
            HSTRING text = nullptr;
            if (SUCCEEDED(properties_->get_Title(&text))) now.track.title = runtime_.Text(text);
            text = nullptr;
            if (SUCCEEDED(properties_->get_Artist(&text))) now.track.artist = runtime_.Text(text);
            text = nullptr;
            if (SUCCEEDED(properties_->get_AlbumTitle(&text))) now.track.album = runtime_.Text(text);
        }
        ComPtr<Control::IGlobalSystemMediaTransportControlsSessionPlaybackInfo> info;
        ComPtr<Control::IGlobalSystemMediaTransportControlsSessionPlaybackControls> controls;
        if (SUCCEEDED(session_->GetPlaybackInfo(&info)) && info) {
            Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus status{};
            if (SUCCEEDED(info->get_PlaybackStatus(&status))) now.playback = PlaybackOf(status);
            if (SUCCEEDED(info->get_Controls(&controls)) && controls) {
                boolean on = false;
                if (SUCCEEDED(controls->get_IsPlayEnabled(&on))) now.controls.play = on != 0;
                if (SUCCEEDED(controls->get_IsPauseEnabled(&on))) now.controls.pause = on != 0;
                if (SUCCEEDED(controls->get_IsNextEnabled(&on))) now.controls.next = on != 0;
                if (SUCCEEDED(controls->get_IsPreviousEnabled(&on))) now.controls.previous = on != 0;
            }
        }
        return true;
    }
    bool Cover(media::Art& art) override {
        ComPtr<Streams::IRandomAccessStreamReference> thumbnail;
        ComPtr<Foundation::IAsyncOperation<Streams::IRandomAccessStreamWithContentType*>> opening;
        ComPtr<Streams::IRandomAccessStreamWithContentType> opened;
        ComPtr<Streams::IRandomAccessStream> random;
        ComPtr<IStream> stream;
        UINT64 bytes = 0;
        if (!properties_ || !images_ || FAILED(properties_->get_Thumbnail(&thumbnail)) || !thumbnail ||
            FAILED(thumbnail->OpenReadAsync(&opening)) || !Await(opening.Get(), opened.GetAddressOf()) || !opened ||
            FAILED(opened.As(&random)) || FAILED(random->get_Size(&bytes)) || !bytes || bytes > MostCoverBytes ||
            FAILED(runtime_.asStream(opened.Get(), IID_PPV_ARGS(&stream))))
            return false;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        UINT width = 0, height = 0;
        const char* step = "";
        if (FAILED(images_->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || !width || !height || width > 8192 || height > 8192 ||
            FAILED(FitBgra(images_.Get(), frame.Get(), media::ArtSide, width, height, art.bgra, step)))
            return false;
        art.width = static_cast<int>(width);
        art.height = static_cast<int>(height);
        return true;
    }
    // To the session the last round read, which is the one the screens showed.
    void Send(media::Order order) override {
        if (!session_) return;
        ComPtr<Foundation::IAsyncOperation<bool>> sent;
        HRESULT hr = E_FAIL;
        switch (order) {
        case media::Order::Play: hr = session_->TryPlayAsync(&sent); break;
        case media::Order::Pause: hr = session_->TryPauseAsync(&sent); break;
        case media::Order::Next: hr = session_->TrySkipNextAsync(&sent); break;
        case media::Order::Previous: hr = session_->TrySkipPreviousAsync(&sent); break;
        }
        boolean taken = false;
        if (FAILED(hr) || !Await(sent.Get(), &taken) || !taken) spdlog::info("System media: the app did not take a button ({})", static_cast<int>(order));
    }

private:
    Runtime runtime_;
    ComPtr<Control::IGlobalSystemMediaTransportControlsSessionManager> manager_;
    ComPtr<Control::IGlobalSystemMediaTransportControlsSession> session_;
    ComPtr<Control::IGlobalSystemMediaTransportControlsSessionMediaProperties> properties_;
    ComPtr<IWICImagingFactory> images_;
};

// The media thread: every WinRT object is made, used and let go here. It
// lives as long as the process, like the DLL it runs in.
void Run() {
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) {
        spdlog::info("System media: Wine or Proton has no Windows media controls");
        Shared().Unavailable(media::Why::Wine);
        return;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        Shared().Unavailable(media::Why::NoMediaControls);
        return;
    }
    auto session = std::make_unique<WindowsSession>();
    const auto why = session->Open();
    if (why != media::Why::None) {
        Shared().Unavailable(why);
        session.reset();
        CoUninitialize();
        return;
    }
    for (;;) {
        Shared().Round(*session);
        if (GetTickCount64() - lastRead.load() < ReadRecently) Shared().Wait(RoundShown);
        else Shared().Wait();
    }
}
void Start() {
    // A screen that reads again after a while does not wait for the round.
    const ULONGLONG now = GetTickCount64();
    if (now - lastRead.exchange(now) >= ReadRecently) Shared().Wake();
    std::call_once(started, [] {
        try { std::thread(Run).detach(); } catch (const std::exception&) { Shared().Unavailable(media::Why::NoMediaControls); }
    });
}
}

std::shared_ptr<const media::Snapshot> Read() {
    Start();
    return Shared().Read();
}

std::shared_ptr<const media::Snapshot> Peek() { return Shared().Read(); }

bool Ask(media::Order order) {
    Start();
    return Shared().Ask(order);
}
} } }
