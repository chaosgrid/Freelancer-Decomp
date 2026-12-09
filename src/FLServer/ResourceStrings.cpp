// String-table access through FLServer's list of resource DLLs (declared in ResourceStrings.h).
//
// Plain C++ translation unit (no MFC): only Win32 resource calls and the std::vector of modules.
//
// Retail: FLServer.exe.

#include "ResourceStrings.h"

#include <cwchar>

std::vector<HMODULE> g_ResourceDlls;

// The returned base is computed before the push_back (size 0 when the vector
// has no storage yet). Retail's inlined VC6 insert grows to size + max(size, 1); the port lets
// std::vector choose its capacity, which nothing observes.
// Retail: 0x00417480
unsigned int AddResourceDll(HMODULE module)
{
	const unsigned int idsBase = (unsigned int)g_ResourceDlls.size() << 16;
	g_ResourceDlls.push_back(module);
	return idsBase;
}

// Retail: 0x00417600
int LoadResourceString(HMODULE module, unsigned int id, wchar_t* buf, int bufChars)
{
	if (buf != nullptr && bufChars < 1)
	{
		return 0;
	}

	const WORD block = (WORD)((id >> 4) + 1);
	unsigned int skip = id & 0xf;
	const wchar_t* entry = nullptr;
	HRSRC resource = FindResourceExA(module, MAKEINTRESOURCEA(6), MAKEINTRESOURCEA(block), 0);
	if (resource != nullptr)
	{
		HGLOBAL loaded = LoadResource(module, resource);
		if (loaded != nullptr)
		{
			entry = static_cast<const wchar_t*>(LockResource(loaded));
		}
	}
	if (entry == nullptr)
	{
		if (buf != nullptr)
		{
			buf[0] = 0;
		}
		return 0;
	}

	// Each entry is a length word followed by that many UTF-16 units.
	while (skip != 0)
	{
		--skip;
		entry += *entry + 1;
	}

	const unsigned int length = *entry;
	if (buf == nullptr)
	{
		return (int)length;
	}
	unsigned int count = (unsigned int)(bufChars - 1);
	if (count >= length)
	{
		count = length;
	}
	wcsncpy(buf, entry + 1, count);
	buf[count] = 0;
	return (int)count;
}

// Retail: 0x004176b0
int LoadIDsString(void* unused, unsigned int ids, wchar_t* buf, int bufChars)
{
	(void)unused;
	const unsigned int dllIndex = ids >> 16;
	HMODULE module;
	unsigned int id;
	if (dllIndex < g_ResourceDlls.size())
	{
		module = g_ResourceDlls[dllIndex];
		id = ids & 0xffff;
	}
	else
	{
		module = nullptr;
		id = ids;
	}
	return LoadResourceString(module, id, buf, bufChars);
}
