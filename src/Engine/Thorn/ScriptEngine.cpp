// The IScriptEngine object of Thorn (with its IGeoTransformControl and IScriptControl facets),
// the default save parser it uses when none is set, and ThornCreateScriptEngine, which the
// script engine factory in Thorn.cpp calls. Declarations are in ThornInternal.h and the
// architecture in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\Thorn.cpp.

#include "ThornInternal.h"
#include "ReadFile/ReadFile.h"
#include "ThornScene.h"

#include <cstring>
#include <new>
#include <memory>
#include <string>

// Types and helpers local to this file.
namespace
{
    class CThornDefaultSaveParser final : public IThornSaveParser
    {
    public:
        explicit CThornDefaultSaveParser(ThornScene& scene)
            : m_Scene(scene), m_EntityCount(0), m_EventCount(0), m_DurationMs(0)
        {
        }

        // Retail: 0x06f2a9e0
        void DACOM_API SetEntityCount(unsigned int count) override { m_EntityCount = count; }
        // Retail: 0x06f2a9f0
        void DACOM_API SetEventCount(unsigned int count) override { m_EventCount = count; }
        // Retail: 0x06f2aa00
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
        explicit ThornContextTailRelease(IThornComContext*& contextValue) : Context(contextValue) {}
        ~ThornContextTailRelease() noexcept(false)
        {
            // A callback may install a new context during Clear.
            if (Context != nullptr)
            {
                Context->Release();
                Context = nullptr;
            }
        }
        IThornComContext*& Context;
    };

    // The script engine object: a Thorn scene behind three real bases, IScriptEngine,
    // IGeoTransformControl and IScriptControl.
    class CScriptEngine final : public IScriptEngine, public IGeoTransformControl,
                                public IScriptControl
    {
    public:
        // The controlling unknown is the inner unknown until Aggregate() runs.
        // Retail: 0x06f37b50
        CScriptEngine()
            : m_Outer(nullptr),
              m_Inner(this),
              m_ComContext(nullptr), m_ContextTailRelease(m_ComContext), m_LoadParser(nullptr), m_SaveParser(nullptr)
        {
            m_Outer = &m_Inner;
            m_Scene.ForwardCsys().translation = {0.0f, 0.0f, 0.0f};
            std::memset(&m_Scene.ForwardCsys().rotation, 0, sizeof(m_Scene.ForwardCsys().rotation));
            m_Scene.ForwardCsys().rotation.e[0][0] = 1.0f;
            m_Scene.ForwardCsys().rotation.e[1][1] = 1.0f;
            m_Scene.ForwardCsys().rotation.e[2][2] = 1.0f;
            // The inverse starts as identity directly.
            TransformSetIdentity(m_SceneCsys);
        }

        // Retail: 0x06f37e00
        ~CScriptEngine() noexcept(false)
        {
            // Releases the COM context twice, testing for null between the calls; this pairs
            // with SetComContext's double AddRef.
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

        // COM aggregation: the public facets' QueryInterface, AddRef and Release forward to the
        // controlling unknown, either the aggregating outer or the object's own inner unknown.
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

        // The inner unknown's QueryInterface: the IID table walk is a plain case-sensitive
        // strcmp, unlike the module's other dispatchers. A hit AddRefs through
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

        // Called by the inner unknown's Release when the count reaches zero.
        void DestroyFromInner() { delete this; }

        // Retail: 0x06f3a910
        Genresult DACOM_API Slot3(void* a, void* b) override
        {
            // Does nothing and returns 0.
            (void)a;
            (void)b;
            return GR_OK;
        }

        // Retail: 0x06f38250
        Genresult DACOM_API Load(IFileSystem* fileSystem) override
        {
            // A null file system returns 0 without creating a parser.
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
            // As in the original, this heap event is never freed.
            CThornEvent* temporary = new(std::nothrow) CThornEvent(THORN_TYPE_SET_CAMERA, desc);
            const void* temporaryDesc = temporary != nullptr
                ? &temporary->GetMonitorCameraDesc() : nullptr;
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
                // As in the original, the member is read again after the callbacks and freed
                // without a virtual destructor call.
                ::operator delete(m_SaveParser);
                m_SaveParser = nullptr;
            }
            return hr;
        }

        unsigned long DACOM_API GetEntityCount() override { return m_Scene.LiveEntityCount(); }

        void* DACOM_API GetEntityHandle(int index) override { return m_Scene.EntityHandle(index); }

        // Retail: 0x06f388c0
        void* DACOM_API GetEntityDescInOrder(int index) override
        {
            // The same in-order walk as GetEntityHandle, returning the entity's description
            // snapshot; 0 on failure.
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

        // Retail: 0x06f39430
        Genresult __thiscall SetLooping(unsigned char value) override
        {
            m_Scene.SetLoop(value);
            return GR_OK;
        }

        // Retail: 0x06f39440
        Genresult DACOM_API GetPlayState() override
        {
            return (Genresult)m_Scene.PlaybackState();
        }

        Genresult DACOM_API StartPlayback(int arg) override { return m_Scene.StartPlayback(arg); }

        Genresult DACOM_API StopPlayback() override { return m_Scene.StopPlayback(); }

        Genresult DACOM_API PausePlayback() override { return m_Scene.PausePlayback(); }

        // Retail: 0x06f39450
        Genresult DACOM_API Slot25Start(int arg) override
        {
            // Calls StartPlayback through the virtual table.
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

        // Retail: 0x06f38ca0
        unsigned long DACOM_API GetUserPropCount(int index) override
        {
            // The size of the entity's user property map.
            return m_Scene.UserPropCount(index);
        }

        const char* DACOM_API GetUserPropKey(int index, int n) override
        {
            // The n-th in-order key of the user property map that GetUserProp and SetUserProp
            // use.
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

        // Retail: 0x06f3a380
        Genresult DACOM_API SetComContext(IThornComContext* com) override
        {
            // The old context is released twice and the new one AddRef'd twice.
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

        // Retail: 0x06f38110
        Genresult DACOM_API LoadFromPath(const char* path) override
        {
            // A null path still goes to Load. The path is stored only on the non-null branch.
            IFileSystem* fileSystem = nullptr;
            if (path != nullptr)
            {
                m_ScriptPath = path;
                FileSystemDesc desc;
                desc.Init(path, "FileSystem");
                ICOManager* manager = DACOM_Acquire();
                const Genresult result = manager->CreateInstance(
                    &desc,
                    reinterpret_cast<void**>(&fileSystem));
                if (result < 0)
                    return result;
            }
            const Genresult hr = Load(fileSystem);
            if (fileSystem != nullptr)
                fileSystem->Release();
            return hr;
        }

        // Retail: 0x06f38590
        Genresult DACOM_API SaveToPath(const char* path) override
        {
            // No null path test; Release follows on both result paths, even when the create
            // failed.
            m_ScriptPath = path;
            FileSystemDesc desc;
            desc.Init(m_ScriptPath.c_str(), "FileSystem");
            desc.Access = GENERIC_READ | GENERIC_WRITE;
            desc.Creation = CREATE_ALWAYS;
            IFileSystem* fileSystem;
            ICOManager* manager = DACOM_Acquire();
            Genresult result = manager->CreateInstance(&desc,
                                                       reinterpret_cast<void**>(&fileSystem));
            if (result >= 0)
                result = Save(fileSystem);
            fileSystem->Release();
            return result;
        }

        // IGeoTransformControl facet. QueryInterface / AddRef / Release are the forwarding
        // overrides above.

        // Snapshot the inverse csys, copy the three floats into the
        // forward position, rebuild the inverse and push it to the bound entities.
        // Retail: 0x06f3b530
        Genresult DACOM_API SetPosition(const Vector* position) override
        {
            Transform oldInverse = *SceneCsys();
            const float* source = &position->x;
            // Three raw forward copies, sequential, so overlapping input behaves as in the
            // original.
            for (int index = 0; index < 3; ++index)
                BitCopy((&ScenePos()->x)[index], source[index]);
            RebuildSceneCsys();
            m_Scene.PushBoundGeoFromScene(oldInverse, false);
            return GR_OK;
        }

        // The same for the nine orientation words.
        // Retail: 0x06f3b6c0
        Genresult DACOM_API SetOrientation(const Matrix* orient9) override
        {
            Transform oldInverse = *SceneCsys();
            const float* source = &orient9->e[0][0];
            // A forward raw copy, one word at a time, as in the original.
            for (int index = 0; index < 9; ++index)
                BitCopy((&SceneOrient()->e[0][0])[index], source[index]);
            RebuildSceneCsys();
            m_Scene.PushBoundGeoFromScene(oldInverse, true);
            return GR_OK;
        }

        // Copies the forward position. Nothing is null-tested.
        // Retail: 0x06f3b860
        Genresult DACOM_API GetPosition(Vector* outPosition) override
        {
            *outPosition = *ScenePos();
            return GR_OK;
        }

        // Copies the forward orientation.
        // Retail: 0x06f3b880
        Genresult DACOM_API GetOrientation(Matrix* outOrient9) override
        {
            *outOrient9 = *SceneOrient();
            return GR_OK;
        }

        // IScriptControl facet. Each method calls the matching IScriptEngine method of this
        // object.
        // Retail: 0x06f3c080
        Genresult DACOM_API Start(int arg) override { return StartPlayback(arg); }
        // Retail: 0x06f3c0a0
        Genresult DACOM_API Tick(int dtMs) override { return TickPlayback(dtMs); }
        // Retail: 0x06f3c0c0
        Genresult DACOM_API Stop() override { return StopPlayback(); }
        // Retail: 0x06f3c0e0
        int DACOM_API GetDuration() override { return GetScriptDuration(); }

        Vector* ScenePos() { return &m_Scene.ForwardCsys().translation; }
        Matrix* SceneOrient() { return &m_Scene.ForwardCsys().rotation; }

        void RebuildSceneCsys()
        {
            // The math engine's TransposeTransform, then the packed inverse.
            m_Scene.BuildInverseCsys(&m_SceneCsys);
        }

        const Transform* SceneCsys() const { return &m_SceneCsys; }

    private:
        // The controlling unknown and the embedded inner unknown, which holds the reference
        // count.
        IDAComponent* m_Outer;
        CDacomInnerUnknown<CScriptEngine> m_Inner;
        // The last path handed to LoadFromPath or SaveToPath; only SaveToPath reads it back,
        // for its file system descriptor.
        std::string m_ScriptPath;
        IThornComContext* m_ComContext;
        // Reverse member destruction: scene teardown, late context Release, path string.
        ThornContextTailRelease m_ContextTailRelease;
        ThornScene m_Scene;
        Transform m_SceneCsys;
        IThornLoadParser* m_LoadParser;
        IThornSaveParser* m_SaveParser;
    };
} // namespace

// Retail: 0x06f3f4c0
IDAComponent* ThornCreateScriptEngine(IDAComponent* outer, IDAComponent** outInnerUnknown)
{
    CScriptEngine* engine = new (std::nothrow) CScriptEngine();
    if (engine == nullptr)
        return nullptr;
    *outInnerUnknown = engine->Aggregate(outer);
    return static_cast<IScriptEngine*>(engine);
}
