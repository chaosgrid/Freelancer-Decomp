// The base class of the g_TriMesh and g_SphereMesh render plugins: the IRenderComponent plumbing, the
// instance map with its last-hit cache and the tick helpers.
//
// Methods that touch CTriMeshAnim are defined in TriMesh.cpp; CSphereMeshPlugin
// derives from this class too.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#pragma once

#include "RendCompInternal.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>

static int IrcHandleOk(void* handle)
{
    if (handle == nullptr || handle == (void*)HANDLE_FAIL)
        return 0;
    return 1;
}

// LAB_06c215a0's QueryGeometry test: the mode is argument A, the flags B, the out pointer D.
static int QueryGeometryCanWrite(int queryMode, unsigned long flags, void* out)
{
    if (queryMode != 0 && queryMode != 2 && queryMode != 3)
        return 0;
    if ((flags & 0xFFF) != 3)
        return 0;
    if ((flags & 0x4000) == 0)
        return 0;
    if (out == nullptr)
        return 0;
    return 1;
}

class CTriMeshAnim;

class CRenderPlugin : public IRenderComponent
{
private:
    unsigned long m_RefCount;

protected:
    std::map<long, CTriMeshAnim*> m_InstanceMap;   // retail: std::map<long,...>, signed keys
    void* m_LastHitKey;
    CTriMeshAnim* m_LastHitAnim;
    unsigned char m_LastHit;
    unsigned long m_LookupCount;
    unsigned long m_HitCount;

public:
    CRenderPlugin()
        : m_RefCount(1)
        , m_LastHitKey(nullptr)
        , m_LastHitAnim(nullptr)
        , m_LastHit(0)
        , m_LookupCount(0)
        , m_HitCount(0)
    {
    }

    virtual ~CRenderPlugin();

    CTriMeshAnim* FindInstance(void* instID);
    void ClearLastHit(void* instID);
    void DropInstance(void* instID);
    void TickInstance(void* instID, void* arg);
    void TickAllInstances(void* arg);
    void DestroyInstanceMap();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (std::strcmp(iid, Iids::g_RenderComponent) != 0)
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        IRenderComponent* interfaceObject = static_cast<IRenderComponent*>(this);
        interfaceObject->AddRef();
        *out = interfaceObject;
        return GR_OK;
    }

    unsigned long DACOM_API AddRef() override
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    unsigned long DACOM_API Release() override
    {
        if (m_RefCount != 0)
            m_RefCount -= 1;
        const unsigned long count = m_RefCount;
        if (count == 0)
        {
            delete this;
            return 0;
        }
        return count;
    }

    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        return (int)HANDLE_FAIL;
    }

    int DACOM_API QueryHandle(void* handle, const char* iid, void** out) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return -1;
        IDAComponent* object = static_cast<IDAComponent*>(handle);
        return object->QueryInterface(iid, out);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex /*InstId*/, void* handle) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex instID, void* /*Handle*/) override
    {
        DropInstance((void*)instID);
        return 0;
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex /*InstId*/, void* /*Arg*/) override
    {
        return 0;
    }

    // Defined in TriMesh.cpp, after CTriMeshAnim.
    int DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*Handle*/, const char* iid, void** out) override;

    int DACOM_API UpdateMeshInstances(void* /*InstId*/) override
    {
        return 0;
    }

    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* a, void* b, void* /*C*/, int* out,
                         void* /*E*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        const int queryMode = (int)((intptr_t)a);
        const unsigned long flags = (unsigned long)((uintptr_t)b);
        if (QueryGeometryCanWrite(queryMode, flags, out) == 0)
            return 0;
        return 1;
    }

    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* /*Out*/) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* /*Out*/) override
    {
        if (handle == nullptr || handle == (void*)HANDLE_FAIL)
            return 0;
        return 1;
    }

    // As g_SphereMesh LAB_06c29bc0, whose FUN_06c2aef0 always fails: 0 either way.
    int DACOM_API SplitByPlane(void* handle, float* /*A*/, void* /*B*/, void** /*C*/, void** /*D*/, void* /*E*/,
                         void* /*F*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        return 0;
    }

    // FUN_06c21a00 (g_TriMesh table 06c36114; g_SphereMesh overrides it). Defined after
    // CTriMeshAnim.
    int DACOM_API BindMeshInstance(InstanceIndex instID, void* handle) override;
};
