#pragma once

#include <deque>
#include <stdint.h>
#include <string>
#include <windows.h>
#include <d3d9.h>

#include "Dimps__Eva.hxx"

// These are derived from address 0x9670f0- GfxApp::Initialize is not called
// with a pointer to the various sizes that define the app, so the app uses
// its defaults at that address.
#define NUM_GFX_ACTIONS 0x44c
#define NUM_GFX_NODES 0x44c
#define NUM_GFX_BATCHNODES 0x100 
#define NUM_GFX_RENDERRELATED 0x100
#define NUM_GFX_MATRICES 0x20
#define NUM_GFX_CALLBACKS 0x100

namespace Dimps {
	namespace Platform {
		template <class T>
		struct WithReleaser {
			T* obj;
			void (T::* releaser)();
		};

		template <class T>
		struct list_entry {
			list_entry<T>* next;
			list_entry<T>* prev;
			T data;
		};

		template <class T>
		struct list {
			list_entry<T>* root;
			int numUsed;
		};

		// While SF4 seems to use std::string internally and std::string
		// pointers can actually be used to read data, they can't naively
		// be used to _write_ data. It's unclear if this is because SF4
		// uses a custom allocator for strings, because the DLL is linking
		// against a different std::string implementation that could be solved
		// with a different msvcrt, or another unidentified reason.
		// Regardless, we can hack around all of these by "de-templatizing"
		// the allocator and locating the allocator methods as if they were
		// method pointers of a string.
		struct dString : std::string {
			typedef struct __publicMethods {
				dString* (dString::* assign)(const char* s, int count);
			} __publicMethods;

			static __publicMethods publicMethods;
			static void Locate(HMODULE peRoot);
		};

		// The problems of the string also apply here to the deque,
		// but with the additional twist that there are far more
		// template specializations of the std::deque due to
		// allocating differently sized memory.
		struct Stub0x10 {
			int pad[4];
		};

		struct dDeque_0x10 : std::deque<Stub0x10> {
			typedef struct __publicMethods {
				void (dDeque_0x10::* push_back)(Stub0x10* value);
				void (dDeque_0x10::* clear)();
			} __publicMethods;

			static __publicMethods publicMethods;
			static void Locate(HMODULE peRoot);
		};

		void Locate(HMODULE peRoot);

		// The game's block of display settings, 13 dwords. The graphics device
		// keeps one, which BuildPresentParameters builds from (0x7719D0), and
		// Main another, which WriteDisplayConfig saves (0x77D5F0); the
		// framework's setter copies a whole block (0x77FF30).
		struct DisplayBlock {
			uint32_t unknown0[3];
			uint32_t width, height;
			float refresh;
			uint32_t unknown6[6];
			// 1 for exclusive fullscreen, 0 for a window.
			uint32_t fullScreen;
		};
		static_assert(sizeof(DisplayBlock) == 0x34, "13 dwords");

		// The frame's render commands as the graphics device replays them: one
		// allocation holding the command stream and its range table right
		// after it (alloc 0x773B30). Framework::run merges the frame's buffers
		// into a new one of exactly their summed size (0x8EC840); the writers
		// check no capacity (0x773AD0, 0x773C40, 0x773CC0).
		struct CommandBuffer {
			uint32_t capacityBytes;
			uint32_t tableCapacityBytes;
			uint32_t* base;
			// End of the written dwords.
			uint32_t* cursor;
			// Equal to base + capacityBytes.
			void* tableBase;
			// End of the written ranges, 8 bytes each. executeFrame puts it back
			// at tableBase once the frame is drawn (0x77275F).
			void* tableCursor;
		};
		static_assert(sizeof(CommandBuffer) == 0x18, "6 dwords (ctor 0x773A00)");

		// The battle's own command buffer, where the fighters, stage and
		// effects are recorded. EvaApp::onInit (0x405210) makes it once at
		// startup with the sizes it pushes, and only the allocator reads them
		// (0x6B8DD0, 0x773B30); nothing rebuilds it. Each frame's merge sizes
		// the merged buffer to what its sources wrote.
		struct BattleCommandBuffer {
			static CommandBuffer* instance;  // 0xAAD778, the device's +0x9D8
			static BYTE* rangesPush;         // 0x40524B: push 0xC00
			static BYTE* dwordsPush;         // 0x405250: push 0x50000
			static void Locate(HMODULE peRoot);
		};

		struct D3D
		{
			typedef struct __privateMethods {
				void(D3D::* Destroy)();
				DWORD (D3D::* Reset)();
				// executeRanges: replays the frame's ranges between the BeginScene
				// and EndScene of executeFrame (0x7726D0), which then resets the
				// buffer.
				void (D3D::* RunScene_Render)(CommandBuffer* pList);
				// The FIXED frame-rate limiter, run after Present: spins until
				// periodSeconds after lastLimiterExit, then records the exit.
				int (D3D::* LimitFrame)(float frameDelta);
				// Fills the present parameters for device creation and Reset.
				void (D3D::* BuildPresentParameters)();
				// Builds the present parameters, creates the device and takes its
				// render target and depth stencil into GetDefaultTargets. 0 when made.
				DWORD (D3D::* CreateDevice)();
			} __privateMethods;

			typedef struct __publicMethods {
				// TODO
			} __publicMethods;

			typedef struct __staticMethods {
				D3D* (WINAPI* GetSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __privateMethods privateMethods;
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;

			// Instance values here
			void* vtable;
			HWND hFocusWindow;
			// The adapter the device is created and reset on.
			DWORD adapterOrdinal;
			DWORD deviceType;
			DWORD behaviorFlags;
			IDirect3D9* lpD3D;
			IDirect3DDevice9* lpD3DDevice;

			static unsigned long long* GetLastLimiterExit(D3D* d) {
				return (unsigned long long*)((unsigned int)d + 0x1f0); // QPC ticks
			}
			static float* GetFramePeriodSeconds(D3D* d) {
				return (float*)((unsigned int)d + 0x1f8); // 1/60 under FIXED
			}
			// The limiter (0x770DE0) adds each frame's overrun past the period to
			// this lateness; past a threshold (0x200) it skips drawing frames,
			// counted at 0x204 and returned, so the game catches up unseen.
			static float* GetLimiterLateness(D3D* d) {
				return (float*)((unsigned int)d + 0x1fc); // seconds
			}
			static int* GetLimiterSkips(D3D* d) {
				return (int*)((unsigned int)d + 0x204);
			}
			// The render target and depth stencil the game draws to by default,
			// taken after CreateDevice and each Reset (0x771BD0), released before
			// Reset; the game never asks the device for its backbuffer.
			static IDirect3DSurface9** GetDefaultTargets(D3D* d) {
				return (IDirect3DSurface9**)((unsigned int)d + 0x184);
			}
			static D3DPRESENT_PARAMETERS* GetPresentParameters(D3D* d) {
				return (D3DPRESENT_PARAMETERS*)((unsigned int)d + 0x1c);
			}
			// The display settings BuildPresentParameters (0x7719D0) builds from.
			static DisplayBlock* GetDisplay(D3D* d) {
				return (DisplayBlock*)((unsigned int)d + 0x24c);
			}
			// The monitor of the adapter the game draws on; null without one.
			static HMONITOR AdapterMonitor(D3D* d) {
				return d->lpD3D ? d->lpD3D->GetAdapterMonitor(d->adapterOrdinal) : nullptr;
			}
		};

		struct Main
		{
			typedef struct __privateMethods {
				// Puts the display keys, SYSTEM/RenderingThread among them, into
				// the config.ini the game then saves: on exit (Destroy) and from
				// its display options (0x77E680).
				void (Main::* WriteDisplayConfig)();
				// Copies the startup parameters into Main, the RenderingThread
				// flag among them (0x780380). Initialize calls it once, after
				// reading config.ini and before the app init that latches the
				// flag (StartupRenderingThread).
				int (Main::* ApplyStartupParams)(void* params);
			} __privateMethods;

			typedef struct __publicMethods {
				int (Main::* Initialize)(void*, void*, void*);
				void (Main::* Destroy)();
			} __publicMethods;

			typedef struct __staticMethods {
				Main* (*GetSingleton)();
				void (WINAPI* RunWindowFunc)(Main* lpMain, HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
				// The singleton at 0xAACAD8 that the window procedure asks for
				// its state on a focus change. Built on first use (0x6B5C00).
				void* (*GetFocusStateSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __privateMethods privateMethods;
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;

			typedef struct Win32_WindowData {
				void* field_0x0;
				HWND hWnd;
				char field_0x8[0x3c];
				// Set on WM_SETFOCUS, cleared on WM_KILLFOCUS (0x77EB20).
				int hasFocus;
			} Win32_WindowData;

			static Win32_WindowData** GetWindowData(Main* m) {
				return (Win32_WindowData**)((unsigned int)m + 0x490);
			}
			// Asks the game to close, as its window's close button does; nothing
			// before Main is up.
			static void Close();
			// SYSTEM/RenderingThread, set from config.ini inside Initialize
			// (0x780380) and read only through the vtable's 0xA4 getter. Run
			// (0x780600) starts the "Afx Rendering" thread when it is 1;
			// otherwise each frame renders on the game thread.
			static int* GetRenderingThread(Main* m) {
				return (int*)((unsigned int)m + 0x110);
			}
			// The startup parameters' copy of the flag, which ApplyStartupParams
			// stores into Main. The rest of Initialize latches it: the graphics
			// device's app init (0x405210) turns it into deferred resource
			// releases (device+0xAA4), which only a frame with the flag still on
			// drains (0x405580). Changing Main's flag after Initialize leaves the
			// releases queued for good.
			static int* StartupRenderingThread(void* params) {
				return (int*)((unsigned int)params + 0x70);
			}
			// The display settings WriteDisplayConfig saves (0x77D5F0). The game
			// refills them from the device's (D3D::GetDisplay) when it applies
			// the brightness option (0x68F8E0), at startup and as its options close.
			static DisplayBlock* GetDisplay(Main* m) {
				return (DisplayBlock*)((unsigned int)m + 0xdc);
			}
		};

		struct GFxApp
		{
			template <class T>
			struct ObjectPool {
				void* myData;
				T* raw;
				T** free;
				uint8_t* useIndex;
				uint32_t max;
				uint32_t used;
				uint32_t count_0x18;
				uint32_t pad_0x1c;
			};

			typedef struct __publicMethods {
				void (GFxApp::* SetFrameDelta_Float)(float frames);
				float (GFxApp::* GetFrameDelta_Float)();
			} __publicMethods;

			typedef struct __staticMethods {
				GFxApp* (*GetSingleton)();
			} __staticMethods;

			static ObjectPool<Dimps::Eva::IEmSpriteAction>* GetActionPool(GFxApp* a) {
				return (GFxApp::ObjectPool<Dimps::Eva::IEmSpriteAction>*)((unsigned int)a + 0x4);
			}
			// static ObjectPool<void*> GetBatchPool(GFxApp* a);
			static ObjectPool<Dimps::Eva::IEmSpriteNode>* GetNodePool(GFxApp* a) {
				return (GFxApp::ObjectPool<Dimps::Eva::IEmSpriteNode>*)((unsigned int)a + 0x24);
			}
			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
		};

		struct Allocator
		{
			typedef struct __publicMethods {
				// arg2 and arg3 are almost always 0 and -1, respectively
				void* (Allocator::* Allocate)(size_t size, DWORD arg2, DWORD arg3);
				void (Allocator::* Free)(void* block);
			} __publicMethods;

			typedef struct __staticMethods {
				Allocator* (*GetSingleton)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __publicMethods publicMethods;
			static __staticMethods staticMethods;
		};

		struct Sound
		{
			typedef struct __staticMethods {
				uint32_t (*GetNewPlayerHandle)();
			} __staticMethods;

			static void Locate(HMODULE peRoot);
			static __staticMethods staticMethods;
		};

		template <int N>
		struct SoundObjectPoolEntry {
			uint32_t handle;
			DWORD field_0x4;
			SoundObjectPoolEntry<N>* prev;
			SoundObjectPoolEntry<N>* next;
			uint8_t data[N];
		};

		template <int N>
		struct SoundObjectPool {
			using Entry = SoundObjectPoolEntry<N>;

			SoundObjectPoolEntry<N>* inactiveHead;
			SoundObjectPoolEntry<N>* inactiveTail;
			SoundObjectPoolEntry<N>* activeHead;
			SoundObjectPoolEntry<N>* activeTail;
			uint32_t count;
			BOOL locked;
		};
	}
}