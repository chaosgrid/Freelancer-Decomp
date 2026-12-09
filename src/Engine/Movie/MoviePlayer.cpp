// The DirectShow playback path of movie.dll: builds a filter graph around the WM ASF Reader,
// subclasses the window to end playback on Shift or Escape, and runs the movie. The reader gets
// a CServiceProvider (Authorizer.cpp) as its site. The CLSIDs and IIDs the path needs are kept
// as byte tables read from the retail image. Declared in MoviePlayer.h.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#include "MoviePlayer.h"
#include "MediaPlayer.h"
#include "Authorizer.h"

#include <dshow.h>
#include <servprov.h>
#include <wmsecure.h>
#include <olectl.h>
#include <new>
#include <stdlib.h>

// Bytes read from EXE\movie.dll (image base 0x06ac0000).

// Helpers local to this file.
namespace
{
    // CLSID_FilterGraph {E436EBB3-524F-11CE-9F53-0020AF0BA770} DAT_06adb22c
    const GUID CLSID_FILTER_GRAPH =
    	{0xE436EBB3, 0x524F, 0x11CE, {0x9F, 0x53, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // CLSID_WMAsfReader {187463A0-5BB7-11D3-ACBE-0080C75E246E} DAT_06adb21c
    const GUID CLSID_WM_ASF_READER =
    	{0x187463A0, 0x5BB7, 0x11D3, {0xAC, 0xBE, 0x00, 0x80, 0xC7, 0x5E, 0x24, 0x6E}};

    // IID_IGraphBuilder {56A868A9-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1ac
    const GUID IID_GRAPH_BUILDER =
    	{0x56A868A9, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IBaseFilter {56A86895-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1cc
    const GUID IID_BASE_FILTER =
    	{0x56A86895, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IFileSourceFilter {56A868A6-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1bc
    const GUID IID_FILE_SOURCE_FILTER =
    	{0x56A868A6, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IMediaControl {56A868B1-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb20c
    const GUID IID_MEDIA_CONTROL =
    	{0x56A868B1, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IVideoWindow {56A868B4-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1ec
    const GUID IID_VIDEO_WINDOW =
    	{0x56A868B4, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IBasicVideo {56A868B5-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1dc
    const GUID IID_BASIC_VIDEO =
    	{0x56A868B5, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IMediaEventEx {56A868C0-0AD4-11CE-B03A-0020AF0BA770} DAT_06adb1fc
    const GUID IID_MEDIA_EVENT_EX =
    	{0x56A868C0, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};

    // IID_IObjectWithSite {FC4801A3-2BA9-11CF-A229-00AA003D7352} DAT_06ada970
    const GUID IID_OBJECT_WITH_SITE =
    	{0xFC4801A3, 0x2BA9, 0x11CF, {0xA2, 0x29, 0x00, 0xAA, 0x00, 0x3D, 0x73, 0x52}};

    // __FILE__ baked into FUN_06ac1e50 at 06ada718.
    const char g_MoviePlayerSourceFile[] = "E:\\FL\\Scratch\\Source\\Movie\\MoviePlayer.cpp";

    LRESULT CALLBACK MoviePlaybackWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
} // namespace

// Approach 0. Run() is inside this function; it returns while playback continues.
// Retail: 0x06ac1e50
long __cdecl BuildAndRunWmAsfGraph(HWND hwnd, int fullscreen, const char* path)
{
	long hr = 0;
	CServiceProvider* serviceProvider = nullptr;
	IObjectWithSite* site = nullptr;
	wchar_t widePath[0x400];
	IBaseFilter* asfReader = nullptr;
	IFileSourceFilter* fileSource = nullptr;
	IEnumPins* enumPins = nullptr;
	IPin* pin = nullptr;
	bool renderFailed = false;
	IVideoWindow* video = nullptr;
	IMediaControl* control = nullptr;
	bool paused = false;
	MSG message;
	RECT client;
	HWND frameWindow = nullptr;
	long idealWidth = 0;
	long idealHeight = 0;
	long usedWidth = 0;
	long usedHeight = 0;
	long left = 0;
	long top = 0;
	long style = 0;
	OAFilterState state = 0;
	long nextHr = 0;
	long stateHr = 0;
	long renderHr = 0;
	PIN_DIRECTION direction = PINDIR_INPUT;

	g_Playing = 0;
	g_HwndParent = hwnd;
	g_OriginalWndProc = (WNDPROC)SetWindowLongA(hwnd, GWL_WNDPROC, (LONG)(LONG_PTR)MoviePlaybackWndProc);

	hr = CoCreateInstance(CLSID_FILTER_GRAPH, nullptr, CLSCTX_INPROC_SERVER, IID_GRAPH_BUILDER, (void**)&g_GraphBuilder);
	if (hr < 0)
	{
		goto Epilogue;
	}

	serviceProvider = new (std::nothrow) CServiceProvider;
	g_ServiceProvider = (IUnknown*)serviceProvider;
	serviceProvider->AddRef();

	hr = g_GraphBuilder->QueryInterface(IID_OBJECT_WITH_SITE, (void**)&site);
	if (hr >= 0)
	{
		site->SetSite((IUnknown*)(void*)serviceProvider);
		site->Release();
	}

	mbstowcs(widePath, path, 0x400);

	if (g_GraphBuilder == nullptr)
	{
		hr = E_POINTER;
		goto Epilogue;
	}

	asfReader = nullptr;
	hr = CoCreateInstance(CLSID_WM_ASF_READER, nullptr, CLSCTX_INPROC_SERVER, IID_BASE_FILTER, (void**)&asfReader);
	if (hr < 0)
	{
		goto Epilogue;
	}

	hr = g_GraphBuilder->AddFilter(asfReader, L"MovieSource");
	if (hr < 0)
	{
		asfReader->Release();
		goto Epilogue;
	}

	hr = asfReader->QueryInterface(IID_FILE_SOURCE_FILTER, (void**)&fileSource);
	if (hr < 0)
	{
		asfReader->Release();
		goto Epilogue;
	}

	hr = fileSource->Load(widePath, nullptr);
	if (hr < 0)
	{
		fileSource->Release();
		asfReader->Release();
		goto Epilogue;
	}

	hr = asfReader->EnumPins(&enumPins);
	if (hr < 0)
	{
		fileSource->Release();
		asfReader->Release();
		goto Epilogue;
	}

	renderFailed = false;
	nextHr = enumPins->Next(1, &pin, nullptr);
	if (nextHr < 0)
	{
		hr = nextHr;
		fileSource->Release();
		asfReader->Release();
		goto Epilogue;
	}

	while (nextHr == 0)
	{
		pin->QueryDirection(&direction);
		if (direction == PINDIR_OUTPUT)
		{
			renderHr = g_GraphBuilder->Render(pin);
			if (renderHr != 0)
			{
				renderFailed = true;
			}
		}
		pin->Release();
		nextHr = enumPins->Next(1, &pin, nullptr);
	}
	enumPins->Release();
	if (renderFailed)
	{
		hr = E_ABORT;
	}
	fileSource->Release();
	asfReader->Release();
	if (hr < 0)
	{
		goto Epilogue;
	}

	g_GraphBuilder->QueryInterface(IID_MEDIA_CONTROL, (void**)&g_MediaControl);
	g_GraphBuilder->QueryInterface(IID_VIDEO_WINDOW, (void**)&g_VideoWindow);
	g_GraphBuilder->QueryInterface(IID_BASIC_VIDEO, (void**)&g_BasicVideo);
	g_InitSuccess = 1;

	video = g_VideoWindow;
	video->put_AutoShow(OAFALSE);
	video->put_Visible(OAFALSE);
	video->put_Owner((OAHWND)g_HwndParent);

	control = g_MediaControl;
	hr = control->Pause();
	Movie_LogNegativeCode(hr, g_MoviePlayerSourceFile, 0x21D);
	if (hr == S_FALSE)
	{
		paused = false;
		for (;;)
		{
			control = g_MediaControl;
			stateHr = control->GetState(0xA, &state);
			Movie_LogNegativeCode(stateHr, g_MoviePlayerSourceFile, 0x227);
			if (stateHr == E_FAIL || stateHr == VFW_S_CANT_CUE)
			{
				return E_FAIL;
			}
			if (stateHr == S_OK && state == State_Paused)
			{
				paused = true;
			}

			if (PeekMessageA(&message, nullptr, 0, 0, 0) != 0)
			{
				do
				{
					if (GetMessageA(&message, nullptr, 0, 0) == 0)
					{
						return E_FAIL;
					}
					TranslateMessage(&message);
					DispatchMessageA(&message);
					Sleep(0);
				}
				while (PeekMessageA(&message, nullptr, 0, 0, 0) != 0);
			}

			if (g_GraphBuilder == nullptr)
			{
				return E_FAIL;
			}
			if (!paused)
			{
				continue;
			}
			break;
		}
	}

	LockWindowUpdate(g_HwndParent);
	video = g_VideoWindow;
	video->put_Visible(OATRUE);
	video->get_WindowStyle(&style);
	style = (style & ~(long)(WS_CAPTION | WS_THICKFRAME)) | (long)(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
	video->put_WindowStyle(style);
	LockWindowUpdate(nullptr);
	hr = video->SetWindowForeground(OATRUE);
	Movie_LogNegativeCode(hr, g_MoviePlayerSourceFile, 0x263);

	if ((unsigned char)fullscreen != 0)
	{
		frameWindow = GetDesktopWindow();
	}
	else
	{
		frameWindow = g_HwndParent;
	}
	GetClientRect(frameWindow, &client);

	hr = video->GetMaxIdealImageSize(&idealWidth, &idealHeight);
	Movie_LogNegativeCode(hr, g_MoviePlayerSourceFile, 0x2AD);
	hr = video->SetWindowPosition(0, 0, client.right, client.bottom);
	Movie_LogNegativeCode(hr, g_MoviePlayerSourceFile, 0x2B1);

	usedWidth = idealWidth;
	if (client.right < usedWidth)
	{
		usedWidth = client.right;
	}
	usedHeight = idealHeight;
	if (client.bottom < usedHeight)
	{
		usedHeight = client.bottom;
	}
	left = (client.right - usedWidth) / 2;
	top = (client.bottom - usedHeight) / 2;

	// control.h: SetDefaultSourcePosition sits at 0x78, so SetDestinationPosition is slot 0x7C.
	hr = g_BasicVideo->SetDestinationPosition(left, top, usedWidth, usedHeight);
	Movie_LogNegativeCode(hr, g_MoviePlayerSourceFile, 0x2C6);

	g_GraphBuilder->QueryInterface(IID_MEDIA_EVENT_EX, (void**)&g_MediaEventEx);
	g_MediaEventEx->SetNotifyWindow((OAHWND)g_HwndParent, WM_APP + 1, 0);

	control = g_MediaControl;
	hr = control->Run();
	if (hr >= 0)
	{
		g_Playing = 1;
	}
	else
	{
		g_Playing = 0;
	}

Epilogue:
	if (g_Playing == 0)
	{
		Movie_ReleaseComAndRestoreWndProc();
	}
	return hr;
}

// Helpers local to this file.
namespace
{
    // Subclass proc installed by BuildAndRunWmAsfGraph. RET 0x10.
    // Retail: 0x06ac1cf0
    LRESULT CALLBACK MoviePlaybackWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
    	if (message <= WM_NCACTIVATE)
    	{
    		if (message == WM_NCACTIVATE || message == WM_ACTIVATE)
    		{
    			return 0;
    		}
    		if (message == WM_PAINT)
    		{
    			if (GetUpdateRect(hwnd, nullptr, FALSE) == 0)
    			{
    				return 0;
    			}
    			PAINTSTRUCT paint;
    			BeginPaint(hwnd, &paint);
    			EndPaint(hwnd, &paint);
    			return 0;
    		}
    		if (message == WM_ERASEBKGND)
    		{
    			return 0;
    		}
    	}
    	else
    	{
    		UINT shifted = message - WM_KEYDOWN;
    		if (shifted == 0)
    		{
    			if (wParam == VK_SHIFT || wParam == VK_ESCAPE)
    			{
    				Movie_ReleaseComAndRestoreWndProc();
    			}
    			return 0;
    		}
    		shifted -= WM_SYSCOMMAND - WM_KEYDOWN;
    		if (shifted == 0)
    		{
    			return 0;
    		}
    		shifted -= (WM_APP + 1) - WM_SYSCOMMAND;
    		if (shifted == 0)
    		{
    			IMediaEventEx* events = g_MediaEventEx;
    			if (events == nullptr)
    			{
    				return 0;
    			}
    			long code = 0;
    			LONG_PTR param1 = 0;
    			LONG_PTR param2 = 0;
    			if (events->GetEvent(&code, &param1, &param2, 0) < 0)
    			{
    				return 0;
    			}
    			for (;;)
    			{
    				events = g_MediaEventEx;
    				events->FreeEventParams(code, param1, param2);
    				if (code == 1 || code == 2)
    				{
    					Movie_ReleaseComAndRestoreWndProc();
    					return 0;
    				}
    				events = g_MediaEventEx;
    				if (events->GetEvent(&code, &param1, &param2, 0) < 0)
    				{
    					return 0;
    				}
    			}
    		}
    	}

    	if (g_VideoWindow != nullptr && g_InitSuccess != 0)
    	{
    		g_VideoWindow->NotifyOwnerMessage((OAHWND)hwnd, (long)message, (LONG_PTR)wParam, (LONG_PTR)lParam);
    	}
    	return DefWindowProcA(hwnd, message, wParam, lParam);
    }
} // namespace
