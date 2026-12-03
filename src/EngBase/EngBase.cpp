// DllMain and component registration (Engine, Animation, Hardpoint, g_ChannelArchetype), the
// factory base class and the 3DMathEngine accessor.
//
// The typed animation channels are in EngBaseTypedChannel.cpp.
//
// Retail: EngBase.dll.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "MathEngineCalls.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

#pragma comment(lib, "dacom.lib")

// Thin wrappers over the 3DMathEngine calls the channel and joint code makes (the others are
// in EngBaseInternal.h and EngBaseTypedChannel.cpp).
Genresult MathQuatToMatrix(CI3DMathEngine* math, Matrix* dst, const Quaternion* a)
{
    return math->QuaternionToMatrix(*dst, *a);
}

static const char* const g_FdumpFmtNotice = "%s(%d) : NOTICE:General:%s";
static const char* const g_FdumpFmtError = "%s(%d) : ERROR:General:%s";
static const char* const g_FdumpFmtWarning = "%s(%d) : WARNING:General:%s";
// Pushed with 0x100000 (e.g. 06615567 / 0661556c).
static const char* const g_FdumpFmtFatal = "%s(%d) : FATAL:General:%s";
static_assert(sizeof(AggDesc18) == 0x18, "AGGDESC 0x18");
static_assert(sizeof(AggDescC) == 0xC, "AGGDESC 0xC");

// Preserve imported FDUMP formatting and call behavior.
void EngBaseFdump(int flags, const char* file, int line, const char* kind, const char* message)
{
    const char* format = g_FdumpFmtNotice;
    if (flags == FDUMP_ERROR)
        format = g_FdumpFmtError;
    else if (flags == FDUMP_WARNING)
        format = g_FdumpFmtWarning;
    else if (flags == FDUMP_FATAL)
        format = g_FdumpFmtFatal;
    (void)kind;
    g_Fdump(flags, format, file, line, message);
}

// FUN_06611d80 (cdecl, variadic): _vsnprintf(Buffer, 0x2000, Format, args) and return Buffer.
char* FormatFdumpMessage(char* buffer, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, 0x2000, format, args);
    va_end(args);
    return buffer;
}

// FUN_0661d700: always 0; factories destroy the object if nonzero.
int DACOM_API EngBaseAggregationHook(void* desc)
{
    (void)desc;
    return 0;
}

Genresult DACOM_API CDacomFactory::QueryInterface(const char* iid, void** out)
{
    if (out != nullptr)
        *out = nullptr;
    if (iid == nullptr || out == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    if (!Iids::Equal(iid, Iids::g_ComponentFactory))
        return GR_INTERFACE_UNSUPPORTED;
    *out = this;
    AddRef();
    return GR_OK;
}

unsigned long DACOM_API CDacomFactory::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CDacomFactory::Release()
{
    if (m_RefCount != 0)
        m_RefCount -= 1;
    const unsigned long count = m_RefCount;
    if (count == 0)
    {
        m_RefCount = 1;
        std::free(this);
        return 0;
    }
    return count;
}

// The IFileSystem calls every EngBase site makes inline through the vtable, without testing
// the pointer or the arguments.
int FileSystemOpenNode(IFileSystem* fileSystem, const char* name)
{
    return fileSystem->OpenNode(name); // +0x60
}

int FileSystemFindFirst(IFileSystem* fileSystem, const char* pattern, WIN32_FIND_DATAA* findData)
{
    return fileSystem->FindFirst(pattern, // +0x48
                                            findData);
}

int FileSystemFindNext(IFileSystem* fileSystem, int findHandle, WIN32_FIND_DATAA* findData)
{
    return fileSystem->FindNext((unsigned long)findHandle, // +0x4C
                                            findData);
}

void FileSystemFindClose(IFileSystem* fileSystem, int findHandle)
{
    fileSystem->FindClose((unsigned long)findHandle); // +0x50
}

void MathMulMatrix3(CI3DMathEngine* math, Matrix* out, const Matrix* left, const Matrix* right)
{
    MathMulMatrix(math, out, left, right);
}

void MathTransformVec(CI3DMathEngine* math, Vector* out, const Matrix* rotation, const Vector* in)
{
    MathTransformMatrix(math, out, rotation, in);
}

static CI3DMathEngine* g_MathEngine = nullptr;

// FUN_06628190. The hr is not tested; the out local is uninitialised in retail, 0 here.
CI3DMathEngine* Create3DMathEngine()
{
    AggDescC desc = {};
    desc.size = AGG_DESC_SIZE_MATH;
    desc.name = g_Name3DMathEngine;
    void* created = nullptr;
    DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &created);
    return static_cast<CI3DMathEngine*>(created);
}

// Shared with EngBaseMixer.cpp; see EngBase.h for the per-site caches retail keeps instead.
CI3DMathEngine* Acquire3DMathEngine()
{
    if (g_MathEngine == nullptr)
        g_MathEngine = Create3DMathEngine();
    return g_MathEngine;
}

static void RegisterFactory(CDacomFactory* factory, const char* name, unsigned long priority)
{
    if (factory == nullptr)
        return;
    factory->m_RefCount = 1;
    factory->m_Name = name;
    ICOManager* dacom = DACOM_Acquire();
    if (dacom != nullptr)
    {
        dacom->RegisterComponent(factory, name,
                                 (void*)priority);
        factory->Release();
    }
    else
    {
        factory->Release();
    }
}

void RegisterEngBaseComponents()
{
    CAnimationFactory* animation =
        static_cast<CAnimationFactory*>(std::calloc(1, sizeof(CAnimationFactory)));
    if (animation != nullptr)
    {
        new (animation) CAnimationFactory();
        RegisterFactory(animation, g_NameAnimation, PRIORITY_ANIMATION);
    }
    CChannelArchetypeFactory* channelArch = static_cast<CChannelArchetypeFactory*>(
        std::calloc(1, sizeof(CChannelArchetypeFactory)));
    if (channelArch != nullptr)
    {
        new (channelArch) CChannelArchetypeFactory();
        RegisterFactory(channelArch, g_NameChannelArchetype, PRIORITY_CHANNEL_ARCHETYPE);
    }
    CHardpointFactory* hardpoint =
        static_cast<CHardpointFactory*>(std::calloc(1, sizeof(CHardpointFactory)));
    if (hardpoint != nullptr)
    {
        new (hardpoint) CHardpointFactory();
        RegisterFactory(hardpoint, g_NameHardpoint, PRIORITY_HARDPOINT);
    }
    CEngineFactory* engine = static_cast<CEngineFactory*>(std::calloc(1, sizeof(CEngineFactory)));
    if (engine != nullptr)
    {
        new (engine) CEngineFactory();
        RegisterFactory(engine, g_NameEngine, PRIORITY_ENGINE);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID Reserved)
{
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        RegisterEngBaseComponents();
    }
    return TRUE;
}
