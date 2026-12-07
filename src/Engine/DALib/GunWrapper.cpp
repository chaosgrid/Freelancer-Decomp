// COM wrapper around the external gundll.dll connection object (IGunConnection): loads the
// DLL, connects to a server name and port with a cd-key, and passes its messages on.
//
// Class CGunWrapper is declared in Net.h. Worker threads release references, and
// Shutdown joins them.
//
// Retail: DALib.dll, class CGunWrapper.

#include "DALib/Net.h"

#include <list>
#include <stdlib.h>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    // gundll.dll's class id and interface ids -- retail .data:065ca034 / 065ca024 / 065ca054 /
    // 065ca044 (bytes read from EXE\DALib.dll).
    const GUID g_CLSIDGunConnection = {0x76633332, 0x52a2, 0x4460, {0xb0, 0x89, 0x35, 0x41, 0xa8, 0x44, 0x3c, 0x9a}};
    const GUID g_IIDGunConnection = {0xeeeeee21, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID g_IIDGunHost = {0xeeeeee26, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    const GUID g_IIDGunBrowser = {0xeeeeee27, 0x85ea, 0x40f7, {0x81, 0x57, 0xcd, 0x07, 0xa1, 0x38, 0xb4, 0x9f}};
    // Retail .rdata:065c7610 {00000001-0000-0000-C000-000000000046}.
    const GUID g_IIDClassFactory = {0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

    // Retail .rdata:065c7558 -- the cd-key used when the caller passes none: L"0".
    const wchar_t g_DefaultCDKey[] = L"0";
    // Retail .rdata:065c7548 -- u"CD-KEY".
    const wchar_t g_CDKeyName[] = L"CD-KEY";

    typedef HRESULT(__stdcall* DllGetClassObjectFn)(REFCLSID, REFIID, void**);

    // The 0x14-byte block the destructor allocates (.text:065c5928) and hands to the worker thread:
    // the wrapper's module and its three references, plus an "empty" flag that the allocation sets
    // to 1 and the hand-over clears.
    struct GunReleaseContext
    {
        HMODULE Module;             // +0x00
        IGunConnection* Connection; // +0x04
        IGunHost* Host;             // +0x08
        IGunBrowser* Browser;       // +0x0c
        bool Empty;                // +0x10
    };

    // Worker handles have module lifetime and are joined by Shutdown.
    std::list<HANDLE> g_GunThreads;

    // The release sequence retail inlines twice -- in the destructor's CreateThread-failed path
    // (.text:065c59a1..065c5a00) and in the worker (.text:065c5ab1..065c5b10). Nothing is released
    // when the module no longer exports DllGetClassObject; the block is emptied either way.
    void ReleaseGunContext(GunReleaseContext* context)
    {
        if (GetProcAddress(context->Module, "DllGetClassObject") != nullptr)
        {
            if (context->Host != nullptr)
            {
                context->Host->Release();
                context->Host = nullptr;
            }
            if (context->Browser != nullptr)
            {
                context->Browser->Release();
                context->Browser = nullptr;
            }
            if (context->Connection != nullptr)
            {
                context->Connection->Disconnect();
                context->Connection->Release();
                context->Connection = nullptr;
            }
            FreeLibrary(context->Module);
        }
        context->Module = nullptr;
        context->Connection = nullptr;
        context->Host = nullptr;
        context->Browser = nullptr;
        context->Empty = true;
    }

    // Retail FUN_065c5a90 -- the worker thread. Releases only when COM initialised (S_OK or
    // S_FALSE); frees the block in every case.
    DWORD __stdcall GunReleaseThread(void* parameter)
    {
        GunReleaseContext* const context = static_cast<GunReleaseContext*>(parameter);
        const HRESULT hr = CoInitialize(nullptr);
        if (hr == S_OK || hr == S_FALSE)
        {
            if (context != nullptr && !context->Empty)
                ReleaseGunContext(context);
            CoUninitialize();
        }
        if (context != nullptr)
            delete context;
        return 0;
    }
} // namespace

// Retail .text:065c5840.
CGunWrapper::CGunWrapper(const char* dllPath, GUID& guid, const char* serverNameIn, unsigned long portIn,
                         wchar_t* cdKey)
{
    m_Module = nullptr;
    m_Connection = nullptr;
    m_Host = nullptr;
    m_Browser = nullptr;
    Field_0x08 = 0;
    m_ServerName = _strdup(serverNameIn);
    m_Port = portIn;
    m_Status = IGunConnection::STATUS_NONE;
    m_RetryTime = 0;

    m_Module = LoadLibraryA(dllPath);
    if (m_Module == nullptr)
        return;
    DllGetClassObjectFn getClassObject =
        (DllGetClassObjectFn)(GetProcAddress(m_Module, "DllGetClassObject"));
    if (getClassObject == nullptr)
        return;

    IClassFactory* factory = nullptr;
    if (getClassObject(g_CLSIDGunConnection, g_IIDClassFactory, (void**)(&factory)) != S_OK)
        return;
    // Retail leaves the factory unreleased when CreateInstance fails (.text:065c58cb).
    if (factory->CreateInstance(nullptr, g_IIDGunConnection, (void**)(&m_Connection)) != S_OK)
        return;
    factory->Release();

    if (m_Connection->Initialize(&guid, cdKey != nullptr ? cdKey : (wchar_t*)g_DefaultCDKey, 0,
                               g_CDKeyName) != 0)
        return;
    // .text:065c5907: the caller's server name (not the _strdup copy) and the full 32-bit port.
    m_Connection->Connect(serverNameIn, (unsigned short)portIn);
}

// Retail .text:065c5b30.
long __stdcall CGunWrapper::Read(Gun2::GUNQueueMessage* message)
{
    (void)message;
    return 0;
}

// Retail .text:065c5920.
CGunWrapper::~CGunWrapper()
{
    GunReleaseContext* const context = new GunReleaseContext();
    context->Module = nullptr;
    context->Connection = nullptr;
    context->Host = nullptr;
    context->Browser = nullptr;
    context->Empty = true;
    // The flag is set just above; retail tests it again (065c5953).
    if (context->Empty)
    {
        context->Empty = false;
        context->Module = m_Module;
        context->Connection = m_Connection;
        context->Host = m_Host;
        context->Browser = m_Browser;
    }
    m_Module = nullptr;
    m_Connection = nullptr;
    m_Host = nullptr;
    m_Browser = nullptr;

    DWORD threadID = 0;
    const HANDLE thread = CreateThread(nullptr, 0, &GunReleaseThread, context, CREATE_SUSPENDED, &threadID);
    if (thread == nullptr)
    {
        if (!context->Empty)
            ReleaseGunContext(context);
        delete context;
    }
    else
    {
        g_GunThreads.push_back(thread);
        ResumeThread(thread);
    }

    if (m_ServerName != nullptr)
    {
        free(m_ServerName);
        m_ServerName = nullptr;
    }
    Field_0x08 = 0;
}

// Retail .text:065c5b40 (+0x18).
IGunConnection::ConnectStatus CGunWrapper::GetStatus()
{
    return m_Status;
}

// Retail .text:065c5b50.
void CGunWrapper::Update()
{
    if (m_Connection == nullptr)
        return;
    IGunConnection::ConnectStatus current = IGunConnection::STATUS_NONE;
    m_Connection->GetStatus(&current);
    const int currentValue = (int)current;
    if (currentValue != IGunConnection::STATUS_FAILED && m_Status == current)
        return;
    m_Status = current;

    if (currentValue == IGunConnection::STATUS_CONNECTED)
    {
        if (m_Host == nullptr)
            m_Connection->QueryInterface(g_IIDGunHost, (void**)(&m_Host));
        if (m_Browser == nullptr)
            m_Connection->QueryInterface(g_IIDGunBrowser, (void**)(&m_Browser));
        return;
    }
    // Signed compares: only STATUS_DISCONNECTED and STATUS_FAILED reconnect.
    if (currentValue < IGunConnection::STATUS_CONNECTED || currentValue > IGunConnection::STATUS_FAILED)
        return;
    // Unsigned compare.
    if (timeGetTime() <= m_RetryTime)
        return;

    m_Connection->Connect(m_ServerName, (unsigned short)m_Port);
    m_Connection->GetStatus(&current);
    if ((int)current == IGunConnection::STATUS_FAILED)
        m_RetryTime = timeGetTime() + 10000;
    else
        m_RetryTime = 0;
}

// Retail .text:065c57d0: joins and closes every worker thread.
void CGunWrapper::Shutdown()
{
    for (std::list<HANDLE>::iterator it = g_GunThreads.begin(); it != g_GunThreads.end(); ++it)
    {
        const HANDLE thread = *it;
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    g_GunThreads.clear();
}
