// The base class of the TriMesh and SphereMesh render plugins: the IRenderComponent plumbing, the
// instance map with its last-hit cache and the tick helpers.
//
// Methods that touch FTriMeshAnim are defined in TriMeshPlugin.cpp; FSphereMeshPlugin
// derives from this class too.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#pragma once

#include "RendComp.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>

static int IrcHandleOk(void* Handle)
{
    if (Handle == nullptr || Handle == (void*)G_HandleFail)
        return 0;
    return 1;
}

// LAB_06c215a0's QueryGeometry test: the mode is argument A, the flags B, the out pointer D.
static int QueryGeometryCanWrite(int QueryMode, unsigned long Flags, void* Out)
{
    if (QueryMode != 0 && QueryMode != 2 && QueryMode != 3)
        return 0;
    if ((Flags & 0xFFF) != 3)
        return 0;
    if ((Flags & 0x4000) == 0)
        return 0;
    if (Out == nullptr)
        return 0;
    return 1;
}

class FTriMeshAnim;

class FRenderPlugin : public IRenderComponent
{
public:
    unsigned long RefCount;
    std::map<long, FTriMeshAnim*> InstanceMap;   // retail: std::map<long,...>, signed keys
    void* LastHitKey;
    FTriMeshAnim* LastHitAnim;
    unsigned char bLastHit;
    unsigned long LookupCount;
    unsigned long HitCount;

    FRenderPlugin()
        : RefCount(1)
        , LastHitKey(nullptr)
        , LastHitAnim(nullptr)
        , bLastHit(0)
        , LookupCount(0)
        , HitCount(0)
    {
    }

    virtual ~FRenderPlugin();

    FTriMeshAnim* FindInstance(void* InstId);
    void ClearLastHit(void* InstId);
    void DropInstance(void* InstId);
    void TickInstance(void* InstId, void* Arg);
    void TickAllInstances(void* Arg);
    void DestroyInstanceMap();

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
    {
        if (std::strcmp(Iid, Iids::RenderComponent) != 0)
        {
            *Out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        IRenderComponent* Interface = static_cast<IRenderComponent*>(this);
        Interface->AddRef();
        *Out = Interface;
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override
    {
        RefCount += 1;
        return RefCount;
    }

    unsigned long DACOM_API Release() override
    {
        if (RefCount != 0)
            RefCount -= 1;
        const unsigned long Count = RefCount;
        if (Count == 0)
        {
            delete this;
            return 0;
        }
        return Count;
    }

    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        return (int)G_HandleFail;
    }

    int DACOM_API QueryHandle(void* Handle, const char* Iid, void** Out) override
    {
        if (Handle == nullptr || Handle == (void*)G_HandleFail)
            return -1;
        IDAComponent* Object = static_cast<IDAComponent*>(Handle);
        return Object->QueryInterface(Iid, Out);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex /*InstId*/, void* Handle) override
    {
        if (Handle == nullptr || Handle == (void*)G_HandleFail)
            return 0;
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex InstId, void* /*Handle*/) override
    {
        DropInstance((void*)InstId);
        return 0;
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex /*InstId*/, void* /*Arg*/) override
    {
        return 0;
    }

    // Defined in TriMeshPlugin.cpp, after FTriMeshAnim.
    int DACOM_API QueryMeshInstance(InstanceIndex InstId, void* /*Handle*/, const char* Iid, void** Out) override;

    int DACOM_API UpdateMeshInstances(void* /*InstId*/) override
    {
        return 0;
    }

    int DACOM_API QueryGeometry(void* Handle, int /*Lod*/, void* A, void* B, void* /*C*/, int* Out,
                         void* /*E*/) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        const int QueryMode = (int)((intptr_t)A);
        const unsigned long Flags = (unsigned long)((uintptr_t)B);
        if (QueryGeometryCanWrite(QueryMode, Flags, Out) == 0)
            return 0;
        return 1;
    }

    int DACOM_API GetBounds(void* Handle, float /*Lod*/, float* /*Out*/) override
    {
        if (Handle == nullptr || Handle == (void*)G_HandleFail)
            return 0;
        return 1;
    }

    int DACOM_API GetCentroid(void* Handle, float /*Lod*/, void* /*Out*/) override
    {
        if (Handle == nullptr || Handle == (void*)G_HandleFail)
            return 0;
        return 1;
    }

    // As SphereMesh LAB_06c29bc0, whose FUN_06c2aef0 always fails: 0 either way.
    int DACOM_API SplitByPlane(void* Handle, float* /*A*/, void* /*B*/, void** /*C*/, void** /*D*/, void* /*E*/,
                         void* /*F*/) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        return 0;
    }

    // FUN_06c21a00 (TriMesh table 06c36114; SphereMesh overrides it). Defined after
    // FTriMeshAnim.
    int DACOM_API BindMeshInstance(InstanceIndex InstId, void* Handle) override;
};
