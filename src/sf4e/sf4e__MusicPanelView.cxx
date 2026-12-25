#include "sf4e__MusicPanelView.hxx"
#include "../Dimps/Dimps__Platform.hxx"
#include "../platform/BgraImage.hxx"
#include "../platform/SystemMedia.hxx"
#include "../ui/MusicPanel.hxx"

#include <d3d9.h>

namespace sf4e { namespace overlay {
namespace {
// Managed, so a Reset keeps it; the cover it holds or last tried, by its serial.
IDirect3DTexture9* s_art = nullptr;
std::uint32_t s_serial = 0;
bool s_tried = false;

void Release() {
	if (s_art) { s_art->Release(); s_art = nullptr; }
	s_tried = false;
}

// None when the snapshot has no cover or the driver cannot make its texture.
// A cover already made is kept from a screen's first frame; a new one is made
// only while a screen shows (`shown`).
ImTextureID Art(const media::Snapshot& snapshot, bool shown) {
	if (!snapshot.art) { Release(); return ImTextureID{}; }
	// A cover the driver could not take is not tried again every frame.
	if (s_tried && s_serial == snapshot.artSerial) return reinterpret_cast<ImTextureID>(s_art);
	if (!shown) return ImTextureID{};
	Release();
	s_tried = true;
	s_serial = snapshot.artSerial;
	const auto& art = *snapshot.art;
	IDirect3DDevice9* device = Dimps::Platform::D3D::staticMethods.GetSingleton()->lpD3DDevice;
	const char* step = "";
	if (!device || FAILED(platform::BgraTexture(device, static_cast<UINT>(art.width), static_cast<UINT>(art.height), art.bgra.data(), &s_art, step))) return ImTextureID{};
	return reinterpret_cast<ImTextureID>(s_art);
}

}

ui::MusicView MusicPanelView(const music::Status& status, const music::Choices& choices) {
	ui::MusicView view{status, choices};
	// The last snapshot always, so a screen's first frame shows it; reading it starts the service.
	const bool shown = ui::MusicShownLately();
	view.media = shown ? platform::system_media::Read() : platform::system_media::Peek();
	view.art = Art(*view.media, shown);
	return view;
}

void ReleaseMusicPanelView() { Release(); }
} }
