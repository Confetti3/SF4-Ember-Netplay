// The picture the game presented, for the self-test (sf4e__SelfTest.hxx:
// Picture). The render target is shrunk on the graphics card and read back,
// only while a test asks for it.
#include "sf4e__SelfTest.hxx"

#include <fstream>
#include <mutex>
#include <string>

#include <windows.h>
#include <d3d9.h>

namespace sf4e { namespace selftest {
namespace {
constexpr unsigned kWidth = 480, kHeight = 270;

// Guards the surfaces; the device's thread draws and resets.
std::mutex s_surfaces;
IDirect3DSurface9* s_small = nullptr;
IDirect3DSurface9* s_system = nullptr;
D3DFORMAT s_format = D3DFMT_UNKNOWN;

std::mutex s_lock;
bool s_wanted = false;
picture::Thumb s_latest;
unsigned s_serial = 0;

void ReleaseSurfaces() {
	if (s_small) { s_small->Release(); s_small = nullptr; }
	if (s_system) { s_system->Release(); s_system = nullptr; }
	s_format = D3DFMT_UNKNOWN;
}
}

void WantPictures(bool wanted) {
	std::lock_guard<std::mutex> lock(s_lock);
	s_wanted = wanted;
}

bool LatestPicture(picture::Thumb& out, unsigned& serial) {
	std::lock_guard<std::mutex> lock(s_lock);
	if (s_latest.Empty()) return false;
	out = s_latest; serial = s_serial;
	return true;
}

void Picture(IDirect3DDevice9* device) {
	{ std::lock_guard<std::mutex> lock(s_lock); if (!s_wanted) return; }
	if (!device) return;
	picture::Thumb thumb;
	{
		std::lock_guard<std::mutex> lock(s_surfaces);
		IDirect3DSurface9* target = nullptr;
		if (FAILED(device->GetRenderTarget(0, &target)) || !target) return;
		D3DSURFACE_DESC desc{};
		target->GetDesc(&desc);
		if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8) { target->Release(); return; }
		if (!s_small || desc.Format != s_format) {
			ReleaseSurfaces();
			if (FAILED(device->CreateRenderTarget(kWidth, kHeight, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &s_small, nullptr)) ||
				FAILED(device->CreateOffscreenPlainSurface(kWidth, kHeight, desc.Format, D3DPOOL_SYSTEMMEM, &s_system, nullptr))) {
				ReleaseSurfaces(); target->Release(); return;
			}
			s_format = desc.Format;
		}
		const bool copied = SUCCEEDED(device->StretchRect(target, nullptr, s_small, nullptr, D3DTEXF_LINEAR)) &&
			SUCCEEDED(device->GetRenderTargetData(s_small, s_system));
		target->Release();
		if (!copied) return;
		D3DLOCKED_RECT rect{};
		if (FAILED(s_system->LockRect(&rect, nullptr, D3DLOCK_READONLY))) return;
		thumb = picture::FromBgra(rect.pBits, rect.Pitch, kWidth, kHeight);
		s_system->UnlockRect();
	}
	std::lock_guard<std::mutex> lock(s_lock);
	s_latest = std::move(thumb);
	++s_serial;
}

void SavePicture(const picture::Thumb& thumb, const char* name) {
	const std::wstring folder = Environment(L"SF4E_SELFTEST_PICTURES");
	if (folder.empty() || thumb.Empty()) return;
	std::ofstream out(folder + L"\\" + std::wstring(name, name + std::char_traits<char>::length(name)) + L".pgm", std::ios::binary);
	out << "P5\n" << thumb.width << " " << thumb.height << "\n255\n";
	out.write(reinterpret_cast<const char*>(thumb.luma.data()), static_cast<std::streamsize>(thumb.luma.size()));
}

void ReleasePictures() {
	std::lock_guard<std::mutex> lock(s_surfaces);
	ReleaseSurfaces();
}

} }
