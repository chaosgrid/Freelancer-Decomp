// Declarations of the texture library service: CTextureLibrary (ITextureLibrary2), texture
// groups, and the playback state of animated textures.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp.

#pragma once

#include "ShadingInternal.h"

#include <map>

// ID values (+0x68) are owned independently of canonical texture records.
// The active-playback tree (+0x7c) borrows these stable map values.
struct TexturePlayback
{
    TextureEntry* m_Source;
    float m_LocalRate;
    bool m_UseLocalRate;
    float m_PlaybackDirection;
    unsigned int m_CurrentFrame;
    unsigned int m_FrameCount;
    double m_ElapsedTime;
    double m_TotalDuration;
    unsigned int m_RefCount;
    int m_WrapMode;

    TexturePlayback() : m_Source(nullptr), m_LocalRate(0.0f), m_UseLocalRate(false),
        m_PlaybackDirection(1.0f), m_CurrentFrame(0), m_FrameCount(0), m_ElapsedTime(0.0),
        m_TotalDuration(0.0), m_RefCount(0), m_WrapMode(TEXTURE_WRAP_LOOP) {}

    // FUN_06ebe7f0 (thiscall). Defined in TextureLibrary.cpp.
    Genresult ReadFrame(unsigned int frame, unsigned long* out);
    // FUN_06ebe5d0 (thiscall). Defined in TextureLibrary.cpp.
    void Initialize(TextureEntry* source);
    // FUN_06ebe940 (thiscall). Defined in TextureLibrary.cpp.
    Genresult SetFrame(unsigned int index);
    // FUN_06ebe8c0 (thiscall). Defined in TextureLibrary.cpp.
    void SetElapsed(float seconds);
    // FUN_06ebe660 (thiscall). Defined in TextureLibrary.cpp.
    void Advance(float milliseconds);
};

// Named group owns playback IDs, independently of canonical name records.
struct TextureGroup
{
    std::unique_ptr<char[]> m_Name;
    std::vector<int> m_Members;

    ~TextureGroup() { m_Name.reset(); }
    void SetName(const char* source)
    {
        m_Name.reset();
        if (source != nullptr)
        {
            const size_t length = std::strlen(source) + 1;
            m_Name.reset(new char[length]);
            std::memcpy(m_Name.get(), source, length);
        }
    }
};

class CTextureLibrary;

// Retail non-delegating IUnknown at g_TextureLibrary+0x98 (LAB_06ec6880 / PTR_LAB_06ed2ac8).
// SystemContainer stores this face in Node->Inner; public QI thunks through Outer/controlling.
class CTextureLibraryController final : public IDAComponent
{
public:
    explicit CTextureLibraryController(CTextureLibrary* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    CTextureLibrary* m_Owner;
};

class CTexLibAggregate final : public IAggregateComponent
{
public:
    CTexLibAggregate();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Initialize() override;

    void SetOwner(CTextureLibrary* value) { m_Owner = value; }

private:
    CTextureLibrary* m_Owner;
};

class CTextureLibrary final : public ITextureLibrary2
{
public:
    CTextureLibrary();
    ~CTextureLibrary();

    Genresult InitializeFromDescriptor(const AggDesc14* desc);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API SetGenericSlot(int index, unsigned long value) override;
    Genresult DACOM_API GetGenericSlot(int index, unsigned long* out) override;
    Genresult DACOM_API LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID) override;
    Genresult DACOM_API LoadTextureLibrary(IFileSystem* fileSystem, const char* name) override;
    Genresult DACOM_API GarbageCollect(int groupID) override;
    Genresult DACOM_API TickAllPlayback(int unused, float deltaSeconds) override;
    Genresult DACOM_API SetGroupName(int id, const char* name) override;
    Genresult DACOM_API GetGroupName(int id, char* buf, unsigned long size) override;
    Genresult DACOM_API FindOrCreateByName(const char* name, void** outTex) override;
    Genresult DACOM_API FindTextureByCRC(void* query, void** outTex) override;
    Genresult DACOM_API CreatePlaybackGroup(void* sourceRecord, int* outID) override;
    Genresult DACOM_API ReleaseTextureRecord(void* record) override;
    Genresult DACOM_API AddRefByID(int id) override;
    Genresult DACOM_API DecRefByID(int id) override;
    Genresult DACOM_API CopyName(void* node, char* buf, unsigned long size) override;
    Genresult DACOM_API SetRecordName(void* record, const char* name) override;
    Genresult DACOM_API SetSubTexture(void* record, int index, int textureID) override;
    Genresult DACOM_API SetFrameHandle(void* record, int index, unsigned long handle) override;
    Genresult DACOM_API SetFrameRect(void* record, int index, float u0, float v0, float u1,
                                     float v1) override;
    Genresult DACOM_API GetTextureFrame(void* tex, int frame, unsigned long* out) override;
    Genresult DACOM_API GetGroupPixelFormat(void* record, void* unused, int* outFormat) override;
    Genresult DACOM_API SetTileRate(void* record, float value) override;
    Genresult DACOM_API GetTileRate(void* record, float* out) override;
    Genresult DACOM_API GetFrameCount(void* record, int* out) override;
    Genresult DACOM_API ResolveTextureRecord(int id, void** out) override;
    Genresult DACOM_API GetFrame(int id, int frame, unsigned long* out) override;
    Genresult DACOM_API SetElapsedTime(int id, float seconds) override;
    Genresult DACOM_API GetElapsedTime(int id, float* out) override;
    Genresult DACOM_API SetFrameIndex(int id, unsigned int index) override;
    Genresult DACOM_API GetFrameIndex(int id, unsigned int* out) override;
    Genresult DACOM_API SetLocalRate(int id, float value) override;
    Genresult DACOM_API GetEffectiveRate(int id, float* out) override;
    Genresult DACOM_API SetWrapMode(int id, int mode) override;
    Genresult DACOM_API GetWrapMode(int id, int* out) override;
    Genresult DACOM_API AdvanceTime(int id, float deltaSeconds) override;
    Genresult DACOM_API PeekNextGroupID(unsigned long* out) override;
    Genresult DACOM_API EnumGroup(int index, int* outID) override;
    Genresult DACOM_API GetSubCount(int id, int* out) override;
    Genresult DACOM_API EnumTexture(int id, int index, void** outRecord) override;
    Genresult DACOM_API AddSubTexture(int groupID, void* record) override;
    Genresult DACOM_API RemoveSubTexture(int groupID, void* record) override;
    Genresult DACOM_API PickGPUFormat(const unsigned long* src, unsigned long* outID) override;
    Genresult DACOM_API AllocateNewTextureID(int* outID) override;

    // The aggregate wiring: with an outer, the outer receives the non-delegating unknown.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut);

private:
    // The aggregate face and the non-delegating unknown work on the library's own state.
    friend class CTexLibAggregate;
    friend class CTextureLibraryController;

    CTexLibAggregate m_Aggregate; // +4
    unsigned long m_RefCount;
    IDAComponent* m_AggregateOwner; // borrowed descriptor +8, retail object +0x0c
    IDAComponent* m_Outer; // retail controlling unknown at +0x94 (Outer or &Controller)
    CTextureLibraryController m_Controller; // retail non-delegating unknown @ +0x98
    IRenderPipeline* m_Pipeline;
    bool m_CapabilitiesCached; // retail +0x2c
    unsigned long m_SquareTexturesOnly; // QueryDeviceAbility(5), retail +0x30
    unsigned long m_MaxTextureWidth; // QueryDeviceAbility(6), retail +0x34
    unsigned long m_MaxTextureHeight; // QueryDeviceAbility(7), retail +0x38
    std::map<int, TextureGroup> m_GroupRecords; // retail signed-key tree +0x3c
    std::map<unsigned long, TextureEntry*> m_CanonicalRecords; // retail name tree +0x54
    std::map<int, TexturePlayback> m_PlaybackRecords;
    std::map<int, TexturePlayback*> m_ActivePlayback;
    int m_NextPlaybackID; // retail +0x90, independent of group counter +0x50
    int m_NextID;
    unsigned long m_GenericSlots[7]; // this+0x10, indexed by TextureLibrarySlot

public:
    Genresult RefreshDeviceAbilities();
    TexturePlayback* FindPlayback(int id);
    int ReleasePlaybackReference(int id);
    TextureGroup* FindGroup(int id);
    TextureEntry* FindEntryByCRC(unsigned long crc);
    void AddRefEntryRecursive(TextureEntry* entry);
    unsigned long SelectTextureMipLevels(unsigned long* width, unsigned long* height);
    Genresult SelectTextureDimensions(unsigned long width, unsigned long height,
                                      unsigned long* outWidth, unsigned long* outHeight);
    Genresult LoadDDSTexture(IFileSystem* fileSystem, const char* name, void** outHandle);
    Genresult LoadTGATexture(IFileSystem* fileSystem, const char* name, void** outHandle);
    Genresult ProbeTextureCubemap(IFileSystem* fileSystem, void** outHandle);
    Genresult LoadTextureRecord(IFileSystem* rootFileSystem, FileSystemDesc* desc,
                                TextureEntry** out, bool retain);
    Genresult LoadLegacyTextureRecord(IFileSystem* rootFileSystem, IFileSystem* textureFileSystem,
                                      const char* name, TextureEntry** out, bool retain);
    void DestroyEntry(TextureEntry* entry);
    void StoreByNameCRC(TextureEntry* entry);
    bool CreateTextureRecord(unsigned long gpuHandle, const char* name, TextureEntry** out, bool retain);
    int ReleaseEntryReference(TextureEntry* entry, bool cleanup = true);
};
