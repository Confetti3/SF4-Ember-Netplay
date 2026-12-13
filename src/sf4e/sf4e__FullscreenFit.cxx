#include "sf4e__FullscreenFit.hxx"

#include <atomic>
#include <optional>

#include "spdlog/spdlog.h"

#include "../Dimps/Dimps__Platform.hxx"
#include "../common/GameDisplayConfig.hxx"

namespace sf4e { namespace fullscreenfit {
namespace {
// The picture the game draws and where it goes on the screen.
struct Plan {
	int width = 0, height = 0;
	gameconfig::Area onScreen;
	int screenWidth = 0, screenHeight = 0;
	D3DFORMAT format = D3DFMT_UNKNOWN, depthFormat = D3DFMT_UNKNOWN;
	D3DMULTISAMPLE_TYPE multiSample = D3DMULTISAMPLE_NONE;
	DWORD multiSampleQuality = 0;
	bool Scaled() const { return onScreen.width != width || onScreen.height != height; }
};
// Written only while the game builds its present parameters, which it does
// at CreateDevice (0x772474) and Reset (0x772620), the latter after
// BeforeRelease took the picture away, so the drawing thread reads it only
// while `picture` is set.
std::optional<Plan> plan;
// The picture's render target while the game holds it in +0x184; the game
// owns the reference.
std::atomic<IDirect3DSurface9*> picture{nullptr};
std::atomic<bool> actualSize{false};

RECT RectOf(int x, int y, int width, int height) { return {x, y, x + width, y + height}; }

// The monitor's own mode, as Windows keeps it for the desktop. The adapter's
// current mode is the game's own once a Reset made the device without a fit.
bool MonitorMode(Dimps::Platform::D3D* device, DEVMODEW& mode) {
	const HMONITOR monitor = Dimps::Platform::D3D::AdapterMonitor(device);
	MONITORINFOEXW info = {};
	info.cbSize = sizeof(info);
	if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
	mode = {};
	mode.dmSize = sizeof(mode);
	return EnumDisplaySettingsW(info.szDevice, ENUM_REGISTRY_SETTINGS, &mode) != FALSE;
}
}

void Choose(bool chosen) {
	actualSize.store(chosen);
}

void AfterPresentParameters(Dimps::Platform::D3D* device, D3DPRESENT_PARAMETERS& parameters) {
	plan.reset();
	DEVMODEW screen;
	if (parameters.Windowed) return;
	if (!MonitorMode(device, screen)) {
		spdlog::warn("Fullscreen fit: no saved mode for the game's monitor ({}); the game keeps its own mode", GetLastError());
		return;
	}
	Plan next;
	next.width = static_cast<int>(parameters.BackBufferWidth);
	next.height = static_cast<int>(parameters.BackBufferHeight);
	next.screenWidth = static_cast<int>(screen.dmPelsWidth);
	next.screenHeight = static_cast<int>(screen.dmPelsHeight);
	next.multiSample = parameters.MultiSampleType;
	next.onScreen = gameconfig::FullscreenFit(next.width, next.height, next.screenWidth, next.screenHeight,
		actualSize.load(), next.multiSample != D3DMULTISAMPLE_NONE);
	if (!next.onScreen.Valid()) return;
	next.format = parameters.BackBufferFormat;
	next.depthFormat = parameters.AutoDepthStencilFormat;
	next.multiSampleQuality = parameters.MultiSampleQuality;
	parameters.BackBufferWidth = screen.dmPelsWidth;
	parameters.BackBufferHeight = screen.dmPelsHeight;
	// 0 and 1 mean the hardware's default rate.
	parameters.FullScreen_RefreshRateInHz = screen.dmDisplayFrequency > 1 ? screen.dmDisplayFrequency : D3DPRESENT_RATE_DEFAULT;
	parameters.MultiSampleType = D3DMULTISAMPLE_NONE;
	parameters.MultiSampleQuality = 0;
	plan = next;
	spdlog::info("Fullscreen fit: {}x{} drawn at {}x{} at {},{} on the monitor's {}x{} at {} Hz", next.width, next.height,
		next.onScreen.width, next.onScreen.height, next.onScreen.x, next.onScreen.y, screen.dmPelsWidth, screen.dmPelsHeight, screen.dmDisplayFrequency);
}

void AfterDevice(Dimps::Platform::D3D* device) {
	IDirect3DSurface9** targets = Dimps::Platform::D3D::GetDefaultTargets(device);
	IDirect3DDevice9* d3d = device->lpD3DDevice;
	if (!plan || !d3d || !targets[0]) return;
	const bool ownDepth = plan->multiSample != D3DMULTISAMPLE_NONE;
	IDirect3DSurface9 *target = nullptr, *depth = nullptr;
	HRESULT result = d3d->CreateRenderTarget(plan->width, plan->height, plan->format, plan->multiSample, plan->multiSampleQuality, FALSE, &target, nullptr);
	// Without multisampling the device's own depth stencil serves: one larger
	// than the render target is allowed.
	if (SUCCEEDED(result) && ownDepth)
		result = d3d->CreateDepthStencilSurface(plan->width, plan->height, plan->depthFormat, plan->multiSample, plan->multiSampleQuality, FALSE, &depth, nullptr);
	if (FAILED(result)) {
		if (target) target->Release();
		spdlog::error("Fullscreen fit: no {}x{} render target ({:#010x}); the game draws in the top left of the screen until the next launch",
			plan->width, plan->height, static_cast<unsigned long>(result));
		plan.reset();
		return;
	}
	d3d->SetRenderTarget(0, target);
	targets[0]->Release();
	targets[0] = target;
	if (depth) {
		d3d->SetDepthStencilSurface(depth);
		if (targets[1]) targets[1]->Release();
		targets[1] = depth;
	}
	picture.store(target);
}

void BeforeRelease() {
	picture.store(nullptr);
}

void Show(Dimps::Platform::D3D* device) {
	IDirect3DSurface9* const source = picture.load();
	IDirect3DDevice9* const d3d = device->lpD3DDevice;
	if (!source || !d3d || Dimps::Platform::D3D::GetDefaultTargets(device)[0] != source) return;
	IDirect3DSurface9* screen = nullptr;
	if (FAILED(d3d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &screen)) || !screen) return;
	const auto& area = plan->onScreen;
	// The backbuffer is discarded each Present, so the black is drawn each frame.
	const RECT bars[] = {
		RectOf(0, 0, area.x, plan->screenHeight),
		RectOf(area.x + area.width, 0, plan->screenWidth - area.x - area.width, plan->screenHeight),
		RectOf(area.x, 0, area.width, area.y),
		RectOf(area.x, area.y + area.height, area.width, plan->screenHeight - area.y - area.height),
	};
	for (const RECT& bar : bars)
		if (bar.right > bar.left && bar.bottom > bar.top) d3d->ColorFill(screen, &bar, D3DCOLOR_XRGB(0, 0, 0));
	const RECT into = RectOf(area.x, area.y, area.width, area.height);
	d3d->StretchRect(source, nullptr, screen, &into, plan->Scaled() ? D3DTEXF_LINEAR : D3DTEXF_NONE);
	screen->Release();
}

ui::RenderArea Current() {
	if (!picture.load()) return {};
	return {ImVec2(static_cast<float>(plan->width), static_cast<float>(plan->height)),
		ImVec2(static_cast<float>(plan->onScreen.x) / plan->screenWidth, static_cast<float>(plan->onScreen.y) / plan->screenHeight)};
}
} }
