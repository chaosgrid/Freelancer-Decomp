// Every DACOM interface id used anywhere in the port, in one place.
//
// The strings come from the retail binaries (QueryInterface and CreateInstance call sites and
// .rdata); a typo is a silent QueryInterface failure at runtime (docs/cross_dll_protocol.md).

#pragma once

#include <cstring>


namespace Iids
{
    // The DACOM version stamp every id carries; dacom.dll strips it before it
    // hashes a name (FCOManager::StripVersionPrefix).
    static const char g_Prefix[] = "1.11_";
    static const unsigned int PREFIX_LENGTH = 5;

    static const char g_AggregateComponent[] = "1.11_IAggregateComponent";
    static const char g_Alchemy[] = "1.11_IAlchemy";
    static const char g_AnimatedSingle[] = "1.11_IAnimatedSingle";
    static const char g_AnimatedSingleRamp[] = "1.11_IAnimatedSingleRamp";
    static const char g_AnimatedTransform[] = "1.11_IAnimatedTransform";
    static const char g_Animation[] = "1.11_IAnimation";
    static const char g_Animation2[] = "1.11_IAnimation2";
    static const char g_BatchedMaterial[] = "1.11_IBatchedMaterial";
    static const char g_BigImage[] = "1.11_IBigImage";
    static const char g_BigImage2[] = "1.11_IBigImage2";
    static const char g_Camera[] = "1.11_ICamera";
    static const char g_CameraControl[] = "1.11_ICameraControl";
    static const char g_Channel[] = "1.11_IChannel";
    static const char g_ChannelArchetype[] = "1.11_ChannelArchetype";
    static const char g_COManager[] = "1.11_ICOManager";
    static const char g_ComponentFactory[] = "1.11_IComponentFactory";
    static const char g_CompoundControl[] = "1.11_ICompoundControl";
    static const char g_CRSpline[] = "1.11_ICRSpline";
    static const char D3DLightControl[] = "1.11_ID3DLightControl";
    static const char g_DAComponent[] = "1.11_IDAComponent";
    static const char g_DAConnectionPointContainer[] = "1.11_IDAConnectionPointContainer";
    static const char g_DataBuffer[] = "1.11_IDataBuffer";
    static const char g_Deformable[] = "1.11_IDeformable";
    static const char g_Engine[] = "1.11_IEngine";
    static const char g_Engine2[] = "1.11_IEngine2";
    static const char g_EngineComponent[] = "1.11_IEngineComponent";
    static const char g_FileSystem[] = "1.11_IFileSystem";
    static const char g_FLAppearance[] = "1.11_IFLAppearance";
    static const char g_FogControl[] = "1.11_IFogControl";
    static const char g_FXAppearance[] = "1.11_IFxAppearance";
    static const char g_FXEffect[] = "1.11_IFxEffect";
    static const char g_FXEffectArchetype[] = "1.11_IFxEffectArchetype";
    static const char g_FXEffectLibrary[] = "1.11_IFxEffectLibrary";
    static const char g_FXEmitter[] = "1.11_IFxEmitter";
    static const char g_FXField[] = "1.11_IFxField";
    static const char g_FXMesh[] = "1.11_IFxMesh";               // freelancer.exe .rdata 005d9958
    static const char g_FXMeshFactory[] = "1.11_IFxMeshFactory"; // freelancer.exe .rdata 005d9978
    static const char g_FXNode[] = "1.11_IFxNode";
    static const char g_FXNodeLibrary[] = "1.11_IFxNodeLibrary";
    static const char g_FXNodePropertySet[] = "1.11_IFxNodePropertySet";
    static const char g_FXRuntime[] = "1.11_IFxRuntime";
    static const char g_GammaControl[] = "1.11_IGammaControl";
    static const char g_GeoTransformControl[] = "1.11_IGeoTransformControl";
    static const char g_Hardpoint[] = "1.11_IHardpoint";
    static const char g_IKControl[] = "1.11_IIKControl";
    static const char g_LightControl[] = "1.11_ILightControl";
    static const char g_MatAnimLibrary[] = "1.11_IMatAnimLibrary";
    static const char g_Material[] = "1.11_IMaterial";
    static const char g_MaterialBatcher[] = "1.11_IMaterialBatcher";
    static const char g_MaterialBatcher2[] = "1.11_IMaterialBatcher2";
    static const char g_MaterialBatcherEvents[] = "1.11_IMaterialBatcherEvents"; // exe .rdata 0x005c924c
    static const char g_MaterialLibrary[] = "1.11_IMaterialLibrary";
    static const char g_MatHookUp[] = "1.11_IMatHookUp";
    static const char g_Mesh[] = "1.11_IMesh";
    static const char g_MotionPath[] = "1.11_IMotionPath";
    static const char g_ParamCurve[] = "1.11_IParamCurve";
    static const char g_PersistString[] = "1.11_IPersistString";
    static const char g_ProfileParser[] = "1.11_IProfileParser";
    static const char g_ProfileParser2[] = "1.11_IProfileParser2";
    static const char g_PSysControl[] = "1.11_IPSysControl";
    static const char g_RampColor[] = "1.11_IRampColor";
    static const char g_RampColorRamp[] = "1.11_IRampColorRamp";
    static const char g_RampSingle[] = "1.11_IRampSingle";
    static const char g_RampSingleRamp[] = "1.11_IRampSingleRamp";
    static const char g_RenderableMesh[] = "1.11_IRenderableMesh";
    static const char g_RenderComponent[] = "1.11_IRenderComponent";
    static const char g_Renderer[] = "1.11_IRenderer";
    static const char g_Renderer2[] = "1.11_IRenderer2";
    static const char g_RenderPipeline8B[] = "1.11_IRenderPipeline8B";
    static const char g_RegExp[] = "1.11_IRegExp"; // dacom .data 065b8418, QI table 065b71dc
    static const char g_ReverbControl[] = "1.11_IReverbControl";
    static const char g_RootData[] = "1.11_IRootData";
    static const char g_RPDraw[] = "1.11_IRPDraw";
    static const char g_RPIndexBuffer[] = "1.11_IRPIndexBuffer";
    static const char g_RPTexture[] = "1.11_IRPTexture";
    static const char g_RPVertexBuffer[] = "1.11_IRPVertexBuffer";
    static const char g_ScriptControl[] = "1.11_IScriptControl";
    static const char g_ScriptEngine[] = "1.11_IScriptEngine";
    static const char SearchPath[] = "1.11_ISearchPath";
    static const char g_SoundArchetype[] = "1.11_ISoundArchetype";
    static const char g_SoundControl[] = "1.11_ISoundControl";
    static const char g_SoundManager[] = "1.11_ISoundManager";
    static const char g_SoundManagerStatus[] = "1.11_ISoundManagerStatus";
    static const char g_SphereMesh[] = "1.11_ISphereMesh";
    static const char g_Streamer[] = "1.11_IStreamer";
    static const char g_Streamer2[] = "1.11_IStreamer2";
    static const char g_SubtitleControl[] = "1.11_ISubtitleControl";
    static const char g_SystemComponent[] = "1.11_ISystemComponent";
    static const char g_SystemContainer[] = "1.11_ISystemContainer";
    static const char g_TextureLibrary2[] = "1.11_ITextureLibrary2";
    static const char g_TextureLibraryA[] = "1.11_ITextureLibraryA";
    static const char g_TriMeshAnim[] = "1.11_ITriMeshAnim";
    static const char g_UserEventControl[] = "1.11_IUserEventControl";
    static const char g_VertexBufferManager[] = "1.11_IVertexBufferManager";
    static const char g_VMeshLibrary[] = "1.11_IVMeshLibrary";
    static const char g_VMeshWire[] = "1.11_IVMeshWire";

    // The exact compare of two interface id strings the QueryInterface and CreateInstance
    // bodies use; retail inlines it in every module (strcmp loops or REPE CMPSB). The ports of
    // Deformable2, EngBase, flmaterials, RendComp, RP9 and Shading test both pointers for null
    // first (false then).
    inline bool Equal(const char* left, const char* right)
    {
        if (left == nullptr || right == nullptr)
            return false;
        return std::strcmp(left, right) == 0;
    }

    // The same compare without the null test: g_SoundManager and SoundStreamer (retail QIs
    // compare inline with no null checks), alchemy (the QI table walks 0620ab50 and every twin
    // compare the requested IID byte by byte with no null test).
    inline bool EqualNoNullTest(const char* left, const char* right)
    {
        return std::strcmp(left, right) == 0;
    }
}
