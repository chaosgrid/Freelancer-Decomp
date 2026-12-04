// The level-of-detail ranges of the client archetypes: the [LOD] sections of an archetype's
// ini (a list of FLODNode, one per part), their copy, and their application to the renderer's
// LOD levels with the two level_of_detail globals.
//
// Retail: freelancer.exe, Client\cmn\ArchLod.cpp (0x00401ed0..0x00402580).

#include "ArchLod.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

namespace Archetype
{
    // Types and helpers local to this file.
    namespace
    {
        FLODNode* MakeLODNode()
        {
            FLODNode* node = new FLODNode();
            memset(node, 0, sizeof(FLODNode));
            node->ranges[0] = -1.0f;
            node->minSpecLOD = 1;
            return node;
        }

        // ArchLod apply context (stack block built by FUN_004021b0 before FUN_00401ed0).
        struct ArchLODContext
        {
            FLODNode* head;       // +0x00
            float maxDistance;    // +0x04  written by apply; returned as m_LODPick
            int unused08;         // +0x08  setnz(bSolarOrShip) — unread by 00401ed0 body
            int minSpecCap;       // +0x0C  MinSpecLOD when global mute set
            float distanceScale;  // +0x10  DAT_006101d4
        };

        // DAT_00616470 / DAT_006101d4 — ArchLod global mute + distance scale.
        unsigned char g_ArchLODMute = 0;
        float g_ArchLODScale = 1.0f;
        unsigned char g_ArchLODWarned = 0;

        // .rdata DAT_005c7478 (float 15000.0) and DAT_005c7410 (double 0.700208).
        static float const ARCH_LOD_FAR_CUTOFF = 15000.0f;
        static double const ARCH_LOD_RANGE_SCALE = 0.700208;

        // FUN_00401ed0 (cdecl, returns 1 on every path) -- the LOD ranges of one mesh onto the
        // renderer. EnumerateArchetypeChildren calls it with (parent, child, 0, context), and
        // FUN_004021b0 directly with (-1, mesh, 0, context). Nothing is null-tested.
        // The node's floats are read raw from the node base (Ranges, then whatever follows at
        // +0x20.. when the renderer reports more than eight levels), as retail indexes them.
        int __cdecl ApplyArchLODRanges(ArchetypeIndex parentOrNeg1, ArchetypeIndex meshHandle, int /*Zero*/,
                                       void* contextRaw)
        {
            ArchLODContext* const ctx = static_cast<ArchLODContext*>(contextRaw);

            // The call's result is not read.
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(meshHandle, &lodCount);
            if (lodCount == 0)
                return 1;

            // The part name is the child record's first member; none -> "Root".
            IEngine* const engine2 = reinterpret_cast<IEngine*>(DALib::g_Engine2);
            char const* partName =
                static_cast<char const*>(engine2->FindArchetypeChild(parentOrNeg1, meshHandle));
            if (partName == nullptr)
                partName = "Root";

            // More than eight levels: always formatted, reported once (DAT_00616471 latch).
            if (lodCount > 8)
            {
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "number of lods(%d) in mesh exceeded max lods(%d) for %s", lodCount, 8,
                          partName);
                if (g_ArchLODWarned == 0)
                {
                    g_ArchLODWarned = 1;
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                          "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0x6a, message);
                }
            }

            // The first node whose part CRC is 0 or matches; no list, or no match -> done.
            unsigned long const partCRC = DACOM_CRC::GetCRC32(partName);
            FLODNode* const head = ctx->head;
            FLODNode* match = head;
            if (match == nullptr)
                return 1;
            while (match->objCRC != 0 && match->objCRC != partCRC)
            {
                match = match->next;
                if (match == nullptr)
                    return 1;
            }
            float const* const raw = match->ranges;

            // The first "previous" range is stored as a float; the cap is clamped (signed) to
            // the level count.
            head->unk28 = 1;
            match->unk28 = 1;
            float priorScaled = (float)((double)raw[0] *
                                                   (double)ctx->distanceScale *
                                                   ARCH_LOD_RANGE_SCALE);
            int cap = ctx->minSpecCap;
            if (cap > lodCount)
                cap = lodCount;

            // Both compares are false when unordered (x87).
            bool farClamp = false;
            if ((double)raw[lodCount] < (double)ARCH_LOD_FAR_CUTOFF &&
                (double)g_ArchLODScale * (double)raw[lodCount] >
                    (double)ARCH_LOD_FAR_CUTOFF)
                farClamp = true;

            // The levels below the cap get the ranges (0, 0); an ordered negative next range
            // warns and stops there.
            int applied = 0;
            if (cap > 0)
            {
                int index = 0;
                for (; index < cap; ++index)
                {
                    if ((double)raw[index + 1] < 0.0)
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              "E:\\FL\\Scratch\\Source\\Client\\cmn\\ArchLod.cpp", 0xa0,
                              "top lod specified more than the number of lods in the file???");
                        break;
                    }
                    DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, 0.0f, 0.0f);   // +0x3c
                }
                applied = index;
            }

            if (applied >= lodCount)
                return 1;

            // Unordered is not greater; the maximum is copied as a dword.
            if ((double)raw[applied] > (double)ctx->maxDistance)
                ctx->maxDistance = raw[applied];

            // Every remaining level I takes the NEXT range, R = range[I + 1]; a negative or
            // unordered one ends the walk. With the far clamp, R becomes I + 15000 (kept in
            // double, as on the x87 stack). The current range is the next "previous".
            int index = applied;
            do
            {
                double range = (double)raw[index + 1];
                if (!(range >= 0.0))
                    return 1;
                if (farClamp &&
                    range * (double)ctx->distanceScale >
                        (double)ARCH_LOD_FAR_CUTOFF)
                    range = (double)index + (double)ARCH_LOD_FAR_CUTOFF;
                float const currentScaled = (float)(ARCH_LOD_RANGE_SCALE * range);
                if (range > (double)ctx->maxDistance)
                    ctx->maxDistance = (float)range;
                DALib::g_Renderer->SetArchetypeLODRange(meshHandle, index, priorScaled, currentScaled);
                DALib::g_Renderer->SetArchetypeRootLODSelection(meshHandle, reinterpret_cast<void*>(-1),
                                        (unsigned long)ctx->unused08);
                priorScaled = currentScaled;
                ++index;
            } while (index < lodCount);

            return 1;
        }

        // FUN_004021b0 — thiscall on LodHead; blends optional source, then ApplyArchLODRanges.
        float ComputeLODPickThis(FLODNode* lodHead, long engineIndex, float const* blendSource,
                                 bool solarOrShip)
        {
            float const result = -1.0f;

            // A blend source that is neither null nor the list itself, with a list: every node
            // takes the source's ranges up to the first negative or unordered one, at most
            // eight, copied as dwords, then -1.0f in the slot after the last copied one.
            if (blendSource != nullptr && blendSource != reinterpret_cast<float const*>(lodHead) &&
                lodHead != nullptr)
            {
                FLODNode* node = lodHead;
                while (node != nullptr)
                {
                    int i = 0;
                    while (i < 8)
                    {
                        if (!((double)blendSource[i] >= 0.0))
                            break;
                        node->ranges[i] = blendSource[i];
                        i += 1;
                    }
                    float* const slot =
                        reinterpret_cast<float*>(reinterpret_cast<char*>(node) + i * 4);
                    *slot = -1.0f;
                    node = node->next;
                }
            }

            if (engineIndex == -1)
                return result;

            // With DAT_00616470 set the cap is the head's +0x2c (read without a null test).
            ArchLODContext ctx;
            ctx.head = lodHead;
            ctx.maxDistance = -1.0f;
            ctx.unused08 = solarOrShip ? 1 : 0;
            ctx.minSpecCap = 0;
            ctx.distanceScale = g_ArchLODScale;
            if (g_ArchLODMute != 0)
                ctx.minSpecCap = lodHead->minSpecLOD;

            // A compound archetype runs FUN_00401ed0 over its children; otherwise on itself. The
            // answer is the context's maximum.
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle) != 0)
            {
                DALib::g_Engine->EnumerateArchetypeChildren(handle, ApplyArchLODRanges, &ctx);
                return ctx.maxDistance;
            }
            ApplyArchLODRanges(-1, handle, 0, &ctx);
            return ctx.maxDistance;
        }
    } // namespace

    void FreeLODList(FLODNode* head)
    {
        FLODNode* node = head;
        while (node != nullptr)
        {
            FLODNode* next = node->next;
            delete node;
            node = next;
        }
    }

    // FUN_00402310 — LODranges / MinSpecLOD into the current node pointer.
    bool ReadLODValue(INIReader* reader, FLODNode** nodeSlot)
    {
        if (reader->IsValue("LODranges"))
        {
            if (*nodeSlot == nullptr)
                *nodeSlot = MakeLODNode();

            FLODNode* node = *nodeSlot;
            unsigned index = 0;
            while (!reader->IsValueEmpty(index) && index < 8)
            {
                node->ranges[index] = reader->GetValueFloat(index);
                index += 1;
            }
            float* termSlot = reinterpret_cast<float*>(
                reinterpret_cast<char*>(node) + index * 4);
            *termSlot = -1.0f;
            if (index < 3)
                node->minSpecLOD = 0;
            return true;
        }

        if (reader->IsValue("MinSpecLOD"))
        {
            if (*nodeSlot != nullptr)
                (*nodeSlot)->minSpecLOD = reader->GetValueInt(0);
            return true;
        }

        return false;
    }

    // FUN_004023f0 — [LOD] header into linked list at ICliObj+0x04.
    void ApplyLODSection(FLODNode** head, INIReader* reader)
    {
        FLODNode* node = nullptr;
        if (!reader->ReadValue())
            return;

        do
        {
            if (reader->IsValue("obj"))
            {
                node = MakeLODNode();
                char const* name = reader->GetValueString();
                node->objCRC = DACOM_CRC::GetCRC32(name);
            }
            else
                ReadLODValue(reader, &node);
        } while (reader->ReadValue());

        if (node == nullptr)
            return;

        if (node->ranges[0] < 0.0f)
        {
            delete node;
            return;
        }

        node->next = *head;
        *head = node;
    }

    // FUN_004022b0
    void SetArchLODGlobals(unsigned char mute, float scale)
    {
        g_ArchLODMute = mute;
        g_ArchLODScale = scale;
    }

    // FUN_004022d0
    unsigned char GetArchLODGlobals(float* outScale)
    {
        if (outScale != nullptr)
            *outScale = g_ArchLODScale;
        return g_ArchLODMute;
    }

    // FUN_004022f0 — cdecl thunk: (EngineIndex, LodHead, BlendSource, bSolarOrShip).
    float ComputeLODPick(long engineIndex, FLODNode* lodHead, int blendSource,
                         bool solarOrShip)
    {
        float const* blend = reinterpret_cast<float const*>(
            (ptrdiff_t)blendSource);
        return ComputeLODPickThis(lodHead, engineIndex, blend, solarOrShip);
    }

    // FUN_00402580 is BindRendererLods (PartCache.h); this file has no caller of it.

    // FUN_00402500 (cdecl; every Redefine and the base Inherit 00406970). Frees the chain
    // in *DestSlot, then copies Source node by node -- but retail uses *DestSlot itself as
    // the walking cursor: each pass stores the new node there, links it after the previous
    // one, then overwrites *DestSlot with the new node's +0x30 (copied from the source
    // node, i.e. the source's next). On return *DestSlot therefore holds the source tail's
    // Next -- null -- and the copied nodes are unreachable (leaked). Every caller then sees
    // an empty LOD list (m_LODPick -1). The port makes the same empty slot without building
    // the copies.
    //
    // Retail UB, safety fix (deviations.md, "FUN_00402500 aliasing"): the base Inherit
    // 00406970 calls this after its memberwise copy, so *DestSlot == Source there and retail
    // frees the donor's chain and then reads the freed nodes. The port does not free a
    // chain that is also the source; the recipient still ends with an empty slot, as in
    // retail. Shipped
    // data never takes that path (only [Light] archetypes use inherit=, and CliEQLight's
    // Inherit 0040b0a0 does not call this).
    void CopyLODChain(FLODNode** destSlot, FLODNode* source)
    {
        if (*destSlot != source)
            FreeLODList(*destSlot);
        *destSlot = nullptr;
    }
}
