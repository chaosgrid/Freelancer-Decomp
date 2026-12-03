// CServiceProvider and CAuthorizer, the COM objects the playback path hands to the WM ASF
// Reader (defined in Authorizer.cpp).
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#pragma once

#include <windows.h>
#include <servprov.h>
#include <wmsecure.h>
#include <stddef.h>

// IServiceProvider is IUnknown plus QueryService. IWMAuthorizer is IUnknown plus the three cert slots.
// Both are stdcall: Quartz PUSHes the object and the method RETs 4/8/0xC/0x10.
struct CServiceProvider : IServiceProvider
{
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override;
	ULONG STDMETHODCALLTYPE AddRef() override;
	ULONG STDMETHODCALLTYPE Release() override;
	HRESULT STDMETHODCALLTYPE QueryService(REFGUID service, REFIID iid, void** out) override;

	CServiceProvider();

	long m_RefCount;
};

struct CAuthorizer : IWMAuthorizer
{
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override;
	ULONG STDMETHODCALLTYPE AddRef() override;
	ULONG STDMETHODCALLTYPE Release() override;
	HRESULT STDMETHODCALLTYPE GetCertCount(DWORD* count) override;
	HRESULT STDMETHODCALLTYPE GetCert(DWORD index, BYTE** certOut) override;
	HRESULT STDMETHODCALLTYPE GetSharedData(DWORD certIndex, const BYTE* sharedData, BYTE* cert, BYTE** outShared) override;

	void ClearInner();

	CAuthorizer();

	long m_RefCount;
	void* m_Inner;
};

static_assert(sizeof(CServiceProvider) == 8, "operator new(8)");
static_assert(offsetof(CServiceProvider, m_RefCount) == 4, "refcount");
static_assert(sizeof(CAuthorizer) == 0xC, "operator new(0xC)");
static_assert(offsetof(CAuthorizer, m_RefCount) == 4, "refcount");
static_assert(offsetof(CAuthorizer, m_Inner) == 8, "inner");
