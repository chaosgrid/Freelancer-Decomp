// CChannelArchetypeObject, the g_ChannelArchetype component.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class ChannelArchetypeObject.

#pragma once

#include "EngBase/EngBase.h"

// g_ChannelArchetype, operator_new(0x20). LAB_0661d8d0 loads a 0xC-byte Header plus a Frames blob.
struct CChannelArchetypeObject : IChannelArchetype
{
private:
    unsigned long m_FrameCount;
    float m_SampleRate;
    unsigned long m_Flags;
    unsigned char* m_Frames;
    unsigned long m_Stride;
    float m_Duration;
    unsigned long m_RefCount;

public:
    void SetRefCount(unsigned long value) { m_RefCount = value; }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Load(IFileSystem* fileSystem) override;
    Genresult DACOM_API GetDuration(float* out) override;
    Genresult DACOM_API GetFlags(unsigned long* out) override;
    Genresult DACOM_API Sample(float time, const unsigned char** outA, const unsigned char** outB,
                                float* alpha) override;
    Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                    const unsigned char** outHi, float* timeLo, float* timeHi,
                                    float* alpha) override;
    Genresult DACOM_API GetFrame(unsigned char last, const unsigned char** out) override;
    Genresult DACOM_API CollectRange(float time0, float time1, float* outKeys,
                                        unsigned long capacity, unsigned long* count) override;
    Genresult DACOM_API CollectAt(float time, float* outKeys, unsigned long capacity,
                                     unsigned long* count) override;

    // FUN_0661d730. Defined in ChannelArch.cpp.
    void InnerCtor();

    // FUN_0661d750. Defined in ChannelArch.cpp.
    void Teardown();

    // FUN_0661d7a0. Defined in ChannelArch.cpp.
    const unsigned char* FramePayload(unsigned long index) const;

    // FUN_0661d820. Defined in ChannelArch.cpp.
    double FrameTime(unsigned long index) const;

    // FUN_0661d820. Defined in ChannelArch.cpp.
    unsigned long FrameIndexAt(float time) const;

    // FUN_0661db70. Defined in ChannelArch.cpp.
    void DecompressFrames();

    // FUN_0661e3d0. Defined in ChannelArch.cpp.
    unsigned long RelocatedKey(unsigned long index) const;
};
