// CWire2Material, the second wireframe material of flmaterials.dll: its parameter table,
// bind, submit and teardown.
//
// Retail: flmaterials.dll, FLMaterials\WireMaterial2.cpp.

#include "FLMaterialsInternal.h"
#include "EngBase/EngBase.h"

// Helpers local to this file.
namespace
{
    const char* const g_Wire2File = "E:\\FL\\Scratch\\Source\\FLMaterials\\WireMaterial2.cpp";

    const unsigned long g_Wire2Rs[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_Wire2Tss0[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // Queries the instance's mesh, selects the current group and draws its edges, twelve
    // output vertices per edge.
    // Retail: 0x066fc150
    Genresult SubmitWire2Geometry(const unsigned long& colorFromP0, const unsigned long& colorFromP1, IRenderPipeline* pipeline,
                         IVertexBufferManager* vertexBufferManager, unsigned long* groupCursor, MaterialSubmitContext* context,
                         unsigned long countArg, unsigned long indexSpanArg)
    {
        MaterialSubmitContext* submit = context;
        if (submit->SourceVertices == nullptr || countArg == 0 || indexSpanArg == 0 || g_FlmEngineOuter == nullptr)
            return (Genresult)(-1);
        ScopedComponentReference meshReference;
        IEngine* engine = g_FlmEngineOuter;
        if (engine->QueryInstance(submit->Inst, Iids::g_Mesh, &meshReference.Object) < 0)
            return (Genresult)(-1);
        IMesh* mesh = static_cast<IMesh*>(meshReference.Object);
        if (!MeshSelectAndAdvanceCursor(mesh, groupCursor))
            return GR_OK;
        return WireDrawEdges(pipeline, vertexBufferManager, mesh, colorFromP0, colorFromP1, true);
    }
} // namespace

CWire2Material::CWire2Material()
    : m_WireColorR(0.0f), m_WireColorG(0.0f), m_WireColorB(0.0f), m_WireColorA(0.0f), m_WireColorARGB(0),
      m_WireColorRGB555(0), m_WireGroupIndex(0)
{
    SeedWhiteMaterial();
}

// Retail: 0x066fc0d0
Genresult DACOM_API CWire2Material::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    ApplyInitialRenderStates(nullptr);
    PipelineVerifyState(m_Pipeline);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    if (verify != GR_OK)
    {
        char message[0x2000];
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_Wire2File, 0x78,
            FormatFdumpText(message, "failed to verify material %s", m_InstanceName));
    }
    return verify;
}

Genresult DACOM_API CWire2Material::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    // m_WireColorARGB colours the original points, m_WireColorRGB555 the shifted duplicates.
    return SubmitWire2Geometry(m_WireColorARGB, m_WireColorRGB555, m_Pipeline, m_VertexBufferManager,
                       &m_WireGroupIndex, context, count, indexSpan);
}

// Retail: 0x066fb1e0
Genresult DACOM_API CWire2Material::GetRenderFlags(unsigned long* out)
{
    *out = 0xa0;
    return GR_OK;
}

const char* __thiscall CWire2Material::ClassName() { return g_NameWireMaterial2; }

// The colour starts white.
// Retail: 0x066fbe60
Genresult __thiscall CWire2Material::InitializeFromDescriptor(void* /*Arg*/)
{
    m_WireColorR = 1.0f;
    m_WireColorG = 1.0f;
    m_WireColorB = 1.0f;
    m_WireColorA = 1.0f;
    m_WireColorARGB = 0xFFFFFFFF;
    m_WireColorRGB555 = 0xFFFFFFFF;
    return GR_OK;
}

// Retail: 0x066fc060
Genresult __thiscall CWire2Material::ApplyInitialRenderStates(void* /*Arg*/)
{
    PipelineApplyRsTable(m_Pipeline, g_Wire2Rs);
    PipelineSetTextureStageTexture(m_Pipeline, 0, 0);
    PipelineApplyTssTable(m_Pipeline, 0, g_Wire2Tss0);
    return GR_OK;
}

// The packed colours are updated after the RGBA store.
// Retail: 0x066fbe90
Genresult __thiscall CWire2Material::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case MATERIAL_PARAM_UNKNOWN_10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_Material.Ambient = m_Material.Diffuse;
    }
    else if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags();

    if (index != 0)
        return GR_OK;

    const float* components = (const float*)(
        (const unsigned long*)(value) + 1);
    unsigned long red;
    unsigned long green;
    unsigned long blue;
    unsigned long alpha;
    // Packs the incoming colour without writing it back to the RGBA fields or the material.
    // The reduced colour keeps the top 5 bits of each channel.
    red = FlmWireColorByte(components[0]);
    green = FlmWireColorByte(components[1]);
    blue = FlmWireColorByte(components[2]);
    alpha = FlmWireColorByte(components[3]);
    m_WireColorARGB = (alpha << 24) | (red << 16) | (green << 8) | blue;
    m_WireColorRGB555 = ((red & 0xf8) << 13) | ((green & 0xf8) << 5) | (blue >> 3);
    m_WireGroupIndex = 0;
    return GR_OK;
}

// Retail: 0x066fbd20
unsigned long __thiscall CWire2Material::GetParameterTable(void** outBase)
{
    void* table = FlmWireColorDescBase(true);
    if (outBase != nullptr)
        *outBase = table;
    return 1;
}

// Only index zero, the RGBA colour.
// Retail: 0x066fbe40
void* __thiscall CWire2Material::GetParameterAddress(unsigned long index)
{
    if (index != 0)
        return nullptr;
    return &m_WireColorR;
}

// Retail: 0x066f32e0
Genresult DACOM_API CWire2Material::Bind(MaterialSubmitContext* context)
{
    m_Pipeline->SetMaterial(&m_Material);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}
