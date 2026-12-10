// The client ICliObj companions and their factory: the member functions of the typed Cli* classes
// that give each solar, ship, asteroid, equipment item, projectile and munition its client-side
// state. The material cache they load their meshes and materials through is in
// Graphics/MaterialLib.cpp, their LOD ranges in Graphics/ArchLod.cpp.
//
// The classes and the type-to-class table are declared in CliArch.h.
//
// Retail: freelancer.exe, Client\cmn\CliArch.cpp.

#include "CliArch.h"

#include "Common/EquipDesc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Common/Graphics/VisEffectArch.h"

#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <windows.h>

// The turn-angle clamp of the camera block of a ship archetype's ini loader
// (CCliShipArchetype::Read below; the third-person camera reads the block back). The three turn
// angles are clamped to [0, 90] degrees and then converted to radians.
// Helpers local to this file.
namespace
{
    const float MIN_TURN_ANGLE_DEGREES = 0.0f;
    const float MAX_TURN_ANGLE_DEGREES = 90.0f;
    const float DEGREES_TO_RADIANS = 0.01745329238474369f;

    float ShipCameraClampTurnAngle(float degrees)
    {
        // Only a strictly negative value clamps to 0 and only a greater one to 90; as in the
        // original, a NaN passes both tests, so a NaN turn angle in the ini stays NaN all the way
        // into the camera.
        if (degrees < MIN_TURN_ANGLE_DEGREES)
            return MIN_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS;
        if (degrees > MAX_TURN_ANGLE_DEGREES)
            return MAX_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS;
        return degrees * DEGREES_TO_RADIANS;
    }
} // namespace

namespace Archetype
{
    // Types and helpers local to this file.
    namespace
    {
        // CliVc6Vector is declared in CliVc6Vector.h, CliMaterialPathPair in MaterialLib.h.

        // m_StateFlags bits, kept by BuildMaterialCache, RealizeMaterials, ReleaseResources,
        // LoadHitEffects, ReleaseHitEffects and Load.
        enum CliObjStateFlags : unsigned char
        {
            CLI_OBJ_FLAG_CACHE_BUILT = 0x01,
            CLI_OBJ_FLAG_MATERIALS_REALIZED = 0x02,
            CLI_OBJ_FLAG_ENGINE_SIDE = 0x04,
            CLI_OBJ_FLAG_HIT_EFFECTS_LOADED = 0x08,
            CLI_OBJ_FLAG_LOD_PICK_DONE = 0x10,
        };

        CCliShipArchetype* AsCliShip(ICliObj* companion)
        {
            return static_cast<CCliShipArchetype*>(companion);
        }

        CCliSolarArchetype* AsCliSolar(ICliObj* companion)
        {
            return static_cast<CCliSolarArchetype*>(companion);
        }

        // The per-mesh body HookUpEngineMaterials runs on the archetype or on each child: for
        // every LOD level from the last down, select it and hook up its materials through
        // IMatHookUp (no null test on the hook).
        void HookUpMeshMaterials(ArchetypeIndex handle)
        {
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(handle, &lodCount);
            for (int index = 0; index < lodCount; ++index)
            {
                DALib::g_Renderer->SetArchetypeLOD(handle, lodCount - index - 1);

                void* matHook = nullptr;
                Genresult const qi = DALib::g_Engine->QueryEngineComponent(
                    (int)handle,
                    Iids::g_MatHookUp, &matHook);
                if (qi >= 0)
                {
                    IMatHookUp* const hook = static_cast<IMatHookUp*>(matHook);
                    hook->HookUpMaterials();
                    hook->Release();
                }
            }
        }

        // A compound archetype runs the per-mesh body on each child; any other archetype on
        // itself. No test of the argument or of the DALib globals.
        // Retail: 0x00425330
        void HookUpEngineMaterials(long engineIndex)
        {
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle) != 0)
            {
                DALib::g_Engine->EnumerateArchetypeChildren(
                    handle,
                    [](ArchetypeIndex parent, ArchetypeIndex childHandle, int zero, void* ctx) -> int {
                        (void)parent;
                        (void)zero;
                        (void)ctx;
                        HookUpMeshMaterials(childHandle);
                        return 1;
                    },
                    nullptr);
                return;
            }
            HookUpMeshMaterials(handle);
        }

        // The EffectArch registry the distance records and CCliMunitionArchetype share: the
        // lookup ::FindEffectArch and ::EffectArch::AddRef / ::EffectArch::Release live with the
        // registry in VisEffectArch.cpp.
    } // namespace

    // Random pick from live EffectArch* vector.
    // Retail: 0x00555810
    EffectArch* CliDistanceRecord::Activate()
    {
        if (m_LiveBegin == nullptr)
            return nullptr;

        int count = (int)(m_LiveEnd - m_LiveBegin);
        if (count == 0)
            return nullptr;

        // Signed divide by 0x8000. rand() is at most 0x7fff, so the index is always below
        // count; as in the original there is no clamp.
        int raw = rand() * count;
        int pick = (raw + ((raw >> 31) & 0x7fff)) >> 15;
        return m_LiveBegin[pick];
    }

    // Also run at the start of Apply.
    // Retail: 0x005559c0
    void CliDistanceRecord::ClearLiveEffects()
    {
        // A null live begin is an empty range.
        if (m_LiveBegin == nullptr)
            return;
        EffectArch** it = m_LiveBegin;
        EffectArch** end = m_LiveEnd;
        while (it != end)
        {
            (*it)->Release();
            it += 1;
        }
        m_LiveEnd = m_LiveBegin;
    }

    // Rebuild the live list from the effect id keys (EffectArch::AddRef does not read arg).
    // Retail: 0x00555860
    void CliDistanceRecord::Apply(unsigned arg)
    {
        ClearLiveEffects();

        int idCount = 0;
        if (m_EffectIDBegin != nullptr && m_EffectIDEnd != nullptr)
            idCount = (int)(m_EffectIDEnd - m_EffectIDBegin);

        int capacity = 0;
        if (m_LiveBegin != nullptr && m_LiveCap != nullptr)
            capacity = (int)(m_LiveCap - m_LiveBegin);

        if (capacity < idCount)
        {
            int newCap = idCount;
            if (newCap < 0)
                newCap = 0;
            EffectArch** newBuf = nullptr;
            if (newCap > 0)
                newBuf = new EffectArch*[(unsigned)newCap];

            // After ClearLiveEffects the live range is empty, so the old buffer is freed
            // without a copy.
            delete[] m_LiveBegin;
            m_LiveBegin = newBuf;
            m_LiveEnd = newBuf;
            m_LiveCap = newBuf != nullptr ? newBuf + newCap : nullptr;
        }

        unsigned* idIt = m_EffectIDBegin;
        unsigned* idEnd = m_EffectIDEnd;
        while (idIt != idEnd)
        {
            // The reserve above guarantees room for every id, so the plain store never
            // outgrows the buffer.
            EffectArch* arch = FindEffectArch(idIt);
            if (arch != nullptr)
            {
                arch->AddRef(arg);
                *m_LiveEnd = arch;
                m_LiveEnd += 1;
            }
            idIt += 1;
        }
    }

    // Retail: 0x004068d0
    CCliObjArchetype::CCliObjArchetype()
        : m_LODHead(nullptr)
        , m_DistanceRender(-1.0f)
        , m_LODPick(-1.0f)
        , m_BoundRoot(nullptr)
        , m_RefCount(0)
        , m_PendingLoad(nullptr)
        , m_StateFlags(0)
    {
        memset(&m_MaterialPaths, 0, sizeof(m_MaterialPaths));
        memset(&m_ResolvedEntries, 0, sizeof(m_ResolvedEntries));
        memset(&m_DistanceRecords, 0, sizeof(m_DistanceRecords));
        m_EnvmapMaterial.Clear();
    }

    // Helpers local to this file.
    namespace
    {
        // Free VC6 vector buffer at header (cookie + begin/end/cap): delete begin, zero ptrs.
        // Retail: 0x004de730
        template <typename T>
        void DestroyVc6Buffer(CliVc6Vector<T>* vec)
        {
            if (vec == nullptr)
                return;
            delete[] vec->Begin;
            vec->Begin = nullptr;
            vec->End = nullptr;
            vec->Capacity = nullptr;
        }
    } // namespace

    void CliDistanceRecord::FreeBuffers()
    {
        delete[] m_EffectIDBegin;
        m_EffectIDBegin = nullptr;
        m_EffectIDEnd = nullptr;
        m_EffectIDCap = nullptr;
        delete[] m_LiveBegin;
        m_LiveBegin = nullptr;
        m_LiveEnd = nullptr;
        m_LiveCap = nullptr;
    }

    void CCliObjArchetype::FreeVectorBuffers()
    {
        if (m_DistanceRecords.Begin != nullptr)
        {
            CliDistanceRecord* it = m_DistanceRecords.Begin;
            CliDistanceRecord* end = m_DistanceRecords.End;
            while (it != end)
            {
                // Only the buffers are freed; ReleaseHitEffects releases the live EffectArch
                // references.
                it->FreeBuffers();
                it += 1;
            }
            delete[] m_DistanceRecords.Begin;
            m_DistanceRecords.Begin = nullptr;
            m_DistanceRecords.End = nullptr;
            m_DistanceRecords.Capacity = nullptr;
        }

        DestroyVc6Buffer(&m_ResolvedEntries);
        DestroyVc6Buffer(&m_MaterialPaths);
    }

    // Free the live then the effect id buffers of one distance record.
    // Retail: 0x00407000
    void CliDistanceRecord::DestroyBuffers()
    {
        delete[] m_LiveBegin;
        m_LiveBegin = nullptr;
        m_LiveEnd = nullptr;
        m_LiveCap = nullptr;
        delete[] m_EffectIDBegin;
        m_EffectIDBegin = nullptr;
        m_EffectIDEnd = nullptr;
        m_EffectIDCap = nullptr;
    }

    // Helpers local to this file.
    namespace
    {
        // VC6 vector<POD>::operator= (for pointers, unsigned and the 8-byte path pairs): only a
        // self test; a count within the capacity reuses the buffer, otherwise it is freed and
        // reallocated to exactly the count.
        template <typename T>
        void AssignVc6Vector(CliVc6Vector<T>* dst, CliVc6Vector<T> const* src)
        {
            if (dst == src)
                return;

            unsigned srcCount = 0;
            if (src->Begin != nullptr && src->End != nullptr)
                srcCount = static_cast<unsigned>(src->End - src->Begin);

            unsigned dstCap = 0;
            if (dst->Begin != nullptr && dst->Capacity != nullptr)
                dstCap = static_cast<unsigned>(dst->Capacity - dst->Begin);

            if (dstCap < srcCount)
            {
                delete[] dst->Begin;
                T* newBuf = nullptr;
                if (srcCount > 0)
                    newBuf = new T[srcCount];
                dst->Begin = newBuf;
                dst->End = newBuf;
                dst->Capacity = newBuf != nullptr ? newBuf + srcCount : nullptr;
            }

            unsigned index = 0;
            while (index < srcCount)
            {
                dst->Begin[index] = src->Begin[index];
                index += 1;
            }
            if (dst->Begin != nullptr)
                dst->End = dst->Begin + srcCount;
            else
                dst->End = nullptr;
        }
    } // namespace

    // Copy-construct a distance record in raw storage: threshold, both
    // cookies, and each vector with a buffer of exactly its size (allocated even for n == 0),
    // end = cap = begin + n.
    // Retail: 0x0040dfa0
    void CliDistanceRecord::CopyConstruct(CliDistanceRecord* dst, CliDistanceRecord const* src)
    {
        dst->DistanceThreshold = src->DistanceThreshold;
        dst->m_EffectIDCookie = src->m_EffectIDCookie;
        unsigned idCount = 0;
        if (src->m_EffectIDBegin != nullptr)
            idCount = (unsigned)(src->m_EffectIDEnd - src->m_EffectIDBegin);
        unsigned* ids = new unsigned[idCount];
        unsigned j = 0;
        while (j < idCount)
        {
            ids[j] = src->m_EffectIDBegin[j];
            j += 1;
        }
        dst->m_EffectIDBegin = ids;
        dst->m_EffectIDEnd = ids + idCount;
        dst->m_EffectIDCap = ids + idCount;

        dst->m_LiveCookie = src->m_LiveCookie;
        unsigned liveCount = 0;
        if (src->m_LiveBegin != nullptr)
            liveCount = (unsigned)(src->m_LiveEnd - src->m_LiveBegin);
        EffectArch** live = new EffectArch*[liveCount];
        j = 0;
        while (j < liveCount)
        {
            live[j] = src->m_LiveBegin[j];
            j += 1;
        }
        dst->m_LiveBegin = live;
        dst->m_LiveEnd = live + liveCount;
        dst->m_LiveCap = live + liveCount;
    }

    // The distance record operator=: threshold; the id vector (skipped only on
    // self-assignment); then the live vector. Cookies are not copied.
    // Retail: 0x0040e0a0
    void CliDistanceRecord::Assign(CliDistanceRecord const* src)
    {
        CliDistanceRecord* mutableSrc = const_cast<CliDistanceRecord*>(src);
        DistanceThreshold = src->DistanceThreshold;
        if (this != src)
            AssignVc6Vector(GetEffectIDVector(), mutableSrc->GetEffectIDVector());
        AssignVc6Vector(GetLiveVector(), mutableSrc->GetLiveVector());
    }

    // Helpers local to this file.
    namespace
    {
        // vector<distance record>::operator=. Self test only. Source count
        //  <= size:     assign over the first n (Assign), destroy the tail (DestroyBuffers),
        //               end = begin + n;
        //  <= capacity: assign over the existing size, copy-construct the rest (CopyConstruct),
        //               end = begin + n;
        //  else:        destroy all (DestroyBuffers), free, allocate exactly n, copy-construct
        //               each, end = cap = begin + n.
        // Retail: 0x0040d4b0
        void AssignDistanceRecords(CliVc6Vector<CliDistanceRecord>* dst,
                                   CliVc6Vector<CliDistanceRecord> const* src)
        {
            if (dst == src)
                return;

            unsigned srcCount = 0;
            if (src->Begin != nullptr)
                srcCount = (unsigned)(src->End - src->Begin);
            unsigned dstSize = 0;
            if (dst->Begin != nullptr)
                dstSize = (unsigned)(dst->End - dst->Begin);

            if (srcCount <= dstSize)
            {
                unsigned index = 0;
                while (index < srcCount)
                {
                    dst->Begin[index].Assign(&src->Begin[index]);
                    index += 1;
                }
                CliDistanceRecord* it = dst->Begin + srcCount;
                while (it != dst->End)
                {
                    it->DestroyBuffers();
                    it += 1;
                }
                dst->End = dst->Begin + srcCount;
                return;
            }

            unsigned dstCap = 0;
            if (dst->Begin != nullptr)
                dstCap = (unsigned)(dst->Capacity - dst->Begin);

            if (srcCount <= dstCap)
            {
                unsigned index = 0;
                while (index < dstSize)
                {
                    dst->Begin[index].Assign(&src->Begin[index]);
                    index += 1;
                }
                while (index < srcCount)
                {
                    CliDistanceRecord::CopyConstruct(&dst->Begin[index], &src->Begin[index]);
                    index += 1;
                }
                dst->End = dst->Begin + srcCount;
                return;
            }

            CliDistanceRecord* it = dst->Begin;
            while (it != dst->End)
            {
                it->DestroyBuffers();
                it += 1;
            }
            delete[] dst->Begin;
            CliDistanceRecord* buf = new CliDistanceRecord[srcCount];
            unsigned index = 0;
            while (index < srcCount)
            {
                CliDistanceRecord::CopyConstruct(&buf[index], &src->Begin[index]);
                index += 1;
            }
            dst->Begin = buf;
            dst->End = buf + srcCount;
            dst->Capacity = buf + srcCount;
        }
    } // namespace (reopened below): PushMaterialPathPair has a caller outside this file

        // Insert-at-end for a material path list. The buffer comes from new[]; a caller that
        // owns the list frees Begin with delete[].
        // Retail: 0x0040d830
        void PushMaterialPathPair(CliVc6Vector<CliMaterialPathPair>* vec, char const* path,
                                  unsigned arg)
        {
            if (vec == nullptr)
                return;

            unsigned count = 0;
            if (vec->Begin != nullptr && vec->End != nullptr)
                count = (unsigned)(vec->End - vec->Begin);
            unsigned cap = 0;
            if (vec->Begin != nullptr && vec->Capacity != nullptr)
                cap = (unsigned)(vec->Capacity - vec->Begin);

            if (count + 1 > cap)
            {
                unsigned grow = 1;
                if (vec->Begin != nullptr && count >= 1)
                    grow = count;
                unsigned newCap = count + grow;
                if (newCap < count + 1)
                    newCap = count + 1;
                CliMaterialPathPair* newBuf = new CliMaterialPathPair[newCap];
                unsigned index = 0;
                while (index < count)
                {
                    newBuf[index] = vec->Begin[index];
                    index += 1;
                }
                delete[] vec->Begin;
                vec->Begin = newBuf;
                vec->End = newBuf + count;
                vec->Capacity = newBuf + newCap;
            }

            vec->End->Path = path;
            vec->End->LibraryID = arg;
            vec->End += 1;
        }

    // Helpers local to this file.
    namespace
    {
        // Appends one empty distance record and returns it.
        // Retail: 0x0040daa0
        CliDistanceRecord* PushEmptyDistanceRecord(CliVc6Vector<CliDistanceRecord>* vec)
        {
            if (vec == nullptr)
                return nullptr;

            unsigned count = 0;
            if (vec->Begin != nullptr && vec->End != nullptr)
                count = (unsigned)(vec->End - vec->Begin);
            unsigned cap = 0;
            if (vec->Begin != nullptr && vec->Capacity != nullptr)
                cap = (unsigned)(vec->Capacity - vec->Begin);

            if (count + 1 > cap)
            {
                unsigned grow = 1;
                if (vec->Begin != nullptr && count >= 1)
                    grow = count;
                unsigned newCap = count + grow;
                if (newCap < count + 1)
                    newCap = count + 1;
                CliDistanceRecord* newBuf = new CliDistanceRecord[newCap];
                memset(newBuf, 0, sizeof(CliDistanceRecord) * newCap);
                unsigned index = 0;
                while (index < count)
                {
                    newBuf[index] = vec->Begin[index];
                    index += 1;
                }
                delete[] vec->Begin;
                vec->Begin = newBuf;
                vec->End = newBuf + count;
                vec->Capacity = newBuf + newCap;
            }

            memset(vec->End, 0, sizeof(CliDistanceRecord));
            CliDistanceRecord* added = vec->End;
            vec->End += 1;
            return added;
        }

        // A copy of the LOD list from head on, node by node; null for an empty list.
        FLODNode* CloneLODList(FLODNode const* head)
        {
            FLODNode* first = nullptr;
            FLODNode** tail = &first;
            for (FLODNode const* node = head; node != nullptr; node = node->Next)
            {
                FLODNode* copy = new FLODNode(*node);
                copy->Next = nullptr;
                *tail = copy;
                tail = &copy->Next;
            }
            return first;
        }
    } // namespace

    void CliDistanceRecord::PushEffectID(CliDistanceRecord* record, unsigned effectID)
    {
        if (record == nullptr)
            return;

        unsigned count = 0;
        if (record->m_EffectIDBegin != nullptr && record->m_EffectIDEnd != nullptr)
            count = (unsigned)(record->m_EffectIDEnd - record->m_EffectIDBegin);
        unsigned cap = 0;
        if (record->m_EffectIDBegin != nullptr && record->m_EffectIDCap != nullptr)
            cap = (unsigned)(record->m_EffectIDCap - record->m_EffectIDBegin);

        if (count + 1 > cap)
        {
            unsigned newCap = (count == 0) ? 1u : (count * 2);
            unsigned* newBuf = new unsigned[newCap];
            unsigned index = 0;
            while (index < count)
            {
                newBuf[index] = record->m_EffectIDBegin[index];
                index += 1;
            }
            delete[] record->m_EffectIDBegin;
            record->m_EffectIDBegin = newBuf;
            record->m_EffectIDEnd = newBuf + count;
            record->m_EffectIDCap = newBuf + newCap;
        }

        *record->m_EffectIDEnd = effectID;
        record->m_EffectIDEnd += 1;
    }

    // Retail: 0x00406b80
    CCliObjArchetype::~CCliObjArchetype()
    {
        // The LOD list first, then the vectors.
        FreeLODList(m_LODHead);
        m_LODHead = nullptr;
        FreeVectorBuffers();
    }

    void CCliObjArchetype::AddRef()
    {
        m_RefCount += 1;
    }

    // Retail: 0x00406b60
    void CCliObjArchetype::Release()
    {
        // At zero references, ReleaseResources and then the companion is deleted.
        m_RefCount -= 1;
        if (m_RefCount == 0)
        {
            ReleaseResources();
            delete this;
        }
    }

    // Retail: 0x00406dc0
    bool CCliObjArchetype::Read(INIReader* reader)
    {
        // As in the original, reader is not tested for null.
        if (reader->IsValue("material_library"))
        {
            int libID = -1;
            if (!reader->IsValueEmpty(2))
                libID = reader->GetValueInt(2);
            char const* path = StringAlloc(reader->GetValueString(), true);
            PushMaterialPathPair(&m_MaterialPaths, path, (unsigned)libID);
            return true;
        }

        if (ReadLODValue(reader, &m_LODHead))
            return true;

        if (reader->IsValue("distance_render"))
        {
            m_DistanceRender = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("envmap_material"))
        {
            m_EnvmapMaterial.Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (!reader->IsValue("surface_hit_effects"))
            return false;

        float threshold = reader->GetValueFloat(0);
        CliDistanceRecord* added = PushEmptyDistanceRecord(&m_DistanceRecords);
        if (added == nullptr)
            return true;

        added->DistanceThreshold = threshold;
        unsigned valueIndex = 1;
        while (!reader->IsValueEmpty(valueIndex))
        {
            unsigned effectID = CreateID(reader->GetValueString(valueIndex));
            CliDistanceRecord::PushEffectID(added, effectID);
            valueIndex += 1;
        }
        return true;

    }

    // Retail: 0x00407030
    void CCliObjArchetype::ReadLODSection(INIReader* reader)
    {
        // A straight forward to ApplyLODSection, no test of reader.
        ApplyLODSection(&m_LODHead, reader);
    }

    // Base redefine: deep-copy LOD + m_DistanceRender, then m_LODPick.
    // As in the original, m_LODPick is left untouched while m_BoundRoot is not loaded.
    // Retail: 0x00407050
    void CCliObjArchetype::Redefine(ICliObj* donor)
    {
        // As in the original, donor is not tested for null.
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        if (src->m_DistanceRender != m_DistanceRender)
            m_DistanceRender = src->m_DistanceRender;

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        // Keeps a stale m_LODPick while m_BoundRoot is not loaded (m_BoundRoot is not
        // null-tested).
        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);
        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, nullptr, solarOrShip);
    }

    void CCliObjArchetype::Bind(CRootArchetype* record)
    {
        m_BoundRoot = record;
    }

    // Retail: 0x00406d10
    void CCliObjArchetype::FreeResources()
    {
        ReleaseResources();
    }

    // Retail: 0x004086c0
    void CCliObjArchetype::AssignRootMembers(CCliObjArchetype const* src)
    {
        // Each companion owns its LOD list, which its destructor frees: the donor's list is
        // copied node by node and the own list it replaces is freed.
        if (m_LODHead != src->m_LODHead)
        {
            FreeLODList(m_LODHead);
            m_LODHead = CloneLODList(src->m_LODHead);
        }
        m_DistanceRender = src->m_DistanceRender;
        m_LODPick = src->m_LODPick;
        m_EnvmapMaterial.Value = src->m_EnvmapMaterial.Value;
        m_BoundRoot = src->m_BoundRoot;
        m_RefCount = src->m_RefCount;
        m_PendingLoad = src->m_PendingLoad;

        AssignVc6Vector(&m_MaterialPaths, &src->m_MaterialPaths);
        AssignVc6Vector(&m_ResolvedEntries, &src->m_ResolvedEntries);
        AssignDistanceRecords(&m_DistanceRecords, &src->m_DistanceRecords);

        m_StateFlags = src->m_StateFlags;
    }

    // Inherit for CCliObjArchetype and CCliEQShieldArchetype.
    // Retail: 0x00406970
    void CCliObjArchetype::Inherit(ICliObj* donor)
    {
        // As in the original, donor is not tested for null.
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);
        int savedRef = m_RefCount;

        // AssignRootMembers copies the donor's LOD list; CopyLODChain then frees the copy and
        // leaves the list empty.
        AssignRootMembers(src);

        m_RefCount = savedRef;

        CopyLODChain(&m_LODHead, src->m_LODHead);
        m_DistanceRender = src->m_DistanceRender;
        m_LODPick = src->m_LODPick;
    }

    // Recompute cached m_LODPick; stale value kept when archetype not loaded.
    // Retail: 0x00406c50
    void CCliObjArchetype::RecomputeLODPick(float const* blendSource)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        // As in the original, m_BoundRoot is not tested for null.
        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, blendSource, solarOrShip);
    }

    // Explicit-parameter overload (no IsLoaded gate).
    // Retail: 0x00406cd0
    void CCliObjArchetype::RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                           bool solarOrShip)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            return;
        }

        m_LODPick = ComputeLODPick(engineIndex, m_LODHead, blendSource, solarOrShip);
    }

    void CCliObjArchetype::PushResolvedEntry(CliMaterialEntry* entry)
    {
        // Append to m_ResolvedEntries with VC6 growth when no slot is free:
        // grow = 1 if empty or size < 2, else grow = size; new_cap = size + grow.
        unsigned count = 0;
        if (m_ResolvedEntries.Begin != nullptr && m_ResolvedEntries.End != nullptr)
            count = (unsigned)(m_ResolvedEntries.End - m_ResolvedEntries.Begin);

        unsigned cap = 0;
        if (m_ResolvedEntries.Begin != nullptr && m_ResolvedEntries.Capacity != nullptr)
            cap = (unsigned)(m_ResolvedEntries.Capacity - m_ResolvedEntries.Begin);

        if (count + 1 > cap)
        {
            unsigned grow = 1;
            if (m_ResolvedEntries.Begin != nullptr && count >= 2)
                grow = count;
            unsigned newCap = count + grow;
            if (newCap < count + 1)
                newCap = count + 1;

            CliMaterialEntry** newBuf = new CliMaterialEntry*[newCap];
            unsigned index = 0;
            while (index < count)
            {
                newBuf[index] = m_ResolvedEntries.Begin[index];
                index += 1;
            }
            delete[] m_ResolvedEntries.Begin;
            m_ResolvedEntries.Begin = newBuf;
            m_ResolvedEntries.End = newBuf + count;
            m_ResolvedEntries.Capacity = newBuf + newCap;
        }

        *m_ResolvedEntries.End = entry;
        m_ResolvedEntries.End += 1;
    }

    // Retail: 0x00407100
    bool CCliObjArchetype::BuildMaterialCache(bool applyNow)
    {
        // applyNow is the original's argument negated: true applies each entry as it resolves
        // and latches CLI_OBJ_FLAG_MATERIALS_REALIZED.
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
            return true;

        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_CACHE_BUILT);

        bool const forceApply = applyNow;

        CliMaterialPathPair* pair = m_MaterialPaths.Begin;
        CliMaterialPathPair* pairEnd = m_MaterialPaths.End;
        if (pair != pairEnd)
        {
            while (pair != pairEnd)
            {
                CliMaterialEntry* entry =
                    ResolveMaterialEntry(pair->Path, forceApply, pair->LibraryID);
                if (entry != nullptr)
                    PushResolvedEntry(entry);
                pair += 1;
            }
        }

        // As in the original, m_BoundRoot is not tested for null.
        char const* archPath = m_BoundRoot->DAArchetype.Value;
        CliMaterialEntry* rootEntry =
            ResolveMaterialEntry(archPath, forceApply, 0xFFFFFFFF);
        if (rootEntry != nullptr)
            PushResolvedEntry(rootEntry);

        if (applyNow)
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);

        return true;
    }

    // Retail: 0x00407320
    void CCliObjArchetype::RealizeMaterials()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_MATERIALS_REALIZED) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);
            CliMaterialEntry** it = m_ResolvedEntries.Begin;
            CliMaterialEntry** end = m_ResolvedEntries.End;
            while (it != end)
            {
                ForceRealizeMaterialEntry(*it);
                it += 1;
            }
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_ENGINE_SIDE) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_ENGINE_SIDE);
            // As in the original, m_BoundRoot is not tested for null.
            if (m_BoundRoot->IsLoaded())
                HookUpEngineMaterials(m_BoundRoot->EngineIndex);
        }
    }

    // Retail: 0x00406d20
    void CCliObjArchetype::ReleaseResources()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
        {
            // The original also handles a non-null m_PendingLoad; nothing ever sets it, so that
            // branch is left out.
            CliMaterialEntry** it = m_ResolvedEntries.Begin;
            while (it != m_ResolvedEntries.End)
            {
                ReleaseMaterialEntrySlot(it);
                it += 1;
            }
            m_ResolvedEntries.End = m_ResolvedEntries.Begin;
            m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_CACHE_BUILT | CLI_OBJ_FLAG_MATERIALS_REALIZED));
        }

        ReleaseHitEffects();
        m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_ENGINE_SIDE | CLI_OBJ_FLAG_LOD_PICK_DONE));
    }

    // Retail: 0x004074f0
    void CCliObjArchetype::LoadHitEffects(unsigned arg)
    {
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
        CliDistanceRecord* it = m_DistanceRecords.Begin;
        CliDistanceRecord* end = m_DistanceRecords.End;
        while (it != end)
        {
            it->Apply(arg);
            it += 1;
        }
    }

    // Retail: 0x00407530
    void CCliObjArchetype::ReleaseHitEffects()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            return;

        CliDistanceRecord* it = m_DistanceRecords.Begin;
        CliDistanceRecord* end = m_DistanceRecords.End;
        while (it != end)
        {
            it->ClearLiveEffects();
            it += 1;
        }
        m_StateFlags = (unsigned char)(m_StateFlags & ~CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
    }

    // Helpers local to this file.
    namespace
    {
        // The body PickDistanceRecord (m_DistanceRecords) and PickShieldHitEffect
        // (m_ShieldHitEffects) share: null begin or empty list -> null; the first record whose
        // threshold is above distance (strictly, ordered) selects the record before it, or null
        // when it is the first; no such record -> the last.
        EffectArch* PickRecordByDistance(CliVc6Vector<CliDistanceRecord> const* records, float distance)
        {
            if (records->Begin == nullptr)
                return nullptr;

            int count = (int)(records->End - records->Begin);
            if (count == 0)
                return nullptr;

            int index = 0;
            CliDistanceRecord* it = records->Begin;
            while (index < count)
            {
                if (distance < it->DistanceThreshold)
                {
                    if (index == 0)
                        return nullptr;
                    return (it - 1)->Activate();
                }
                index += 1;
                it += 1;
            }

            return (records->End - 1)->Activate();
        }
    } // namespace

    // Retail: 0x00407450
    EffectArch* CCliObjArchetype::PickDistanceRecord(float distance)
    {
        return PickRecordByDistance(&m_DistanceRecords, distance);
    }

    // Retail: 0x00409f10
    EffectArch* CCliShieldGeneratorArchetype::PickShieldHitEffect(float distance)
    {
        return PickRecordByDistance(&m_ShieldHitEffects, distance);
    }

    // Retail: 0x00407380
    unsigned long CCliObjArchetype::Load(int loadMode)
    {
        // The base does not read loadMode (CCliMunitionArchetype's override does).
        (void)loadMode;

        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) == 0)
        {
            if (BuildMaterialCache(true))
                RealizeMaterials();
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            LoadHitEffects(0);

        if ((m_StateFlags & CLI_OBJ_FLAG_LOD_PICK_DONE) != 0)
            return 1;

        // As in the original, m_BoundRoot is not tested for null.
        if (!m_BoundRoot->IsLoaded())
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        if (!m_BoundRoot->IsLoaded())
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = false;
        if (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR)
            solarOrShip = true;

        if (m_LODHead == nullptr)
        {
            m_LODPick = -1.0f;
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, nullptr, solarOrShip);
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
        return 1;
    }

    CCliShipArchetype::CCliShipArchetype()
        : CameraOffsetX(0.0f)
        , CameraOffsetY(0.0f)
    {
        BayDoorsOpenSnd.Clear();
        BayDoorsCloseSnd.Clear();
        CockpitINI.Clear();
        PilotMesh.Clear();
        CamAngularAccel = 0.07f;
        CamAngularSlerp = 0.04f;
        CamHorizontalTurnAngle = 0.2f;
        CamVerticalTurnUpAngle = 0.2f;
        CamVerticalTurnDownAngle = 0.2f;
        CamTurnLookAhead = 0.5f;
    }

    // The three turn angles go through ShipCameraClampTurnAngle (above): below 0.0 -> 0.0,
    // above 90.0 -> 90.0, NaN kept, then converted to radians.
    // Retail: 0x00407560
    bool CCliShipArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("bay_doors_open_snd"))
        {
            BayDoorsOpenSnd.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("bay_doors_close_snd"))
        {
            BayDoorsCloseSnd.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cockpit"))
        {
            CockpitINI.Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (reader->IsValue("pilot_mesh"))
        {
            PilotMesh.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("camera_offset"))
        {
            CameraOffsetX = reader->GetValueFloat(0);
            CameraOffsetY = reader->GetValueFloat(1);
            return true;
        }

        if (reader->IsValue("camera_angular_slerp_multiplier"))
        {
            CamAngularSlerp = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_angular_acceleration"))
        {
            CamAngularAccel = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_horizontal_turn_angle"))
        {
            CamHorizontalTurnAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_up_angle"))
        {
            CamVerticalTurnUpAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_down_angle"))
        {
            CamVerticalTurnDownAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_turn_look_ahead_slerp_amount"))
        {
            CamTurnLookAhead = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Retail: 0x00407830
    void CCliShipArchetype::Redefine(ICliObj* donor)
    {
        // The base redefine, then the ship camera and id fields.
        CCliObjArchetype::Redefine(donor);

        CCliShipArchetype* src = AsCliShip(donor);
        if (src->BayDoorsOpenSnd.ID != BayDoorsOpenSnd.ID)
            BayDoorsOpenSnd.ID = src->BayDoorsOpenSnd.ID;
        if (src->BayDoorsCloseSnd.ID != BayDoorsCloseSnd.ID)
            BayDoorsCloseSnd.ID = src->BayDoorsCloseSnd.ID;
        if (src->CamAngularSlerp != CamAngularSlerp)
            CamAngularSlerp = src->CamAngularSlerp;
        if (src->CamAngularAccel != CamAngularAccel)
            CamAngularAccel = src->CamAngularAccel;
        if (src->CamHorizontalTurnAngle != CamHorizontalTurnAngle)
            CamHorizontalTurnAngle = src->CamHorizontalTurnAngle;
        if (src->CamVerticalTurnUpAngle != CamVerticalTurnUpAngle)
            CamVerticalTurnUpAngle = src->CamVerticalTurnUpAngle;
        if (src->CamVerticalTurnDownAngle != CamVerticalTurnDownAngle)
            CamVerticalTurnDownAngle = src->CamVerticalTurnDownAngle;
        if (src->CamTurnLookAhead != CamTurnLookAhead)
            CamTurnLookAhead = src->CamTurnLookAhead;
        if (src->CameraOffsetX != CameraOffsetX || src->CameraOffsetY != CameraOffsetY)
        {
            CameraOffsetX = src->CameraOffsetX;
            CameraOffsetY = src->CameraOffsetY;
        }
    }

    // The root members are assigned (the LOD list as a copy of the donor's); then
    // BayDoorsOpenSnd..CamTurnLookAhead are copied, with m_RefCount kept. The
    // original also copies the unused field before BayDoorsOpenSnd that this class leaves out.
    // Retail: 0x00407990
    void CCliShipArchetype::Inherit(ICliObj* donor)
    {
        CCliShipArchetype* donorShip = AsCliShip(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorShip);

        BayDoorsOpenSnd.ID = donorShip->BayDoorsOpenSnd.ID;
        BayDoorsCloseSnd.ID = donorShip->BayDoorsCloseSnd.ID;
        CockpitINI.Value = donorShip->CockpitINI.Value;
        PilotMesh.ID = donorShip->PilotMesh.ID;
        CameraOffsetX = donorShip->CameraOffsetX;
        CameraOffsetY = donorShip->CameraOffsetY;
        CamAngularAccel = donorShip->CamAngularAccel;
        CamAngularSlerp = donorShip->CamAngularSlerp;
        CamHorizontalTurnAngle = donorShip->CamHorizontalTurnAngle;
        CamVerticalTurnUpAngle = donorShip->CamVerticalTurnUpAngle;
        CamVerticalTurnDownAngle = donorShip->CamVerticalTurnDownAngle;
        CamTurnLookAhead = donorShip->CamTurnLookAhead;

        m_RefCount = savedRef;
    }

    CCliSolarArchetype::CCliSolarArchetype()
        : m_ShapeNameLen(0)
        , m_IDsInfo(0)
        , m_AnimatedTextures(0)
    {
        m_OpenSound.Clear();
        m_CloseSound.Clear();
        memset(m_ShapeNameText, 0, sizeof(m_ShapeNameText));

        char const* src = "DEFAULT_TEXTURE";
        unsigned len = 0;
        while (src[len] != '\0')
            len += 1;
        if (len > 0x1F)
            len = 0x1F;
        memcpy(m_ShapeNameText, src, len);
        m_ShapeNameText[len] = '\0';
        m_ShapeNameLen = len;
    }

    // Retail: 0x00407bd0
    bool CCliSolarArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("shape_name"))
        {
            char const* text = reader->GetValueString();
            if (text == nullptr)
            {
                m_ShapeNameLen = 0;
                m_ShapeNameText[0] = '\0';
                return true;
            }

            unsigned len = 0;
            while (text[len] != '\0' && len < 0x1F)
                len += 1;
            memcpy(m_ShapeNameText, text, len);
            m_ShapeNameText[len] = '\0';
            m_ShapeNameLen = len;
            return true;
        }

        if (reader->IsValue("infocard_ids") || reader->IsValue("ids_info"))
        {
            m_IDsInfo = (unsigned)reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("open_sound"))
        {
            m_OpenSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("close_sound"))
        {
            m_CloseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("animated_textures"))
        {
            m_AnimatedTextures = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // The root members are assigned (the LOD list as a copy of the donor's); then the solar
    // fields, with m_RefCount kept.
    // Retail: 0x00407d20
    void CCliSolarArchetype::Inherit(ICliObj* donor)
    {
        CCliSolarArchetype* donorSolar = AsCliSolar(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorSolar);

        m_OpenSound = donorSolar->m_OpenSound;
        m_CloseSound = donorSolar->m_CloseSound;

        unsigned len = 0;
        while (len < 0x1F && donorSolar->m_ShapeNameText[len] != '\0')
            len += 1;
        memcpy(m_ShapeNameText, donorSolar->m_ShapeNameText, len);
        m_ShapeNameText[len] = '\0';
        m_ShapeNameLen = len;

        m_IDsInfo = donorSolar->m_IDsInfo;
        m_AnimatedTextures = donorSolar->m_AnimatedTextures;

        m_RefCount = savedRef;
    }

    // Helpers local to this file.
    namespace
    {
        void AdoptCompanion(ICliObj** out, CCliObjArchetype* obj)
        {
            *out = obj;
            obj->AddRef();
        }

        // vector<unsigned>::push_back.
        // Retail: 0x00537260
        void PushU32ToVc6Vector(CliVc6Vector<unsigned>* vec, unsigned value)
        {
            if (vec->End == vec->Capacity)
            {
                unsigned oldCount = 0;
                if (vec->Begin != nullptr && vec->End != nullptr)
                    oldCount = (unsigned)(vec->End - vec->Begin);
                unsigned newCap = (oldCount == 0) ? 1u : (oldCount * 2);
                unsigned* newBuf = new unsigned[newCap];
                unsigned index = 0;
                while (index < oldCount)
                {
                    newBuf[index] = vec->Begin[index];
                    index += 1;
                }
                delete[] vec->Begin;
                vec->Begin = newBuf;
                vec->End = newBuf + oldCount;
                vec->Capacity = newBuf + newCap;
            }

            *vec->End = value;
            vec->End += 1;
        }

        template <typename T>
        T* NewCompanion(ICliObj** out)
        {
            T* obj = new T();
            AdoptCompanion(out, obj);
            return obj;
        }
    } // namespace

    CCliProjArchetype::CCliProjArchetype()
    {
        m_ConstEffectDelay = 0.0f;
        m_ConstEffect.Clear();
        m_OneShotSound.Clear();
    }

    // Retail: 0x00407e60
    bool CCliProjArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("const_effect_delay"))
        {
            m_ConstEffectDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("const_effect"))
        {
            m_ConstEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("one_shot_sound"))
        {
            m_OneShotSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // The base redefine, then m_ConstEffectDelay and m_ConstEffect are copied when they differ
    // (a NaN compares unequal, so it copies). m_OneShotSound is not touched.
    // Retail: 0x00407f00
    void CCliProjArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(donor);
        if (src->m_ConstEffectDelay != m_ConstEffectDelay)
            m_ConstEffectDelay = src->m_ConstEffectDelay;
        if (src->m_ConstEffect.ID != m_ConstEffect.ID)
            m_ConstEffect.ID = src->m_ConstEffect.ID;
    }

    // The root members (the LOD list as a copy of the donor's) and the three projectile fields
    // are copied, with m_RefCount kept.
    // Retail: 0x00407fc0
    void CCliProjArchetype::Inherit(ICliObj* donor)
    {
        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(donor));
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
        m_OneShotSound.ID = src->m_OneShotSound.ID;

        m_RefCount = savedRef;
    }

    CCliEQAttachedFXArchetype::CCliEQAttachedFXArchetype()
    {
        m_Particles.Clear();
        m_UseThrottle = false;
    }

    // Retail: 0x0040b6d0
    bool CCliEQAttachedFXArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("use_throttle"))
        {
            m_UseThrottle = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // The base redefine, then m_Particles and m_UseThrottle copied when they differ.
    // Retail: 0x0040b740
    void CCliEQAttachedFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        if (src->m_Particles.ID != m_Particles.ID)
            m_Particles.ID = src->m_Particles.ID;
        if (src->m_UseThrottle != m_UseThrottle)
            m_UseThrottle = src->m_UseThrottle;
    }

    // The root members, m_Particles and m_UseThrottle are copied, with m_RefCount kept.
    // Retail: 0x0040b7f0
    void CCliEQAttachedFXArchetype::Inherit(ICliObj* donor)
    {
        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_Particles.ID = src->m_Particles.ID;
        m_UseThrottle = src->m_UseThrottle;

        m_RefCount = savedRef;
    }

    // The root members are copied, with m_RefCount kept. Nothing else.
    // Retail: 0x00408ae0
    void CCliAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliAsteroidArchetype* src = static_cast<CCliAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_RefCount = savedRef;
    }

    // m_ParticleEffect is cleared and then set to CreateID(null).
    CCliDynamicAsteroidArchetype::CCliDynamicAsteroidArchetype()
    {
        m_ParticleEffect.Clear();
        m_ParticleEffect.ID = CreateID(nullptr);
        m_HasParticleEffect = false;
    }

    // Retail: 0x00408cd0
    bool CCliDynamicAsteroidArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particle_effect"))
        {
            m_ParticleEffect.ID = CreateID(reader->GetValueString());
            m_HasParticleEffect = true;
            return true;
        }

        return false;
    }

    // The root members, m_ParticleEffect and m_HasParticleEffect are copied, with m_RefCount
    // kept.
    // Retail: 0x00408d20
    void CCliDynamicAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliDynamicAsteroidArchetype* src = static_cast<CCliDynamicAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ParticleEffect.ID = src->m_ParticleEffect.ID;
        m_HasParticleEffect = src->m_HasParticleEffect;
        m_RefCount = savedRef;
    }

    // The byte after m_Color is left as allocated.
    CCliTractorArchetype::CCliTractorArchetype()
    {
        m_OperatingEffect.Clear();
        m_CompleteSound.Clear();
        m_Color[2] = 0xff;
        m_Color[1] = 0xff;
        m_Color[0] = 0xff;
    }

    // Retail: 0x0040b320
    bool CCliTractorArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        // Truncated to int, the low byte stored.
        if (reader->IsValue("color"))
        {
            m_Color[0] = (unsigned char)(int)reader->GetValueFloat(0);
            m_Color[1] = (unsigned char)(int)reader->GetValueFloat(1);
            m_Color[2] = (unsigned char)(int)reader->GetValueFloat(2);
            return true;
        }

        if (reader->IsValue("operating_effect"))
        {
            m_OperatingEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("tractor_complete_snd"))
        {
            m_CompleteSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // The base redefine, then when any of the three color bytes differs, all three are
    // copied. m_OperatingEffect and m_CompleteSound are not touched.
    // Retail: 0x0040b3f0
    void CCliTractorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        if (src->m_Color[0] != m_Color[0] || src->m_Color[1] != m_Color[1] || src->m_Color[2] != m_Color[2])
        {
            m_Color[0] = src->m_Color[0];
            m_Color[1] = src->m_Color[1];
            m_Color[2] = src->m_Color[2];
        }
    }

    // The root members, the three color bytes, m_OperatingEffect and m_CompleteSound are
    // copied, with m_RefCount kept.
    // Retail: 0x0040b4c0
    void CCliTractorArchetype::Inherit(ICliObj* donor)
    {
        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Color[0] = src->m_Color[0];
        m_Color[1] = src->m_Color[1];
        m_Color[2] = src->m_Color[2];
        m_OperatingEffect.ID = src->m_OperatingEffect.ID;
        m_CompleteSound.ID = src->m_CompleteSound.ID;
        m_RefCount = savedRef;
    }

    CCliEQThrusterArchetype::CCliEQThrusterArchetype()
    {
        m_Particles.Clear();
        m_HPParticles.Clear();
    }

    // Retail: 0x0040a060
    bool CCliEQThrusterArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("hp_particles"))
        {
            m_HPParticles.Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    // In the original also CCliSolarArchetype's Redefine: the base redefine, then m_Particles
    // and m_HPParticles copied when they differ. The hp_particles pointer is copied; the string
    // is shared.
    // Retail: 0x0040a0e0
    void CCliEQThrusterArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        if (src->m_Particles.ID != m_Particles.ID)
            m_Particles.ID = src->m_Particles.ID;
        if (src->m_HPParticles.Value != m_HPParticles.Value)
            m_HPParticles.Value = src->m_HPParticles.Value;
    }

    // In the original the same function as CCliEQThrusterArchetype::Redefine: open_sound and
    // close_sound follow the donor; the shape name and infocard do not.
    // Retail: 0x0040a0e0
    void CCliSolarArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliSolarArchetype* src = static_cast<CCliSolarArchetype*>(donor);
        if (src->m_OpenSound.ID != m_OpenSound.ID)
            m_OpenSound.ID = src->m_OpenSound.ID;
        if (src->m_CloseSound.ID != m_CloseSound.ID)
            m_CloseSound.ID = src->m_CloseSound.ID;
    }

    // The root members, m_Particles and m_HPParticles are copied, with m_RefCount kept.
    // Retail: 0x0040a190
    void CCliEQThrusterArchetype::Inherit(ICliObj* donor)
    {
        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Particles.ID = src->m_Particles.ID;
        m_HPParticles.Value = src->m_HPParticles.Value;
        m_RefCount = savedRef;
    }

    // The stores follow the original's order.
    // Retail: 0x0040a9e0
    CCliEQLightArchetype::CCliEQLightArchetype()
    {
        AvgDelay = 0.0f;
        Intensity = 0.0f;
        BulbSize = 1.0f;
        GlowSize = 1.0f;
        MinColor.r = 0.0f;
        MinColor.g = 0.0f;
        MinColor.b = 0.0f;
        GlowColor.r = 0.0f;
        GlowColor.g = 0.0f;
        GlowColor.b = 0.0f;
        Color.r = 0.0f;
        Color.g = 0.0f;
        Color.b = 0.0f;
        FlareConeCos[0] = -1.0f;
        FlareConeCos[1] = -1.0f;
        BlinkDuration = 0.3f;
        LightsourceCone = 180.0f;
    }

    // CCliEQLightArchetype keys (read by FlashLight.cpp).
    // Retail: 0x0040ab30
    bool CCliEQLightArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        static float const COLOR_SCALE = 1.0f / 255.0f;
        static float const DEG_TO_RAD = 0.017453292f;

        if (reader->IsValue("color"))
        {
            float r = reader->GetValueFloat(0) * COLOR_SCALE;
            float g = reader->GetValueFloat(1) * COLOR_SCALE;
            float b = reader->GetValueFloat(2) * COLOR_SCALE;
            Color.r = r;
            Color.g = g;
            Color.b = b;
            // The copy into glow_color happens only while all three glow components are
            // still exactly 0.0 (unordered skips too), so a `color=` line seeds an unset glow.
            if (GlowColor.r == 0.0f && GlowColor.g == 0.0f && GlowColor.b == 0.0f)
            {
                GlowColor.r = r;
                GlowColor.g = g;
                GlowColor.b = b;
            }
            return true;
        }

        if (reader->IsValue("glow_color"))
        {
            float r = reader->GetValueFloat(0);
            float g = reader->GetValueFloat(1);
            float b = reader->GetValueFloat(2);
            GlowColor.r = r * COLOR_SCALE;
            GlowColor.g = g * COLOR_SCALE;
            GlowColor.b = b * COLOR_SCALE;
            return true;
        }

        if (reader->IsValue("min_color"))
        {
            float r = reader->GetValueFloat(0);
            float g = reader->GetValueFloat(1);
            float b = reader->GetValueFloat(2);
            MinColor.r = r * COLOR_SCALE;
            MinColor.g = g * COLOR_SCALE;
            MinColor.b = b * COLOR_SCALE;
            return true;
        }

        if (reader->IsValue("avg_delay"))
        {
            AvgDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("intensity"))
        {
            Intensity = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("bulb_size"))
        {
            BulbSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("glow_size"))
        {
            GlowSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("blink_duration"))
        {
            BlinkDuration = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("flare_cone"))
        {
            // Value 0 read first; note the swap: cos(v1) -> FlareConeCos[0], cos(v0) ->
            // FlareConeCos[1]. Computed in double and rounded to float once (x87).
            float v0 = reader->GetValueFloat(0);
            float v1 = reader->GetValueFloat(1);
            FlareConeCos[0] = (float)(
                cos((double)v1 * (double)DEG_TO_RAD));
            FlareConeCos[1] = (float)(
                cos((double)v0 * (double)DEG_TO_RAD));
            return true;
        }

        if (reader->IsValue("lightsource_cone"))
        {
            LightsourceCone = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // The base redefine, then each color triplet is copied whole when any component differs
    // (NaN counts as different); the scalars each unless equal; the flare-cone pair together
    // when either differs.
    // Retail: 0x0040ae70
    void CCliEQLightArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        if (!(src->Color.r == Color.r) || !(src->Color.g == Color.g) ||
            !(src->Color.b == Color.b))
        {
            Color.r = src->Color.r;
            Color.g = src->Color.g;
            Color.b = src->Color.b;
        }
        if (!(src->GlowColor.r == GlowColor.r) || !(src->GlowColor.g == GlowColor.g) ||
            !(src->GlowColor.b == GlowColor.b))
        {
            GlowColor.r = src->GlowColor.r;
            GlowColor.g = src->GlowColor.g;
            GlowColor.b = src->GlowColor.b;
        }
        if (!(src->MinColor.r == MinColor.r) || !(src->MinColor.g == MinColor.g) ||
            !(src->MinColor.b == MinColor.b))
        {
            MinColor.r = src->MinColor.r;
            MinColor.g = src->MinColor.g;
            MinColor.b = src->MinColor.b;
        }
        if (!(src->AvgDelay == AvgDelay))
            AvgDelay = src->AvgDelay;
        if (!(src->Intensity == Intensity))
            Intensity = src->Intensity;
        if (!(src->BulbSize == BulbSize))
            BulbSize = src->BulbSize;
        if (!(src->GlowSize == GlowSize))
            GlowSize = src->GlowSize;
        if (!(src->BlinkDuration == BlinkDuration))
            BlinkDuration = src->BlinkDuration;
        if (!(src->FlareConeCos[0] == FlareConeCos[0]) ||
            !(src->FlareConeCos[1] == FlareConeCos[1]))
        {
            FlareConeCos[0] = src->FlareConeCos[0];
            FlareConeCos[1] = src->FlareConeCos[1];
        }
        if (!(src->LightsourceCone == LightsourceCone))
            LightsourceCone = src->LightsourceCone;
    }

    // The root members and every light field are copied, with m_RefCount kept.
    // Retail: 0x0040b0a0
    void CCliEQLightArchetype::Inherit(ICliObj* donor)
    {
        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        Color.r = src->Color.r;
        Color.g = src->Color.g;
        Color.b = src->Color.b;
        GlowColor.r = src->GlowColor.r;
        GlowColor.g = src->GlowColor.g;
        GlowColor.b = src->GlowColor.b;
        MinColor.r = src->MinColor.r;
        MinColor.g = src->MinColor.g;
        MinColor.b = src->MinColor.b;
        BulbSize = src->BulbSize;
        GlowSize = src->GlowSize;
        AvgDelay = src->AvgDelay;
        BlinkDuration = src->BlinkDuration;
        Intensity = src->Intensity;
        FlareConeCos[0] = src->FlareConeCos[0];
        FlareConeCos[1] = src->FlareConeCos[1];
        LightsourceCone = src->LightsourceCone;
        m_RefCount = savedRef;
    }

    CCliInternalFXArchetype::CCliInternalFXArchetype()
    {
        m_UseSound.Clear();
        m_InsideSoundCone = 360.0f;
        m_OutsideSoundCone = 360.0f;
        m_OutsideConeAttenuation = 0.0f;
    }

    // Retail: 0x0040b9f0
    bool CCliInternalFXArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("use_sound"))
        {
            m_UseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // The base redefine, then each field copied unless equal (a NaN float copies).
    // Retail: 0x0040bab0
    void CCliInternalFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        if (src->m_UseSound.ID != m_UseSound.ID)
            m_UseSound.ID = src->m_UseSound.ID;
        if (!(src->m_InsideSoundCone == m_InsideSoundCone))
            m_InsideSoundCone = src->m_InsideSoundCone;
        if (!(src->m_OutsideSoundCone == m_OutsideSoundCone))
            m_OutsideSoundCone = src->m_OutsideSoundCone;
        if (!(src->m_OutsideConeAttenuation == m_OutsideConeAttenuation))
            m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
    }

    // The root members and the four internal-FX fields are copied, with m_RefCount kept.
    // Retail: 0x0040bb90
    void CCliInternalFXArchetype::Inherit(ICliObj* donor)
    {
        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_UseSound.ID = src->m_UseSound.ID;
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RefCount = savedRef;
    }

    // Calls CCliObjArchetype::Read directly and repeats the three CCliProjArchetype keys
    // itself.
    // Retail: 0x004083a0
    bool CCliMunitionArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("const_effect_delay"))
        {
            m_ConstEffectDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("const_effect"))
        {
            m_ConstEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("one_shot_sound"))
        {
            m_OneShotSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("munition_hit_effect"))
        {
            PushU32ToVc6Vector(&m_HitEffectIDs, CreateID(reader->GetValueString()));
            return true;
        }

        if (reader->IsValue("HP_trail_parent"))
        {
            m_HPTrailParent.Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    CCliMunitionArchetype::CCliMunitionArchetype()
    {
        m_HPTrailParent.Clear();
        memset(&m_HitEffectIDs, 0, sizeof(m_HitEffectIDs));
        memset(&m_LiveEffects, 0, sizeof(m_LiveEffects));
    }

    // Free the m_LiveEffects and m_HitEffectIDs buffers (no EffectArch release --
    // ReleaseResources does that before Release reaches the destructor), then the
    // CCliObjArchetype part.
    // Retail: 0x0040d1e0
    CCliMunitionArchetype::~CCliMunitionArchetype()
    {
        delete[] m_LiveEffects.Begin;
        m_LiveEffects.Begin = nullptr;
        m_LiveEffects.End = nullptr;
        m_LiveEffects.Capacity = nullptr;
        delete[] m_HitEffectIDs.Begin;
        m_HitEffectIDs.Begin = nullptr;
        m_HitEffectIDs.End = nullptr;
        m_HitEffectIDs.Capacity = nullptr;
    }

    // Used by ReleaseResources and Load: release every live EffectArch, then erase.
    void CCliMunitionArchetype::ReleaseLiveEffects()
    {
        EffectArch** it = m_LiveEffects.Begin;
        while (it != m_LiveEffects.End)
        {
            (*it)->Release();
            it += 1;
        }
        m_LiveEffects.End = m_LiveEffects.Begin;
    }

    // The tail of Load.
    void CCliMunitionArchetype::RebuildLiveEffects(unsigned arg)
    {
        ReleaseLiveEffects();

        // reserve(m_HitEffectIDs.size()): a buffer of exactly that many slots when the
        // capacity is smaller.
        unsigned idCount = 0;
        if (m_HitEffectIDs.Begin != nullptr)
            idCount = (unsigned)(m_HitEffectIDs.End - m_HitEffectIDs.Begin);
        unsigned liveCap = 0;
        if (m_LiveEffects.Begin != nullptr)
            liveCap = (unsigned)(m_LiveEffects.Capacity - m_LiveEffects.Begin);
        if (liveCap < idCount)
        {
            EffectArch** newBuf = new EffectArch*[idCount];
            unsigned liveCount = (unsigned)(m_LiveEffects.End - m_LiveEffects.Begin);
            unsigned index = 0;
            while (index < liveCount)
            {
                newBuf[index] = m_LiveEffects.Begin[index];
                index += 1;
            }
            delete[] m_LiveEffects.Begin;
            m_LiveEffects.Capacity = newBuf + idCount;
            m_LiveEffects.End = newBuf + liveCount;
            m_LiveEffects.Begin = newBuf;
        }

        // The reserve above guarantees room for every push.
        unsigned* idIt = m_HitEffectIDs.Begin;
        while (idIt != m_HitEffectIDs.End)
        {
            EffectArch* arch = FindEffectArch(idIt);
            if (arch != nullptr)
            {
                arch->AddRef(arg);
                *m_LiveEffects.End = arch;
                m_LiveEffects.End += 1;
            }
            idIt += 1;
        }
    }

    // Retail: 0x00408a70
    EffectArch* CCliMunitionArchetype::PickLiveEffect()
    {
        if (m_LiveEffects.Begin == nullptr)
            return nullptr;
        int count = (int)(m_LiveEffects.End - m_LiveEffects.Begin);
        if (count == 0)
            return nullptr;

        // Signed divide by 0x8000, as in CliDistanceRecord::Activate.
        int raw = rand() * count;
        int pick = (raw + ((raw >> 31) & 0x7fff)) >> 15;
        return m_LiveEffects.Begin[pick];
    }

    // Release and erase the live list, then the base ReleaseResources.
    // Retail: 0x004089a0
    void CCliMunitionArchetype::ReleaseResources()
    {
        ReleaseLiveEffects();
        CCliObjArchetype::ReleaseResources();
    }

    // "skip" = cache built and hit effects loaded, sampled before anything runs; then the base
    // Load.
    // Retail: 0x004081c0
    unsigned long CCliMunitionArchetype::Load(int loadMode)
    {
        bool skipEffectRebuild =
            ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0) &&
            ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0);

        unsigned long result = CCliObjArchetype::Load(loadMode);

        if (!skipEffectRebuild)
            RebuildLiveEffects((unsigned)loadMode);

        return result;
    }

    // CopyLODChain on the LOD list, m_DistanceRender copied when unequal, RecomputeLODPick(null)
    // -- together the base redefine's effect -- then m_ConstEffectDelay, m_ConstEffect and the
    // m_HPTrailParent string pointer copied when unequal. m_OneShotSound is not touched.
    // Retail: 0x004084b0
    void CCliMunitionArchetype::Redefine(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        if (src->m_DistanceRender != m_DistanceRender)
            m_DistanceRender = src->m_DistanceRender;
        RecomputeLODPick(nullptr);

        if (src->m_ConstEffectDelay != m_ConstEffectDelay)
            m_ConstEffectDelay = src->m_ConstEffectDelay;
        if (src->m_ConstEffect.ID != m_ConstEffect.ID)
            m_ConstEffect.ID = src->m_ConstEffect.ID;
        if (src->m_HPTrailParent.Value != m_HPTrailParent.Value)
            m_HPTrailParent.Value = src->m_HPTrailParent.Value;
    }

    // AssignRootMembers, the four projectile and munition fields copied, m_HitEffectIDs
    // assigned, m_LiveEffects assigned (a plain pointer copy, no AddRef and no release of what
    // was there), with m_RefCount kept.
    // Retail: 0x00408520
    void CCliMunitionArchetype::Inherit(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);

        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
        m_OneShotSound.ID = src->m_OneShotSound.ID;
        m_HPTrailParent.Value = src->m_HPTrailParent.Value;

        AssignVc6Vector(&m_HitEffectIDs, &src->m_HitEffectIDs);
        AssignVc6Vector(&m_LiveEffects, &src->m_LiveEffects);

        m_RefCount = savedRef;
    }

    // An empty function.
    // Retail: 0x00401e90
    void CCliEQShieldArchetype::RealizeMaterials()
    {
    }

    CCliRepairDroidArchetype::CCliRepairDroidArchetype()
    {
        m_ActiveEffect.Clear();
    }

    // Retail: 0x0040c810
    bool CCliRepairDroidArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("active_effect"))
        {
            m_ActiveEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // In the original the same function as CCliShieldGeneratorArchetype::Redefine: the base
    // redefine, then m_ActiveEffect copied when it differs.
    // Retail: 0x00409bd0
    void CCliRepairDroidArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        if (src->m_ActiveEffect.ID != m_ActiveEffect.ID)
            m_ActiveEffect.ID = src->m_ActiveEffect.ID;
    }

    // The root members and m_ActiveEffect are copied, with m_RefCount kept.
    // Retail: 0x0040c860
    void CCliRepairDroidArchetype::Inherit(ICliObj* donor)
    {
        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ActiveEffect.ID = src->m_ActiveEffect.ID;
        m_RefCount = savedRef;
    }

    CCliShieldGeneratorArchetype::CCliShieldGeneratorArchetype()
    {
        m_CollapseParticle.Clear();
        m_CollapseSound.Clear();
        m_RebuiltSound.Clear();
        memset(&m_ShieldHitEffects, 0, sizeof(m_ShieldHitEffects));
    }

    // Every m_ShieldHitEffects record's buffers are freed -- no EffectArch release -- then
    // the vector's own buffer; then the CCliObjArchetype part.
    // Retail: 0x004097a0
    CCliShieldGeneratorArchetype::~CCliShieldGeneratorArchetype()
    {
        CliDistanceRecord* it = m_ShieldHitEffects.Begin;
        CliDistanceRecord* end = m_ShieldHitEffects.End;
        while (it != end)
        {
            it->DestroyBuffers();
            it += 1;
        }
        delete[] m_ShieldHitEffects.Begin;
        m_ShieldHitEffects.Begin = nullptr;
        m_ShieldHitEffects.End = nullptr;
        m_ShieldHitEffects.Capacity = nullptr;
    }

    // Retail: 0x004098b0
    bool CCliShieldGeneratorArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("shield_collapse_particle"))
        {
            m_CollapseParticle.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_collapse_sound"))
        {
            m_CollapseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_rebuilt_sound"))
        {
            m_RebuiltSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (!reader->IsValue("shield_hit_effects"))
            return false;

        // Unlike the base's surface_hit_effects, the appended record is not null-tested.
        float threshold = reader->GetValueFloat(0);
        CliDistanceRecord* added = PushEmptyDistanceRecord(&m_ShieldHitEffects);
        added->DistanceThreshold = threshold;
        unsigned valueIndex = 1;
        while (!reader->IsValueEmpty(valueIndex))
        {
            unsigned effectID = CreateID(reader->GetValueString(valueIndex));
            CliDistanceRecord::PushEffectID(added, effectID);
            valueIndex += 1;
        }
        return true;

    }

    // The base redefine, then m_CollapseParticle copied when it differs.
    // Retail: 0x00409bd0
    void CCliShieldGeneratorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        if (src->m_CollapseParticle.ID != m_CollapseParticle.ID)
            m_CollapseParticle.ID = src->m_CollapseParticle.ID;
    }

    // The root members; m_CollapseParticle, m_CollapseSound and m_RebuiltSound raw; the
    // m_ShieldHitEffects records assigned when the two vectors differ; m_RefCount kept.
    // Retail: 0x00409c80
    void CCliShieldGeneratorArchetype::Inherit(ICliObj* donor)
    {
        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_CollapseParticle.ID = src->m_CollapseParticle.ID;
        m_CollapseSound.ID = src->m_CollapseSound.ID;
        m_RebuiltSound.ID = src->m_RebuiltSound.ID;
        AssignDistanceRecords(&m_ShieldHitEffects, &src->m_ShieldHitEffects);
        m_RefCount = savedRef;
    }

    // CLI_OBJ_FLAG_HIT_EFFECTS_LOADED raised, Apply(arg) on every m_DistanceRecords record,
    // then on every m_ShieldHitEffects record.
    // Retail: 0x00409fb0
    void CCliShieldGeneratorArchetype::LoadHitEffects(unsigned arg)
    {
        CCliObjArchetype::LoadHitEffects(arg);
        CliDistanceRecord* it = m_ShieldHitEffects.Begin;
        while (it != m_ShieldHitEffects.End)
        {
            it->Apply(arg);
            it += 1;
        }
    }

    // The m_DistanceRecords records released and CLI_OBJ_FLAG_HIT_EFFECTS_LOADED dropped only
    // when it was set (the base ReleaseHitEffects); the m_ShieldHitEffects records are released
    // unconditionally.
    // Retail: 0x0040a010
    void CCliShieldGeneratorArchetype::ReleaseHitEffects()
    {
        CCliObjArchetype::ReleaseHitEffects();
        CliDistanceRecord* it = m_ShieldHitEffects.Begin;
        while (it != m_ShieldHitEffects.End)
        {
            it->ClearLiveEffects();
            it += 1;
        }
    }

    CCliLauncherArchetype::CCliLauncherArchetype()
    {
        FlashParticle.Clear();
        FlashRadius = 4.0f;
        LightAnimLength = 0;
        LightAnim[0] = 0;
        DryFireSound.Clear();
    }

    void CCliLauncherArchetype::AssignLightAnim(char const* text)
    {
        if (text == nullptr)
        {
            LightAnimLength = 0;
            LightAnim[0] = 0;
            return;
        }

        unsigned len = (unsigned)strlen(text);
        if (len >= 0x20)
            len = 0x1f;
        memcpy(LightAnim, text, len);
        LightAnim[len] = 0;
        LightAnimLength = len;
    }

    // Retail: 0x0040a4d0
    bool CCliLauncherArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("flash_radius"))
        {
            FlashRadius = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("light_anim"))
        {
            AssignLightAnim(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("flash_particle_name"))
        {
            FlashParticle.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("dry_fire_sound"))
        {
            DryFireSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Also CCliGunArchetype's Redefine: the base redefine, then FlashRadius unless equal, the
    // light_anim string when strcmp says it differs, FlashParticle when it differs.
    // DryFireSound (and the gun's m_TurretSound) are not touched.
    // Retail: 0x0040a5e0
    void CCliLauncherArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        if (!(src->FlashRadius == FlashRadius))
            FlashRadius = src->FlashRadius;
        if (strcmp(src->LightAnim, LightAnim) != 0)
            AssignLightAnim(src->LightAnim);
        if (src->FlashParticle.ID != FlashParticle.ID)
            FlashParticle.ID = src->FlashParticle.ID;
    }

    // The root members, FlashParticle, FlashRadius, the light_anim string assigned from the
    // donor's, and DryFireSound, with m_RefCount kept.
    // Retail: 0x0040a720
    void CCliLauncherArchetype::Inherit(ICliObj* donor)
    {
        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        FlashParticle.ID = src->FlashParticle.ID;
        FlashRadius = src->FlashRadius;
        AssignLightAnim(src->LightAnim);
        DryFireSound.ID = src->DryFireSound.ID;
        m_RefCount = savedRef;
    }

    // Whether this object was already fully loaded (cache built and hit effects loaded) is
    // taken on entry; then the base Load; then, unless it was already loaded, the launcher's
    // projectile_archetype companion is loaded with the same argument (the companion is not
    // null-tested).
    // Retail: 0x0040a3b0
    unsigned long CCliLauncherArchetype::Load(int loadMode)
    {
        bool const wasLoaded = (m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0 &&
                                (m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0;

        unsigned long const result = CCliObjArchetype::Load(loadMode);
        if (wasLoaded)
            return result;

        CLauncherArchetype const* launcherArch = static_cast<CLauncherArchetype const*>(m_BoundRoot);
        if (launcherArch->ProjectileArchetype.IsEmpty())
            return result;

        CEquipmentArchetype* projectile = GetEquipment(launcherArch->ProjectileArchetype.ID);
        if (projectile == nullptr)
            return result;

        return projectile->Companion->Load(loadMode);
    }

    CCliGunArchetype::CCliGunArchetype()
    {
        m_TurretSound.Clear();
    }

    // CCliLauncherArchetype::Read first, then "turret_sound" -> CreateID -> m_TurretSound.
    // Retail: 0x0040a850
    bool CCliGunArchetype::Read(INIReader* reader)
    {
        if (CCliLauncherArchetype::Read(reader))
            return true;

        if (reader->IsValue("turret_sound"))
        {
            m_TurretSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // The same body as CCliLauncherArchetype::Inherit plus m_TurretSound.
    // Retail: 0x0040a8a0
    void CCliGunArchetype::Inherit(ICliObj* donor)
    {
        CCliGunArchetype* src = static_cast<CCliGunArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        FlashParticle.ID = src->FlashParticle.ID;
        FlashRadius = src->FlashRadius;
        AssignLightAnim(src->LightAnim);
        DryFireSound.ID = src->DryFireSound.ID;
        m_TurretSound.ID = src->m_TurretSound.ID;
        m_RefCount = savedRef;
    }

    // Companion sound cue CreateIDs (CCliEngineArchetype::Read).
    IDString CCliEngineArchetype::* const CCliEngineArchetype::SOUND_CUES[] = {
        &CCliEngineArchetype::m_RumbleSound,         // rumble_sound
        &CCliEngineArchetype::m_CharacterStartSound, // character_start_sound
        &CCliEngineArchetype::m_CharacterLoopSound,  // character_loop_sound
        &CCliEngineArchetype::m_EngineKillSound,     // engine_kill_sound
        &CCliEngineArchetype::m_CruiseStartSound,    // cruise_start_sound
        &CCliEngineArchetype::m_CruiseLoopSound,     // cruise_loop_sound
        &CCliEngineArchetype::m_CruiseStopSound,     // cruise_stop_sound
        &CCliEngineArchetype::m_CruiseDisruptSound,  // cruise_disrupt_sound
        &CCliEngineArchetype::m_CruiseBackfireSound, // cruise_backfire_sound
    };

    // Retail: 0x00408f20
    CCliEngineArchetype::CCliEngineArchetype()
    {
        m_InsideSoundCone = 0;
        m_OutsideSoundCone = 0x168;
        m_OutsideConeAttenuation = 0.0f;
        m_RumbleSound.Clear();
        m_RumblePitchRange[0] = 0;
        m_RumblePitchRange[1] = 0;
        m_RumbleAttenRange[0] = 0;
        m_RumbleAttenRange[1] = 0;
        m_CharacterStartSound.Clear();
        m_CharacterLoopSound.Clear();
        m_CharacterPitchRange[0] = 0;
        m_CharacterPitchRange[1] = 0;
        m_EngineKillSound.Clear();
        m_CruiseStartSound.Clear();
        m_CruiseLoopSound.Clear();
        m_CruiseStopSound.Clear();
        m_CruiseDisruptSound.Clear();
        m_CruiseBackfireSound.Clear();
        m_FlameEffect.Clear();
        m_TrailEffect.Clear();
        m_TrailEffectPlayer.Clear();
        m_CruiseDisruptEffect.Clear();
    }

    // Helpers local to this file.
    namespace
    {
        // The three "*_range" keys: when the first is greater (signed), LogLink with the
        // "... out of order!" text and the second forced to the first.
        void ReadEngineRange(INIReader* reader, int* range, char const* outOfOrder)
        {
            range[0] = reader->GetValueInt(0);
            range[1] = reader->GetValueInt(1);
            if (range[0] > range[1])
            {
                reader->LogLink(outOfOrder);
                range[1] = range[0];
            }
        }
    } // namespace

    // Retail: 0x00408ff0
    bool CCliEngineArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("flame_effect"))
        {
            m_FlameEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect"))
        {
            m_TrailEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect_player"))
        {
            m_TrailEffectPlayer.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("cruise_disrupt_effect"))
        {
            m_CruiseDisruptEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("rumble_sound"))
        {
            m_RumbleSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("rumble_pitch_range"))
        {
            ReadEngineRange(reader, m_RumblePitchRange, "rumble_pitch_range out of order!");
            return true;
        }

        if (reader->IsValue("rumble_atten_range"))
        {
            ReadEngineRange(reader, m_RumbleAttenRange, "rumble_atten_range out of order!");
            return true;
        }

        if (reader->IsValue("character_start_sound"))
        {
            m_CharacterStartSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_loop_sound"))
        {
            m_CharacterLoopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_pitch_range"))
        {
            ReadEngineRange(reader, m_CharacterPitchRange,
                            "character_pitch_range out of order!");
            return true;
        }

        if (reader->IsValue("cruise_start_sound"))
        {
            m_CruiseStartSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_loop_sound"))
        {
            m_CruiseLoopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_stop_sound"))
        {
            m_CruiseStopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_disrupt_sound"))
        {
            m_CruiseDisruptSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_backfire_sound"))
        {
            m_CruiseBackfireSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("engine_kill_sound"))
        {
            m_EngineKillSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // The base redefine, then each of the three int pairs copied whole when either half
    // differs. Nothing else follows the donor.
    // Retail: 0x004093e0
    void CCliEngineArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        if (src->m_RumblePitchRange[0] != m_RumblePitchRange[0] ||
            src->m_RumblePitchRange[1] != m_RumblePitchRange[1])
        {
            m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
            m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        }
        if (src->m_RumbleAttenRange[0] != m_RumbleAttenRange[0] ||
            src->m_RumbleAttenRange[1] != m_RumbleAttenRange[1])
        {
            m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
            m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        }
        if (src->m_CharacterPitchRange[0] != m_CharacterPitchRange[0] ||
            src->m_CharacterPitchRange[1] != m_CharacterPitchRange[1])
        {
            m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
            m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        }
    }

    // The root members and every engine field are copied, with m_RefCount kept.
    // Retail: 0x004094e0
    void CCliEngineArchetype::Inherit(ICliObj* donor)
    {
        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RumbleSound.ID = src->m_RumbleSound.ID;
        m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
        m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
        m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        m_CharacterStartSound.ID = src->m_CharacterStartSound.ID;
        m_CharacterLoopSound.ID = src->m_CharacterLoopSound.ID;
        m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
        m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        m_EngineKillSound.ID = src->m_EngineKillSound.ID;
        m_CruiseStartSound.ID = src->m_CruiseStartSound.ID;
        m_CruiseLoopSound.ID = src->m_CruiseLoopSound.ID;
        m_CruiseStopSound.ID = src->m_CruiseStopSound.ID;
        m_CruiseDisruptSound.ID = src->m_CruiseDisruptSound.ID;
        m_CruiseBackfireSound.ID = src->m_CruiseBackfireSound.ID;
        m_FlameEffect.ID = src->m_FlameEffect.ID;
        m_TrailEffect.ID = src->m_TrailEffect.ID;
        m_TrailEffectPlayer.ID = src->m_TrailEffectPlayer.ID;
        m_CruiseDisruptEffect.ID = src->m_CruiseDisruptEffect.ID;
        m_RefCount = savedRef;
    }

    // The stores follow the original's order. The original leaves the five effect pointers
    // unset; AddEffectRef writes them before anything reads them, and here they start null.
    // Retail: 0x0040bd90
    CCliTradeLaneArchetype::CCliTradeLaneArchetype()
    {
        PlayerEnter.Clear();
        PlayerTravel.Clear();
        PlayerSplash.Clear();
        PlayerExit.Clear();
        PlayerDisrupt.Clear();
        ShipEnter.Clear();
        ShipTravel.Clear();
        ShipSplash.Clear();
        ShipExit.Clear();
        ShipDisrupt.Clear();
        RingActive.Clear();
        RingShield.Clear();
        RingTube.Clear();
        RingActiveStart.Clear();
        RingActiveLoop.Clear();
        RingActiveEnd.Clear();
        SecsBeforeEnter = 1.0f;
        SecsBeforeSplash = 1.0f;
        SecsBeforeExit = 1.0f;
        ActivationEnd = 300.0f;
        ActivationStart = 600.0f;
        SpinAccel = 25.0f;
        SpinMax = 50.0f;
        EffectRefCount = 0;
        unsigned index = 0;
        while (index < 5)
        {
            Effects[index] = nullptr;
            index += 1;
        }
    }

    // Retail: 0x0040be90
    bool CCliTradeLaneArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        struct IDKey
        {
            char const* Key;
            IDString CCliTradeLaneArchetype::* Field;
        };
        static IDKey const idKeys[16] = {
            { "tl_player_enter", &CCliTradeLaneArchetype::PlayerEnter },
            { "tl_player_travel", &CCliTradeLaneArchetype::PlayerTravel },
            { "tl_player_splash", &CCliTradeLaneArchetype::PlayerSplash },
            { "tl_player_exit", &CCliTradeLaneArchetype::PlayerExit },
            { "tl_player_disrupt", &CCliTradeLaneArchetype::PlayerDisrupt },
            { "tl_ship_enter", &CCliTradeLaneArchetype::ShipEnter },
            { "tl_ship_travel", &CCliTradeLaneArchetype::ShipTravel },
            { "tl_ship_splash", &CCliTradeLaneArchetype::ShipSplash },
            { "tl_ship_exit", &CCliTradeLaneArchetype::ShipExit },
            { "tl_ship_disrupt", &CCliTradeLaneArchetype::ShipDisrupt },
            { "tl_ring_active", &CCliTradeLaneArchetype::RingActive },
            { "tl_ring_shield", &CCliTradeLaneArchetype::RingShield },
            { "tl_ring_tube", &CCliTradeLaneArchetype::RingTube },
            { "tl_ring_active_start", &CCliTradeLaneArchetype::RingActiveStart },
            { "tl_ring_active_loop", &CCliTradeLaneArchetype::RingActiveLoop },
            { "tl_ring_active_end", &CCliTradeLaneArchetype::RingActiveEnd },
        };
        unsigned index = 0;
        while (index < 16)
        {
            if (reader->IsValue(idKeys[index].Key))
            {
                (this->*(idKeys[index].Field)).ID = CreateID(reader->GetValueString());
                return true;
            }
            index += 1;
        }

        struct FloatKey
        {
            char const* Key;
            float CCliTradeLaneArchetype::* Field;
        };
        static FloatKey const floatKeys[7] = {
            { "secs_before_enter", &CCliTradeLaneArchetype::SecsBeforeEnter },
            { "secs_before_exit", &CCliTradeLaneArchetype::SecsBeforeExit },
            { "secs_before_splash", &CCliTradeLaneArchetype::SecsBeforeSplash },
            { "activation_start", &CCliTradeLaneArchetype::ActivationStart },
            { "activation_end", &CCliTradeLaneArchetype::ActivationEnd },
            { "spin_max", &CCliTradeLaneArchetype::SpinMax },
            { "spin_accel", &CCliTradeLaneArchetype::SpinAccel },
        };
        index = 0;
        while (index < 7)
        {
            if (reader->IsValue(floatKeys[index].Key))
            {
                this->*(floatKeys[index].Field) = reader->GetValueFloat(0);
                return true;
            }
            index += 1;
        }

        return false;
    }

    // Unlike every other Redefine it tests the donor for null. Then the base redefine, then
    // five floats, each -- when it differs (NaN differs) -- warned about with (this value,
    // donor value) and then copied.
    // Retail: 0x0040c290
    void CCliTradeLaneArchetype::Redefine(ICliObj* donor)
    {
        if (donor == nullptr)
            return;

        CCliObjArchetype::Redefine(donor);

        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        char const* const file = "E:\\FL\\Scratch\\Source\\Client\\cmn\\CliArch.cpp";
        if (!(src->SpinMax == SpinMax))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_max' changed to %f.", file,
                  0x747, (double)SpinMax, (double)src->SpinMax);
            SpinMax = src->SpinMax;
        }
        if (!(src->SpinAccel == SpinAccel))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_accel' changed to %f.", file,
                  0x748, (double)SpinAccel, (double)src->SpinAccel);
            SpinAccel = src->SpinAccel;
        }
        if (!(src->SecsBeforeEnter == SecsBeforeEnter))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_enter' changed to %f.",
                  file, 0x74a, (double)SecsBeforeEnter,
                  (double)src->SecsBeforeEnter);
            SecsBeforeEnter = src->SecsBeforeEnter;
        }
        if (!(src->SecsBeforeSplash == SecsBeforeSplash))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_splash' changed to %f.",
                  file, 0x74b, (double)SecsBeforeSplash,
                  (double)src->SecsBeforeSplash);
            SecsBeforeSplash = src->SecsBeforeSplash;
        }
        if (src->SecsBeforeExit == SecsBeforeExit)
            return;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_exit' changed to %f.",
              file, 0x74c, (double)SecsBeforeExit,
              (double)src->SecsBeforeExit);
        SecsBeforeExit = src->SecsBeforeExit;
    }

    // The root members, every field through EffectRefCount and the five effect pointers
    // copied raw (no AddRef), with m_RefCount kept.
    // Retail: 0x0040c4d0
    void CCliTradeLaneArchetype::Inherit(ICliObj* donor)
    {
        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        PlayerEnter = src->PlayerEnter;
        PlayerTravel = src->PlayerTravel;
        PlayerSplash = src->PlayerSplash;
        PlayerExit = src->PlayerExit;
        PlayerDisrupt = src->PlayerDisrupt;
        ShipEnter = src->ShipEnter;
        ShipTravel = src->ShipTravel;
        ShipSplash = src->ShipSplash;
        ShipExit = src->ShipExit;
        ShipDisrupt = src->ShipDisrupt;
        RingActive = src->RingActive;
        RingShield = src->RingShield;
        RingTube = src->RingTube;
        RingActiveStart = src->RingActiveStart;
        RingActiveLoop = src->RingActiveLoop;
        RingActiveEnd = src->RingActiveEnd;
        SecsBeforeEnter = src->SecsBeforeEnter;
        SecsBeforeExit = src->SecsBeforeExit;
        SecsBeforeSplash = src->SecsBeforeSplash;
        ActivationStart = src->ActivationStart;
        ActivationEnd = src->ActivationEnd;
        SpinAccel = src->SpinAccel;
        SpinMax = src->SpinMax;
        EffectRefCount = src->EffectRefCount;
        for (int i = 0; i < 5; ++i)
            Effects[i] = src->Effects[i];
        m_RefCount = savedRef;
    }

    // The first reference resolves the five effects -- the player variant through
    // FindEffectArch, else the ship variant -- and takes an AddRef(0) reference on each one
    // found; every call bumps EffectRefCount.
    // Retail: 0x0040c690
    void CCliTradeLaneArchetype::AddEffectRef()
    {
        if (EffectRefCount == 0)
        {
            static IDString CCliTradeLaneArchetype::* const playerIDs[5] = {
                &CCliTradeLaneArchetype::PlayerEnter, &CCliTradeLaneArchetype::PlayerTravel,
                &CCliTradeLaneArchetype::PlayerSplash, &CCliTradeLaneArchetype::PlayerExit,
                &CCliTradeLaneArchetype::PlayerDisrupt,
            };
            static IDString CCliTradeLaneArchetype::* const shipIDs[5] = {
                &CCliTradeLaneArchetype::ShipEnter, &CCliTradeLaneArchetype::ShipTravel,
                &CCliTradeLaneArchetype::ShipSplash, &CCliTradeLaneArchetype::ShipExit,
                &CCliTradeLaneArchetype::ShipDisrupt,
            };
            unsigned slot = 0;
            while (slot < 5)
            {
                EffectArch* fx = FindEffectArch(&(this->*(playerIDs[slot])).ID);
                Effects[slot] = fx;
                if (fx == nullptr)
                {
                    fx = FindEffectArch(&(this->*(shipIDs[slot])).ID);
                    Effects[slot] = fx;
                }
                if (Effects[slot] != nullptr)
                    Effects[slot]->AddRef(0);
                slot += 1;
            }
        }
        EffectRefCount += 1;
    }

    // --EffectRefCount; at zero each non-null effect is released and its slot cleared. Returns
    // the remaining count.
    // Retail: 0x0040c7d0
    int CCliTradeLaneArchetype::ReleaseEffectRef()
    {
        EffectRefCount -= 1;
        if (EffectRefCount != 0)
            return EffectRefCount;

        unsigned slot = 0;
        while (slot < 5)
        {
            if (Effects[slot] != nullptr)
            {
                Effects[slot]->Release();
                Effects[slot] = nullptr;
            }
            slot += 1;
        }
        return EffectRefCount;
    }

    // typeID is the record's AClassType, which the Load* functions of Common.dll pass. Every
    // case stores the new object through out with no null test and AddRefs it. The original
    // returns 0, which no caller reads; here Create returns nothing.
    // Retail: 0x0040ca50
    void CCliObjFactoryArchetype::Create(int typeID, ICliObj** out)
    {
        switch (typeID)
        {
        case A_CLASS_SOLAR:
        {
            CCliSolarArchetype* solar = new CCliSolarArchetype();
            AdoptCompanion(out, solar);
            return;
        }

        case A_CLASS_SHIP:
        {
            CCliShipArchetype* ship = new CCliShipArchetype();
            AdoptCompanion(out, ship);
            return;
        }

        case A_CLASS_ASTEROID:
        {
            NewCompanion<CCliAsteroidArchetype>(out);
            return;
        }

        case A_CLASS_DYNAMIC_ASTEROID:
        {
            NewCompanion<CCliDynamicAsteroidArchetype>(out);
            return;
        }

        case A_CLASS_ENGINE:
        {
            NewCompanion<CCliEngineArchetype>(out);
            return;
        }

        case A_CLASS_SHIELD:
        {
            NewCompanion<CCliEQShieldArchetype>(out);
            return;
        }

        case A_CLASS_SHIELD_GENERATOR:
        {
            NewCompanion<CCliShieldGeneratorArchetype>(out);
            return;
        }

        case A_CLASS_THRUSTER:
        {
            NewCompanion<CCliEQThrusterArchetype>(out);
            return;
        }

        case A_CLASS_GUN:
        {
            NewCompanion<CCliGunArchetype>(out);
            return;
        }

        case A_CLASS_MINE_DROPPER:
        case A_CLASS_COUNTER_MEASURE_DROPPER:
        {
            NewCompanion<CCliLauncherArchetype>(out);
            return;
        }

        case A_CLASS_LIGHT:
        {
            NewCompanion<CCliEQLightArchetype>(out);
            return;
        }

        case A_CLASS_TRACTOR:
        {
            NewCompanion<CCliTractorArchetype>(out);
            return;
        }

        case A_CLASS_ATTACHED_FX:
        {
            NewCompanion<CCliEQAttachedFXArchetype>(out);
            return;
        }

        case A_CLASS_INTERNAL_FX:
        {
            NewCompanion<CCliInternalFXArchetype>(out);
            return;
        }

        case A_CLASS_REPAIR_DROID:
        {
            NewCompanion<CCliRepairDroidArchetype>(out);
            return;
        }

        case A_CLASS_TRADE_LANE:
        {
            NewCompanion<CCliTradeLaneArchetype>(out);
            return;
        }

        case A_CLASS_MUNITION:
        {
            NewCompanion<CCliMunitionArchetype>(out);
            return;
        }

        case A_CLASS_MINE:
        case A_CLASS_COUNTER_MEASURE:
        {
            NewCompanion<CCliProjArchetype>(out);
            return;
        }

        default:
        {
            // A bare CCliObjArchetype: A_CLASS_EQUIPMENT, A_CLASS_ATTACHED_EQUIPMENT,
            // A_CLASS_LOOT_CRATE, A_CLASS_CARGO_POD, A_CLASS_COMMODITY, A_CLASS_POWER,
            // A_CLASS_LAUNCHER, A_CLASS_SCANNER, A_CLASS_REPAIR_KIT, A_CLASS_SHIELD_BATTERY,
            // A_CLASS_CLOAKING_DEVICE, A_CLASS_PROJECTILE; plus A_CLASS_ROOT, A_CLASS_EQ_OBJ and
            // A_CLASS_ARMOR and above.
            CCliObjArchetype* simple = new CCliObjArchetype();
            AdoptCompanion(out, simple);
            return;
        }
        }
    }

    CCliObjFactoryArchetype g_CliObjFactory;

    // Retail: 0x00407310
    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply)
    {
        // Called directly (not through the vtable) on the archetype's companion, which
        // CCliObjFactoryArchetype::Create always fills with a CCliObjArchetype or a subclass of
        // it. A false deferApply means apply now and latch CLI_OBJ_FLAG_MATERIALS_REALIZED, so
        // RealizeMaterials then skips its walk.
        return static_cast<CCliObjArchetype*>(companion)->PreloadMaterials(!deferApply);
    }

    void CliTradeLaneAddEffectRef(ICliObj* companion)
    {
        // Called on the equipment archetype's companion with no null test; the equipment is a
        // trade lane, whose companion the factory built as CCliTradeLaneArchetype.
        static_cast<CCliTradeLaneArchetype*>(static_cast<CCliObjArchetype*>(companion))->AddEffectRef();
    }

    int CliTradeLaneReleaseEffectRef(ICliObj* companion)
    {
        // Called the same way.
        return static_cast<CCliTradeLaneArchetype*>(static_cast<CCliObjArchetype*>(companion))->ReleaseEffectRef();
    }

    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance)
    {
        // On the archetype's companion; the game object passes the companion or null with no
        // test, so a null companion reaches the callee, as in the original.
        return static_cast<CCliObjArchetype*>(companion)->PickDistanceRecord(distance);
    }

    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance)
    {
        // On a shield generator's companion (the factory builds CCliShieldGeneratorArchetype for
        // that equipment type).
        return static_cast<CCliShieldGeneratorArchetype*>(static_cast<CCliObjArchetype*>(companion))
            ->PickShieldHitEffect(distance);
    }

    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion)
    {
        // On a munition archetype's companion (CCliMunitionArchetype by the factory table).
        return static_cast<CCliMunitionArchetype*>(static_cast<CCliObjArchetype*>(companion))->PickLiveEffect();
    }

    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open)
    {
        // On a ship archetype's companion (a CCliShipArchetype by the factory table):
        // bay_doors_open_snd or bay_doors_close_snd.
        CCliShipArchetype* const ship = static_cast<CCliShipArchetype*>(static_cast<CCliObjArchetype*>(companion));
        return open ? &ship->BayDoorsOpenSnd : &ship->BayDoorsCloseSnd;
    }

    IDString const* CliSolarDoorSound(ICliObj* companion, bool open)
    {
        // On a solar archetype's companion (a CCliSolarArchetype by the factory table):
        // open_sound or close_sound.
        return static_cast<CCliSolarArchetype*>(static_cast<CCliObjArchetype*>(companion))->DoorSound(open);
    }

    IDString const* CliEngineFlameEffect(ICliObj* companion)
    {
        // The ship object reads this on the companion of an archetype whose class is
        // A_CLASS_ENGINE.
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetFlameEffect();
    }

    IDString const* CliEngineRumbleSound(ICliObj* companion)
    {
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetRumbleSound();
    }

    IDString const* CliEngineCharacterLoopSound(ICliObj* companion)
    {
        return &static_cast<CCliEngineArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetCharacterLoopSound();
    }

    // The reads Gf::ObjectProp makes on the archetype's companion. The same
    // CCliObjArchetype-or-subclass guarantee as above holds.
    char const* CliObjEnvmapMaterial(ICliObj* companion)
    {
        return static_cast<CCliObjArchetype*>(companion)->GetEnvmapMaterial().Value;
    }

    CliVc6Vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion)
    {
        return &static_cast<CCliObjArchetype*>(companion)->GetMaterialPaths();
    }

    char const* CliSolarShapeName(ICliObj* companion)
    {
        // Read by the nav map, among others.
        return static_cast<CCliSolarArchetype*>(companion)->ShapeName();
    }

    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip)
    {
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPickExplicit(engineIndex, blendSource,
                                                                   solarOrShip);
    }

    // Retail: 0x005595a0
    void CliObjRecomputeInstanceLODPick(ICliObj* companion, long engineIndex)
    {
        if (engineIndex == -1)
            return;
        CliObjRecomputeLODPickExplicit(companion, engineIndex, nullptr, false);
    }

    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource)
    {
        // Called by the level_of_detail enumerator.
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPick(blendSource);
    }

    IDString const* CliProjConstEffect(ICliObj* companion)
    {
        return &static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetConstEffect();
    }

    float CliProjConstEffectDelay(ICliObj* companion)
    {
        return static_cast<CCliProjArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetConstEffectDelay();
    }

    char const* CliMunitionHPTrailParent(ICliObj* companion)
    {
        // The read the guided munition makes: the CacheString's text pointer, tested by its
        // first byte.
        return static_cast<CCliMunitionArchetype*>(static_cast<CCliObjArchetype*>(companion))->GetHPTrailParent().Value;
    }

    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion)
    {
        return static_cast<CCliDynamicAsteroidArchetype*>(static_cast<CCliObjArchetype*>(companion))
            ->HasParticleEffect();
    }

    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion)
    {
        return &static_cast<CCliDynamicAsteroidArchetype*>(static_cast<CCliObjArchetype*>(companion))
                    ->GetParticleEffect();
    }

    // Retail: 0x004252d0
    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode)
    {
        for (EquipDesc const* desc = items->begin(); desc != items->End; ++desc)
        {
            CEquipmentArchetype* const arch = GetEquipment(desc->ArchID);
            if (arch == nullptr)
                continue;
            if (desc->IsInternal())
                continue;
            if (!desc->Equipped)
                continue;
            arch->Companion->Load(loadMode);
        }
    }

    // Helpers local to this file.
    namespace
    {
        // The per-instance body of HookUpInstanceTreeMaterials (the instance, then each related
        // instance): for every LOD index from the last down, select it and hook up the
        // instance's materials through IMatHookUp.
        void HookUpInstanceMaterials(InstanceIndex instance)
        {
            int count = 0;
            DALib::g_Renderer->GetInstanceLODCount(instance, &count);
            for (int index = 0; index < count; ++index)
            {
                DALib::g_Renderer->SetInstanceLOD(instance, count - index - 1);
                void* hook = nullptr;
                if (DALib::g_Engine->QueryInstance(instance, Iids::g_MatHookUp, &hook) >= 0)
                {
                    IMatHookUp* const matHook = static_cast<IMatHookUp*>(hook);
                    matHook->HookUpMaterials();
                    matHook->Release();
                }
            }
        }
    } // namespace

    // Retail: 0x00425480
    void HookUpInstanceTreeMaterials(long engineIndex)
    {
        const InstanceIndex instance = engineIndex;
        HookUpInstanceMaterials(instance);
        // The related-instance cursor starts from -1 and ends at -1.
        const InstanceIndex NO_INSTANCE = -1;
        InstanceIndex related = DALib::g_Engine->GetRelatedInstance(instance, 1, NO_INSTANCE);
        while (related != NO_INSTANCE)
        {
            HookUpInstanceMaterials(related);
            related = DALib::g_Engine->GetRelatedInstance(instance, 1, related);
        }
    }
}
