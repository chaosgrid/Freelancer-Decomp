// Declarations of the texture library service: CTextureLibrary (ITextureLibrary2), texture
// groups, and the playback state of animated textures.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp.

#pragma once

#include "ShadingInternal.h"

#include <map>

// The playback state of one id, owned by m_PlaybackRecords independently of the canonical
// texture records. m_ActivePlayback borrows these stable map values.
struct TexturePlayback
{
    TextureEntry* Source;
    float LocalRate;
    bool UseLocalRate;
    float PlaybackDirection;
    unsigned int CurrentFrame;
    unsigned int FrameCount;
    double ElapsedTime;
    double TotalDuration;
    unsigned int RefCount;
    int WrapMode;

    TexturePlayback() : Source(nullptr), LocalRate(0.0f), UseLocalRate(false),
        PlaybackDirection(1.0f), CurrentFrame(0), FrameCount(0), ElapsedTime(0.0),
        TotalDuration(0.0), RefCount(0), WrapMode(TEXTURE_WRAP_LOOP) {}

    // Defined in TextureLibrary.cpp.
    Genresult ReadFrame(unsigned int frame, unsigned long* out);
    // Defined in TextureLibrary.cpp.
    void Initialize(TextureEntry* source);
    // Defined in TextureLibrary.cpp.
    Genresult SetFrame(unsigned int index);
    // Defined in TextureLibrary.cpp.
    void SetElapsed(float seconds);
    // Defined in TextureLibrary.cpp.
    void Advance(float milliseconds);
};

// Named group owns playback IDs, independently of canonical name records.
struct TextureGroup
{
    std::unique_ptr<char[]> Name;
    std::vector<int> Members;

    ~TextureGroup() { Name.reset(); }
    void SetName(const char* source)
    {
        Name.reset();
        if (source != nullptr)
        {
            const size_t length = std::strlen(source) + 1;
            Name.reset(new char[length]);
            std::memcpy(Name.get(), source, length);
        }
    }
};

class CTextureLibrary;

// The non-delegating unknown of CTextureLibrary. The system container stores this face as the
// node's inner component; the public QueryInterface goes through m_Outer.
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

    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);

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
    Genresult DACOM_API FindTextureByCRC(const NameKey* query, void** outTex) override;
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

    CTexLibAggregate m_Aggregate;
    unsigned long m_RefCount;
    IDAComponent* m_AggregateOwner; // the descriptor's Outer, borrowed
    IDAComponent* m_Outer; // controlling unknown: the outer, else &m_Controller
    CTextureLibraryController m_Controller; // non-delegating unknown
    IRenderPipeline* m_Pipeline;
    bool m_CapabilitiesCached;
    unsigned long m_SquareTexturesOnly; // QueryDeviceAbility(5)
    unsigned long m_MaxTextureWidth; // QueryDeviceAbility(6)
    unsigned long m_MaxTextureHeight; // QueryDeviceAbility(7)
    std::map<int, TextureGroup> m_GroupRecords; // keyed by signed group id
    std::map<unsigned long, TextureEntry*> m_CanonicalRecords; // keyed by name CRC
    std::map<int, TexturePlayback> m_PlaybackRecords;
    std::map<int, TexturePlayback*> m_ActivePlayback;
    int m_NextPlaybackID; // separate from the group id counter
    int m_NextID;
    unsigned long m_GenericSlots[7]; // indexed by TextureLibrarySlot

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
