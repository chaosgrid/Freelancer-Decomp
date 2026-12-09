// CServiceProvider, the IServiceProvider the playback path gives the WM ASF Reader: it answers
// a request for IWMReader with a CAuthorizer, an IWMAuthorizer whose certificates and
// shared-data computation (using the arithmetic of the crypto folder) the reader asks for. The
// IIDs it needs are kept as byte tables read from the retail image. Declared in Authorizer.h.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#include "Authorizer.h"
#include "Crypto/MovieFieldHolder.h"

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
    // IID_IUnknown {00000000-0000-0000-C000-000000000046} DAT_06ada960
    const GUID IID_UNKNOWN =
    	{0x00000000, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

    // IID_IServiceProvider {6D5140C1-7436-11CE-8034-00AA006009FA} DAT_06ada980
    const GUID IID_SERVICE_PROVIDER =
    	{0x6D5140C1, 0x7436, 0x11CE, {0x80, 0x34, 0x00, 0xAA, 0x00, 0x60, 0x09, 0xFA}};

    // IID_IWMReader {96406BD6-2B2B-11D3-B36B-00C04F6108FF} DAT_06add108
    const GUID IID_WM_READER =
    	{0x96406BD6, 0x2B2B, 0x11D3, {0xB3, 0x6B, 0x00, 0xC0, 0x4F, 0x61, 0x08, 0xFF}};

    // IID_IWMAuthorizer {D9B67D36-A9AD-4EB4-BAEF-DB284EF5504C} DAT_06ada760
    const GUID IID_WM_AUTHORIZER =
    	{0xD9B67D36, 0xA9AD, 0x4EB4, {0xBA, 0xEF, 0xDB, 0x28, 0x4E, 0xF5, 0x50, 0x4C}};

    // DAT_06add1d0. Four certificate records follow at DAT_06add1d8, stride 0x78.
    // DAT_06add23c is DAT_06add1d8 + 0x64.
    int g_AuthorizerCertCount = 4;

    const unsigned char g_AuthorizerCerts[4 * 0x78] =
    {
    	0x00, 0x01, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x4D, 0x9F, 0x93, 0x85, 0x06, 0x73, 0x5B, 0xAF,
    	0xD5, 0xA2, 0xD8, 0x17, 0x7C, 0xC8, 0x62, 0x7B, 0x00, 0xD5, 0xFB, 0x36, 0x03, 0x6D, 0x93, 0x1C,
    	0xD4, 0x9A, 0x0C, 0x4A, 0x0A, 0xC7, 0xC2, 0xA3, 0x94, 0xDD, 0xF0, 0x37, 0xF9, 0x04, 0xAF, 0x6F,
    	0xE4, 0x91, 0x06, 0x5A, 0x1F, 0x65, 0xA7, 0xE8, 0x60, 0x19, 0x1E, 0xCB, 0x69, 0x86, 0x94, 0xC6,
    	0xCE, 0x46, 0x8D, 0x25, 0x74, 0xB8, 0x60, 0x81, 0x0A, 0x40, 0xFC, 0x94, 0x14, 0xE4, 0xFF, 0xCB,
    	0x63, 0x65, 0xDE, 0xA3, 0x17, 0x9F, 0x24, 0x0F, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x96,
    	0x00, 0x00, 0x00, 0xFE, 0xE8, 0xD9, 0xC5, 0x50, 0x3F, 0xCB, 0x2F, 0xB2, 0x35, 0x62, 0x08, 0xEF,
    	0x45, 0x38, 0x79, 0x29, 0xE8, 0x17, 0x97, 0x3E, 0x00, 0x01, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00,
    	0x73, 0x75, 0x8A, 0xA9, 0x3C, 0x44, 0x86, 0x8E, 0x52, 0x2A, 0x6B, 0x14, 0x60, 0x98, 0x2B, 0x8F,
    	0xB3, 0xB8, 0xC6, 0x7D, 0x17, 0x38, 0x93, 0x22, 0xBB, 0xA4, 0xC5, 0x4A, 0xE2, 0x04, 0x44, 0x9E,
    	0x30, 0x9E, 0x95, 0xCC, 0x9C, 0x77, 0x6C, 0x1F, 0xD9, 0x28, 0xD4, 0x2D, 0x35, 0x6C, 0x0D, 0xA5,
    	0x09, 0x74, 0x76, 0xC9, 0x16, 0xD0, 0x6B, 0xF6, 0x03, 0xB0, 0xAE, 0x32, 0xC9, 0x93, 0xAC, 0x06,
    	0x8F, 0x13, 0xDD, 0x29, 0xA0, 0x6B, 0x64, 0x74, 0xE5, 0x55, 0xC4, 0xEF, 0x4C, 0x42, 0x9A, 0x60,
    	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x96, 0x00, 0x00, 0x00, 0xFE, 0x4D, 0xF8, 0xC1, 0x3E,
    	0x9D, 0xAB, 0x3A, 0x8B, 0x66, 0xB1, 0xF8, 0xB7, 0x75, 0x20, 0xC7, 0xF0, 0xDB, 0xA0, 0xFE, 0x1C,
    	0x00, 0x01, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x39, 0x14, 0x0E, 0xD8, 0x4B, 0x50, 0x79, 0xE4,
    	0xA0, 0xEE, 0x58, 0xE2, 0x6B, 0xDD, 0x50, 0x10, 0x8E, 0xF6, 0xB8, 0x23, 0xD7, 0xB3, 0xB3, 0xCE,
    	0xEB, 0xA8, 0x16, 0x20, 0xDD, 0xA4, 0x13, 0x12, 0xBB, 0x15, 0x2E, 0xBA, 0x8A, 0x56, 0xA3, 0x57,
    	0x36, 0xE9, 0xE1, 0xA1, 0x85, 0x75, 0xFC, 0xD3, 0x57, 0xC2, 0xD8, 0xBF, 0x60, 0xD5, 0x8B, 0x69,
    	0x05, 0x0D, 0x47, 0x83, 0x2E, 0x53, 0xD2, 0x6E, 0x09, 0x70, 0xA1, 0x68, 0x85, 0xBE, 0x6F, 0x3B,
    	0x08, 0x14, 0x28, 0x76, 0x3B, 0xFF, 0x00, 0x54, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x96,
    	0x00, 0x00, 0x00, 0xFE, 0x6E, 0x80, 0x42, 0xF5, 0x8E, 0x4E, 0x7E, 0x65, 0xA6, 0x8D, 0x3D, 0x56,
    	0x4C, 0xF4, 0xFC, 0xDB, 0xC6, 0x34, 0x67, 0x67, 0x00, 0x01, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00,
    	0x67, 0xD3, 0xAB, 0xC2, 0x50, 0xCF, 0xA2, 0xC5, 0x42, 0x34, 0x94, 0xD7, 0x13, 0x66, 0x83, 0xFB,
    	0x67, 0xF6, 0x1A, 0x5B, 0x84, 0x9B, 0xFD, 0x44, 0x1B, 0xF2, 0xEA, 0x2C, 0x5B, 0x47, 0xFB, 0xB6,
    	0xD8, 0xCE, 0x39, 0x35, 0x5F, 0x98, 0x12, 0x41, 0x95, 0x48, 0x4B, 0xFB, 0x5B, 0xA2, 0xF9, 0x28,
    	0x32, 0x8A, 0x1B, 0xE4, 0x42, 0x3C, 0xCB, 0x47, 0x90, 0xAA, 0xEE, 0x13, 0xF2, 0x19, 0x8C, 0xAF,
    	0xC8, 0x96, 0xFC, 0x11, 0xC3, 0x76, 0x98, 0x83, 0x34, 0x89, 0x9A, 0x10, 0x99, 0xED, 0xDA, 0x6F,
    	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x96, 0x00, 0x00, 0x00, 0xFE, 0x76, 0x02, 0x9D, 0x7E,
    	0xAC, 0x5E, 0x06, 0xA6, 0x6F, 0xA0, 0x4A, 0x64, 0x26, 0xAF, 0xA4, 0x93, 0xB1, 0xD9, 0xFC, 0x46
    };

    bool GuidsMatch(const GUID* left, const GUID* right)
    {
    	const unsigned long* leftWords = (const unsigned long*)left;
    	const unsigned long* rightWords = (const unsigned long*)right;
    	return leftWords[0] == rightWords[0]
    		&& leftWords[1] == rightWords[1]
    		&& leftWords[2] == rightWords[2]
    		&& leftWords[3] == rightWords[3];
    }
} // namespace

// Thiscall ctor. RefCount starts at 1. Inner is 0.
// Retail: 0x06ac23fc
CAuthorizer::CAuthorizer()
{
	m_Inner = nullptr;
	m_RefCount = 1;
}

// FUN_06ac2410. Drops Inner when Release hits zero.
// Retail rewrites the vfptr with PTR_FUN_06ada770 first. The compiler vfptr is already that table.
void CAuthorizer::ClearInner()
{
	IWMAuthorizer* held = m_Inner;
	if (held != nullptr)
	{
		held->Release();
		m_Inner = nullptr;
	}
}

// IUnknown::AddRef. RET 4.
// Retail: 0x06ac242c
ULONG STDMETHODCALLTYPE CAuthorizer::AddRef()
{
	return (unsigned long)InterlockedIncrement(&m_RefCount);
}

// IUnknown::Release. RET 4. Deletes on a zero return from the decrement.
// Retail: 0x06ac243d
ULONG STDMETHODCALLTYPE CAuthorizer::Release()
{
	long count = InterlockedDecrement(&m_RefCount);
	if (count != 0)
	{
		return (unsigned long)count;
	}
	ClearInner();
	::operator delete(this);
	return 0;
}

// QueryInterface. IID_IUnknown or IID_IWMAuthorizer. RET 0xC.
// Failure stores NULL through Out.
// Retail: 0x06ac2468
HRESULT STDMETHODCALLTYPE CAuthorizer::QueryInterface(REFIID iid, void** out)
{
	const unsigned long* iidWords = (const unsigned long*)&iid;
	const unsigned long* unknownWords = (const unsigned long*)&IID_UNKNOWN;
	long index = 4;
	bool match = true;
	for (long word = 0; word < index; word += 1)
	{
		if (iidWords[word] != unknownWords[word])
		{
			match = false;
			break;
		}
	}
	if (!match)
	{
		const unsigned long* authorizerWords = (const unsigned long*)&IID_WM_AUTHORIZER;
		match = true;
		for (long word = 0; word < index; word += 1)
		{
			if (iidWords[word] != authorizerWords[word])
			{
				match = false;
				break;
			}
		}
	}
	if (match)
	{
		*out = this;
		AddRef();
		return 0;
	}
	*out = nullptr;
	return E_NOINTERFACE;
}

// Helpers local to this file.
namespace
{
    long ForwardInnerAuthorizer(IWMAuthorizer* authorizer, int slot, void* countOrIndex, void* certOut)
    {
    	if (slot == 3)
    	{
    		return authorizer->GetCertCount((unsigned long*)countOrIndex);
    	}
    	return authorizer->GetCert((unsigned long)(ULONG_PTR)countOrIndex, (unsigned char**)certOut);
    }
} // namespace

// IWMAuthorizer::GetCertCount. RET 8.
// Retail: 0x06ac24b2
HRESULT STDMETHODCALLTYPE CAuthorizer::GetCertCount(DWORD* count)
{
	if (count == nullptr)
	{
		return E_POINTER;
	}
	if (m_Inner != nullptr)
	{
		return ForwardInnerAuthorizer(m_Inner, 3, count, nullptr);
	}
	*count = (unsigned long)g_AuthorizerCertCount;
	return 0;
}

// FUN_06ac24e1. IWMAuthorizer::GetCert. RET 0xC.
// Copies 0x19 dwords from DAT_06add1d8 + Index * 0x78.
HRESULT STDMETHODCALLTYPE CAuthorizer::GetCert(DWORD index, BYTE** certOut)
{
	if (certOut == nullptr)
	{
		return E_POINTER;
	}
	if (m_Inner != nullptr)
	{
		return ForwardInnerAuthorizer(m_Inner, 4, (void*)(ULONG_PTR)index, certOut);
	}
	if (index >= (unsigned long)g_AuthorizerCertCount)
	{
		return E_INVALIDARG;
	}
	unsigned char* blob = (unsigned char*)CoTaskMemAlloc(0x64);
	*certOut = blob;
	if (blob == nullptr)
	{
		return E_OUTOFMEMORY;
	}
	const unsigned long* certDwords = (const unsigned long*)(g_AuthorizerCerts + index * 0x78);
	unsigned long* destDwords = (unsigned long*)blob;
	for (int count = 0x19; count != 0; count -= 1)
	{
		*destDwords = *certDwords;
		destDwords += 1;
		certDwords += 1;
	}
	return 0;
}

// FUN_06ac2549. IWMAuthorizer::GetSharedData. RET 0x14.
// Works through a MovieFieldHolder (FUN_06ac2ae0 / 28e0 / 3060 / 2e40 / 2b30, MovieFieldHolder.h).
HRESULT STDMETHODCALLTYPE CAuthorizer::GetSharedData(DWORD certIndex, const BYTE* sharedData, BYTE* cert, BYTE** outShared)
{
	if (cert == nullptr || sharedData == nullptr || outShared == nullptr)
	{
		return E_POINTER;
	}

	MovieFieldHolder context;
	long status = context.HresultIfNonZeroLocked();
	if (status < 0)
	{
		context.ReleaseFieldContext();
		return status;
	}

	unsigned char* sharedScratch = (unsigned char*)CoTaskMemAlloc(0x10);
	if (sharedScratch == nullptr)
	{
		context.ReleaseFieldContext();
		return E_OUTOFMEMORY;
	}

	if (m_Inner != nullptr)
	{
		unsigned char* innerOut = nullptr;
		long innerHr = m_Inner->GetSharedData(certIndex, sharedData, (unsigned char*)g_AuthorizerCerts, &innerOut);
		if (innerHr < 0)
		{
			CoTaskMemFree(sharedScratch);
			context.ReleaseFieldContext();
			return innerHr;
		}
		long stepHr = context.RecoverFieldLimbsLocked((unsigned int*)(g_AuthorizerCerts + 0x64), (unsigned int*)innerOut, (unsigned int*)sharedScratch);
		if (stepHr < 0)
		{
			CoTaskMemFree(sharedScratch);
			sharedScratch = nullptr;
		}
		CoTaskMemFree(innerOut);
	}
	else
	{
		if (certIndex >= (unsigned long)g_AuthorizerCertCount)
		{
			CoTaskMemFree(sharedScratch);
			context.ReleaseFieldContext();
			return E_INVALIDARG;
		}
		const unsigned char* record = g_AuthorizerCerts + 0x64 + certIndex * 0x78;
		long stepHr = context.RecoverFieldLimbsLocked((unsigned int*)record, (unsigned int*)sharedData, (unsigned int*)sharedScratch);
		if (stepHr < 0)
		{
			CoTaskMemFree(sharedScratch);
			sharedScratch = nullptr;
		}
	}

	if (sharedScratch == nullptr)
	{
		context.ReleaseFieldContext();
		return E_UNEXPECTED;
	}

	unsigned char* sharedResult = (unsigned char*)CoTaskMemAlloc(0x50);
	if (sharedResult == nullptr)
	{
		context.ReleaseFieldContext();
		return E_OUTOFMEMORY;
	}

	long stepHr = context.MapFieldLimbsLocked((unsigned int*)(cert + 0x30), (unsigned int*)sharedScratch, (unsigned int*)sharedResult);
	if (stepHr < 0)
	{
		context.ReleaseFieldContext();
		return E_UNEXPECTED;
	}

	*outShared = sharedResult;
	CoTaskMemFree(sharedScratch);
	context.ReleaseFieldContext();
	return 0;
}

// Helpers local to this file.
namespace
{
    // Builds an IWMAuthorizer and QI's it for IID_IUnknown into *OutUnknown.
    // A failed QI becomes 0x8000FFFF. RET 4.
    // Retail: 0x06ac23a0
    long __stdcall CreateAuthorizer(void** outUnknown)
    {
    	if (outUnknown == nullptr)
    	{
    		return E_POINTER;
    	}
    	CAuthorizer* object = new (std::nothrow) CAuthorizer;
    	if (object == nullptr)
    	{
    		return E_OUTOFMEMORY;
    	}
    	long hr = object->QueryInterface(IID_UNKNOWN, outUnknown);
    	if (hr < 0)
    	{
    		hr = E_UNEXPECTED;
    	}
    	object->Release();
    	return hr;
    }
} // namespace

// RefCount starts at 0; the following AddRef stores 1. The vfptr is the compiler table.
// Retail: 0x06ac1ea3
CServiceProvider::CServiceProvider()
{
	m_RefCount = 0;
}

// AddRef. JMP InterlockedIncrement(&RefCount).
// Retail: 0x06ac1aa0
ULONG STDMETHODCALLTYPE CServiceProvider::AddRef()
{
	return (unsigned long)InterlockedIncrement(&m_RefCount);
}

// Release. operator delete when the stored count is 0. RET 4.
// Retail: 0x06ac1ac0
ULONG STDMETHODCALLTYPE CServiceProvider::Release()
{
	long count = InterlockedDecrement(&m_RefCount);
	if (m_RefCount != 0)
	{
		return (unsigned long)count;
	}
	::operator delete(this);
	return 0;
}

// QueryInterface. IID_IUnknown or IID_IServiceProvider. RET 0xC.
// Does not write Out on E_NOINTERFACE.
// Retail: 0x06ac1af0
HRESULT STDMETHODCALLTYPE CServiceProvider::QueryInterface(REFIID iid, void** out)
{
	if (out == nullptr)
	{
		return E_POINTER;
	}
	if (GuidsMatch(&iid, &IID_UNKNOWN) || GuidsMatch(&iid, &IID_SERVICE_PROVIDER))
	{
		*out = this;
		AddRef();
		return 0;
	}
	return E_NOINTERFACE;
}

// IServiceProvider::QueryService. RET 0x10.
// Succeeds only for service IID_IWMReader and riid IID_IUnknown.
// Retail: 0x06ac1b60
HRESULT STDMETHODCALLTYPE CServiceProvider::QueryService(REFGUID service, REFIID iid, void** out)
{
	if (out == nullptr)
	{
		return E_POINTER;
	}
	if (!GuidsMatch(&service, &IID_WM_READER) || !GuidsMatch(&iid, &IID_UNKNOWN))
	{
		return E_NOINTERFACE;
	}
	void* authorizer = out;
	long hr = CreateAuthorizer(&authorizer);
	if (hr < 0)
	{
		return hr;
	}
	*out = authorizer;
	return hr;
}
