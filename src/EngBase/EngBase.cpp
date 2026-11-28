// DllMain and component registration (Engine, Animation, Hardpoint, ChannelArchetype), the
// factory base class and the 3DMathEngine accessor.
//
// The typed animation channels are in EngBaseTypedChannel.cpp.
//
// Retail: EngBase.dll.

#include "x86math.h"
#include "EngBase.h"
#include "EngBaseInternal.h"
#include "readfile.h"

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
GENRESULT MathQuatToMatrix(I3DMathEngine* Math, Matrix* Dst, const Quaternion* A)
{
    return Math->QuaternionToMatrix(*Dst, *A);
}

static const char* const G_FdumpFmtNotice = "%s(%d) : NOTICE:General:%s";
static const char* const G_FdumpFmtError = "%s(%d) : ERROR:General:%s";
static const char* const G_FdumpFmtWarning = "%s(%d) : WARNING:General:%s";
// Pushed with 0x100000 (e.g. 06615567 / 0661556c).
static const char* const G_FdumpFmtFatal = "%s(%d) : FATAL:General:%s";
static_assert(sizeof(FAggDesc18) == 0x18, "AGGDESC 0x18");
static_assert(sizeof(FAggDescC) == 0xC, "AGGDESC 0xC");

// Preserve imported FDUMP formatting and call behavior.
void EngBaseFdump(int Flags, const char* File, int Line, const char* Kind, const char* Message)
{
    const char* Format = G_FdumpFmtNotice;
    if (Flags == kFdumpError)
        Format = G_FdumpFmtError;
    else if (Flags == kFdumpWarning)
        Format = G_FdumpFmtWarning;
    else if (Flags == kFdumpFatal)
        Format = G_FdumpFmtFatal;
    (void)Kind;
    FDUMP(Flags, Format, File, Line, Message);
}

// FUN_06611d80 (cdecl, variadic): _vsnprintf(Buffer, 0x2000, Format, args) and return Buffer.
char* FormatFdumpMessage(char* Buffer, const char* Format, ...)
{
    va_list Args;
    va_start(Args, Format);
    _vsnprintf(Buffer, 0x2000, Format, Args);
    va_end(Args);
    return Buffer;
}

// FUN_0661d700: always 0; factories destroy the object if nonzero.
int DACOM_API EngBaseAggregationHook(void* Desc)
{
    (void)Desc;
    return 0;
}

GENRESULT DACOM_API FDacomFactory::QueryInterface(const char* Iid, void** Out)
{
    if (Out != nullptr)
        *Out = nullptr;
    if (Iid == nullptr || Out == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    if (!Iids::Equal(Iid, Iids::ComponentFactory))
        return GR_INTERFACE_UNSUPPORTED;
    *Out = this;
    AddRef();
    return GR_OK;
}

unsigned long DACOM_API FDacomFactory::AddRef()
{
    RefCount += 1;
    return RefCount;
}

unsigned long DACOM_API FDacomFactory::Release()
{
    if (RefCount != 0)
        RefCount -= 1;
    const unsigned long Count = RefCount;
    if (Count == 0)
    {
        RefCount = 1;
        std::free(this);
        return 0;
    }
    return Count;
}

// The hardpoint IEngineComponent table's empty slots (06612160 RET 8 for DestroyInstance and
// Notify, 06626ce0 RET 0Ch for UpdateInstance) are a bare RET n and leave EAX unset; these
// return GR_GENERIC in its place.
GENRESULT DACOM_API StubRet8(void* This, void* A)
{
    (void)This;
    (void)A;
    return GR_GENERIC;
}

GENRESULT DACOM_API StubRetC(void* This, void* A, void* B)
{
    (void)This;
    (void)A;
    (void)B;
    return GR_GENERIC;
}

// The IFileSystem calls every EngBase site makes inline through the vtable, without testing
// the pointer or the arguments.
int FileSystemOpenNode(IFileSystem* FileSystem, const char* Name)
{
    return FileSystem->OpenNode(Name); // +0x60
}

int FileSystemFindFirst(IFileSystem* FileSystem, const char* Pattern, WIN32_FIND_DATAA* FindData)
{
    return FileSystem->FindFirst(Pattern, // +0x48
                                            FindData);
}

int FileSystemFindNext(IFileSystem* FileSystem, int FindHandle, WIN32_FIND_DATAA* FindData)
{
    return FileSystem->FindNext((unsigned long)FindHandle, // +0x4C
                                            FindData);
}

void FileSystemFindClose(IFileSystem* FileSystem, int FindHandle)
{
    FileSystem->FindClose((unsigned long)FindHandle); // +0x50
}

void MathMulMatrix3(I3DMathEngine* Math, Matrix* Out, const Matrix* Left, const Matrix* Right)
{
    MathMulMatrix(Math, Out, Left, Right);
}

void MathTransformVec(I3DMathEngine* Math, Vector* Out, const Matrix* Rotation, const Vector* In)
{
    MathTransformMatrix(Math, Out, Rotation, In);
}

static I3DMathEngine* G_MathEngine = nullptr;

// FUN_06628190. The hr is not tested; the out local is uninitialised in retail, 0 here.
I3DMathEngine* Create3DMathEngine()
{
    FAggDescC Desc = {};
    Desc.Size = G_AggDescSizeMath;
    Desc.Name = G_Name3DMathEngine;
    void* Created = nullptr;
    DACOM_Acquire()->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Created);
    return static_cast<I3DMathEngine*>(Created);
}

// Shared with EngBaseMixer.cpp; see EngBase.h for the per-site caches retail keeps instead.
I3DMathEngine* Acquire3DMathEngine()
{
    if (G_MathEngine == nullptr)
        G_MathEngine = Create3DMathEngine();
    return G_MathEngine;
}
struct FEngineFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override;
};
struct FAnimationFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override;
};
struct FHardpointFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override;
};
struct FChannelArchetypeFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override;
};

GENRESULT DACOM_API FEngineFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    return EngineFactoryCreateInstance(this, Desc, Out);
}
GENRESULT DACOM_API FAnimationFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    return AnimationFactoryCreateInstance(this, Desc, Out);
}
GENRESULT DACOM_API FHardpointFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    return HardpointFactoryCreateInstance(this, Desc, Out);
}
GENRESULT DACOM_API FChannelArchetypeFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    return ChannelArchetypeFactoryCreateInstance(this, Desc, Out);
}

static void RegisterFactory(FDacomFactory* Factory, const char* Name, unsigned long Priority)
{
    if (Factory == nullptr)
        return;
    Factory->RefCount = 1;
    Factory->Name = Name;
    ICOManager* Dacom = DACOM_Acquire();
    if (Dacom != nullptr)
    {
        Dacom->RegisterComponent(Factory, Name,
                                 (void*)Priority);
        Factory->Release();
    }
    else
    {
        Factory->Release();
    }
}

void RegisterEngBaseComponents()
{
    FAnimationFactory* Animation =
        static_cast<FAnimationFactory*>(std::calloc(1, sizeof(FAnimationFactory)));
    if (Animation != nullptr)
    {
        new (Animation) FAnimationFactory();
        RegisterFactory(Animation, G_NameAnimation, G_PriorityAnimation);
    }
    FChannelArchetypeFactory* ChannelArch = static_cast<FChannelArchetypeFactory*>(
        std::calloc(1, sizeof(FChannelArchetypeFactory)));
    if (ChannelArch != nullptr)
    {
        new (ChannelArch) FChannelArchetypeFactory();
        RegisterFactory(ChannelArch, G_NameChannelArchetype, G_PriorityChannelArchetype);
    }
    FHardpointFactory* Hardpoint =
        static_cast<FHardpointFactory*>(std::calloc(1, sizeof(FHardpointFactory)));
    if (Hardpoint != nullptr)
    {
        new (Hardpoint) FHardpointFactory();
        RegisterFactory(Hardpoint, G_NameHardpoint, G_PriorityHardpoint);
    }
    FEngineFactory* Engine = static_cast<FEngineFactory*>(std::calloc(1, sizeof(FEngineFactory)));
    if (Engine != nullptr)
    {
        new (Engine) FEngineFactory();
        RegisterFactory(Engine, G_NameEngine, G_PriorityEngine);
    }
}

BOOL APIENTRY DllMain(HMODULE Module, DWORD Reason, LPVOID Reserved)
{
    (void)Reserved;
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Module);
        RegisterEngBaseComponents();
    }
    return TRUE;
}
