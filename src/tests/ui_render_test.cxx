// Render the real UI into a hidden DX9 surface; no game or network is started.
#include "../ui/ApplicationShell.hxx"
#include "../ui/Theme.hxx"
#include "../ui/TrainingPanel.hxx"
#include "../ui/TrainingRows.hxx"
#include "../ui/OverlayPresentation.hxx"
#include "../ui/OverlayLayers.hxx"
#include "../ui/FighterSelector.hxx"
#include "../ui/RecoveryMenu.hxx"
#include "../ui/TableCardShape.hxx"
#include "../common/Localization.hxx"
#include "../common/StageCatalog.hxx"
#include "ui_render_support.hxx"
#include "shell_action_support.hxx"
#include "ui_render_prompt_assets.hxx"
#include <imgui_internal.h>
#include <imgui_impl_dx9.h>
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <d3d9.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>
#include <chrono>
#include <memory>
#include <random>
#include <thread>

void Require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
std::set<std::string> knownGaps;
void KnownV2Gap(bool condition, const char* message) { if (!condition) knownGaps.insert(message); }
ImGuiWindow* FindWindow(const char* fragment) {
    for (auto* window : GImGui->Windows)
        if (window->Active && std::string(window->Name).find(fragment) != std::string::npos) return window;
    throw std::runtime_error(std::string("Missing UI window: ") + fragment);
}
bool WindowDrawn(const char* name) {
    for (const auto* window : GImGui->Windows)
        if (window->LastFrameActive==ImGui::GetFrameCount()&&std::string(window->Name).find(name)!=std::string::npos)return true;
    return false;
}
namespace {
// What lies behind a training shot's panel: the game as it is, or under the dimming a
// confirmation modal draws (ModalWindowDimBg is the palette's ink, 72% opaque; see MenuDialogs.cxx).
// FullWindow is the SF6-style Training look, which dims the whole fight on purpose by any amount up to the ink.
enum class Background { Plain, ModalDim, FullWindow };
constexpr unsigned GameBackground = 0x2d2f31, ModalInk = 0x141312;
constexpr float ModalDimAlpha = static_cast<int>(.72f * 255) / 255.f;
inline unsigned ExpectedBackground(bool dimmed, float ratio) {
    if (!dimmed) return GameBackground;
    const float alpha = ModalDimAlpha * (std::min)(1.f, (std::max)(0.f, ratio));
    unsigned out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        const float game = static_cast<float>((GameBackground >> shift) & 0xff), ink = static_cast<float>((ModalInk >> shift) & 0xff);
        out |= static_cast<unsigned>(std::lround(game + (ink - game) * alpha)) << shift;
    }
    return out;
}
// Both corners must be the expected background, within a rounding step per channel when dimmed.
inline bool GameBackgroundHolds(unsigned first, unsigned second, bool dimmed, float ratio) {
    const unsigned want = ExpectedBackground(dimmed, ratio);
    const int tolerance = dimmed ? 2 : 0;
    for (const unsigned pixel : {first, second})
        for (int shift = 0; shift <= 16; shift += 8)
            if (std::abs(static_cast<int>((pixel >> shift) & 0xff) - static_cast<int>((want >> shift) & 0xff)) > tolerance) return false;
    return true;
}
// The corner is the game background pulled toward the ink by one amount in every channel (0 to 1), within a rounding step.
inline bool GameDimmedHolds(unsigned first, unsigned second) {
    const auto channel = [](unsigned pixel, int shift) { return static_cast<int>((pixel >> shift) & 0xff); };
    if (std::abs(channel(first, 16) - channel(second, 16)) > 2 || std::abs(channel(first, 8) - channel(second, 8)) > 2 || std::abs(channel(first, 0) - channel(second, 0)) > 2) return false;
    const int game = channel(GameBackground, 16), ink = channel(ModalInk, 16);
    const float amount = static_cast<float>(game - channel(first, 16)) / static_cast<float>(game - ink);
    if (amount < -.05f || amount > 1.05f) return false;
    for (int shift = 0; shift <= 16; shift += 8) {
        const float g = static_cast<float>(channel(GameBackground, shift)), i = static_cast<float>(channel(ModalInk, shift));
        if (std::fabs(g + (i - g) * amount - static_cast<float>(channel(first, shift))) > 2.5f) return false;
    }
    return true;
}
inline void CheckBackgroundExpectation() {
    Require(GameDimmedHolds(GameBackground, GameBackground) && GameDimmedHolds(ModalInk, ModalInk) && GameDimmedHolds(ExpectedBackground(true, .5f), ExpectedBackground(true, .5f)), "Full-window dim was refused");
    Require(!GameDimmedHolds(0x000000, 0x000000) && !GameDimmedHolds(0x2d2f31 + 0x000a00, 0x2d2f31 + 0x000a00) && !GameDimmedHolds(ModalInk, GameBackground) && !GameDimmedHolds(0xffffff, 0xffffff), "Something other than the dim passed outside the full-window look");
    const unsigned dim = ExpectedBackground(true, 1.f);
    Require(GameBackgroundHolds(GameBackground, GameBackground, false, 0) && !GameBackgroundHolds(dim, dim, false, 0), "Plain background check is not exact");
    Require(GameBackgroundHolds(dim, dim, true, 1.f) && GameBackgroundHolds(ExpectedBackground(true, .3f), ExpectedBackground(true, .3f), true, .3f), "Intended modal dim was refused");
    Require(!GameBackgroundHolds(0x000000, 0x000000, true, 1.f), "Opaque black passed as the modal dim");
    Require(!GameBackgroundHolds(dim + 0x000a00, dim + 0x000a00, true, 1.f), "A wrong tint passed as the modal dim");
    Require(!GameBackgroundHolds(dim, GameBackground, true, 1.f), "Unequal corners passed as the modal dim");
    Require(!GameBackgroundHolds(GameBackground, GameBackground, true, 1.f), "An undimmed game passed as the modal dim");
}
struct Renderer {
    HWND window = nullptr;
    IDirect3D9* d3d = nullptr;
    IDirect3DDevice9* device = nullptr;
    bool headless = false, hardwareVertices = false;
    Renderer(bool withoutDevice = false) : headless(withoutDevice) {
        if (headless) return;
        window = CreateWindowA("STATIC", "SF4 UI rendering check", WS_OVERLAPPEDWINDOW,
            0, 0, 2560, 1440, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        Require(window != nullptr, "Hidden window creation failed");
        d3d = Direct3DCreate9(D3D_SDK_VERSION);
        Require(d3d != nullptr, "Direct3D9 unavailable");
        D3DPRESENT_PARAMETERS p{};
        p.Windowed = TRUE; p.SwapEffect = D3DSWAPEFFECT_DISCARD;
        p.BackBufferFormat = D3DFMT_A8R8G8B8; p.BackBufferWidth = 2560; p.BackBufferHeight = 1440;
        p.hDeviceWindow = window;
        // Transforming ImGui's vertices on the CPU cost about 9 ms a frame,
        // nearly all of the sweeps' time, so the GPU does it where it can.
        D3DCAPS9 caps{};
        hardwareVertices = SUCCEEDED(d3d->GetDeviceCaps(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps)) &&
            (caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT);
        const HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
            hardwareVertices ? D3DCREATE_HARDWARE_VERTEXPROCESSING : D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &device);
        char message[64];
        std::snprintf(message, sizeof(message), "DX9 device creation failed (0x%08lx)", static_cast<unsigned long>(hr));
        Require(SUCCEEDED(hr), message);
    }
    ~Renderer() { if (device) device->Release(); if (d3d) d3d->Release(); if (window) DestroyWindow(window); }
    void Init() { if (!headless) ImGui_ImplDX9_Init(device); }
    void NewFrame() { if (!headless) ImGui_ImplDX9_NewFrame(); }
    void Invalidate() { if (!headless) ImGui_ImplDX9_InvalidateDeviceObjects(); }
    void Shutdown() { if (!headless) ImGui_ImplDX9_Shutdown(); }
    void Resize(int width, int height) {
        if (headless) return;
        D3DPRESENT_PARAMETERS params{};
        params.Windowed = TRUE; params.SwapEffect = D3DSWAPEFFECT_DISCARD;
        params.BackBufferFormat = D3DFMT_A8R8G8B8;
        params.BackBufferWidth = width; params.BackBufferHeight = height; params.hDeviceWindow = window;
        // Another window, a display change, a sleeping monitor or a lock can
        // take the device away. Wait until it can be reset, as
        // RecoverySurface does, for up to two minutes.
        HRESULT hr = D3DERR_DEVICELOST;
        for (int wait = 0; wait < 2400 && hr == D3DERR_DEVICELOST; ++wait) {
            if (device->TestCooperativeLevel() == D3DERR_DEVICELOST) { Sleep(50); continue; }
            hr = device->Reset(&params);
            if (hr == D3DERR_DEVICELOST) Sleep(50);
        }
        if (FAILED(hr)) {
            char message[64];
            std::snprintf(message, sizeof(message), "DX9 device reset failed (0x%08lx)", static_cast<unsigned long>(hr));
            throw std::runtime_error(message);
        }
    }
    void Draw() {
        if (headless) return;
        device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(45, 47, 49), 1.f, 0);
        Require(SUCCEEDED(device->BeginScene()), "BeginScene failed");
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        device->EndScene();
    }
    void Capture(const std::string& name, int width, int height, bool trainingOverlay = false, Background background = Background::Plain) {
        IDirect3DSurface9 *target = nullptr, *copy = nullptr;
        Require(SUCCEEDED(device->GetRenderTarget(0, &target)), "GetRenderTarget failed");
        HRESULT result = device->CreateOffscreenPlainSurface(width, height, D3DFMT_A8R8G8B8,
            D3DPOOL_SYSTEMMEM, &copy, nullptr);
        if (SUCCEEDED(result)) result = device->GetRenderTargetData(target, copy);
        target->Release();
        Require(SUCCEEDED(result), "Readback failed");
        D3DLOCKED_RECT pixels{};
        Require(SUCCEEDED(copy->LockRect(&pixels, nullptr, D3DLOCK_READONLY)), "Surface lock failed");
        if(trainingOverlay) {
            const auto at=[&](int x,int y){return *reinterpret_cast<const unsigned*>(static_cast<const char*>(pixels.pBits)+y*pixels.Pitch+x*4)&0xffffff;};
            // A modal dim is drawn at DimBgRatio of its full alpha, which is still rising a few frames in.
            const float ratio=background==Background::ModalDim?GImGui->DimBgRatio:0.f;
            if(!(background==Background::FullWindow?GameDimmedHolds(at(5,5),at(width-6,height-6)):GameBackgroundHolds(at(5,5),at(width-6,height-6),background==Background::ModalDim,ratio))){
                char hex[32];std::snprintf(hex,sizeof(hex),"%06x/%06x",at(5,5),at(width-6,height-6));
                throw std::runtime_error("Training rendering altered the game outside its panel: "+name+" corners="+hex);}
        }
        BITMAPFILEHEADER file{}; BITMAPINFOHEADER info{};
        file.bfType = 0x4d42; file.bfOffBits = sizeof(file) + sizeof(info);
        file.bfSize = file.bfOffBits + width * height * 4;
        info.biSize = sizeof(info); info.biWidth = width; info.biHeight = -height;
        info.biPlanes = 1; info.biBitCount = 32; info.biCompression = BI_RGB;
        std::ofstream out(name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&file), sizeof(file));
        out.write(reinterpret_cast<const char*>(&info), sizeof(info));
        for (int y = 0; y < height; ++y)
            out.write(static_cast<const char*>(pixels.pBits) + y * pixels.Pitch, width * 4);
        copy->UnlockRect(); copy->Release();
        Require(out.good(), "Screenshot write failed");
    }
};
void Activate(const char* windowFragment, const char* label) {
    ImGui::ActivateItemByID(FindWindow(windowFragment)->GetID(label));
}
void CheckStacks() {
    Require(GImGui->CurrentWindowStack.Size == 1, "Unbalanced window stack");
    Require(GImGui->ColorStack.Size == 0 && GImGui->StyleVarStack.Size == 0 &&
            GImGui->FontStack.Size == 0 && GImGui->DisabledStackSize == 0, "Unbalanced style stack");
    Require(GImGui->CurrentTable == nullptr, "Unbalanced table");
    Require(GImGui->ErrorCountCurrentFrame == 0, "ImGui reported a rendering error");
}
// How the 2 GB of address space this 32-bit process has is used: what is
// committed, what is only reserved, and the largest block still free, which is
// what an atlas or texture allocation needs to find.
void PrintAddressSpace(const char* label) {
    SYSTEM_INFO system{}; GetSystemInfo(&system);
    std::size_t committed[3] = {}, reserved[3] = {}, freeTotal = 0, freeLargest = 0;
    const char* names[3] = {"private", "mapped", "image"};
    MEMORY_BASIC_INFORMATION region{};
    for (auto* address = static_cast<char*>(system.lpMinimumApplicationAddress);
         address < static_cast<char*>(system.lpMaximumApplicationAddress) &&
         VirtualQuery(address, &region, sizeof(region)) == sizeof(region);
         address = static_cast<char*>(region.BaseAddress) + region.RegionSize) {
        if (region.State == MEM_FREE) { freeTotal += region.RegionSize; if (region.RegionSize > freeLargest) freeLargest = region.RegionSize; continue; }
        const int kind = region.Type == MEM_IMAGE ? 2 : region.Type == MEM_MAPPED ? 1 : 0;
        (region.State == MEM_COMMIT ? committed : reserved)[kind] += region.RegionSize;
    }
    std::fprintf(stderr, "ADDRESS %s: free %zu MB (largest %zu MB)", label, freeTotal >> 20, freeLargest >> 20);
    for (int kind = 0; kind < 3; ++kind)
        std::fprintf(stderr, ", %s %zu MB committed + %zu MB reserved", names[kind], committed[kind] >> 20, reserved[kind] >> 20);
    std::fprintf(stderr, "\n");
}
// A crash here would otherwise be a bare SEGFAULT from ctest. Print what
// faulted, the symbolized stack and how much memory the process held, and write
// a minidump beside the test, so an intermittent failure names itself.
LONG WINAPI ReportCrash(EXCEPTION_POINTERS* info) {
    static volatile LONG reporting = 0;
    if (InterlockedExchange(&reporting, 1)) return EXCEPTION_CONTINUE_SEARCH;
    const auto* record = info->ExceptionRecord;
    std::fprintf(stderr, "UI render check crashed: exception 0x%08lx at %p", record->ExceptionCode, record->ExceptionAddress);
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
        std::fprintf(stderr, " (%s address %p)", record->ExceptionInformation[0] == 0 ? "read of" : record->ExceptionInformation[0] == 1 ? "write to" : "execute of",
            reinterpret_cast<void*>(record->ExceptionInformation[1]));
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        std::fprintf(stderr, "\n  working set %zu MB, private %zu MB", memory.WorkingSetSize >> 20, memory.PrivateUsage >> 20);
    std::fprintf(stderr, "\n");
    PrintAddressSpace("at crash");
    const HANDLE process = GetCurrentProcess(), thread = GetCurrentThread();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    if (SymInitialize(process, nullptr, TRUE)) {
        CONTEXT context = *info->ContextRecord;
        STACKFRAME64 frame{};
        frame.AddrPC.Offset = context.Eip; frame.AddrFrame.Offset = context.Ebp; frame.AddrStack.Offset = context.Esp;
        frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
        for (int depth = 0; depth < 48 && StackWalk64(IMAGE_FILE_MACHINE_I386, process, thread, &frame, &context, nullptr,
                SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && frame.AddrPC.Offset; ++depth) {
            alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO) + 256] = {};
            auto* symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO); symbol->MaxNameLen = 255;
            DWORD64 displacement = 0; DWORD lineDisplacement = 0;
            IMAGEHLP_LINE64 line{}; line.SizeOfStruct = sizeof(line);
            const bool named = SymFromAddr(process, frame.AddrPC.Offset, &displacement, symbol) != FALSE;
            const bool located = SymGetLineFromAddr64(process, frame.AddrPC.Offset, &lineDisplacement, &line) != FALSE;
            std::fprintf(stderr, "  #%d 0x%08llx %s+0x%llx", depth, frame.AddrPC.Offset, named ? symbol->Name : "?", displacement);
            if (located) std::fprintf(stderr, " (%s:%lu)", line.FileName, line.LineNumber);
            std::fprintf(stderr, "\n");
        }
    }
    // Render shards run side by side in one folder, so each names its own dump.
    char dumpName[64];
    std::snprintf(dumpName, sizeof(dumpName), "UiRenderTest-crash-%lu.dmp", GetCurrentProcessId());
    const HANDLE dump = CreateFileA(dumpName, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE) {
        std::fprintf(stderr, "Crash dump: %s\n", dumpName);
        MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(), info, FALSE};
        MiniDumpWriteDump(process, GetCurrentProcessId(), dump, MiniDumpWithIndirectlyReferencedMemory, &exception, nullptr, nullptr);
        CloseHandle(dump);
    }
    std::fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
// The atlas is kept as RGBA (the brand mark is painted into it) and the backend
// uploads it as a texture, so a rebuild needs that many bytes in one piece,
// twice over while the old texture lives. The game is a 32-bit process with
// 2 GB of address space and ImGui does not survive a failed allocation: the
// rebuild crashed in ImFontAtlas::GetTexDataAsRGBA32 when no free block was
// left, at 4096x8192 (128 MB) for a Japanese atlas at 300% scale. Nothing may
// bake more than this, whatever the language, scale or player text.
constexpr int AtlasBudgetPixels = 2048 * 4096; // 32 MB as RGBA
void RequireAtlasWithinBudget(const char* what, float dpi) {
    const auto& atlas = *ImGui::GetIO().Fonts;
    if (atlas.TexWidth * atlas.TexHeight <= AtlasBudgetPixels) return;
    char message[160];
    std::snprintf(message, sizeof(message), "%s at %.2fx bakes a %dx%d atlas, over the 2048x4096 budget", what, dpi, atlas.TexWidth, atlas.TexHeight);
    throw std::runtime_error(message);
}
// Check the baked atlas, not just the source fonts' cmaps: reducing its cost
// must keep the active catalog and the language picker in all three sizes.
void RequireAtlasCoverage(sf4e::loc::Locale locale, float dpi) {
    using namespace sf4e;
    std::string text = loc::InterfaceText(locale);
    for (int i = 0; i < static_cast<int>(loc::Locale::Count); ++i)
        text += loc::NativeName(static_cast<loc::Locale>(i));
    ImFontGlyphRangesBuilder characters;
    characters.AddText(text.c_str());
    ImVector<ImWchar> ranges;
    characters.BuildRanges(&ranges);
    for (auto* font : ImGui::GetIO().Fonts->Fonts)
        for (int i = 0; i + 1 < ranges.Size && ranges[i]; i += 2)
            for (unsigned cp = ranges[i]; cp <= ranges[i + 1]; ++cp) {
                if (cp < 0x20 || font->FindGlyphNoFallback(static_cast<ImWchar>(cp))) continue;
                char message[160];
                std::snprintf(message, sizeof(message), "%s at %.2fx lacks U+%04X in the %.0fpx font",
                    loc::Tag(locale), dpi, cp, font->FontSize);
                throw std::runtime_error(message);
            }
}
// Drives the atlas rebuild the way play does: between frames, for a changing
// language and DPI, with player text of characters chosen at random from the
// whole basic multilingual plane, some of which no font draws. Every rebuild
// is followed by a frame that draws that text, so a rebuild that leaves the
// context or the backend holding the old atlas shows up as a crash here, and
// the atlas has to stay within its budget for the fullest text the atlas takes.
void StressAtlas(Renderer& renderer, int iterations, unsigned seed) {
    using namespace sf4e;
    std::mt19937 rng(seed);
    renderer.Resize(1280, 720);
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr; io.DisplaySize = ImVec2(1280, 720); io.DeltaTime = 1.f / 60;
    ui::ApplyTheme(1.f);
    renderer.Init();
    const auto appendUtf8 = [](std::string& out, unsigned cp) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    };
    const unsigned edges[] = {0xFFFF, 0xFFFE, 0xD800, 0xDFFF, 0xE000, 0x2028, 0x200B, 0x0300, 0x0080, 0x009F, 0x3000, 0x4E00, 0x9FFF, 0xAC00, 0xD7A3};
    const auto randomText = [&](std::size_t length) {
        std::string text;
        for (std::size_t i = 0; i < length; ++i) {
            const unsigned pick = rng() % 10;
            unsigned cp;
            if (pick < 6) { const unsigned base[] = {0x3040, 0x30A0, 0x4E00, 0xAC00, 0x3400}, span[] = {0x60, 0x60, 0x51A5, 0x2BA4, 0x19C0};
                const unsigned range = rng() % 5; cp = base[range] + rng() % span[range]; }
            else if (pick < 9) cp = 0x80 + rng() % 0xFF7F;
            else cp = edges[rng() % std::size(edges)];
            appendUtf8(text, cp);
        }
        return text;
    };
    const auto drawFrame = [&](const std::string& name, const std::string& chat, const std::string& draft) {
        renderer.NewFrame(); ImGui::NewFrame();
        ImGui::Begin("Atlas stress");
        ImGui::PushFont(ui::HeadingFont()); ImGui::TextWrapped("%s", name.c_str()); ImGui::PopFont();
        ImGui::TextWrapped("%s", chat.c_str());
        ImGui::PushFont(ui::DiagnosticFont()); ImGui::TextWrapped("%s", draft.c_str()); ImGui::PopFont();
        ImGui::End();
        ImGui::Render(); renderer.Draw();
    };
    // Every language at every scale the overlay clamps to, first with only its
    // catalog, then holding as many player characters as the atlas takes.
    ui::SetUserGlyphRebuildInterval(std::chrono::milliseconds(0));
    for (const auto locale : {loc::Locale::En, loc::Locale::Ru, loc::Locale::Ja, loc::Locale::Ko, loc::Locale::ZhHans})
        for (const float dpi : {1.f, 1.25f, 1.5f, 2.f, 3.f}) {
            loc::SetActive(locale);
            ui::SetUserGlyphRetention(std::chrono::milliseconds(1)); Sleep(5);
            ui::ApplyTheme(dpi + .01f); renderer.Invalidate(); ui::ApplyTheme(dpi);
            RequireAtlasWithinBudget(loc::Tag(locale), dpi);
            RequireAtlasCoverage(locale, dpi);
            ui::SetUserGlyphRetention(std::chrono::milliseconds(60000));
            std::string full;
            for (unsigned i = 0; i < 512; ++i) appendUtf8(full, i % 3 == 0 ? 0x4E00 + i * 7 : i % 3 == 1 ? 0xAC00 + i * 11 : 0x3400 + i * 5);
            ui::NoteUserText(full);
            Require(ui::ApplyTheme(dpi), "Player text needing 512 glyphs did not rebuild the atlas");
            renderer.Invalidate();
            RequireAtlasWithinBudget((std::string(loc::Tag(locale)) + " with 512 player characters").c_str(), dpi);
            RequireAtlasCoverage(locale, dpi);
            drawFrame("Player", full, "Draft");
        }
    const float scales[] = {1.f, 1.25f, 1.5f, 2.f, 3.f};
    const std::chrono::milliseconds retentions[] = {std::chrono::milliseconds(0), std::chrono::milliseconds(30), std::chrono::milliseconds(10000)};
    int rebuilds = 0;
    for (int frame = 0; frame < iterations; ++frame) {
        loc::SetActive(static_cast<loc::Locale>(rng() % static_cast<unsigned>(loc::Locale::Count)));
        ui::SetUserGlyphRetention(retentions[rng() % std::size(retentions)]);
        const std::string name = randomText(1 + rng() % 24), chat = randomText(rng() % 160), draft = randomText(rng() % 40);
        ui::NoteUserText(name); ui::NoteUserText(chat, ui::UserTextRole::Chat); ui::NoteUserText(draft, ui::UserTextRole::Draft);
        if (ui::ApplyTheme(scales[rng() % std::size(scales)])) { renderer.Invalidate(); ++rebuilds; }
        RequireAtlasWithinBudget("Random player text", ImGui::GetIO().FontGlobalScale);
        drawFrame(name, chat, draft);
        if (rng() % 8 == 0) Sleep(35);
    }
    Require(rebuilds > iterations / 8, "The atlas stress never rebuilt the atlas");
    std::printf("Atlas stress: %d frames, %d atlas rebuilds.\n", iterations, rebuilds);
    renderer.Shutdown(); ImGui::DestroyContext();
    loc::SetActive(loc::Locale::En);
}
}

#include "ui_render_public_rooms.hxx"
#include "ui_render_rankings.hxx"
#include "ui_render_profile.hxx"
#include "ui_render_friends.hxx"
#include "ui_render_player.hxx"
#include "ui_render_match_hud.hxx"
#include "ui_render_chat.hxx"
#include "ui_render_latency.hxx"
#include "ui_render_pictures.hxx"
#include "ui_render_room_points.hxx"
#include "ui_render_random_card.hxx"
#include "ui_render_training.hxx"
#include "ui_render_training_look.hxx"
#include "ui_render_overlay.hxx"
#include "ui_render_training_room.hxx"
#include "ui_render_replays.hxx"
#include "ui_render_custom_content.hxx"
#include "ui_render_updates.hxx"
#include "ui_render_news.hxx"
#include "ui_render_replay_controls.hxx"
#include "ui_render_camera_panel.hxx"
#include "ui_render_reports.hxx"
#include "ui_render_prompts.hxx"
#include "ui_render_controllers.hxx"
#include "ui_render_button_layout.hxx"
#include "ui_render_pad_setup.hxx"
#include "ui_render_flags.hxx"

// The native art checks below run when a game folder or the packaged previews
// are supplied. Each waits for its own assets to load; main runs them in this order.
void CheckNativePortraits(sf4e::ui::SelectionArt& art) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    int loaded = 0;
    do {
        art.Pump(); loaded = 0;
        for (int id = 0; id < sf4e::selection::FighterCount; ++id) {
            const auto portrait = art.Portrait(id);
            if (portrait.missing) throw std::runtime_error(std::string("Native portrait decode failed: ") + sf4e::selection::FindFighter(id)->code);
            if (portrait.texture) ++loaded;
        }
        if (loaded == sf4e::selection::FighterCount) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < deadline);
    Require(loaded == sf4e::selection::FighterCount, "Native portrait loading timed out");
    std::printf("All 44 native portraits decoded and uploaded to DX9.\n");
}
void CheckCostumePhotos(sf4e::ui::SelectionArt& art) {
    int loaded = 0;
    // Exercise the real file decoder/upload path for every costume photo.
    // Also settle these asynchronous loads before taking UI captures.
    const auto costumeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    int expected = 0;
    for (int id = 0; id < sf4e::selection::FighterCount; ++id)
        expected += sf4e::selection::CostumeCount(id) - 1;
    do {
        art.Pump(); loaded = 0;
        for (int id = 0; id < sf4e::selection::FighterCount; ++id)
            for (int costume = 1; costume < sf4e::selection::CostumeCount(id); ++costume) {
                const auto photo = art.Appearance(id, costume, 0);
                if (photo.missing) throw std::runtime_error(std::string("Costume decode failed: ") +
                    sf4e::selection::FindFighter(id)->code + "/" + std::to_string(costume));
                if (photo.texture) ++loaded;
            }
        if (loaded == expected) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < costumeDeadline);
    Require(loaded == expected, "Costume photo loading timed out");
    std::printf("All %d alternate costume photos decoded and uploaded to DX9.\n", expected);
}
void CheckStagePhotos(sf4e::ui::SelectionArt& art) {
    int loaded = 0;
    const auto stageDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do {
        art.Pump(); loaded = 0;
        for (const auto& stage : sf4e::selection::StageList()) {
            const auto photo = art.Stage(stage.id);
            if (photo.missing) throw std::runtime_error(std::string("Stage photo decode failed: ") + stage.code);
            if (photo.texture) {
                Require(photo.width * 9 == photo.height * 16, "Stage photo aspect ratio changed");
                ++loaded;
            }
        }
        if (loaded == sf4e::selection::VersusStageCount) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < stageDeadline);
    Require(loaded == sf4e::selection::VersusStageCount, "Stage photo loading timed out");
    std::printf("All 28 stage photos decoded and uploaded to DX9.\n");
}
void CheckRandomStageTile(sf4e::ui::SelectionArt& art, const std::string& root) {
    // The Random card is the game's character-select random tile, cropped
    // to its content, so it is not held to the 16:9 stage framing. A run
    // without a game folder (UiRenderGallery) has only the packaged art.
    if (std::filesystem::is_directory(std::filesystem::path(root))) {
        const auto randomDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        sf4e::ui::SelectionImage randomTile;
        do {
            art.Pump();
            randomTile = art.Stage(sf4e::selection::RandomStageId);
            Require(!randomTile.missing, "Random stage tile decode failed");
            if (randomTile.texture) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while (std::chrono::steady_clock::now() < randomDeadline);
        Require(randomTile.texture && randomTile.width > 0 && randomTile.height > 0, "Random stage tile loading timed out");
        std::printf("Random stage tile decoded and uploaded to DX9 (%dx%d).\n", randomTile.width, randomTile.height);
    } else std::printf("No game folder: the Random stage tile is not checked.\n");
}
void CheckUltraPhotos(sf4e::ui::SelectionArt& art, const std::string& assets) {
    int loaded = 0;
    std::vector<std::pair<int, int>> ultraPhotos;
    for (int id = 0; id < sf4e::selection::FighterCount; ++id) for (int ultra = 0; ultra < 2; ++ultra) {
        const std::string path = assets + "/" + sf4e::selection::FindFighter(id)->code + "/ultra-" + std::to_string(ultra) + ".png";
        const bool present = std::ifstream(path, std::ios::binary).good();
        // The archived 2010 guides cover both Ultras for every SSFIV fighter.
        if (sf4e::selection::EditionAllowed(id, 1, true)) Require(present, "Missing archived SSFIV Ultra photo");
        if (present) ultraPhotos.emplace_back(id, ultra);
    }
    const auto ultraDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do {
        art.Pump(); loaded = 0;
        for (const auto& option : ultraPhotos) {
            const auto photo = art.Ultra(option.first, option.second);
            Require(!photo.missing, "Ultra photo decode failed");
            if (photo.texture) {
                Require(photo.width == 256 && photo.height == 144, "Ultra photo framing changed");
                ++loaded;
            }
        }
        if (loaded == static_cast<int>(ultraPhotos.size())) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < ultraDeadline);
    Require(loaded == static_cast<int>(ultraPhotos.size()), "Ultra photo loading timed out");
    std::printf("All %d supplied Ultra photos decoded and uploaded to DX9.\n", loaded);
}
void CheckNumberedColorCutouts(sf4e::ui::SelectionArt& art, const std::string& assets) {
    int loaded = 0;
    // Load numbered color assets in bounded groups, allowing the real
    // texture cache to evict previous groups as it does during browsing.
    struct ColorPhoto { int fighter, costume, color; };
    std::vector<ColorPhoto> colorPhotos;
    for (int id = 0; id < sf4e::selection::FighterCount; ++id)
        for (int costume = 0; costume < sf4e::selection::CostumeCount(id); ++costume)
            for (int color = 0; color < sf4e::selection::ColorCount(id, costume); ++color) {
                const std::string stem = assets + "/" + sf4e::selection::FindFighter(id)->code +
                    "/costume-" + std::to_string(costume) + "/color-" + std::to_string(color);
                // Sheet-cropped palettes ship as a cutout alone; a
                // preserved photograph must always have its cutout.
                const bool photo = GetFileAttributesA((stem + ".png").c_str()) != INVALID_FILE_ATTRIBUTES;
                const bool cutout = GetFileAttributesA((stem + "-cutout.png").c_str()) != INVALID_FILE_ATTRIBUTES;
                Require(!photo || cutout, "Numbered color photograph has not been masked");
                if (cutout) colorPhotos.push_back({id, costume, color});
            }
    for (std::size_t first = 0; first < colorPhotos.size(); first += 32) {
        const std::size_t end = (std::min)(first + 32, colorPhotos.size());
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        do {
            art.Pump(); loaded = 0;
            for (std::size_t i = first; i < end; ++i) {
                const auto& key = colorPhotos[i];
                const auto photo = art.Appearance(key.fighter, key.costume, key.color);
                Require(!photo.missing, "Numbered color decode failed");
                if (photo.texture) ++loaded;
            }
            if (loaded == static_cast<int>(end - first)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } while (std::chrono::steady_clock::now() < deadline);
        Require(loaded == static_cast<int>(end - first), "Numbered color loading timed out");
    }
    std::printf("All %d supplied numbered color cutouts decoded and uploaded to DX9.\n", static_cast<int>(colorPhotos.size()));
}
void CheckOriginalOutfitPreview(sf4e::ui::SelectionArt& art) {
    const auto originalDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    bool originalLoaded = false;
    do {
        art.Pump();
        originalLoaded = art.Appearance(0, 0, 0).texture != 0;
        if (originalLoaded) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < originalDeadline);
    Require(originalLoaded, "Original outfit preview failed");
}
// The Ember background and the packaged input prompts, for a run with a device.
void LoadMenuArt(Renderer& renderer, std::unique_ptr<sf4e::ui::SelectionArt>& art) {
    if(!art)art.reset(new sf4e::ui::SelectionArt(renderer.device,L"",L"" SF4E_TEST_ASSET_ROOT));
    sf4e::ui::SetMenuArt(art.get());
    const auto brandDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!art->MenuBackdrop().texture&&std::chrono::steady_clock::now()<brandDeadline){
        art->Pump();std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Require(art->MenuBackdrop().texture!=0,"Ember background failed to load");
    for(const auto* prompt:promptAssets){
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while(!art->InputPrompt(prompt).texture&&std::chrono::steady_clock::now()<deadline){art->Pump();std::this_thread::sleep_for(std::chrono::milliseconds(5));}
        Require(art->InputPrompt(prompt).texture!=0,"Packaged Kenney prompt failed to load");
    }
}
template<class Draw>
void ShootGameSettingsCard(sf4e::ui::ShellView& view,const Draw& draw) {
    using namespace sf4e;using namespace ui;
    // The launch card opens once for mismatched game settings. Right
    // moves to "Don't show again" and Back declines it, so this covers
    // the two-button notice without writing the real preference.
    view.showGameSettingsCard=true;
    view.gameSettings.frameRate="SMOOTH";view.gameSettings.msaa="4X";
    draw("game-settings-card");
    Require(ImGui::GetTopMostPopupModal()!=nullptr,"Game settings card did not open");
    draw(nullptr,MenuInput::Right,1);draw();
    Require(ImGui::GetTopMostPopupModal()!=nullptr,"Choosing the alternative closed the card early");
    draw(nullptr,MenuInput::Back,1);draw();
    Require(ImGui::GetTopMostPopupModal()==nullptr,"Game settings card did not close");
    view.gameSettings={};view.showGameSettingsCard=false;
}
template<class Draw,class Page>
void CheckTextEditBack(sf4e::ui::ApplicationShell& shell,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    // Real editor activation and cancellation through the same input snapshot.
    page("player");draw(nullptr,MenuInput::Select,1);draw("text-edit");draw(nullptr,MenuInput::Back,1);draw();
    Require(!shell.Navigation().Editing()&&shell.Navigation().Screen()=="player","Text Back escaped the screen");
}
template<class Draw,class Page>
void CheckAboutReader(sf4e::ui::ApplicationShell& shell,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    // Long text opens in a reader; a language opens as a list; Home
    // keeps its help line under a status.
    page("about");draw(nullptr,MenuInput::Select,1);draw("about-reader");
    Require(shell.Navigation().Reading(),"About's controls did not open in the reader");
    draw(nullptr,MenuInput::Back,1);draw();Require(!shell.Navigation().Reading(),"Back did not close the reader");
}
template<class Draw,class Page>
void CheckLanguageChoice(sf4e::ui::ApplicationShell& shell,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    page("tab-interface/screen");
    for(int i=0;i<20&&shell.Navigation().Focus()!="language";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
    draw(nullptr,MenuInput::Select,1);draw("language-choice");
    Require(shell.Navigation().Choosing(),"Select on Language did not open the list");
    draw(nullptr,MenuInput::Back,1);draw();
}
template<class Draw,class Page>
void CheckControllerStatusHint(sf4e::ui::ApplicationShell& shell,sf4e::ui::ShellView& view,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    std::string controllerStatus;Tone controllerTone=Tone::Neutral;
    SetMenuStatusProbe([&](const char* status,Tone tone){controllerStatus=status;controllerTone=tone;});
    view.padHint=loc::Tf("controller.using_for_now","Saved pad","Other pad");page("home");
    Require(controllerStatus==view.padHint&&controllerTone==Tone::Neutral,"Provisional controller hint did not reach Home's status");
    view.error="The helper stopped responding. Ember is restarting it.";draw("home-status");
    Require(controllerStatus==view.error&&controllerTone==Tone::Error,"Controller hint replaced a Home error");
    view.error.clear();view.padHint=loc::Tf("controller.connected_adopted","Saved pad");draw("controller-restored");
    Require(controllerStatus==view.padHint&&controllerTone==Tone::Neutral,"Restored controller hint did not reach Home's status");
    view.padHint.clear();SetMenuStatusProbe({});
    view.inputCapture=input::Capture::ReleaseAll;draw("controller-assignment");view.inputCapture=input::Capture::Idle;
}
template<class Draw,class Page>
void CheckSettingsSaveErrorAndPortraitRetry(sf4e::ui::ApplicationShell& shell,sf4e::ui::ShellView& view,const Draw& draw,const Page& page) {
    using namespace sf4e;using namespace ui;
    view.settingsError="The settings directory is temporarily unavailable.";page("tab-controls");draw("save-error");
    page("main-character");
    for(int i=0;i<50&&shell.Navigation().Focus()!="retry-save";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
    // Down preserves the grid column; the short final row may require
    // moving right to reach its last action.
    for(int i=0;i<8&&shell.Navigation().Focus()!="retry-save";++i){draw(nullptr,MenuInput::Right,1);draw(nullptr,0,1);}
    Require(shell.Navigation().Focus()=="retry-save","Portrait retry is unreachable");draw("portrait-save-error");
}
template<class Availability,class ShowAppearance>
void ShootEveryAppearance(sf4e::selection::Pick& pick,const Availability& availability,const ShowAppearance& showAppearance) {
    using namespace sf4e;using namespace ui;
    const auto savedPick=pick;
    for(int id=0;id<selection::FighterCount;++id){
        const std::string code=selection::FindFighter(id)->code;
        pick=selection::Pick{};pick.fighter=id;
        for(int costume:selection::AllowedCostumes(id,availability(id))){
            pick.costume=costume;showAppearance("gallery-"+code+"-"+std::to_string(costume));
        }
    }
    pick=savedPick;std::printf("Every fighter's costumes and colors loaded and drawn on the board.\n");
}
template<class Draw>
void CheckSelectOnRandomPoolRestoresStage(sf4e::ui::FighterSelector& selector,sf4e::selection::RandomPool& stagePool,const Draw& draw) {
    using namespace sf4e;using namespace ui;
    // Select on the Random pool puts a skipped stage back (the page
    // opens on the Training Stage, which the fixture skips).
    selector.Navigation().Home();selector.Navigation().Push("random-pool");draw();
    draw(nullptr,MenuInput::Select,1);draw();
    Require(stagePool.Excluded()==std::vector<int>{15},"Select did not put a skipped stage back in the Random pool");
}

int main(int argc, char** argv) {
    SetUnhandledExceptionFilter(ReportCrash);
    try {
        const bool headless = std::getenv("SF4E_UI_RENDER_HEADLESS") != nullptr;
        Require(!headless || argc == 1, "Headless UI checks cannot capture images");
        CheckBackgroundExpectation();
        Renderer renderer(headless);
        if (const char* stress = std::getenv("SF4E_UI_RENDER_ATLAS_STRESS")) {
            StressAtlas(renderer, std::atoi(stress), 1);
            for (const auto& gap : knownGaps) std::fprintf(stderr, "Known V2 gap: %s\n", gap.c_str());
            return knownGaps.empty() ? 0 : 1;
        }
        // "-" draws without saving, for a run that also needs the game and asset arguments.
        const std::string output = argc > 1 && std::string(argv[1]) != "-" ? argv[1] : "";
        const bool trainingShotsOnly = argc > 2 && std::string(argv[2]) == "--training-shots-only";
        const bool recoveryShotsOnly = argc > 2 && std::string(argv[2]) == "--recovery-shots-only";
        const bool matchShotsOnly = argc > 2 && std::string(argv[2]) == "--match-shots-only";
        const bool uxShotsOnly = argc > 4 && std::string(argv[4]) == "--ux-shots-only";
        const bool readmeShots = argc > 4 && std::string(argv[4]) == "--readme-shots";
        std::unique_ptr<sf4e::ui::SelectionArt> art;
        if (argc > 2 && !trainingShotsOnly && !recoveryShotsOnly && !matchShotsOnly) {
            const std::string root = argv[2];
            const std::string assets = argc > 3 ? argv[3] : "assets/selection";
            art.reset(new sf4e::ui::SelectionArt(renderer.device, std::wstring(root.begin(), root.end()), std::wstring(assets.begin(), assets.end())));
            CheckNativePortraits(*art);
            CheckCostumePhotos(*art);
            CheckStagePhotos(*art);
            CheckRandomStageTile(*art, root);
            CheckUltraPhotos(*art, assets);
            CheckNumberedColorCutouts(*art, assets);
            CheckOriginalOutfitPreview(*art);
        }
        if(!headless) {
            LoadMenuArt(renderer, art);
        }
        struct Size { int w, h; float dpi; };
        // English and the padded pseudo locale sweep every size. The
        // UiRenderLocales run sweeps each translation at the tightest, the
        // commonest and a scaled size, which keeps both runs inside their timeouts.
        const char* localeRun = std::getenv("SF4E_UI_RENDER_LOCALES");
        // "translations" sweeps every translation; "translations:N/M" only the
        // Nth of M shares (1-based), so no one process rebuilds the atlas
        // texture at new sizes more often than the D3D9 driver's address
        // space allows (each new size leaves a reservation behind; 13
        // languages x 3 sizes in one 32-bit process ran out).
        const std::string localeMode = localeRun ? localeRun : "";
        const bool translations = localeMode.rfind("translations", 0) == 0;
        int shard = 1, shards = 1;
        if (translations && localeMode.size() > 12 && localeMode[12] == ':' &&
            (std::sscanf(localeMode.c_str() + 13, "%d/%d", &shard, &shards) != 2 || shards < 1 || shard < 1 || shard > shards)) {
            std::fprintf(stderr, "SF4E_UI_RENDER_LOCALES=%s: expected translations or translations:N/M\n", localeMode.c_str());
            return 2;
        }
        // SF4E_UI_RENDER_QUICK=1 is for a quick look at a change: English at 1920x1080 only.
        const char* quickRun = std::getenv("SF4E_UI_RENDER_QUICK");
        const std::string quickMode = quickRun ? quickRun : "";
        // =WxH or =WxH@scale draws that one viewport, English only (a fit study across resolutions).
        int chosenW = 0, chosenH = 0; float chosenScale = 1;
        if (quickMode.find('x') != std::string::npos) std::sscanf(quickMode.c_str(), "%dx%d@%f", &chosenW, &chosenH, &chosenScale);
        const bool quick = quickMode == "1" || quickMode == "narrow" || quickMode == "720" || chosenW > 0;
        // SF4E_UI_RENDER_QUICK=narrow is the same at 640x720, =720 at 1280x720 and 100%, and SF4E_UI_RENDER_SHOTS=text writes only the shots whose name has it.
        const char* shotFilter = std::getenv("SF4E_UI_RENDER_SHOTS");
        const bool galleryRun = std::getenv("SF4E_UI_RENDER_GALLERY") != nullptr;
        bool galleryShown = false;
        const std::vector<Size> sizes = chosenW > 0 ? std::vector<Size>{{chosenW,chosenH,chosenScale}} : quickMode == "narrow" ? std::vector<Size>{{640,720,1.5f}} : quickMode == "720" ? std::vector<Size>{{1280,720,1}} : quick ? std::vector<Size>{{1920,1080,1}} : translations ?
            std::vector<Size>{{640,720,1.5f}, {1280,720,1}, {1920,1080,1.5f}} :
            std::vector<Size>{{1280,720,1}, {1280,800,1}, {1920,1080,1}, {1920,1080,1.25f}, {1920,1080,1.5f}, {2560,1440,1.5f}, {640,720,1.5f}, {3440,1440,1.333f}, {3840,2160,2}, {3840,2160,3}, {1280,720,2}, {1280,720,.7f}, {1920,1080,.7f}};
        std::printf("UI backend: %s\n", headless ? "headless ImGui geometry" :
            renderer.hardwareVertices ? "DX9" : "DX9, vertices on the CPU");
        int frames = 0;
        // Overflows are collected rather than thrown, so one run lists every
        // row a translation needs shortened, with the locale and size it hit.
        std::string probeContext;
        std::set<std::string> overflows;
        const sf4e::ui::MenuTextProbe overflowProbe=[&](const char* id,float text,float interior,float width,float available){
            if(text>interior+.5f)overflows.insert(probeContext+" row "+id+": text height "+std::to_string(static_cast<int>(text))+" exceeds padded row "+std::to_string(static_cast<int>(interior)));
            if(width>available+.5f)overflows.insert(probeContext+" row "+id+": label width "+std::to_string(static_cast<int>(width))+" exceeds "+std::to_string(static_cast<int>(available)));
        };
        sf4e::ui::SetMenuTextProbe(overflowProbe);

        // A negative locale is the pseudo catalog.
        struct LocalePass { std::string name; int locale; };
        std::vector<LocalePass> localePasses;
        if(quick)localePasses={{"en",0}};
        else if(!translations)localePasses={{"en",0},{"pseudo",-1}};
        else for(int i=1;i<static_cast<int>(sf4e::loc::Locale::Count);++i)
            if((i-1)%shards==shard-1)localePasses.push_back({sf4e::loc::Tag(static_cast<sf4e::loc::Locale>(i)),i});
        for(const auto& localePass:localePasses) {
          if(localePass.locale<0)sf4e::loc::testing::SetPseudoActive();
          else sf4e::loc::SetActive(static_cast<sf4e::loc::Locale>(localePass.locale));
        for(const auto size:sizes) {
            using namespace sf4e;using namespace ui;
            std::printf("UI viewport %dx%d at %.0f%% DPI\n",size.w,size.h,size.dpi*100);std::fflush(stdout);
            probeContext=localePass.name+" "+std::to_string(size.w)+"x"+std::to_string(size.h)+"@"+std::to_string(static_cast<int>(size.dpi*100))+"%";
            renderer.Resize(size.w,size.h);ImGui::CreateContext();
            auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(static_cast<float>(size.w),static_cast<float>(size.h));io.DeltaTime=1.f/60;
            ApplyTheme(size.dpi);renderer.Init();
            ApplicationShell shell;ShellView view;bool open=true;std::vector<std::string> exportsStarted;bool refuseExports=false;
            view.controllerReady=view.canChangeController=view.canEditPreferences=view.canEditSelection=view.canOpenRoom=view.helperReady=true;
            view.controller="Assigned controller";view.preferences.displayName="Ember Player";view.preferences.autoInputDelay=false;view.selectionSummary="Ryu / Original / Color 01 / Ultra I";
            FighterSelector selector;selection::Pick pick;bool randomPick=false;int stage=0;selection::RandomPool stagePool(std::vector<std::int64_t>{0,15});
            const selection::InstalledContent* selectorContent=nullptr;
            auto availability=[](int id){selection::Availability a;a.ready=true;a.personalActions=0x3ff;
                for(int c=0;c<selection::CostumeCount(id);++c){a.costumes|=1u<<c;a.colors[c]=(1u<<selection::ColorCount(id,c))-1;}return a;};
            training::View training;training.available=training.ready=training.checkpoint=true;training.generation=static_cast<unsigned>(size.w+size.dpi*100);
            training.lengths[0]=120;training.lengths[2]=45;training.on[0]=true;training.playable=training.replyable=1u; // Slot 1 on, slot 3 off.
            training::FrameMeter meter;std::array<training::FighterSample,2> fighters;
            for(int f=0;f<120;++f){
                for(int p=0;p<2;++p){auto& s=fighters[p];s.valid=true;s.timeScale=1;s.status=p?(f<40?0:f<65?22:0):(f<30?0:f<70?16:0);
                    s.action=s.status?100+p:0;s.actionFrame=static_cast<float>(f);s.firstActiveFrame=p?-1:34;s.lastActiveFrame=p?-1:38;s.health=p?920:1000;s.damage=p?80:0;s.comboDamage=p?160:0;}
                meter.Observe(f,fighters);
            }
            training.meter=meter.View();training.history[0]={{0x14,5},{1,3},{0,16}};training.history[1]={{0x40,2},{0,10}};
            int mode=0;
            OverlayLayersView overlayLayers;
            MatchStripView matchStrip;matchStrip.names[0]="Player One";matchStrip.names[1]="Player Two";
            matchStrip.links[0]=NetworkLink::Wired;matchStrip.links[1]=NetworkLink::Wireless;
            matchStrip.pingMs=68;matchStrip.rollbackFrames=2;matchStrip.appliedDelay=3;
            training::Command trainingCommand;
            bool cameraAvailable=false,cameraCover=false;ui::ReplayBar cameraBar;ui::PanelMusic cameraMusic;ui::OverlayPresentation cameraShell;
            bool acceptTraining=false,answerTickets=false,holdIdentity=false,overlayTooltip=false;
            std::uint64_t heldTicket=0;
            std::optional<uilab::ModerationLab> moderationDoor;
            GameMenu recoveryMenu;recoveryMenu.navigation=RecoveryNavigation(false);ProblemReportPanel reportPanel;platform::ServiceSnapshot reportState;
            platform::ServiceSnapshot recoveryState;bool recoveryUpdates=false;ChannelPick recoveryPick;RecoveryReport recoveryReport;std::string recoveryMessage=RecoveryFolderMessage;
            const auto draw=[&](const char* shot=nullptr,unsigned buttons=0,int settle=3){
                for(int i=0;i<settle;++i){
                    if(art)art->Pump();SetMenuInput({buttons,0});
                    if(mode==1){const ImGuiKey keys[]={ImGuiKey_UpArrow,ImGuiKey_DownArrow,ImGuiKey_LeftArrow,ImGuiKey_RightArrow,ImGuiKey_Enter,ImGuiKey_Escape};
                        for(unsigned key=0;key<6;++key)io.AddKeyEvent(keys[key],(buttons&(1u<<key))!=0);}
                    renderer.NewFrame();ImGui::NewFrame();
                    if(mode==0)shell.Draw(view,&open,[&](ShellAction a){
                        // An identity request is answered at once, successfully.
                        if(const auto* identity=test::As<commands::Identity>(a)){
                            // Held: the helper has not answered, so a setup stays on its step until the shot answers by hand.
                            if(holdIdentity){heldTicket=identity->identity.ticket;return true;}
                            view.identityTicket=identity->identity.ticket;view.identityRequest=view.identity.requestId=view.identityTicket+1000;
                            view.identity.ok=true;view.identity.failure.clear();return true;
                        }
                        if(const auto* save=test::As<commands::SavePreferences>(a))if(view.settingsError.empty())view.preferences=save->preferences;
                        if(const auto* r=test::As<commands::Replay>(a))if(r->replay.mode==replay::Mode::Export){if(refuseExports)return false;const auto& c=r->replay.caption;exportsStarted.push_back(r->replay.path+(c.set?" set "+std::to_string(c.wins[0])+"-"+std::to_string(c.wins[1]):""));}
                        if(moderationDoor)if(const auto* asked=test::As<commands::Tournament>(a))moderationDoor->Asked(asked->tournament);
                        // A public room's ticket is answered with an admission to the room it asked for.
                        if(answerTickets&&test::TournamentIs(a,netplay::tournament::Command::Op::RoomTicket)){
                            const auto& ticket=test::As<commands::Tournament>(a)->tournament;
                            view.publicRooms.answered=ticket.request;view.publicRooms.failure.clear();
                            view.publicRooms.admission.room.id=ticket.roomId;
                        }
                        return true;},[&]{selector.Draw(pick,true,art.get(),availability,&stage,view.canEditSelection,{},&stagePool,selectorContent,false,&randomPick);});
                    else if(mode==1){DrawTrainingHoldIndicator(trainingStartHeld);DrawTrainingFlyout(training,[&](training::Command c){trainingCommand=c;return acceptTraining;},{},netplay::TrainingWidthAuto,cameraMusic);}
                    else if(mode==4)DrawRecoveryMenu(recoveryMenu,recoveryState,recoveryMessage,recoveryUpdates,Tone::Error,false,true,&recoveryPick,recoveryReport);
                    if(mode==8)DrawReportPreviewMode(reportPanel,reportState);
                    else if(mode!=0&&mode!=4) {
                        if(mode!=7)overlayLayers=OverlayRenderLayers(mode,matchStrip);
                        (void)DrawOverlayLayers(overlayLayers,training);
                        // As the overlay: the views the panel offers here and the shell it lends the screen from; its key is the panel's.
                        if(cameraCover)DrawShellCover();DrawCameraPanel(CameraPanelFrame(OfferedViews(cameraAvailable,cameraBar.on,false),cameraAvailable,true,cameraShell,netplay::TrainingWidthAuto),{},cameraBar,cameraMusic);
                        if(mode==9)DrawMatchKeysNotice({"training.match.checkpoint_disabled","training.match.end_hint"});
                        if(mode==10)DrawMatchKeysNotice({"runtime.watching_hint"});
                    }
                    if(overlayTooltip) {
                        ImGui::Begin("Open window tooltip");ImGui::TextUnformatted("Detail");
                        ImGui::SetTooltip("Open window detail");ImGui::End();
                    }
                    CheckStacks();ImGui::Render();renderer.Draw();++frames;
                    if(mode==3)CheckMatchHudFrame(matchStrip,size.w,size.h);
                    if((mode==0||mode==4)&&i==settle-1&&settle>=3){
                        const auto* root=FindWindow(mode==0?"EmberShell":"###EmberRecovery");
                        // The screen is laid out to the window's edges, its hint bar over the
                        // bottom padding: the content may reach into that padding, no further.
                        if(root->ScrollMax.y>=root->WindowPadding.y+1)throw std::runtime_error(std::string("Player menu footer escaped on ")+(mode==0?shell.Navigation().Screen():"recovery")+" by "+std::to_string(root->ScrollMax.y)+" pixels");
                    }
                    if(mode==1){
                        auto* flyout=FindWindow("###TrainingControls");
                        // The row table's pages take the whole screen (the SF6-style look); Music,
                        // the phone remote and the readers keep the centred window.
                        const bool whole=flyout->Pos.x<=1&&flyout->Pos.y<=1&&flyout->Size.x>=size.w-1&&flyout->Size.y>=size.h-1;
                        Require(whole||(flyout->Size.x<=size.w*.8f+1&&flyout->Size.y<=size.h*.8f+1),"Training flyout covers too much game");
                        Require(whole||(std::abs(flyout->Pos.x*2+flyout->Size.x-size.w)<=2&&std::abs(flyout->Pos.y*2+flyout->Size.y-size.h)<=2),"Training flyout is not centred");
                        // Laid out to the window's edges, its hint bar over the bottom padding.
                        if(flyout->ScrollMax.y>=flyout->WindowPadding.y+1)throw std::runtime_error("Training footer displaced by overflowing content on "+TrainingNavigation().Screen()+
                            (shot?std::string(" (")+shot+")":std::string())+" by "+std::to_string(flyout->ScrollMax.y)+" pixels");
                        for(auto* window:GImGui->Windows){
                            if(window->LastFrameActive!=ImGui::GetFrameCount()||window->RootWindow!=flyout)continue;
                            Require(window->Pos.x>=flyout->Pos.x-1&&window->Pos.y>=flyout->Pos.y-1&&
                                window->Pos.x+window->Size.x<=flyout->Pos.x+flyout->Size.x+1&&
                                window->Pos.y+window->Size.y<=flyout->Pos.y+flyout->Size.y+1,"Training child escapes the flyout");
                        }
                    }
                    const bool recoveryShot=shot && (std::string(shot).find("table-delay-")==0 ||
                        std::string(shot).find("room-transfer-host")==0 ||
                        std::string(shot).find("table-terminal-pending")==0 ||
                        std::string(shot).find("table-spectator-locked")==0 ||
                        std::string(shot).find("table-recover")==0 || std::string(shot).find("table-replacement")==0);
                    const bool matchShot=shot&&mode==3&&MatchHudShotCaptured(shot,size.w,size.h,size.dpi);
                    if(i==settle-1&&shot&&!output.empty()&&(!shotFilter||std::string(shot).find(shotFilter)!=std::string::npos)&&(!trainingShotsOnly||mode==1||mode==2)&&
                        (!recoveryShotsOnly||recoveryShot)&&(!matchShotsOnly||matchShot) && (!uxShotsOnly ||
                            ((std::string(shot)=="table-delay-checking" || std::string(shot)=="table-delay-retry" ||
                              std::string(shot)=="table-recover-updating" || std::string(shot)=="table-recover-leaving") &&
                             ((size.w==1280&&size.dpi==1) || (size.w==1920&&size.dpi==1.5f) || size.w==640))))
                        renderer.Capture(output+shot+"-"+localePass.name+"-"+std::to_string(size.w)+"-"+std::to_string(static_cast<int>(size.dpi*100))+".bmp",size.w,size.h,mode==1||mode==2,mode==1&&TrainingNavigation().Confirming()?Background::ModalDim:(mode==1||mode==2)&&training_rows::HasPage(TrainingNavigation().Screen())&&!TrainingNavigation().Reading()?Background::FullWindow:Background::Plain);
                }
            };
            // A Settings panel's screen ("tab-gameplay/defaults") is shot without its slash.
            const auto page=[&](const char* screen){shell.Navigation().Home();if(std::string(screen)!="home")shell.Navigation().Push(screen);
                std::string shot=screen;std::replace(shot.begin(),shot.end(),'/','-');draw(shot.c_str());};
            SetMenuGlyphs(3,0x40000,0x20000);
            ShootGameSettingsCard(view,draw);
            for(const char* screen:{"home","profile","main-character","online","create","join","tab-controls","player","tab-gameplay/defaults","tab-interface/watched","tab-interface/match-hud","tab-interface/room-layout","tab-access/speech","tab-access/help","tab-audio/music","tab-interface/screen","tab-account/privacy","tab-account/connections","tab-account/friends","tab-system/updates","about"})page(screen);
            // A Settings panel reaches the right end of the tabs over it wherever it shows beside its rail (a narrow window shows the rail alone).
            {float tabsEnd=0;SetMenuCardProbe([&](const char* id,ImVec2,ImVec2 max){if(std::string(id)=="tabs")tabsEnd=max.x;});page("tab-interface/screen");SetMenuCardProbe({});
             if(!ui::v2::Narrow(FindWindow("EmberShell")->Size.x,ui::Scale())){const auto* rows=FindWindow("settings rows");
              Require(std::abs(rows->Pos.x+rows->Size.x-tabsEnd)<=1,"A Settings panel stops short of the tabs' right end");}}
            ShootButtonPrompts(shell,view,mode,draw,page);
            ShootControllers(shell,view,draw,page);
            ShootPadSetup(shell,view,draw,page);
            ShootReplays(shell,view,draw,page,exportsStarted,refuseExports);
            ShootVersionAndChannel(shell,view,draw,page);
            // News: the hub with five release bodies at the update check's cap and with a very long title, at three Interface sizes on the two common screens, 0.70 included (ui_render_news.hxx).
            // The two 0.70 sizes are swept there already (Interface size .7 at 1280x720 and 1920x1080), so they are not drawn again here.
            if(size.dpi>=1.f)ShootNews(shell,view,draw,page,[&](float interfaceSize){if(ApplyTheme(size.dpi,interfaceSize))renderer.Invalidate();},size.dpi==1.f&&(size.w==1280||size.w==1920),size.w,size.h,size.dpi);
            ShootReportScreens(shell,view,draw,page,reportPanel,reportState,mode);
            view.preferences.autoInputDelay=true;page("tab-gameplay/defaults");view.preferences.autoInputDelay=false;
            page("home");
            for(int i=0;i<8;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
            draw("home-last-row");
            CheckTextEditBack(shell,draw,page);
            CheckAboutReader(shell,draw,page);
            CheckLanguageChoice(shell,draw,page);
            CheckControllerStatusHint(shell,view,draw,page);
            CheckSettingsSaveErrorAndPortraitRetry(shell,view,draw,page);
            view.settingsError.clear();shell=ApplicationShell{};
            page("selection");
            // The board once every color preview of the pick's costume has loaded.
            const auto showAppearance=[&](const std::string& shot){
                if(art){
                    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
                    bool loaded=false;
                    do{
                        art->Pump();loaded=true;
                        for(int color:selection::AllowedColors(pick.fighter,pick.costume,availability(pick.fighter))){
                            const auto img=art->Appearance(pick.fighter,pick.costume,color);
                            if(img.missing)throw std::runtime_error("Appearance preview asset is missing: "+shot+" "+std::to_string(color));
                            loaded=loaded&&img.texture!=0;
                        }
                        if(!loaded)std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }while(!loaded&&std::chrono::steady_clock::now()<deadline);
                    if(!loaded)throw std::runtime_error("Appearance preview loading timed out: "+shot);
                }
                draw(shot.c_str());
            };
            // SF4E_UI_RENDER_GALLERY: once per run, every fighter's costumes,
            // each with every color's preview loaded, so every preview is checked.
            if(art&&galleryRun&&!galleryShown){
                galleryShown=true;
                ShootEveryAppearance(pick,availability,[&](const std::string& shot){selector.Navigation().Home();showAppearance(shot);});
            }
            // The board with its Costume and Ultra values open, then the Ultra
            // row with each Ultra saved, then its pages.
            // The board is the grid alone; a fighter's choices are on their own page.
            const auto boardRow=[&](const char* row){selector.Navigation().Home();selector.Navigation().Prefer(row);draw();};
            const auto lookRow=[&](const char* row){selector.Navigation().Home();selector.Navigation().Push("look");selector.Navigation().Prefer(row);draw();};
            // Costume opens its picture grid; Back leaves the pick as it was.
            lookRow("costume");draw(nullptr,MenuInput::Select,1);showAppearance("look-costume-grid");
            Require(selector.Navigation().Screen()=="costumes","The fighter page's Costume row did not open the costume grid");
            draw(nullptr,MenuInput::Back,1);draw();
            // Ultra opens its cards, each its picture with its mark (the game's
            // I, II or W, else the drawn badge), name, and its input's symbols
            // and words, once the pictures have loaded; Select on the saved one
            // keeps it and comes back.
            const auto ultraPicturesLoaded=[&]{
                const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
                const auto ready=[](const sf4e::ui::SelectionImage& img){return img.missing||img.texture!=0;};
                const auto settled=[&](int ultra){return ready(art->Ultra(pick.fighter,ultra))&&ready(art->UltraIcon(ultra))&&ready(art->UltraIcon(2));};
                while(art&&!(settled(0)&&settled(1))&&std::chrono::steady_clock::now()<deadline){art->Pump();std::this_thread::sleep_for(std::chrono::milliseconds(5));}
            };
            lookRow("ultra");draw(nullptr,MenuInput::Select,1);ultraPicturesLoaded();showAppearance("look-ultra-cards");
            Require(selector.Navigation().Screen()=="ultras","The fighter page's Ultra row did not open the Ultra cards");
            const int savedUltra=pick.ultra;
            draw(nullptr,MenuInput::Select,1);draw();
            Require(selector.Navigation().Screen()=="look"&&pick.ultra==savedUltra,"Select on the saved Ultra card changed it or stayed on the cards");
            lookRow("ultra");
            for(int ultra:{0,1,2}){pick.ultra=ultra;draw(("ultra-saved-"+std::to_string(ultra)).c_str());}
            // The cards with each Ultra saved: Ultra Double shows its large W and both inputs.
            for(int ultra:{0,1,2}){
                pick.ultra=ultra;selector.Navigation().Home();selector.Navigation().Push("look");selector.Navigation().Push("ultras");
                draw(("ultra-cards-saved-"+std::to_string(ultra)).c_str());
            }
            selector.Navigation().Home();
            pick.ultra=savedUltra;
            for(const char* screen:{"stage","random-pool","options"}){
                selector.Navigation().Home();selector.Navigation().Push(screen);draw(screen);
            }
            CheckSelectOnRandomPoolRestoresStage(selector,stagePool,draw);
            ShootCustomContent(selector,pick,stage,stagePool,selectorContent,draw);ShootRandomCard(selector,randomPick,draw);
            // The board opens on the saved fighter; two steps right land on another.
            const int saved=pick.fighter;boardRow(("fighter-"+std::to_string(saved)).c_str());
            draw(nullptr,MenuInput::Right,1);draw(nullptr,0,1);draw(nullptr,MenuInput::Right,1);draw("fighter-focus");
            Require(pick.fighter==saved&&selector.Navigation().Focus().rfind("fighter-",0)==0,"Grid movement committed fighter or left the grid");
            draw(nullptr,MenuInput::Select,1);draw();Require(pick.fighter!=saved,"Select did not commit focused fighter");
            Require(selector.Navigation().Screen()=="look","Select on a fighter did not open their page");draw("fighter-page");
            draw(nullptr,MenuInput::Back,1);draw();Require(selector.Navigation().Screen()=="home","Back from a fighter's page did not return to the grid");
            const int lockedFighter=pick.fighter;
            view.canEditSelection=false;draw(nullptr,MenuInput::Right,1);draw(nullptr,0,1);draw(nullptr,MenuInput::Select,1);
            Require(pick.fighter==lockedFighter,"Locked fighter changed");draw("fighter-locked");view.canEditSelection=true;
            view.session.room=netplay::RoomState::Joined;view.session.control=netplay::Health::Healthy;view.session.generation.room=1;
            view.room.roomEpoch=42;view.room.name="Friday Night Fights";view.room.capacity=16;view.room.host=view.room.localMember=1;
            view.canEditPreferences=false;view.canReady=true;view.localSlot=0;view.invitation="sf4://test-only";
            // Three-digit scores test the score's width; the README pictures show a set score instead.
            for(int i=0;i<4;++i){auto& t=view.room.tables[i];t.id=i;t.revision=1;t.phase=i==0?room::TablePhase::Waiting:i==1?room::TablePhase::Playing:room::TablePhase::Idle;
                if(i<2){t.p1=i*2+1;t.p2=i*2+2;t.score[0]=readmeShots?i*2:i*120;t.score[1]=readmeShots?i:i*99;}}
            // The playing table's first fighter has won sets in a row there: the
            // table card shows the streak under their fighter. An open table has
            // the host's name for it, a long one, cut at the narrow sizes.
            view.room.tables[1].streakHolder=3;view.room.tables[1].streak=3;
            if(!readmeShots)view.room.tables[2].name="Long table name to cut";
            const char* sampleNames[]={"Ember Player","Akira","Jamie","Alex","Morgan","Riley","Sam","Jordan","Casey","Taylor","Robin","Ash","Sky","Reese","Avery","Drew"};
            for(int i=1;i<=16;++i){room::Member m;m.id=i;m.name=readmeShots?sampleNames[i-1]:(i==2?"Long player name for layout test":"Member "+std::to_string(i));m.host=i==1;m.fighter=(i-1)*2;m.mainFighter=(i+7)%44;
                if(i<=4){m.table=(i-1)/2;m.seat=(i-1)%2;m.status=i<3?room::MemberStatus::Seated:room::MemberStatus::Playing;}
                m.link=static_cast<NetworkLink>(i%3);
                // Idle readings on a seated member (hours) and on waiting members (minutes).
                if(!readmeShots&&(i==2||i>=5))m.idleSeconds=i==2?4500u:300u*i;
                view.room.members.push_back(m);}
            const char* sampleChat[]={"Welcome! Grab a table or join a queue.","Good games. I'll watch the next one.","Ready for another set?","Let's run it back!"};
            for(int i=0;i<20;++i)view.room.chat.push_back({static_cast<std::uint64_t>(i+1),static_cast<room::MemberId>(i%16+1),readmeShots?sampleChat[i%4]:"Ready for the next set? This is a longer chat message for narrow-layout inspection."});
            // The newest message has words the chat filter hides, so the chat shots show its stars.
            if(!readmeShots)view.room.chat.back().text="That combo was fucking clean, holy shit. GGs!";
            ShootMemberLatency(view,draw,page);
            draw();for(const char* screen:{"room","room-table","room-members","room-chat","room-admin"})page(screen);
            page("room");
            // TableCardsFillTheColumn: the room's four tables (a pair waiting, a
            // game, two quiet) are one height and fill the column to within a
            // gap, or stop at the cap; only where four at one height do not fit
            // does each keep its own least (a banner's card its line more), the
            // quiet ones no taller than a full card.
            {
                std::map<std::string,std::pair<ImVec2,ImVec2>> cards;
                SetMenuCardProbe([&](const char* id,ImVec2 min,ImVec2 max){cards[id]={min,max};});
                draw();SetMenuCardProbe({});
                if(WindowDrawn("Room tables")&&cards.count("table-0")&&cards.count("table-3")){
                    namespace card=ui::table_card;
                    const auto* tables=FindWindow("Room tables");
                    const float s=ui::Scale(),foot=tables->Pos.y+tables->Size.y;
                    const auto height=[&](int i){const auto& b=cards.at("table-"+std::to_string(i));return b.second.y-b.first.y;};
                    const bool even=std::fabs(height(1)-height(0))<.5f&&std::fabs(height(2)-height(0))<.5f&&std::fabs(height(3)-height(0))<.5f;
                    const float last=cards.at("table-3").second.y;
                    if(even)Require((last<=foot+.5f&&last>=foot-card::Between*s-.5f)||height(0)>=card::Cap*s-.5f,"Four table cards of one height neither filled the column nor stopped at the cap");
                    else{
                        const float full=(std::min)(height(0),height(1));
                        // Your own card (table 1) keeps its strip's 38 px on top of a banner's 18.
                        Require(std::fabs(height(1)-height(0))<=(card::Banner+card::Between+card::Strip)*s+.5f&&height(2)<=full+.5f&&height(3)<=full+.5f&&
                            full>=(card::Head+card::Face+card::Foot)*s-.5f,"Table cards of different heights were not each at its least");
                    }
                }
            }
            ShootRoomPictures(view,draw,page);
            ShootRoomPoints(view,draw,page);
            ShootRoomPromptBrands(view,draw,page);
            ShootChat(shell,view,draw);
            ShootFlags(shell,view,art.get(),draw,page,[&]{if(ApplyTheme(size.dpi))renderer.Invalidate();});
            // The room board moves by where it draws its rows (MenuNavigation::Place):
            // reach `id` by trying each direction from every row reached so far,
            // as a player would, at whatever columns this viewport gives the board.
            const auto reach=[&](const char* id){
                std::vector<std::string> seen{shell.Navigation().Focus()};
                for(std::size_t i=0;i<seen.size()&&shell.Navigation().Focus()!=id;++i)
                    for(const unsigned direction:{MenuInput::Up,MenuInput::Down,MenuInput::Left,MenuInput::Right}){
                        shell.Navigation().Prefer(seen[i]);draw(nullptr,0,1);
                        draw(nullptr,direction,1);draw(nullptr,0,1);
                        const std::string at=shell.Navigation().Focus();
                        if(at==id)return;
                        if(std::find(seen.begin(),seen.end(),at)==seen.end())seen.push_back(at);
                    }
            };
            // An empty table's seats, for a member with no seat: the focused
            // card lights P1, Right lights P2; nothing opens.
            view.room.tables[0].p1=5;view.room.members[0].table=-1;view.room.members[0].seat=-1;
            page("room");
            reach("table-2");
            Require(shell.Navigation().Focus()=="table-2","An empty table is unreachable at this viewport/DPI");
            draw("room-seats-p1");
            draw(nullptr,MenuInput::Right,1);draw(nullptr,0,1);draw("room-seats-p2");
            Require(shell.Navigation().Focus()=="table-2"&&!shell.Navigation().Choosing(),"Right on an empty table left it or opened a choice");
            // A full table offers the queue and watching at its head while
            // focused; a watcher sees Unwatch instead.
            reach("table-1");
            Require(shell.Navigation().Focus()=="table-1","A full table is unreachable at this viewport/DPI");
            draw("room-seats-full");
            view.room.tables[1].spectators={1};
            draw("room-seats-watching");
            view.room.tables[1].spectators.clear();
            reach("table-0");
            view.room.tables[0].p1=1;view.room.members[0].table=0;view.room.members[0].seat=0;
            page("room-members");
            for(int i=0;i<24&&shell.Navigation().Focus()!="member-2";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
            Require(shell.Navigation().Focus()=="member-2","Host-transfer recipient is unreachable at this viewport/DPI");
            draw(nullptr,MenuInput::Select,1);draw();
            Require(shell.Navigation().Choosing(),"Member activation did not open its actions");
            // Transfer host is the last of the member's actions; it asks first, on the member's page.
            for(int i=0;i<4;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
            draw("room-transfer-host");
            draw(nullptr,MenuInput::Select,1);draw(nullptr,0,2);draw("room-transfer-host-confirm");
            Require(shell.Navigation().Confirming()&&!shell.Navigation().ConfirmSelected(),"Host transfer confirmation did not default to Cancel");
            draw(nullptr,MenuInput::Back,1);draw();
            page("room-table");view.room.tables[0].p2=0;view.canReady=false;draw("table-waiting-opponent");
            view.room.tables[0].p2=2;view.canReady=true;draw("table-ready-up");
            // Delay advice is a setup aid: the recommendation is read-only,
            // manual adjustment is bounded and immediate, and insufficient
            // probe data never blocks a manual Ready.
            view.recommendedDelay=4;view.selectedDelay=2;view.canProbe=true;view.canApplyDelay=true;
            view.probeStatus="complete";view.probeSamples=96;view.probeLost=4;draw("table-delay-recommended");
            view.probeStatus="checking";draw("table-delay-checking");
            view.probeStatus="unavailable";view.recommendedDelay=-1;draw("table-delay-retry");
            view.probeStatus="complete";view.recommendedDelay=4;
            for(const char* control:{"ultra","input-delay","check-connection"}) {
                for(int i=0;i<24&&shell.Navigation().Focus()!=control;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
                Require(shell.Navigation().Focus()==control,"Delay control is unreachable at this viewport/DPI");
                draw((std::string("table-delay-focus-")+control).c_str());
            }
            // Auto on the focused delay row: the delay it resolves to and its bounds. Up passes Opponent's delay first.
            for(int i=0;i<2&&shell.Navigation().Focus()!="input-delay";++i){draw(nullptr,MenuInput::Up,1);draw(nullptr,0,1);}
            Require(shell.Navigation().Focus()=="input-delay","Delay control is unreachable at this viewport/DPI");
            // Auto before its check, Auto once the opponent is measured, then one step Right: the floor.
            view.preferences.autoInputDelay=true;view.autoDelayMeasured=false;view.selectedDelay=2;draw("table-delay-auto-unmeasured");
            view.autoDelayMeasured=true;draw("table-delay-auto-measured");
            view.preferences.autoInputDelay=false;view.autoDelayMeasured=false;view.selectedDelay=0;draw("table-delay-auto-then-zero");
            view.selectedDelay=2;
            draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);
            view.recommendedDelay=-1;view.canApplyDelay=false;view.probeStatus="insufficient samples";view.probeSamples=12;view.probeLost=88;
            view.canReady=true;draw("table-delay-manual-ready");
            view.room.tables[0].ready[0]=true;view.canReady=false;view.canEditSelection=false;draw("table-unready");
            view.room.tables[0].ready[1]=true;view.room.tables[0].phase=room::TablePhase::Playing;
            view.session.match=netplay::MatchState::PostMatch;draw("table-postmatch-waiting");
            view.room.tables[0].resultPending=true;draw("table-postmatch-reporting");
            view.room.tables[0].phase=room::TablePhase::Paused;draw("table-postmatch-unresolved");
            view.room.tables[0].phase=room::TablePhase::Waiting;
            view.room.tables[0].ready[0]=view.room.tables[0].ready[1]=false;
            view.room.tables[0].resultPending=false;view.canReady=view.canEditSelection=true;draw("table-rematch");
            // The same table in a Practice room (ui_render_training_room.hxx).
            CheckPracticeRoomRules(view,draw,page);
            // The opponent's new fighter: a line on the table card, with no modal.
            view.session.match=netplay::MatchState::None;view.opponentChangedFighter=10;++view.opponentChangeSequence;
            const int shownFighter=view.room.members[1].fighter;view.room.members[1].fighter=10;
            page("room");draw("room-opponent-changed");view.room.members[1].fighter=shownFighter;
            Require(!shell.NoticeOpen(),"The opponent's new fighter opened a modal notice");
            view.opponentChangedFighter=-1;
            // The opponent waits in Training and is being called back.
            // A fighter's own Practice match: Ember over the fight offers End practice on the board.
            view.room.tables[0].phase=room::TablePhase::Playing;view.session.match=netplay::MatchState::Playing;view.practiceFight=true;
            view.room.practice=true;page("room");draw("room-practice-fight");view.room.practice=false;
            view.practiceFight=false;view.session.match=netplay::MatchState::None;view.room.tables[0].phase=room::TablePhase::Waiting;
            // An Own delay room: the table card says so beside the rules, and its page reads the player's own delay.
            view.room.delayPolicy=room::DelayPolicy::Own;page("room");draw("room-own-delay");page("room-table");draw("table-own-delay");view.room.delayPolicy=room::DelayPolicy::Shared;
            view.room.members[1].training=true;page("room");draw("room-training-call");view.room.members[1].training=false;page("room-table");view.session.match=netplay::MatchState::PostMatch;draw();
            // Applied terminal receipts remain a committed eligibility fence
            // until native/socket/helper retirement and explicit ACK.  Render
            // the waiting reason at every viewport/DPI so it cannot disappear
            // when the room table is narrow or scaled.
            view.room.localTerminalPending=true;view.room.terminalPending[0]=true;
            view.canReady=true;view.canEditSelection=true;
            // Ready itself stays pressable (the runtime parks it); the fighter
            // change control carries the committed waiting reason.
            // Fighter sits under Ready, above the rows focused so far.
            for(int i=0;i<24&&shell.Navigation().Focus()!="selection";++i){draw(nullptr,MenuInput::Up,1);draw(nullptr,0,1);}
            for(int i=0;i<24&&shell.Navigation().Focus()!="selection";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
            Require(shell.Navigation().Focus()=="selection","Terminal waiting reason is unreachable at this viewport/DPI");
            draw("table-terminal-pending");
            view.room.localTerminalPending=false;view.room.terminalPending[0]=false;
            // A locked-in watcher: the lock-in row and its detail.
            view.room.tables[0].p1=5;view.room.tables[0].spectators={1};
            view.room.members[0].seat=-1;view.room.members[0].spectatorLocked=true;
            draw("table-spectator-locked");
            // Ember over the game it watches: Stop watching on the board.
            {const auto phase=view.room.tables[0].phase;const auto match=view.session.match;const auto generation=view.room.tables[0].matchGeneration;
             view.room.tables[0].phase=room::TablePhase::Playing;view.session.match=netplay::MatchState::Playing;
             view.room.tables[0].matchGeneration=9;view.watchedGame={0,9};page("room");draw("room-watched-match");
             view.watchedPicture=ImGui::GetIO().Fonts->TexID;page("room");draw("room-watched-picture");
             // The board shows a Big picture in its tables' place; otherwise the corner window shows it.
             if(WindowDrawn("Watched game")){auto* pip=FindWindow("Watched game");
              Require(pip->Pos.x>=-1&&pip->Pos.y>=-1&&pip->Pos.x+pip->Size.x<=size.w+1&&pip->Pos.y+pip->Size.y<=size.h+1,"The watched game's picture left the screen");
              Require(!(pip->Flags&ImGuiWindowFlags_NoMouseInputs)&&(pip->Flags&ImGuiWindowFlags_NoNav)==ImGuiWindowFlags_NoNav,"The watched game's picture lets the pointer through to the rows it hides, or takes navigation");}
             // The room's other screens keep the corner picture; the Main Menu and Settings stay clear of it.
             page("room-chat");Require(WindowDrawn("Watched game"),"The watched game's picture is missing on a room screen");
             page("home");Require(!WindowDrawn("Watched game"),"The watched game's picture covers the Main Menu");
             page("settings");Require(!WindowDrawn("Watched game"),"The watched game's picture covers Settings");
             const auto selectorFrom=[&](const char* screen){page(screen);shell.Navigation().Push("selection");draw();};
             // The fighter selector opened from the room is the room's: it keeps the picture. Home's does not.
             selectorFrom("room");Require(WindowDrawn("Watched game"),"The watched game's picture is missing on the room's fighter selector");
             selectorFrom("home");Require(!WindowDrawn("Watched game"),"The watched game's picture covers Home's fighter selector");
             // With no picture (Off, or the capture failed) only room screens show the match through the menu.
             view.watchedPicture={};
             const auto shellAlpha=[&]{const auto* w=FindWindow("EmberShell");Require(w&&w->DrawList->VtxBuffer.Size>0,"The shell drew no window background");return static_cast<int>(w->DrawList->VtxBuffer[0].col>>24);};
             const int seeThroughMax=static_cast<int>(ui::WatchedMatchWindowAlpha*255)+1;
             page("room");Require(shellAlpha()<=seeThroughMax,"The room's menu does not show the watched game through it");
             page("home");Require(shellAlpha()>seeThroughMax,"The Main Menu is see-through over the watched game");
             page("settings");Require(shellAlpha()>seeThroughMax,"Settings is see-through over the watched game");
             selectorFrom("room");Require(shellAlpha()<=seeThroughMax,"The room's fighter selector does not show the watched game through it");
             page("room-table");
             view.watchedGame={};view.session.match=match;view.room.tables[0].phase=phase;view.room.tables[0].matchGeneration=generation;}
            // The start held for this locked-in spectator: the card and the
            // lock-in row say the game waits for them.
            {
                auto& held=view.room.tables[0];
                held.phase=room::TablePhase::Ready;held.spectatorHold=true;held.ready[0]=held.ready[1]=true;held.holdRemainingMs=7000;
                view.room.localTerminalPending=true;
                page("room");draw("room-hold-spectator");page("room-table");
                for(int i=0;i<24&&shell.Navigation().Focus()!="lock-spectating";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
                Require(shell.Navigation().Focus()=="lock-spectating","The lock-in row is unreachable during a held start");
                draw("table-hold-spectator");
                // The watcher releases the lock-in before taking the seat
                // below, so no notice of why it ended covers the next shots.
                draw(nullptr,MenuInput::Select,1);draw(nullptr,0,1);
                view.room.localTerminalPending=false;
            }
            view.room.tables[0].p1=1;view.room.tables[0].spectators.clear();
            view.room.members[0].seat=0;view.room.members[0].spectatorLocked=false;
            // The same hold as the fighters see it: who they wait for, the time
            // left, and that B cancels the start.
            {
                auto& held=view.room.tables[0];
                held.spectators={6};view.room.members[5].spectatorLocked=true;view.canEditSelection=false;
                page("room");draw("room-hold-fighter");page("room-table");
                for(int i=0;i<24&&shell.Navigation().Focus()!="ready";++i){draw(nullptr,MenuInput::Up,1);draw(nullptr,0,1);}
                Require(shell.Navigation().Focus()=="ready","Ready is unreachable during a held start");
                draw("table-hold-fighter");
                held.spectators.clear();view.room.members[5].spectatorLocked=false;view.canEditSelection=true;
                held.phase=room::TablePhase::Waiting;held.spectatorHold=false;held.ready[0]=held.ready[1]=false;held.holdRemainingMs=0;
            }
            // The watcher's rows have no fighter change, so focus moved; put it back.
            for(int i=0;i<24&&shell.Navigation().Focus()!="selection";++i){draw(nullptr,MenuInput::Up,1);draw(nullptr,0,1);}
            for(int i=0;i<24&&shell.Navigation().Focus()!="selection";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
            Require(shell.Navigation().Focus()=="selection","Fighter change is unreachable after the watcher view");
            view.session.coordinated=true;view.session.authorityWritable=false;
            draw("table-recover-updating");
            view.session.authorityWritable=true;view.session.room=netplay::RoomState::Closing;
            draw("table-recover-leaving");
            view.session.room=netplay::RoomState::Joined;view.session.coordinated=false;
            view.session.recovery=netplay::Recovery::Recovering;
            view.session.error="Room control is recovering. Room actions are paused.";
            const auto recoveryFocus=shell.Navigation().Focus();
            std::string recoveryStatus;Tone recoveryTone=Tone::Neutral;
            SetMenuStatusProbe([&](const char* status,Tone tone){recoveryStatus=status;recoveryTone=tone;});
            draw();
            SetMenuStatusProbe({});
            Require(shell.Navigation().Focus()==recoveryFocus,"Recovery feedback displaced menu focus");
            Require(recoveryStatus==view.session.error,"Pinned recovery status lost its explanation");
            Require(recoveryTone==Tone::Error,"Room control failure is not rendered as an error");
            draw("table-recovering");
            view.session.recovery=netplay::Recovery::ReplacementOffered;
            view.session.error="Room control unavailable. Replace the room when no match is active.";
            view.canReplaceRoom=true;
            // Replace room is on the board; the table page is only the table.
            page("room");draw();
            reach("replace-room");
            Require(shell.Navigation().Focus()=="replace-room","Replacement action is unreachable at this viewport/DPI");
            draw("table-replacement");
            view.room.tables[0].phase=room::TablePhase::Playing;view.session.match=netplay::MatchState::Preparing;
            view.canReady=false;view.canReplaceRoom=false;
            draw("table-replacement-waiting");
            view.canReplaceRoom=true;draw("table-replacement-preparation");
            view.session.match=netplay::MatchState::PostMatch;view.canReplaceRoom=true;
            draw("table-replacement-local-retired");
            draw(nullptr,MenuInput::Select,1);draw("table-replacement-local-retired-confirmation");
            Require(shell.Navigation().Confirming()&&!shell.Navigation().ConfirmSelected(),
                "Locally retired replacement confirmation is unsafe at this viewport/DPI");
            draw(nullptr,MenuInput::Back,1);draw();
            view.room.tables[0].phase=room::TablePhase::Waiting;view.session.match=netplay::MatchState::None;
            view.canReplaceRoom=false;view.session.recovery=netplay::Recovery::None;view.session.error.clear();
            view.session.match=netplay::MatchState::None;view.canReady=false;
            view.room.tables[0].ready[0]=false;view.canEditSelection=true;view.controllerReady=false;page("room-table");draw("table-controller-needed");
            view.controllerReady=view.canReady=true;
            const auto roomTitle=view.room.name;view.room.name=std::string(64,'W');page("room");draw("room-long-title");view.room.name=roomTitle;
            page("room");
            // Move to Leave by the board's navigation, then open the safe dialog.
            reach("leave");
            draw(nullptr,MenuInput::Select,1);draw("leave-confirmation");
            Require(shell.Navigation().Confirming()&&!shell.Navigation().ConfirmSelected(),"Leave confirmation not safe");
            auto* confirmation=FindWindow("###ConfirmAction");
            Require(confirmation&&confirmation->Size.x>(std::min)(300*size.dpi,size.w*.5f)&&confirmation->Size.x<size.w&&confirmation->Size.y<size.h,"Confirmation geometry unusable");
            draw(nullptr,MenuInput::Back,1);draw();
            view.discordPending=view.discordConfirm=view.discordCanSwitch=true;view.discordRevision=3;draw("discord-invitation");
            view.discordPending=false;draw();
            {
                // The Ember ID screens in each state that changes their rows.
                auto& id=view.identity;id=netplay::IdentityView{};id.known=true;
                id.state="disabled";id.passphraseRequired=true;page("identity");draw("identity-disabled-passphrase");
                id.state="locked";id.passphraseRequired=false;id.backend="passphrase";
                id.emberId="emb1_j25zrhe6yjirrt6lgivzsqfrlszk3sqwxwoa6k2xtkugpmdhvlja";id.fingerprint="j25zrhe6-pmdhvlja";
                page("identity");draw("identity-locked");
                id.state="recovery_required";page("identity");draw("identity-recovery");
                id.state="ready";id.backend="dpapi";page("identity");draw("identity-ready");
                id.exportPath="C:\\Users\\Player\\AppData\\Roaming\\sf4e\\identity-backups\\ember-id-20261001-120000.backup";
                page("identity-backup");draw("identity-backup");
                id.bridges={{"brg_00000000-0000-4000-8000-000000000001","https://tournaments.example","Example Tournaments"}};
                id.inspected=id.bridges[0];id.connections={{"blumint","BluMint"},{"mock-local","Mock provider"}};
                id.links={{"lnk_1","blumint","BluMint","PlayerOne"}};id.pending={{"clm_1","mock-local","Mock provider",{}}};
                // The page lists services, then inspects and lists the first.
                page("linked-accounts");draw(nullptr,0,12);draw("linked-accounts");
                Require(shell.Navigation().Screen()=="linked-accounts","Linked accounts did not open");
                // The matches page with a match in play, one to play and one
                // the organizer enters, then with none and no service.
                auto& t=view.tournament;t=netplay::tournament::Status{};
                t.list.bridge=id.bridges[0].id;
                netplay::tournament::Assignment match;match.matchId="emt_1";match.state="ready";match.profile="ember-room-v1";
                match.slot=0;match.gamesToWin=3;match.wins={1,2};match.roundLabel="Winners Round 1";match.opponentFingerprint="abcd1234-efgh5678";
                auto organizer=match;organizer.matchId="emt_2";organizer.profile="organizer-reported-v1";organizer.roundLabel="Grand Final";
                t.list.items={match,organizer};
                t.phase=netplay::tournament::Phase::InRoom;t.matchId="emt_1";t.waitingForPermit=true;
                page("tournament-matches");draw(nullptr,0,4);draw("tournament-matches");
                Require(shell.Navigation().Screen()=="tournament-matches","Tournament matches did not open");
                t=netplay::tournament::Status{};t.list.bridge=id.bridges[0].id;
                page("tournament-matches");draw(nullptr,0,4);draw("tournament-matches-none");
                // The tournament desk: the events, an event's sets as a queue and as
                // its bracket, and a set that needs the organizer.
                id.deskEvents={{"t1","Ember Weekly #13","live"}};id.deskEvents[0].signedUp=8;id.deskEvent="t1";
                netplay::DeskSet review;review.id="r1-3";review.roundLabel="Quarterfinals";
                review.round=1;review.players[0]="Ashgrove";review.players[1]="Minnow";review.score[0]=review.score[1]=1;review.scored=true;
                review.state="needs_review";review.matchId="emt_7";review.revision="4";
                review.games={{"att_1","p1_win","accepted"},{"att_2","","review"}};
                auto live=review;live.id="r2-1";live.roundLabel="Semifinals";live.round=2;
                live.players[0]="Kuro";live.players[1]="Velvet";live.score[0]=2;live.state="playing";live.games.clear();
                auto later=live;later.id="r3-1";later.roundLabel="Final";later.round=3;
                later.players[0].clear();later.players[1].clear();later.scored=false;later.state="not_ready";later.matchId.clear();
                id.deskSets={review,live,later};
                page("tournament-desk");draw(nullptr,0,4);draw("tournament-desk");
                // A notice with an action holds the focus until another press; Left leaves it.
                draw(nullptr,MenuInput::Left,1);draw(nullptr,0,1);
                draw(nullptr,MenuInput::Select,1);draw(nullptr,0,4);draw("desk-event");
                Require(shell.Navigation().Screen()=="desk-event","The desk's event did not open");
                // Past its state and sign-ups to the view.
                for(int i=0;i<2;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
                draw(nullptr,MenuInput::Right,1);draw(nullptr,0,2);draw("desk-bracket");
                draw(nullptr,MenuInput::Left,1);draw(nullptr,0,1);
                for(int i=0;i<2;++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
                draw(nullptr,MenuInput::Select,1);draw(nullptr,0,4);draw("desk-set");
                Require(shell.Navigation().Screen()=="desk-set","A desk set did not open");
                id.deskEvents.clear();id.deskSets.clear();id.deskEvent.clear();
                id.state="disabled";page("linked-accounts");draw("linked-accounts-no-id");
                // Public rooms: the list, the card states, the setup cards and the room link (ui_render_public_rooms.hxx).
                ShootPublicRooms(shell,view,draw,page,[&]{if(ApplyTheme(size.dpi))renderer.Invalidate();},answerTickets,holdIdentity,heldTicket,moderationDoor);
                // Rankings: your class in each state and the board by class (ui_render_rankings.hxx).
                ShootRankings(shell,view,draw,page);
                // Profile: the Card and Fighters tabs in each state of the levels (ui_render_profile.hxx).
                ShootProfile(shell,view,draw,page);
                // Friends: the tab in each state, its pages, More and the visit question (ui_render_friends.hxx).
                ShootFriends(shell,view,draw,page);
                // Another player's profile: the Card tab in each state, the pick list and their other tabs (ui_render_player.hxx).
                ShootPlayer(shell,view,draw,page);
                view.preferences.roomPublic=true;view.preferences.roomName="Open Mic";shell.Navigation().Home();draw(nullptr,0,4);
                page("create");draw(nullptr,0,8);draw("create-public");
                view.preferences.roomDelayPolicy=room::DelayPolicy::Own;page("create");draw("create-own-delay");view.preferences.roomDelayPolicy=room::DelayPolicy::Shared;
                view.preferences.roomPublic=false;view.preferences.roomName="Private room";shell.Navigation().Home();draw(nullptr,0,4);
                {
                    // Create with each room type chosen, once the notice of the room
                    // just left has gone.
                    page("create");draw(nullptr,0,200);
                    for(int i=0;i<12&&shell.Navigation().Focus()!="room-type";++i){draw(nullptr,MenuInput::Down,1);draw(nullptr,0,1);}
                    Require(shell.Navigation().Focus()=="room-type","Create's Room type row is unreachable");
                    draw(nullptr,MenuInput::Right,1);draw("create-arcade");
                    draw(nullptr,MenuInput::Right,1);draw("create-king");
                    shell.Navigation().Home();draw(nullptr,0,4);
                }
                {
                    // Home leads with a tournament match ready to play; Ember ID itself is
                    // under Online play. A match link names the service the matches are read from.
                    id=netplay::IdentityView{};id.known=true;id.state="ready";
                    id.bridges={{"brg_00000000-0000-4000-8000-000000000001","https://bridge.embernetplay.link","Ember"}};
                    t=netplay::tournament::Status{};t.list.bridge=id.bridges[0].id;
                    netplay::tournament::Assignment ready;ready.matchId="emt_1";ready.state="ready";ready.profile="ember-room-v1";ready.gamesToWin=2;
                    t.list.items={ready};t.link.bridge=id.bridges[0].id;t.link.match="emt_1";t.link.sequence=101;draw(nullptr,0,2);
                    std::vector<MenuEntry> homeRows;SetMenuEntriesProbe([&](const std::vector<MenuEntry>& rows){homeRows=rows;});
                    shell.Navigation().Home();draw(nullptr,0,2);draw("home-tournament-match");
                    Require(!homeRows.empty()&&homeRows[0].id=="home-matches"&&homeRows[0].detail==loc::Tf("home.identity_matches",1),"Home does not lead with the ready tournament match");
                    SetMenuEntriesProbe({});
                }
                // The match link stays the one already opened, so clearing the rest does not open it again.
                const auto seenLink=view.tournament.link.sequence;
                view.identity=netplay::IdentityView{};view.tournament=netplay::tournament::Status{};view.publicRooms=netplay::publicrooms::Status{};
                view.tournament.link.sequence=seenLink;
            }
            CheckHomeRendering(shell,view,mode,size,draw);
            ShootTraining(training,fighters,trainingCommand,acceptTraining,mode,size,draw,io,[&](float dpi){ApplyTheme(dpi);renderer.Invalidate();});
            ShootTrainingLook(training,trainingCommand,mode,size,draw);
            CheckOverlayVisibility(training,overlayLayers,overlayTooltip,mode,draw);
            ShootReplayControls(training,overlayLayers,mode,size.h,draw);
            ShootCameraPanel(cameraAvailable,cameraCover,cameraBar,cameraMusic,cameraShell,overlayLayers,mode,draw);
            ShootTrainingRoom(training,overlayLayers,mode,size,draw);
            mode=3;draw("match-hud");
            ShootMatchHud(matchStrip,draw,[&]{renderer.Invalidate();});
            mode=5;draw("controller-warning");
            Require(!io.WantCaptureKeyboard&&!io.WantCaptureMouse,"Controller warning captured input");
            auto* warning=FindWindow("Controller warning");
            Require(warning->ScrollMax.y<1&&warning->Pos.y+warning->Size.y<size.h,"Controller warning escaped viewport");
            // The keys over a fight Ember opens over: a Practice match's (no shared reset there, and how a
            // fighter ends the game), then a watched game's first seconds (how a spectator leaves it).
            for(const int keys:{9,10}){
                mode=keys;draw(keys==9?"match-practice-notice":"match-watching-notice");
                const auto* notice=FindWindow(MatchKeysWindow);
                Require(WindowDrawn(MatchKeysWindow)&&notice->Pos.x>=0&&notice->Pos.x+notice->Size.x<=size.w&&
                    notice->Pos.y+notice->Size.y<=size.h,"A match keys notice left the screen");
            }
            // The crash report's offer (ui_render_reports.hxx), then the launch window and the updater (ui_render_updates.hxx).
            mode=4;ShootCrashReportOffer(recoveryMenu,recoveryState,recoveryReport,recoveryMessage,draw);
            ShootLaunchAndUpdates(recoveryMenu,recoveryState,recoveryUpdates,recoveryPick,mode,draw);
            mode=0;shell.Navigation().Home();draw("home-restored");
            auto* main=FindWindow("EmberShell");
            Require(main->Pos.x==0&&main->Pos.y==0&&main->Size.x==size.w&&main->Size.y==size.h,"Shell geometry changed");
            const float padding=ImGui::GetStyle().WindowPadding.x;
            ApplyTheme(size.dpi+.25f);ApplyTheme(size.dpi);renderer.Invalidate();
            Require(ImGui::GetStyle().WindowPadding.x==padding,"DPI scaling accumulated");draw();
            renderer.Invalidate();renderer.Resize(size.w,size.h);draw();
            ShootButtonLayout(shell,view,draw,page);
            renderer.Shutdown();ImGui::DestroyContext();
        }
        }
        sf4e::loc::SetActive(sf4e::loc::Locale::En);
        sf4e::ui::SetMenuTextProbe({});
        for(const auto& gap:knownGaps)std::fprintf(stderr,"Known V2 gap: %s\n",gap.c_str());
        if(!overflows.empty()){
            for(const auto& overflow:overflows)std::fprintf(stderr,"Menu overflow: %s\n",overflow.c_str());
            std::fprintf(stderr,"UI render check failed: %d menu rows overflow\n",static_cast<int>(overflows.size()));
            return 1;
        }
        if(!knownGaps.empty()){std::fprintf(stderr,"UI render check failed: %d known V2 gaps\n",static_cast<int>(knownGaps.size()));return 1;}
        std::printf("Localized controller-first UI render checks passed: %d frames across %d locale/viewport/DPI configurations.\n",
            frames,static_cast<int>(localePasses.size()*sizes.size()));
        return 0;
    }catch(const std::exception& error){std::fprintf(stderr,"UI render check failed: %s\n",error.what());return 1;}
}
