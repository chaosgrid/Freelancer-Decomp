// The DLL entry and the component factories of Thorn: DllMain registers the script engine and
// the curve and spline path factories (fifteen components) with DACOM and opens the Lua state.
//
// Also holds the IScriptEngine object (with its IGeoTransformControl and IScriptControl facets),
// the factory that creates it, and the wrappers that call the x86math 3DMathEngine for the
// quaternion and matrix operations the other Thorn files need. Declarations are in ThornInternal.h and
// the architecture in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\Thorn.cpp and the DllMain parts of ParamCurve.cpp, SplinePath.cpp.

#include "ThornInternal.h"
#include "Port/BitCast.h"
#include "Port/TextOrEmpty.h"
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory
#include "ReadFile/ReadFile.h"
#include "ThornScene.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <memory>
#include <string>

// DllMain is FUN_06f3b8b0. Retail's PE export table is empty: no .def, no exported names.

namespace
{
}

void ThornFdump(const char* message)
{
    if (message != nullptr)
        OutputDebugStringA(message);
    if (g_Fdump != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              "ThornEvent.cpp", 0,
              TextOrEmpty(message));
    }
}

bool ThornNameEqual(const char* left, const char* right)
{
    if (left == nullptr || right == nullptr)
        return false;
    // Retail's IID-table lookups here compare case-insensitively.
    return _stricmp(left, right) == 0;
}

CI3DMathEngine* ThornAcquire3DMathEngine()
{
    CI3DMathEngine* mathEngine;
    ICOManager* manager = DACOM_Acquire();

    AggDescC desc;
    desc.size = AGG_DESC_SIZE_MATH;
    desc.nameAt4 = g_Name3DMathEngine;
    desc.outer = nullptr;
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                            reinterpret_cast<void**>(&mathEngine));
    return mathEngine;
}

namespace
{
    // Lua 3.2 process state: ThornLuaLoadParser.cpp (FUN_06f24c80 / FUN_06f24cb0).

    class CThornDefaultSaveParser final : public IThornSaveParser
    {
    public:
        explicit CThornDefaultSaveParser(ThornScene& scene)
            : m_Scene(scene), m_EntityCount(0), m_EventCount(0), m_DurationMs(0)
        {
        }

        void DACOM_API SetEntityCount(unsigned int count) override { m_EntityCount = count; }
        void DACOM_API SetEventCount(unsigned int count) override { m_EventCount = count; }
        void DACOM_API SetDuration(unsigned int ms) override { m_DurationMs = ms; }

        Genresult DACOM_API Save(IFileSystem* fileSystem, IScriptEngine* engine,
                                 IThornComContext* comContext) override
        {
            // The default writer needs FS, engine, and either entities or a nonzero duration.
            if (fileSystem == nullptr || engine == nullptr ||
                (m_EntityCount == 0 && m_DurationMs == 0))
                return GR_GENERIC;
            return m_Scene.SaveToFileSystem(fileSystem, comContext, m_DurationMs);
        }

    private:
        ThornScene& m_Scene;
        unsigned int m_EntityCount;
        unsigned int m_EventCount;
        unsigned int m_DurationMs;
    };

    struct ThornFileSystemRelease
    {
        void operator()(IFileSystem* fileSystem) const { fileSystem->Release(); }
    };

    struct ThornContextTailRelease
    {
        explicit ThornContextTailRelease(IThornComContext*& contextValue) : context(contextValue) {}
        ~ThornContextTailRelease() noexcept(false)
        {
            // A callback may install a new context during Clear.
            if (context != nullptr)
            {
                context->Release();
                context = nullptr;
            }
        }
        IThornComContext*& context;
    };

    // FUN_06f37b50 stores three vtables: +0 IScriptEngine (.rdata:06f5ad50), +4
    // IGeoTransformControl (06f5ad34, seven slots) and +8 IScriptControl (06f5ad18, seven
    // slots) -- three real bases, answered by the {IID, offset} table at .rdata:06f5b010
    // (offsets 0 / 4 / 8).
    class CScriptEngine final : public IScriptEngine, public IGeoTransformControl,
                                public IScriptControl
    {
    public:
        // FUN_06f37b50 (0x118-byte object): +0/+4/+8 the three facet vtables,
        // +0xc a VC6 basic_string (m_ScriptPath -- assigned by LAB_06f38110
        // LoadFromPath / LAB_06f38590 SaveToPath, read back only by
        // SavePath as the "FileSystem"/"DOS" AGGDESC DataPath), the scene
        // containers (+0xa4 map, +0xbc/+0xcc/+0xdc vectors, +0xe8/+0xf4
        // lists), +0x108 controlling unknown and +0x10c the embedded inner
        // unknown {PTR_LAB_06f5b004, RefCount=1, Owner}.
        CScriptEngine()
            : m_Outer(nullptr),
              m_Inner(this, &CScriptEngine::InnerQueryInterface, &CScriptEngine::InnerDestroy),
              m_ComContext(nullptr), m_ContextTailRelease(m_ComContext), m_LoadParser(nullptr), m_SaveParser(nullptr)
        {
            m_Outer = &m_Inner;
            m_Scene.ForwardCsys().translation = {0.0f, 0.0f, 0.0f};
            std::memset(&m_Scene.ForwardCsys().rotation, 0, sizeof(m_Scene.ForwardCsys().rotation));
            m_Scene.ForwardCsys().rotation.e[0][0] = 1.0f;
            m_Scene.ForwardCsys().rotation.e[1][1] = 1.0f;
            m_Scene.ForwardCsys().rotation.e[2][2] = 1.0f;
            // FUN_06f37b50 initializes the inverse to identity/+0 directly.
            TransformSetIdentity(m_SceneCsys);
        }

        ~CScriptEngine() noexcept(false)
        {
            // FUN_06f37e00 releases the COM context twice, re-checking for null between calls;
            // this pairs with SetComContext's double AddRef.
            if (m_ComContext != nullptr)
            {
                m_ComContext->Release();
                if (m_ComContext != nullptr)
                {
                    m_ComContext->Release();
                    m_ComContext = nullptr;
                }
            }
            // The scene is cleared only after both context releases.
            m_Scene.Clear();
        }

        // COM aggregation (LAB_06f3f4c0 factory): the public facets' QI/AddRef/Release
        // (FUN_06f3f7a0 / 7c0 / 7e0) forward to the controlling unknown at +0x108, either the
        // aggregating Outer or the object's own inner unknown at +0x10c.
        IDAComponent* Aggregate(IDAComponent* outer)
        {
            m_Outer = (outer != nullptr) ? outer : static_cast<IDAComponent*>(&m_Inner);
            return &m_Inner;
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }

        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return m_Outer->Release(); }

        // LAB_06f3f690 (inner unknown slot 0): the table walk (.rdata:06f5b010) is a plain
        // case-sensitive strcmp, unlike the module's other dispatchers. A hit AddRefs through
        // the facet's own (delegating) AddRef.
        Genresult NonDelegatingQueryInterface(const char* iid, void** out)
        {
            void* interfaceObject;
            if (std::strcmp(iid, Iids::g_ScriptEngine) == 0)
                interfaceObject = static_cast<IScriptEngine*>(this);
            else if (std::strcmp(iid, Iids::g_GeoTransformControl) == 0)
                interfaceObject = static_cast<IGeoTransformControl*>(this);
            else if (std::strcmp(iid, Iids::g_ScriptControl) == 0)
                interfaceObject = static_cast<IScriptControl*>(this);
            else
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            AddRef();
            *out = interfaceObject;
            return GR_OK;
        }

        static Genresult InnerQueryInterface(void* owner, const char* iid, void** out)
        {
            return static_cast<CScriptEngine*>(owner)->NonDelegatingQueryInterface(iid, out);
        }

        // LAB_06f3f760 (inner Release, count reached 0): FUN_06f37e00 dtor +
        // operator delete on the owner.
        static void InnerDestroy(void* owner) { delete static_cast<CScriptEngine*>(owner); }

        Genresult DACOM_API Slot3(void* a, void* b) override
        {
            // LAB_06f3a910: returns 0.
            (void)a;
            (void)b;
            return GR_OK;
        }

        Genresult DACOM_API Load(IFileSystem* fileSystem) override
        {
            // LAB_06f38250: a NULL FS returns 0 without creating a parser.
            if (m_Scene.PlaybackState() != 0)
                m_Scene.Clear();
            if (fileSystem == nullptr)
                return GR_OK;
            const bool defaultParser = m_LoadParser == nullptr;
            if (defaultParser)
                m_LoadParser = ThornCreateLuaLoadParser(&m_Scene);
            Genresult result = GR_GENERIC;
            const Genresult loadResult = m_LoadParser->Load(fileSystem);
            if (loadResult >= 0)
            {
                m_Scene.SetDuration((int)m_LoadParser->GetDuration());
                m_LoadParser->Build(fileSystem,
                                   static_cast<IScriptEngine*>(this), m_ComContext);
                m_Scene.MarkLoaded();
                m_Scene.FinalizeLoad((int)m_LoadParser->GetDuration());
                result = GR_OK;
            }
            if (defaultParser)
            {
                if (m_LoadParser != nullptr)
                    m_LoadParser->Destroy(1);
                m_LoadParser = nullptr;
            }
            if (result < 0)
                return result;

            // Exactly one monitor and camera, with no existing SET_CAMERA event, produces a
            // zero-time default event.
            int monitorCount = 0;
            int cameraCount = 0;
            int monitorIndex = 0;
            int cameraIndex = 0;
            for (unsigned long index = 0; index < m_Scene.EntityCount(); ++index)
            {
                const int handle = (int)reinterpret_cast<std::intptr_t>(
                    GetEntityHandle((int)index));
                const CThornEntity* entity = m_Scene.EntityAt(handle);
                if (entity->GetType() == THORN_ENTITY_MONITOR)
                {
                    ++monitorCount;
                    monitorIndex = (int)index;
                }
                else if (entity->GetType() == THORN_ENTITY_CAMERA)
                {
                    ++cameraCount;
                    cameraIndex = (int)index;
                }
            }
            if (monitorCount != 1 || cameraCount != 1 || m_Scene.HasEventType(THORN_TYPE_SET_CAMERA))
                return result;

            int desc[11] = {};
            desc[0] = THORN_TYPE_SET_CAMERA;
            desc[5] = -1;
            desc[7] = monitorIndex;
            desc[8] = cameraIndex;
            // Retail constructs this heap event and never frees it.
            CThornEvent* temporary = new(std::nothrow) CThornEvent(THORN_TYPE_SET_CAMERA, desc);
            const void* temporaryDesc = temporary != nullptr
                ? &temporary->m_SetCameraDesc : nullptr;
            int eventID;
            AddEvent(temporaryDesc, &eventID);
            return result;
        }

        Genresult DACOM_API Save(IFileSystem* fileSystem) override
        {
            if (fileSystem == nullptr)
                return GR_GENERIC;
            IFileSystem* fs = fileSystem;
            fs->AddRef();
            std::unique_ptr<IFileSystem, ThornFileSystemRelease> fileSystemReference(fs);
            const bool defaultParser = m_SaveParser == nullptr;
            if (defaultParser)
                m_SaveParser = new(std::nothrow) CThornDefaultSaveParser(m_Scene);
            m_SaveParser->SetEntityCount((unsigned int)m_Scene.LiveEntityCount());
            m_SaveParser->SetEventCount((unsigned int)m_Scene.EventCount());
            m_SaveParser->SetDuration((unsigned int)m_Scene.DurationMs());
            const Genresult hr = m_SaveParser->Save(fs, static_cast<IScriptEngine*>(this), m_ComContext);
            if (defaultParser)
            {
                // Retail reloads the member after the callbacks and deallocates without a
                // virtual destructor call.
                ::operator delete(m_SaveParser);
                m_SaveParser = nullptr;
            }
            return hr;
        }

        unsigned long DACOM_API GetEntityCount() override { return m_Scene.LiveEntityCount(); }

        void* DACOM_API GetEntityHandle(int index) override { return m_Scene.EntityHandle(index); }

        void* DACOM_API GetEntityDescInOrder(int index) override
        {
            // LAB_06f388c0: same inorder walk as slot 7, inner vtable+0x1C snapshot; fail → 0.
            return m_Scene.EntitySnapInorder(index);
        }

        void* DACOM_API GetEntityDesc(int index) override { return m_Scene.EntitySnap(index); }

        Genresult DACOM_API GetEntityPosition(int index, Vector* outVec3) override
        {
            return m_Scene.GetEntityPos(index, outVec3);
        }

        Genresult DACOM_API GetEntityOrientation(int index, Matrix* outMat9) override
        {
            return m_Scene.GetEntityOrient(index, outMat9);
        }

        Genresult DACOM_API AttachEntity(int index, void* engineObj) override
        {
            if ((unsigned int)index >= m_Scene.EntityCount())
                return GR_GENERIC;
            return m_Scene.Attach(index, engineObj);
        }

        Genresult DACOM_API DetachEntity(int index) override
        {
            if ((unsigned int)index >= m_Scene.EntityCount())
                return GR_GENERIC;
            return m_Scene.Detach(index);
        }

        unsigned long DACOM_API GetEventCount() override { return m_Scene.EventCount(); }

        void* DACOM_API GetEventByIndex(int index) override
        {
            return m_Scene.EventDescByIndex(index);
        }

        void* DACOM_API GetEventByID(int id) override { return m_Scene.EventDescByID(id); }

        int DACOM_API GetScriptDuration() override { return m_Scene.DurationMs(); }

        Genresult DACOM_API SetScriptDuration(int ms) override
        {
            m_Scene.SetDuration(ms);
            return GR_OK;
        }

        int DACOM_API GetClockMs() override { return m_Scene.ClockMs(); }

        Genresult __thiscall SetLooping(unsigned char value) override
        {
            // LAB_06f39430: byte at +0x30.
            m_Scene.SetLoop(value);
            return GR_OK;
        }

        Genresult DACOM_API GetPlayState() override
        {
            // LAB_06f39440: return this+0x2c.
            return (Genresult)m_Scene.PlaybackState();
        }

        Genresult DACOM_API StartPlayback(int arg) override { return m_Scene.StartPlayback(arg); }

        Genresult DACOM_API StopPlayback() override { return m_Scene.StopPlayback(); }

        Genresult DACOM_API PausePlayback() override { return m_Scene.PausePlayback(); }

        Genresult DACOM_API Slot25Start(int arg) override
        {
            // LAB_06f39450: tail-jumps to slot 22 through the vtable.
            return StartPlayback(arg);
        }

        Genresult DACOM_API TickPlayback(int dtMs) override { return m_Scene.Tick(dtMs); }

        Genresult DACOM_API Slot27(void* a) override
        {
            (void)a;
            return GR_OK;
        }

        Genresult DACOM_API Slot28(void* a, void* b) override
        {
            (void)a;
            (void)b;
            return GR_OK;
        }

        Genresult DACOM_API Slot29(void* a, void* b, void* c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return GR_GENERIC;
        }

        Genresult DACOM_API Slot30(void* a, void* b, void* c) override
        {
            (void)a;
            (void)b;
            (void)c;
            return GR_GENERIC;
        }

        unsigned long DACOM_API GetUserPropCount(int index) override
        {
            // LAB_06f38ca0: lookup entity; return inner+0x80 (_Mysize of string userprops).
            return m_Scene.UserPropCount(index);
        }

        const char* DACOM_API GetUserPropKey(int index, int n) override
        {
            // LAB_06f38d20: N-th inorder key of the same map as slots 33/34 (inner+0x74).
            return m_Scene.UserPropKey(index, n);
        }

        Genresult DACOM_API GetUserProp(void* handle, const char* key, char** out) override
        {
            return m_Scene.UserProp(handle, key, out);
        }

        Genresult DACOM_API SetUserProp(int index, const char* key, const char* value) override
        {
            return m_Scene.SetUserProp(index, key, value);
        }

        Genresult DACOM_API AddEntity(void* desc, int* outIndex) override
        {
            return m_Scene.AddEntityFromDesc(desc, outIndex);
        }

        Genresult DACOM_API RemoveEntity(int index) override
        {
            return m_Scene.RemoveEntityAt(index);
        }

        Genresult DACOM_API UpdateEntity(int index, void* desc) override
        {
            return m_Scene.UpdateEntityFromDesc(index, desc);
        }

        Genresult DACOM_API AddEvent(const void* desc, int* outID) override
        {
            return m_Scene.AddEventFromDesc(desc, outID);
        }

        Genresult DACOM_API RemoveEvent(int id) override
        {
            return m_Scene.RemoveEventByID(id);
        }

        Genresult DACOM_API SetComContext(IThornComContext* com) override
        {
            // FUN_06f3a380: the old context (+0x1c) is released twice and the new one AddRef'd
            // twice.
            if (m_ComContext != nullptr)
            {
                m_ComContext->Release();
                if (m_ComContext != nullptr)
                {
                    m_ComContext->Release();
                    m_ComContext = nullptr;
                }
            }
            if (m_ComContext != com)
            {
                if (m_ComContext != nullptr)
                {
                    m_ComContext->Release();
                    m_ComContext = nullptr;
                }
                m_ComContext = com;
                if (com != nullptr)
                    com->AddRef();
            }
            if (m_ComContext != nullptr)
            {
                m_ComContext->AddRef();
                return GR_OK;
            }
            return GR_GENERIC;
        }

        Genresult DACOM_API SetLoadParser(IThornLoadParser* parser) override
        {
            m_LoadParser = parser;
            return GR_OK;
        }

        Genresult DACOM_API SetSaveParser(IThornSaveParser* parser) override
        {
            m_SaveParser = parser;
            return GR_OK;
        }

        Genresult DACOM_API LoadFromPath(const char* path) override
        {
            // LAB_06f38110: a NULL path still goes to slot 4. The path is stored into the +0xc
            // string only on the non-NULL branch.
            IFileSystem* fileSystem = nullptr;
            if (path != nullptr)
            {
                m_ScriptPath = path;
                FileSystemDesc desc = {};
                desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
                desc.m_ComponentName = "FileSystem";
                desc.m_Path = path;
                desc.m_Access = GENERIC_READ;
                desc.m_ShareMode = FILE_SHARE_READ;
                desc.m_Creation = OPEN_EXISTING;
                desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
                desc.m_FindHandle = 0xFFFFFFFF;
                ICOManager* manager = DACOM_Acquire();
                const Genresult result = manager->CreateInstance(
                    reinterpret_cast<Aggdesc*>(&desc),
                    reinterpret_cast<void**>(&fileSystem));
                if (result < 0)
                    return result;
            }
            const Genresult hr = Load(fileSystem);
            if (fileSystem != nullptr)
                fileSystem->Release();
            return hr;
        }

        Genresult DACOM_API SaveToPath(const char* path) override
        {
            // LAB_06f38590: no null path gate; Release follows on both result paths, even when
            // the create failed.
            m_ScriptPath = path;
            FileSystemDesc desc = {};
            desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
            desc.m_ComponentName = "FileSystem";
            desc.m_Path = m_ScriptPath.c_str();
            desc.m_Access = GENERIC_READ | GENERIC_WRITE;
            desc.m_ShareMode = FILE_SHARE_READ;
            desc.m_Creation = CREATE_ALWAYS;
            desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
            desc.m_FindHandle = 0xFFFFFFFF;
            IFileSystem* fileSystem;
            ICOManager* manager = DACOM_Acquire();
            Genresult result = manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                                       reinterpret_cast<void**>(&fileSystem));
            if (result >= 0)
                result = Save(fileSystem);
            fileSystem->Release();
            return result;
        }

        // IGeoTransformControl facet (+4, .rdata:06f5ad34). QueryInterface / AddRef / Release
        // are the forwarding overrides above.

        // Slot 3, LAB_06f3b530: snapshot the inverse csys, copy the three floats into the
        // forward position, rebuild the inverse and push it to the bound entities.
        Genresult DACOM_API SetPosition(const Vector* position) override
        {
            Transform oldInverse = *SceneCsys();
            const float* source = &position->x;
            // Three raw forward copies, sequential, matching overlapping input (as retail).
            for (int index = 0; index < 3; ++index)
                BitCopy((&ScenePos()->x)[index], source[index]);
            RebuildSceneCsys();
            m_Scene.PushBoundGeoFromScene(oldInverse, false);
            return GR_OK;
        }

        // Slot 4, LAB_06f3b6c0: the same for the nine orientation dwords.
        Genresult DACOM_API SetOrientation(const Matrix* orient9) override
        {
            Transform oldInverse = *SceneCsys();
            const float* source = &orient9->e[0][0];
            // A forward raw copy, one dword at a time (as retail).
            for (int index = 0; index < 9; ++index)
                BitCopy((&SceneOrient()->e[0][0])[index], source[index]);
            RebuildSceneCsys();
            m_Scene.PushBoundGeoFromScene(oldInverse, true);
            return GR_OK;
        }

        // Slot 5, LAB_06f3b860: three dwords from facet+0x54. Nothing is null-tested.
        Genresult DACOM_API GetPosition(Vector* outPosition) override
        {
            *outPosition = *ScenePos();
            return GR_OK;
        }

        // Slot 6, LAB_06f3b880: nine dwords from facet+0x30.
        Genresult DACOM_API GetOrientation(Matrix* outOrient9) override
        {
            *outOrient9 = *SceneOrient();
            return GR_OK;
        }

        // IScriptControl facet (+8, .rdata:06f5ad18). Each slot is an adjustor thunk into this
        // object's IScriptEngine slot.
        // Slot 3, LAB_06f3c080 -> +0x58, slot 22.
        Genresult DACOM_API Start(int arg) override { return StartPlayback(arg); }
        // Slot 4, LAB_06f3c0a0 -> +0x68, slot 26.
        Genresult DACOM_API Tick(int dtMs) override { return TickPlayback(dtMs); }
        // Slot 5, LAB_06f3c0c0 -> +0x5c, slot 23.
        Genresult DACOM_API Stop() override { return StopPlayback(); }
        // Slot 6, LAB_06f3c0e0 -> +0x44, slot 17.
        int DACOM_API GetDuration() override { return GetScriptDuration(); }

        Vector* ScenePos() { return &m_Scene.ForwardCsys().translation; }
        Matrix* SceneOrient() { return &m_Scene.ForwardCsys().rotation; }
        ThornScene& Scene() { return m_Scene; }

        void RebuildSceneCsys()
        {
            // Retail (06f3b9a0) calls 3DMath +0x38, then packs the inverse.
            m_Scene.BuildInverseCsys(&m_SceneCsys);
        }

        const Transform* SceneCsys() const { return &m_SceneCsys; }

    private:
        // Retail +0x108 controlling unknown / +0x10c embedded inner unknown, which holds the
        // reference count.
        IDAComponent* m_Outer;
        CThornInnerUnknown m_Inner;
        // Retail +0xc basic_string: the last path handed to LoadPath/SavePath.
        std::string m_ScriptPath;
        IThornComContext* m_ComContext;
        // Reverse member destruction: scene teardown, late context Release, path string.
        ThornContextTailRelease m_ContextTailRelease;
        ThornScene m_Scene;
        Transform m_SceneCsys;
        IThornLoadParser* m_LoadParser;
        IThornSaveParser* m_SaveParser;
    };

    enum ThornFactoryKind
    {
        KIND_SCRIPT_ENGINE,
        KIND_PARAM_CURVE,
        KIND_SPLINE_POS,
        KIND_SPLINE_ORIENT,
    };

    // QueryInterface (an exact compare of FACTORY_IID_COMPARE_BYTES = 0x17 bytes), AddRef and
    // Release are CDacomComponentFactory's.
    class CThornFactory final : public CDacomComponentFactory
    {
    public:
        CThornFactory(const char* inName, ThornFactoryKind kind, bool deadSecondLinear)
            : CDacomComponentFactory(inName), m_Kind(kind), m_DeadSecondLinear(deadSecondLinear)
        {
        }

        // LAB_06f37400 (CV_CRSplinePath / CV_CROrientationSplinePath) and LAB_06f3f4c0
        // (IScriptEngine) share one shape: operator_new(0x80) / calloc(1, 0x118), ctor
        // FUN_06f374d0 / FUN_06f37b50, controlling unknown at +0x70 / +0x108, and with an Outer
        // *[Desc+0xc] = inner without a NULL test. The post-init calls FUN_06f34830 /
        // FUN_06f3b520 return 0. The name compare is case-sensitive.
        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            if (desc->size != AGG_DESC_SIZE_THORN)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            Faggdesc14* extended = reinterpret_cast<Faggdesc14*>(desc);
            if (std::strcmp(extended->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            IDAComponent* object = nullptr;
            IDAComponent* inner = nullptr;
            if (m_Kind == KIND_SCRIPT_ENGINE)
            {
                CScriptEngine* engine = new (std::nothrow) CScriptEngine();
                if (engine == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
                inner = engine->Aggregate(extended->outerUnknown);
                object = static_cast<IScriptEngine*>(engine);
            }
            else if (m_Kind == KIND_PARAM_CURVE)
            {
                // 06f31e70 and its eleven factory clones: neither Desc+8 nor Desc+0xc is
                // read; curves do not aggregate.
                object = ThornCreateParamCurve(m_Name, m_DeadSecondLinear);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else if (m_Kind == KIND_SPLINE_POS || m_Kind == KIND_SPLINE_ORIENT)
            {
                // Only allocation failure returns -4 here; math is acquired lazily by spline
                // operations.
                object = ThornCreateSplinePath(m_Name, m_Kind == KIND_SPLINE_ORIENT, extended->outerUnknown,
                                               &inner);
                if (object == nullptr)
                {
                    *instance = nullptr;
                    return GR_OUT_OF_MEMORY;
                }
            }
            else
            {
                return GR_GENERIC;
            }

            if (m_Kind != KIND_PARAM_CURVE && extended->outerUnknown != nullptr)
                *extended->innerUnknown = inner;

            *instance = object;
            return GR_OK;
        }

    private:
        ThornFactoryKind m_Kind;
        bool m_DeadSecondLinear;
    };

    struct ThornFactoryWarning
    {
        const char* message;
        int line;
    };

    struct ThornCurveRegistration
    {
        const char* name;
        ThornFactoryWarning registerFailure;
        ThornFactoryWarning allocationFailure;
    };

    const char* const g_ParamCurveRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\ParamCurve.cpp";
    const char* const g_SplineRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\SplinePath.cpp";
    const char* const g_ThornRegistrationSource = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\Thorn.cpp";

    const ThornCurveRegistration g_ParamCurveRegistrations[] = {
        {"CatmullRomPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_CR_PCurve component!\n", 852},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", 858}},
        {"ThornParamCurve",
         {"ParamCurve: DllMain: unable to register CLSID_THORN_CR_PCurve component!\n", 865},
         {"ParamCurve: DllMain: unable to create CLSID_CR_PCurve component factory!\n", 871}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_LinearPCurve component!\n", 878},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", 884}},
        {"ThornLPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_ThornLPCurve component!\n", 891},
         {"ParamCurve: DllMain: unable to create CLSID_LinearPCurve component factory!\n", 897}},
        {"SmoothPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Smooth_PCurve component!\n", 904},
         {"ParamCurve: DllMain: unable to create CLSID_Smooth_PCurve component factory!\n", 910}},
        {"StepPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Step_PCurve component!\n", 917},
         {"ParamCurve: DllMain: unable to create CLSID_Step_PCurve component factory!\n", 923}},
        {"LinearPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_Linear_PCurve component!\n", 930},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", 936}},
        {"RampUpPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampUp_PCurve component!\n", 943},
         {"ParamCurve: DllMain: unable to create CLSID_Linear_PCurve component factory!\n", 949}},
        {"RampDownPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_RampDown_PCurve component!\n", 956},
         {"ParamCurve: DllMain: unable to create CLSID_RampDown_PCurve component factory!\n", 962}},
        {"BumpOutPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpOut_PCurve component!\n", 969},
         {"ParamCurve: DllMain: unable to create CLSID_BumpOut_PCurve component factory!\n", 975}},
        {"BumpInPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_BumpIn_PCurve component!\n", 982},
         {"ParamCurve: DllMain: unable to create CLSID_BumpIn_PCurve component factory!\n", 988}},
        {"FreeFormPCurve",
         {"ParamCurve: DllMain: unable to register CLSID_FreeForm_PCurve component!\n", 995},
         {"ParamCurve: DllMain: unable to create CLSID_FreeForm_PCurve component factory!\n", 1001}},
    };

    const char* const g_SplineNames[] = {
        "CV_CRSplinePath",
        "CV_CROrientationSplinePath",
    };

    void RegisterOneFactory(const char* name, ThornFactoryKind kind,
                            bool deadSecondLinear, const ThornCurveRegistration* warnings)
    {
        CThornFactory* factory =
            new (std::nothrow) CThornFactory(name, kind, deadSecondLinear);
        if (factory == nullptr)
        {
            if (warnings != nullptr)
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      g_ParamCurveRegistrationSource, warnings->allocationFailure.line,
                      warnings->allocationFailure.message);
            return;
        }

        ICOManager* manager = DACOM_Acquire();
        const Genresult result =
            manager->RegisterComponent(factory, name, reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
        if (result != GR_OK && warnings != nullptr)
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ParamCurveRegistrationSource, warnings->registerFailure.line,
                  warnings->registerFailure.message);
        factory->Release();
    }

    void RegisterParamCurveComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ParamCurveRegistrationSource, 0x34c, "register_param_curve_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(g_ParamCurveRegistrations) / sizeof(g_ParamCurveRegistrations[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornCurveRegistration& registration = g_ParamCurveRegistrations[index];
            const bool deadSecondLinear = index == 6;
            RegisterOneFactory(registration.name, KIND_PARAM_CURVE, deadSecondLinear, &registration);
        }
    }

    void RegisterSplinePathComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_SplineRegistrationSource, 0x2bc, "register_spline_path_components: unable to get DACOM!\n");
            return;
        }

        const int count = (int)(sizeof(g_SplineNames) / sizeof(g_SplineNames[0]));
        for (int index = 0; index < count; ++index)
        {
            const ThornFactoryKind kind = index == 0 ? KIND_SPLINE_POS : KIND_SPLINE_ORIENT;
            RegisterOneFactory(g_SplineNames[index], kind, false, nullptr);
        }
    }

    void RegisterThornComponents()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                  g_ThornRegistrationSource, 0x6a6, "Thorn: DllMain: unable to get DACOM!\n");
            return;
        }

        CThornFactory* scriptFactory =
            new (std::nothrow) CThornFactory(g_NameScriptEngine, KIND_SCRIPT_ENGINE, false);
        if (scriptFactory != nullptr)
        {
            manager = DACOM_Acquire();
            manager->RegisterComponent(scriptFactory, g_NameScriptEngine,
                                       reinterpret_cast<void*>(THORN_REGISTER_PRIORITY));
            scriptFactory->Release();
            ThornLuaOpen();
        }

        RegisterParamCurveComponents();
        RegisterSplinePathComponents();
    }
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterThornComponents();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        ThornLuaClose();
    }
    return TRUE;
}
