// The ALE node-library data: the readers of ramps, node properties and node links, and the
// writers of node properties.
// Declared in NodeLibraryFile.h.
//
// Retail: alchemy.dll, Src\Alchemy\FxNodeLibrary.cpp.

#include "Shared.h"
#include "NodeLibraryFile.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

// CGenericFXObjectBase's definition, for IntegratePool / ApplyFieldsToPool (its friends);
// included here rather than in NodeLibraryFile.h to avoid an include cycle.
#include "GenericFXObjectBase.h"
#include "FXParticleAppearance.h" // ParticleAppRecord (the g_PoolParticle record)

// The concrete ramp classes the node-lib readers construct with `new`, as retail does
// (FUN_06229eb0 / FUN_06229f00 children, the FUN_06227c70 IAnimatedSingle children).
#include "Ramp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

namespace AlchemyImpl
{
    const unsigned long ALE_VERSION10_BITS = 0x3F800000; // 1.0f DAT_0624bac4
    const unsigned long ALE_VERSION11_BITS = 0x3F8CCCCD; // 1.1f
    template <typename InterfaceType>
    struct AlchemyReaderRef
    {
        InterfaceType* m_Pointer;

        explicit AlchemyReaderRef(InterfaceType* inPointer = nullptr) : m_Pointer(inPointer) {}
        AlchemyReaderRef(const AlchemyReaderRef&) = delete;
        AlchemyReaderRef& operator=(const AlchemyReaderRef&) = delete;
        ~AlchemyReaderRef() { ReleaseDescriptorSlot(m_Pointer); }

        InterfaceType* Detach()
        {
            InterfaceType* result = m_Pointer;
            m_Pointer = nullptr;
            return result;
        }
    };

    // FUN_0622ae40: target mutations are interleaved with the chunk reads.
    int ReadRampSingleBlock(ALEChunk* chunk, IRampSingle* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, 1) < 0)
            return -6;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, 1);
        if (result < 0)
            return -6;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            float value;
            result = chunk->ReadBytes(&value, 4);
            if (result < 0)
                return -6;
            target->AddKey(time, &value);
        }
        return result;
    }

    // FUN_0622af10: mode/count bytes followed by time and three-float colour.
    int ReadRampColorBlock(ALEChunk* chunk, IRampColor* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, 1) < 0)
            return -6;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, 1);
        if (result < 0)
            return -6;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            float rgb[3];
            result = chunk->ReadBytes(rgb, 0xC);
            if (result < 0)
                return -6;
            target->AddKey(time, rgb);
        }
        return result;
    }

    static void DumpUnknownRampVersion(int line)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
              line, "Unknown version");
    }

    // FUN_06227a20: Reset, header, SetWeight, keys, then SetLoopType.
    int ReadAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        float weight;
        if (chunk->ReadBytes(&weight, 4) < 0)
            return -6;
        unsigned short loopType;
        if (chunk->ReadBytes(&loopType, 2) < 0)
            return -6;
        unsigned short keyCount;
        int result = chunk->ReadBytes(&keyCount, 2);
        if (result < 0)
            return -6;
        target->SetWeight(weight);
        for (unsigned short index = 0; index < keyCount; ++index)
        {
            float time;
            float value[3] = {0.0f, 0.0f, 0.0f};
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            result = chunk->ReadBytes(value, 0xC);
            if (result < 0)
                return -6;
            target->AddKey(time, value);
        }
        if (target->SetLoopType(loopType) == GR_OK || loopType == 0)
            return result;

        g_Fdump(FDUMP_WARNING, g_FdumpWarningFmt,
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
              0x150, "Failed to set non-zero loop type for animated single on load.\n");
        return -1;
    }

    // FUN_06227c70: the temporary child exists before its time is read.
    int ReadAnimatedSingleRamp(ALEChunk* chunk, INestedSingleRamp* outer,
                               unsigned long versionBits)
    {
        if (outer == nullptr)
            return -1;
        outer->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
            const int result = ReadAnimatedSingleBlock(chunk, child.m_Pointer);
            if (result < 0)
                return -6;
            outer->AddKey(0.0f, child.m_Pointer);
            return result;
        }
        if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return -6;
            outer->SetMode(mode);
            unsigned char count;
            int result = chunk->ReadBytes(&count, 1);
            if (result < 0)
                return -6;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return -6;
                result = ReadAnimatedSingleBlock(chunk, child.m_Pointer);
                if (result < 0)
                    return -6;
                outer->AddKey(time, child.m_Pointer);
            }
            return result;
        }
        DumpUnknownRampVersion(0x198);
        return -1;
    }

    // FUN_062280a0: packed modes and, under the header sign gate, nine channels.
    int ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim,
                              unsigned long versionBits)
    {
        if (anim == nullptr)
            return -1;
        signed char header[4];
        int result = chunk->ReadBytes(header, 4);
        if (result < 0)
            return -6;
        anim->SetPackedModes((unsigned long)(long)header[0],
                             (unsigned long)(long)header[1],
                             (unsigned long)(long)header[2]);
        if (header[3] >= 0)
            return result;
        for (unsigned long channel = 0; channel < 9; ++channel)
        {
            AlchemyReaderRef<IDAComponent> child;
            anim->GetChild(channel, &child.m_Pointer);
            result = ReadAnimatedSingleRamp(chunk,
                                            static_cast<INestedSingleRamp*>(child.m_Pointer),
                                            versionBits);
            if (result < 0)
                return -6;
        }
        anim->UpdateChannelFlags();
        return result;
    }

    // FUN_062291a0 case 0x200. Empty children receive a zero key only after
    // the version-specific read completed; every getter reloads the live key count.
    static void ReadNestedSingleRamp(ALEChunk* chunk, INestedSingleRamp* ramp,
                                      unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampSingle> child(new CRampSingle());
            if (ReadRampSingleBlock(chunk, child.m_Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.m_Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, 1) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampSingle> child(new CRampSingle());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return;
                if (ReadRampSingleBlock(chunk, child.m_Pointer) < 0)
                    return;
                ramp->AddKey(time, child.m_Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(0x104);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IDAComponent> child;
            ramp->GetKeyValue(index, &child.m_Pointer);
            IRampSingle* track = static_cast<IRampSingle*>(child.m_Pointer);
            if (track->GetKeyCount() == 0)
            {
                const float zero = 0.0f;
                track->AddKey(0.0f, &zero);
            }
        }
    }

    // FUN_062291a0 case 0x201, with the retail grey default for empty colour tracks.
    static void ReadNestedColorRamp(ALEChunk* chunk, IRampColorRamp* ramp,
                                     unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampColor> child(new CRampColor());
            if (ReadRampColorBlock(chunk, child.m_Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.m_Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, 1) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampColor> child(new CRampColor());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return;
                if (ReadRampColorBlock(chunk, child.m_Pointer) < 0)
                    return;
                ramp->AddKey(time, child.m_Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(0x104);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IRampColor> child;
            ramp->GetKeyValue(index, &child.m_Pointer);
            if (child.m_Pointer->GetKeyCount() == 0)
            {
                const float grey[3] = {0.8f, 0.8f, 0.8f};
                child.m_Pointer->AddKey(0.0f, grey);
            }
        }
    }


    // The helpers below call IGenericFx (AlchemyInternal.h) on the stored node pointer with
    // no QueryInterface, as retail does (0x0621f537 calls [node+0x2c] directly).
    IGenericFx* AsFXNode(void* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    // FUN_06201e90: PUSH child; CALL [child+0x28]; TEST EAX.
    IDAComponent* CallGetAttachParent(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetAttachParent() : nullptr;
    }

    IDAComponent* CallGetFirstChild(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetFirstChild() : nullptr;
    }

    IDAComponent* CallGetNextSibling(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetNextSibling() : nullptr;
    }

    // FUN_06201e00: node-tree link (sort-key ordered), not a particle update.
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child)
    {
        IGenericFx* const parentNode = AsFXNode(parent);
        IGenericFx* const childNode = AsFXNode(child);
        childNode->SetParent(parent);
        IDAComponent* const first = parentNode->GetFirstChild();
        if (first == nullptr)
        {
            parentNode->SetFirstChild(child);
            return;
        }
        const int childKey = childNode->GetSortKey();
        IDAComponent* cursor = parentNode->GetFirstChild();
        IDAComponent* prev = nullptr;
        while (cursor != nullptr)
        {
            if (AsFXNode(cursor)->GetSortKey() > childKey)
                break;
            prev = cursor;
            cursor = AsFXNode(cursor)->GetNextSibling();
        }
        if (prev != nullptr)
            AsFXNode(prev)->SetNextSibling(child);
        else
            parentNode->SetFirstChild(child);
        if (cursor != nullptr)
            AsFXNode(cursor)->SetPrevSibling(child);
        childNode->SetPrevSibling(prev);
        childNode->SetNextSibling(cursor);
    }

    // The type word of a property in an ALE node-library stream: the FXPropKind in the low
    // 15 bits, and for a bool its value in bit 15.
    const unsigned long NODE_LIB_TYPE_KIND_MASK = 0x7FFF;
    const unsigned long NODE_LIB_TYPE_BOOL_SET = 0x8000;

    // LAB_06228d74: DAT_062563a8 pairs until key==0.
    unsigned long RemapNodeLibHash(unsigned long hash)
    {
        if (hash == 0xEE1429BA)
            return 0xFE077E05;
        if (hash == 0xF0382D6B)
            return 0x0C53B008;
        return hash;
    }

    // LAB_06228da0: version==1.0 remaps 0x100/101/102 → 0x200/201/202 (DAT_06256390).
    unsigned long RemapNodeLibKind(unsigned long kind, unsigned long versionBits)
    {
        if (versionBits != ALE_VERSION10_BITS)
            return kind;
        if (kind == FX_PROP_SINGLE_RAMP)
            return FX_PROP_SINGLE_RAMP_RAMP;
        if (kind == FX_PROP_COLOR_RAMP)
            return FX_PROP_COLOR_RAMP_RAMP;
        if (kind == FX_PROP_ANIMATED_SINGLE)
            return FX_PROP_ANIMATED_SINGLE_RAMP;
        return kind;
    }

    static const char g_FXNodeLibraryCppPath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp";

    // FUN_062291a0: one property; its caller ignores EAX and continues the stream.
    static void ReadNodeLibProperty(ALEChunk* chunk, IFxNodePropertySet* set,
                                    unsigned long hash, unsigned long type,
                                    unsigned long versionBits)
    {
        const unsigned long kind = type & NODE_LIB_TYPE_KIND_MASK;
        if (kind == FX_PROP_BOOL)
        {
            set->SetPropBool(hash, (type & NODE_LIB_TYPE_BOOL_SET) == NODE_LIB_TYPE_BOOL_SET ? 1 : 0);
        }
        else if (kind == FX_PROP_INT || kind == FX_PROP_FLOAT)
        {
            unsigned long value;
            if (chunk->ReadBytes(&value, 4) < 0)
                return;
            if (kind == FX_PROP_INT)
            {
                set->SetPropInt(hash, value);
            }
            else
            {
                float floatValue;
                BitCopy(floatValue, value); // a file dword, passed on unchanged
                set->SetPropFloat(hash, floatValue);
            }
        }
        else if (kind == FX_PROP_NAME)
        {
            char name[ALE_NAME_MAX];
            if (chunk->ReadString(name, ALE_NAME_MAX) < 0)
                return;
            set->SetPropName(hash, name);
        }
        else if (kind == FX_PROP_PAIR)
        {
            unsigned long pair[2];
            if (chunk->ReadBytes(pair, 8) < 0)
                return;
            set->SetPropPair(hash, pair);
        }
        else if (kind == FX_PROP_SINGLE_RAMP)
        {
            AlchemyReaderRef<IRampSingle> ramp;
            set->GetPropSingleRamp(hash, &ramp.m_Pointer);
            ReadRampSingleBlock(chunk, ramp.m_Pointer);
        }
        else if (kind == FX_PROP_COLOR_RAMP)
        {
            AlchemyReaderRef<IRampColor> ramp;
            set->GetPropColorRamp(hash, &ramp.m_Pointer);
            ReadRampColorBlock(chunk, ramp.m_Pointer);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE)
        {
            AlchemyReaderRef<IFxAnimatedSingle> single;
            set->GetPropAnimatedSingle(hash, &single.m_Pointer);
            ReadAnimatedSingleBlock(chunk, single.m_Pointer);
        }
        else if (kind == FX_PROP_TRANSFORM)
        {
            AlchemyReaderRef<IAnimatedTransform> anim;
            set->GetPropTransform(hash, &anim.m_Pointer);
            ReadAnimatedTransform(chunk, anim.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropSingleRampRamp(hash, &ramp.m_Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.m_Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxRampSingleRamp", &created.m_Pointer);
                ramp.m_Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            if (ramp.m_Pointer != nullptr)
                ReadNestedSingleRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_COLOR_RAMP_RAMP)
        {
            AlchemyReaderRef<IRampColorRamp> ramp;
            set->GetPropColorRampRamp(hash, &ramp.m_Pointer);
            if (ramp.m_Pointer != nullptr)
                ReadNestedColorRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropAnimatedSingleRamp(hash, &ramp.m_Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.m_Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxAnimatedSingleRamp", &created.m_Pointer);
                ramp.m_Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            ReadAnimatedSingleRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_FXNodeLibraryCppPath, 0x345,
                  "Unknown type of property");
        }
    }


    // The node library loader's property loop (0x06228d44..0x06228dfd), using its
    // already-acquired set: {Type u16 (0 or a short read ends it), Hash (a short read ends
    // it), the hash remap table 0x062563a8, for a 1.0 file the type remap 0x06256390 on
    // the whole 16-bit type, FUN_062291a0}. Nothing a property does ends the loop.
    // Returns 0 when a zero type ended it, -1 on a short read.
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits)
    {
        int result = 0;
        for (;;)
        {
            unsigned short type = 0;
            if (chunk->ReadBytes(&type, 2) < 0)
            {
                result = -1;
                break;
            }
            if (type == 0)
                break;
            unsigned long hash = 0;
            if (chunk->ReadBytes(&hash, 4) < 0)
            {
                result = -1;
                break;
            }
            hash = RemapNodeLibHash(hash);
            const unsigned long remappedType =
                RemapNodeLibKind((unsigned long)type, versionBits);
            ReadNodeLibProperty(chunk, set, hash, remappedType, versionBits);
        }
        return result;
    }

    // Types and helpers local to this file.
    namespace
    {
        // The context FUN_062281c0 hands LAB_06228350 ([ESP+0x24] = {0, &chunk, set}).
        struct NodeWriteContext
        {
            ALEChunk* chunk;
            IFxNodePropertySet* set;
        };

        // FUN_0622ace0 (Chunk, Ramp; cdecl): Mode (+0x30) and key count (+0x38) as one
        // byte each, then per key GetKeyTime (+0x20) and GetKeyValue (+0x24), four bytes
        // each. Write results are ignored throughout the writer.
        void WriteRampSingleBlock(ALEChunk* chunk, IRampSingle* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float value = 0.0f;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &value);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(&value, 4);
            }
        }

        // FUN_0622ad90: the same over FxRampColor -- Mode +0x34, count +0x3c, GetKeyTime
        // +0x24, GetKeyRGB +0x28 (twelve bytes).
        void WriteRampColorBlock(ALEChunk* chunk, IRampColor* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float rgb[3];
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyRGB(index, rgb);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(rgb, 0xC);
            }
        }

        // FUN_06227950 (Chunk, Single; cdecl): GetWeight (+0x1c), GetKeyCount (+0x14),
        // GetLoopType (+0x40); the weight (4), the loop type's low word and the count's
        // low word; per key (u16 index) a zeroed triple, GetKeyTime (+0x2c) and
        // GetKeyValue (+0x30), then the time (4) and the triple (12).
        void WriteAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* single)
        {
            float weight = 0.0f;
            single->GetWeight(&weight);
            const unsigned long keyCount = (unsigned long)single->GetKeyCount();
            unsigned long loopType = 0;
            single->GetLoopType(&loopType);
            chunk->WriteBytes(&weight, 4);
            chunk->WriteBytes(&loopType, 2);
            chunk->WriteBytes(&keyCount, 2);
            const unsigned short count = (unsigned short)keyCount;
            for (unsigned short index = 0; index < count; ++index)
            {
                float value[3] = {0.0f, 0.0f, 0.0f};
                float time = 0.0f;
                single->GetKeyTime(index, &time);
                single->GetKeyValue(index, value);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(value, 0xC);
            }
        }

        // The nested writers LAB_06228350 inlines for kinds 0x200 / 0x202 and FUN_06227ef0
        // for each channel: Mode (+0x30) and count (+0x38) bytes, then per key GetKeyTime
        // (+0x20), GetKeyValue (+0x24, AddRef'd) -> the time and the child block, and the
        // child released.
        void WriteRampSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteRampSingleBlock(chunk, static_cast<IRampSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        void WriteAnimatedSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteAnimatedSingleBlock(chunk, static_cast<IFxAnimatedSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        // Kind 0x201 inline (0x06228767): Mode +0x34, count +0x3c, GetKeyTime +0x24,
        // GetKeyValue +0x28 (AddRef'd), FUN_0622ad90 per child.
        void WriteRampColorRampBlock(ALEChunk* chunk, IRampColorRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IRampColor* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteRampColorBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // FUN_06227ef0 (Chunk, Anim; cdecl): GetPackedModes (+0x28) into header bytes 0..2,
        // UpdateChannelFlags (+0x18), GetChannelFlags (+0x1c); byte 3 = 0 when the flags
        // are 0x1ff, else 0x80 (`SETE; DEC; AND 0x80`); the four bytes; then unless the
        // flags are 0x1ff each of the nine channels (GetChild +0x14, AddRef'd) as a nested
        // animated-single ramp, released.
        void WriteAnimatedTransformBlock(ALEChunk* chunk, IAnimatedTransform* anim)
        {
            unsigned long modes[3] = {0, 0, 0};
            anim->GetPackedModes(&modes[0], &modes[1], &modes[2]);
            unsigned char header[4];
            header[0] = (unsigned char)modes[0];
            header[1] = (unsigned char)modes[1];
            header[2] = (unsigned char)modes[2];
            anim->UpdateChannelFlags();
            unsigned long flags = 0;
            anim->GetChannelFlags(&flags);
            header[3] = flags == CHANNEL_ALL_IDENTITY ? 0 : 0x80;
            chunk->WriteBytes(header, 4);
            if (flags == CHANNEL_ALL_IDENTITY)
                return;
            for (unsigned long channel = 0; channel < 9; ++channel)
            {
                IDAComponent* childObject = nullptr;
                anim->GetChild(channel, &childObject);
                INestedSingleRamp* const child = static_cast<INestedSingleRamp*>(childObject);
                WriteAnimatedSingleRampBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // LAB_06228350 (Row, Context; cdecl), the save's enumeration callback: Node_ClassName
        // (0xF54EF296) is skipped (the save writes it before the list); the type is the
        // row's kind (low word), with 0x8000 when a bool reads non-zero (+0x1c); the type
        // (2) and hash (4); then per kind the getter and its bytes. Getter results are not
        // tested and no ramp is null-checked (every row a set enumerates is one its own
        // getters serve). Always returns 0, so the walk visits every row.
        int WriteNodeProperty(const NodePropertyRow* row, void* contextRaw)
        {
            if (row->hash == NODE_CLASS_NAME_HASH)
                return 0;
            NodeWriteContext* const context = static_cast<NodeWriteContext*>(contextRaw);
            ALEChunk* const chunk = context->chunk;
            IFxNodePropertySet* const set = context->set;
            const unsigned long hash = row->hash;
            const unsigned long kind = row->kind;

            unsigned short type = (unsigned short)kind;
            if (kind == FX_PROP_BOOL)
            {
                unsigned char value = 0;
                set->GetPropBool(hash, &value);
                if (value != 0)
                    type = (unsigned short)(type | NODE_LIB_TYPE_BOOL_SET);
            }
            chunk->WriteBytes(&type, 2);
            chunk->WriteBytes(&hash, 4);

            if (kind == FX_PROP_BOOL)
            {
            }
            else if (kind == FX_PROP_INT)
            {
                unsigned long value = 0;
                set->GetPropInt(hash, &value);
                chunk->WriteBytes(&value, 4);
            }
            else if (kind == FX_PROP_FLOAT)
            {
                float value = 0.0f;
                set->GetPropFloat(hash, &value);
                chunk->WriteBytes(&value, 4);
            }
            else if (kind == FX_PROP_SINGLE_RAMP)
            {
                IRampSingle* ramp = nullptr;
                set->GetPropSingleRamp(hash, &ramp);
                WriteRampSingleBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP)
            {
                IRampColor* ramp = nullptr;
                set->GetPropColorRamp(hash, &ramp);
                WriteRampColorBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE)
            {
                IFxAnimatedSingle* single = nullptr;
                set->GetPropAnimatedSingle(hash, &single);
                WriteAnimatedSingleBlock(chunk, single);
                if (single != nullptr)
                    single->Release();
            }
            else if (kind == FX_PROP_NAME)
            {
                const char* name = nullptr;
                set->GetPropName(hash, &name);
                chunk->WriteString(name);
            }
            else if (kind == FX_PROP_PAIR)
            {
                unsigned long pair[2];
                set->GetPropPair(hash, pair);
                chunk->WriteBytes(pair, 8);
            }
            else if (kind == FX_PROP_TRANSFORM)
            {
                IAnimatedTransform* anim = nullptr;
                set->GetPropTransform(hash, &anim);
                WriteAnimatedTransformBlock(chunk, anim);
                if (anim != nullptr)
                    anim->Release();
            }
            else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropSingleRampRamp(hash, &ramp);
                WriteRampSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP_RAMP)
            {
                IRampColorRamp* ramp = nullptr;
                set->GetPropColorRampRamp(hash, &ramp);
                WriteRampColorRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropAnimatedSingleRamp(hash, &ramp);
                WriteAnimatedSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else
            {
                // 0x062289a7.
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_FXNodeLibraryCppPath, 0x257,
                      "Unknown type of property");
            }
            return 0;
        }
    } // namespace

    // FUN_062281c0's per-node body (0x0622826f..0x062282f7): the node's set (outer +0x80),
    // its Node_ClassName (+0x48) as a string, the set's rows through LAB_06228350
    // (+0x5c), a zero u16, the set released. Write results are ignored; returns 0.
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node)
    {
        struct PropertySetReference
        {
            PropertySetReference() : set(nullptr) {}
            ~PropertySetReference()
            {
                if (set != nullptr)
                    set->Release();
            }
            IFxNodePropertySet* set;
        } owner;
        AsFXNode(node)->GetPropertySet(&owner.set); // 0x06228280
        const char* className = nullptr;
        owner.set->GetPropName(NODE_CLASS_NAME_HASH, &className);
        chunk->WriteString(className);
        NodeWriteContext context;
        context.chunk = chunk;
        context.set = owner.set;
        owner.set->EnumerateProps(&WriteNodeProperty, &context);
        const unsigned short end = 0;
        chunk->WriteBytes(&end, 2);
        return 0;
    }
} // namespace AlchemyImpl
