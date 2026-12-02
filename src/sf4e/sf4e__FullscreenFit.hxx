#pragma once
#include <d3d9.h>

#include "../ui/Win32InputBridge.hxx"

namespace Dimps { namespace Platform { struct D3D; } }

// Exclusive fullscreen on a monitor wider than the game can fill (21:9,
// 32:9), or larger than the picture with Actual size on
// (GameDisplayConfig.hxx: FullscreenFit). The device takes the monitor's
// own mode, the game draws at its resolution into a render target of that
// size, and each frame that picture is copied into its place on the screen
// with black around it. The game never asks the device for its backbuffer:
// it keeps the render target and depth stencil it took after CreateDevice
// (0x7724d5) and each Reset (0x771bd0) at D3D+0x184/+0x188 and draws at its
// display block's size, so swapping +0x184 moves all of its drawing, Ember's
// overlay with it, into the picture.
namespace sf4e { namespace fullscreenfit {
	// The player's Actual size, read once at startup like Borderless: the
	// picture keeps its own pixels on any monitor larger than it.
	void Choose(bool actualSize);
	// After the game builds its present parameters, at device creation and
	// every Reset: in fullscreen where the picture does not fill the monitor,
	// the backbuffer becomes the monitor's mode, without multisampling, and
	// the picture is planned.
	void AfterPresentParameters(Dimps::Platform::D3D* device, D3DPRESENT_PARAMETERS& parameters);
	// After the game made or reset the device and took its targets: the
	// picture's render target replaces the backbuffer in +0x184 (and, with
	// multisampling, a depth stencil of its size +0x188). The game owns both
	// from then and releases them, setting both to 0, before its next Reset.
	void AfterDevice(Dimps::Platform::D3D* device);
	// Before the game releases its targets for a Reset or its device for good.
	void BeforeRelease();
	// The end of the frame, after Ember's overlay: the picture into its place
	// on the backbuffer and black around it.
	void Show(Dimps::Platform::D3D* device);
	// The picture's size and the share of the screen left black on each side
	// while it is shown this way, for the overlay's layout and mouse; an empty
	// size otherwise.
	ui::RenderArea Current();
} }
