// Vtable slot indices (byte offset / 4) of the render components, as named constants.
//
// All are __stdcall with this on the stack. Names only from FDUMP, IMaterialImpl.h and the domain
// docs; unknown slots stay SlotN, and no D3DFMT / D3DRS names are guessed. Sources:
// docs/re/{rp8,shading,rendcomp,flmaterials,ximage,render}.md.

#pragma once

// Evidenced vtable slot indices (byte offset / 4). __stdcall, this on the stack.
// Names only from FDUMP / IMaterialImpl.h / domain docs. Unknown stays SlotN.
// Do not guess D3DFMT / D3DRS names. Sources: docs/re/{rp8,shading,rendcomp,flmaterials,ximage,render}.md.

namespace Render
{
    enum ComponentFactorySlot
    {
        COMPONENT_FACTORY_QUERY_INTERFACE = 0,
        COMPONENT_FACTORY_ADD_REF = 1,
        COMPONENT_FACTORY_RELEASE = 2,
        COMPONENT_CREATE_INSTANCE = 3,
        COMPONENT_FACTORY_SLOT_COUNT = 4,
    };

    enum AggregateComponentSlot
    {
        AGGREGATE_QUERY_INTERFACE = 0,
        AGGREGATE_ADD_REF = 1,
        AGGREGATE_RELEASE = 2,
        AGGREGATE_INITIALIZE = 3,
    };

    enum EngineComponentSlot
    {
        ENGINE_COMPONENT_QUERY_INTERFACE = 0,
        ENGINE_COMPONENT_ADD_REF = 1,
        ENGINE_COMPONENT_RELEASE = 2,
        ENGINE_COMPONENT_INITIALIZE = 3,
        ENGINE_COMPONENT_SLOT4 = 4,
        ENGINE_COMPONENT_SLOT5 = 5,
        ENGINE_COMPONENT_SLOT6 = 6,
        ENGINE_COMPONENT_SLOT7 = 7,
        ENGINE_COMPONENT_SLOT8 = 8,
        ENGINE_COMPONENT_SLOT9 = 9,
        ENGINE_COMPONENT_SLOT10 = 10,
        ENGINE_COMPONENT_SLOT11 = 11,
        ENGINE_COMPONENT_SLOT12 = 12,
    };

    // Consumed by RENDER; implemented in dacom / luaprofile, not here.
    enum ProfileParserSlot
    {
        PROFILE_PARSER_QUERY_INTERFACE = 0,
        PROFILE_PARSER_ADD_REF = 1,
        PROFILE_PARSER_RELEASE = 2,
        PROFILE_PARSER_SLOT3 = 3,
        PROFILE_PARSER_SLOT4 = 4,
        PROFILE_OPEN_SECTION = 5, // +0x14; flags 3 ("RenderPipeline", "MaterialMap", …)
        PROFILE_CLOSE_SECTION = 6, // +0x18
        PROFILE_ENUM_LINE = 7,     // +0x1C
        PROFILE_GET_KEY = 8,       // +0x20
    };

    // IRenderPipeline — 77 slots. FDUMP names (docs/re/render.md).
    enum RenderPipeline8BSlot
    {
        RENDER_PIPELINE_QUERY_INTERFACE = 0,
        RENDER_PIPELINE_ADD_REF = 1,
        RENDER_PIPELINE_RELEASE = 2,
        RENDER_PIPELINE_STARTUP = 3,
        RENDER_PIPELINE_SHUTDOWN_PIPELINE = 4, // DALib Shutdown (Pipeline+0x10); no FDUMP name
        RENDER_PIPELINE_SET_PIPELINE_STATE = 5,
        RENDER_PIPELINE_GET_PIPELINE_STATE = 6,
        RENDER_PIPELINE_GET_DEVICE_INFO = 7,
        RENDER_PIPELINE_QUERY_DEVICE_ABILITY = 8,
        RENDER_PIPELINE_GET_DISPLAY_MODE_COUNT = 9, // FDUMP get_display_mode (adapter mode count)
        RENDER_PIPELINE_GET_DISPLAY_MODE_ENUM = 10, // FDUMP get_display_mode (EnumAdapterModes)
        RENDER_PIPELINE_SELECT_MODE = 11,
        RENDER_PIPELINE_CREATE_BUFFERS = 12,
        RENDER_PIPELINE_GET_MODE_BLOB = 13,
        RENDER_PIPELINE_DESTROY_GPU_RESOURCES = 14, // GPU resource teardown; device stays alive
        RENDER_PIPELINE_CLEAR = 15,  // FDUMP clear / clear_buffers
        RENDER_PIPELINE_SWAP_BUFFERS = 16,
        RENDER_PIPELINE_LOCK_BUFFER = 17,
        RENDER_PIPELINE_UNLOCK_BUFFER = 18,
        RENDER_PIPELINE_GET_BUFFER_INTERFACE = 19,
        RENDER_PIPELINE_GET_DEVICE_STATS = 20,
        RENDER_PIPELINE_SET_VIEWPORT = 21,
        RENDER_PIPELINE_GET_VIEWPORT = 22,
        RENDER_PIPELINE_SET_DEPTH_RANGE = 23,
        RENDER_PIPELINE_GET_DEPTH_RANGE = 24,
        RENDER_PIPELINE_SET_WINDOW = 25,
        RENDER_PIPELINE_GET_WINDOW = 26,
        RENDER_PIPELINE_SET_WORLD = 27,
        RENDER_PIPELINE_GET_WORLD = 28,
        RENDER_PIPELINE_SET_VIEW = 29,
        RENDER_PIPELINE_GET_VIEW = 30, // FDUMP get_modelview
        RENDER_PIPELINE_SET_MODELVIEW = 31,
        RENDER_PIPELINE_GET_MODELVIEW = 32, // FDUMP get_modelview (second)
        RENDER_PIPELINE_SET_PROJECTION = 33,
        RENDER_PIPELINE_GET_PROJECTION = 34,
        RENDER_PIPELINE_SET_LOOKAT = 35,
        RENDER_PIPELINE_SET_ORTHO = 36,
        RENDER_PIPELINE_SET_PERSPECTIVE = 37,
        RENDER_PIPELINE_SET_LIGHT = 38,
        RENDER_PIPELINE_DESTROY_LIGHT = 39,
        RENDER_PIPELINE_GET_LIGHT = 40,
        RENDER_PIPELINE_SET_LIGHT_ENABLE = 41,
        RENDER_PIPELINE_GET_LIGHT_ENABLE = 42,
        RENDER_PIPELINE_SET_MATERIAL = 43,
        RENDER_PIPELINE_GET_MATERIAL = 44,
        RENDER_PIPELINE_CREATE_TEXTURE = 45,
        RENDER_PIPELINE_DESTROY_TEXTURE = 46,
        RENDER_PIPELINE_IS_TEXTURE = 47,
        RENDER_PIPELINE_LOCK_TEXTURE = 48,
        RENDER_PIPELINE_UNLOCK_TEXTURE = 49, // FDUMP string get_subsurface
        RENDER_PIPELINE_GET_TEXTURE_FORMAT = 50,
        RENDER_PIPELINE_GET_TEXTURE_DIM = 51,
        RENDER_PIPELINE_GET_TEXTURE_INTERFACE = 52,
        RENDER_PIPELINE_SET_TEXTURE_LEVEL_DATA = 53,
        RENDER_PIPELINE_BLIT_TEXTURE = 54,
        RENDER_PIPELINE_SET_RENDER_TARGET = 55,
        RENDER_PIPELINE_GET_RENDER_TARGET = 56,
        RENDER_PIPELINE_BEGIN_SCENE = 57,
        RENDER_PIPELINE_END_SCENE = 58,
        RENDER_PIPELINE_RESET_RENDER_STATES_TO_DEFAULTS = 59,
        RENDER_PIPELINE_SET_RENDER_STATE = 60,
        RENDER_PIPELINE_GET_RENDER_STATE = 61,
        RENDER_PIPELINE_SET_TEXTURE_STAGE_STATE = 62,
        RENDER_PIPELINE_GET_TEXTURE_STAGE_STATE = 63,
        RENDER_PIPELINE_SET_TEXTURE_STAGE_TRANSFORM = 64,
        RENDER_PIPELINE_GET_TEXTURE_STAGE_TRANSFORM = 65,
        RENDER_PIPELINE_SET_TEXTURE_STAGE_TEXTURE = 66,
        RENDER_PIPELINE_GET_TEXTURE_STAGE_TEXTURE = 67,
        RENDER_PIPELINE_VERIFY_STATE = 68,
        RENDER_PIPELINE_DRAW_PRIMITIVE = 69,
        RENDER_PIPELINE_DRAW_INDEXED_PRIMITIVE = 70,
        RENDER_PIPELINE_DRAW_PRIMITIVE_VB = 71,
        RENDER_PIPELINE_DRAW_INDEXED_PRIMITIVE_VB = 72,
        RENDER_PIPELINE_ADD_LIGHT = 73,
        RENDER_PIPELINE_REMOVE_LIGHT = 74,
        RENDER_PIPELINE_UPDATE_LIGHT = 75,
        RENDER_PIPELINE_SET_WORLD_N = 76,
        RENDER_PIPELINE_SLOT_COUNT = 77,
    };

    // query_device_ability indices (RP8 FUN_06d19530). 0–3, 19, 20 have no strings.
    enum DeviceAbility
    {
        DEVICE_ABILITY_SLOT0 = 0,
        DEVICE_ABILITY_SLOT1 = 1,
        DEVICE_ABILITY_SLOT2 = 2,
        DEVICE_ABILITY_SLOT3 = 3,
        DEVICE_ABILITY_GEOMETRY = 4,
        DEVICE_ABILITY_TEXTURE_SQUARE_ONLY = 5,
        DEVICE_ABILITY_TEXTURE_MAX_WIDTH = 6,
        DEVICE_ABILITY_TEXTURE_MAX_HEIGHT = 7,
        DEVICE_ABILITY_TEXTURE_CUBEMAPS = 8,
        DEVICE_ABILITY_DEPTH_BIAS = 9,
        DEVICE_ABILITY_FOG_VERTEX = 10,
        DEVICE_ABILITY_FOG_PIXEL = 11,
        DEVICE_ABILITY_FOG_RANGE = 12,
        DEVICE_ABILITY_FOG_W = 13,
        DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES = 14,
        DEVICE_ABILITY_SUPPORT_LEVEL = 15,
        DEVICE_ABILITY_TEXTURE_TRILINEAR = 16,
        DEVICE_ABILITY_BAD_MODE = 17,
        DEVICE_ABILITY_BAD4444 = 18,
        DEVICE_ABILITY_SLOT19 = 19,
        DEVICE_ABILITY_SLOT20 = 20,
    };

    // IRenderPipeline::SetPipelineState / GetPipelineState ids, named after the INI keys of the
    // property map (RP8 FUN_06d01c68; the keys are read from the [RenderPipeline] section).
    enum PipelineState
    {
        PIPELINE_STATE_TEXTURE = 0x0,
        PIPELINE_STATE_LIGHTING = 0x1,
        PIPELINE_STATE_TEXTURE_LOD = 0x2,
        PIPELINE_STATE_TEXTURE_ALLOW8_BIT = 0x3,
        PIPELINE_STATE_TEXTURE_ALLOW32_BIT = 0x4,
        PIPELINE_STATE_TEXTURE_ALLOW_DXT = 0x5,
        PIPELINE_STATE_BROKEN_MULTITEXTURE = 0x6,
        PIPELINE_STATE_VIEWSPACE_LIGHTS = 0x7,
        PIPELINE_STATE_CLEAR_COLOR = 0x8,
        PIPELINE_STATE_CLEAR_Z_DEPTH = 0x9,
        PIPELINE_STATE_CLEAR_STENCIL = 0xA,
        PIPELINE_STATE_STATE_CACHE = 0xB,
        PIPELINE_STATE_BROKEN_MOD2X = 0xC,
        PIPELINE_STATE_BROKEN_FLIP = 0xD,
    };

    // IRPDraw — 4 slots. Slot 3 FDUMP draw_indexed_primitive (RET 0x18).
    enum RpDrawSlot
    {
        RP_DRAW_QUERY_INTERFACE = 0,
        RP_DRAW_ADD_REF = 1,
        RP_DRAW_RELEASE = 2,
        RP_DRAW_INDEXED_PRIMITIVE = 3,
        RP_DRAW_SLOT_COUNT = 4,
    };

    // IVertexBufferManager, IRPVertexBuffer, IRPIndexBuffer, IRPTexture and IGammaControl
    // are declared as interfaces in Render/IRenderPipeline.h; no slot enums here.

    // IMaterial — 29 slots (Shading + flmaterials). C++ name only for initialize / bind.
    enum MaterialSlot
    {
        MATERIAL_QUERY_INTERFACE = 0,
        MATERIAL_ADD_REF = 1,
        MATERIAL_RELEASE = 2,
        MATERIAL_INITIALIZE = 3, // IMaterialImpl::initialize(outer)
        MATERIAL_SLOT4 = 4,      // load properties from IFileSystem
        MATERIAL_SLOT5 = 5,
        MATERIAL_SLOT6 = 6, // apply/verify wrapper
        MATERIAL_SLOT7 = 7, // texture-handle resolve; not unapply
        MATERIAL_BIND = 8,
        MATERIAL_SLOT9 = 9,   // post-verify / teardown
        MATERIAL_SLOT10 = 10, // submit primitives, 7 args, RET 0x20; no C++ name
        MATERIAL_SLOT11 = 11,
        MATERIAL_SLOT12 = 12,
        MATERIAL_SLOT13 = 13, // copy name via slot 20
        MATERIAL_SLOT14 = 14,
        MATERIAL_SLOT15 = 15,
        MATERIAL_SLOT16 = 16, // +0x40 LAB_06eb1b50 writes slot-27 property count
        MATERIAL_SLOT17 = 17,
        MATERIAL_SLOT18 = 18,
        MATERIAL_SLOT19 = 19,
        MATERIAL_SLOT20 = 20, // class-name getter
        MATERIAL_SLOT21 = 21,
        MATERIAL_SLOT22 = 22, // Atmosphere FUN_06eb2b10: Field74 byte = 1
        MATERIAL_SLOT23 = 23,
        MATERIAL_SLOT24 = 24, // setup before bind
        MATERIAL_SLOT25 = 25,
        MATERIAL_SLOT26 = 26, // property block
        MATERIAL_SLOT27 = 27, // property count
        MATERIAL_SLOT28 = 28, // property by index
        MATERIAL_SLOT_COUNT = 29,
    };

    // IMaterialLibrary — named roles only; full table size not evidenced.
    enum MaterialLibrarySlot
    {
        MATERIAL_LIBRARY_QUERY_INTERFACE = 0,
        MATERIAL_LIBRARY_ADD_REF = 1,
        MATERIAL_LIBRARY_RELEASE = 2,
        MATERIAL_LIBRARY_SLOT3 = 3,  // +0x0C bind pattern→type RET 0x10 (Deformable2 EyeMaterial)
        MATERIAL_LIBRARY_SLOT7 = 7,  // unnamed (CRC map; not boot load)
        MATERIAL_LIBRARY_SLOT8 = 8,  // load "Material library" + "Type" + CreateInstance
        MATERIAL_LIBRARY_SLOT15 = 15, // find-or-create (flmaterials override)
        MATERIAL_LIBRARY_SLOT16 = 16, // +0x40 FindByCrc (query+4), no create
        MATERIAL_LIBRARY_SLOT18 = 18, // unnamed (CRC insert-or-replace)
        MATERIAL_LIBRARY_SLOT23 = 23, // unnamed (reserve stride-8)
        MATERIAL_LIBRARY_SLOT25 = 25, // unnamed (HUDAnim getter)
        MATERIAL_LIBRARY_SLOT26 = 26, // CreateInstance after MaterialMap
    };

    // ITextureLibrary2 — slot 6 loads "Texture library"; slot 28 is +0x70. No C++ names.
    enum TextureLibrarySlot
    {
        TEXTURE_LIBRARY_QUERY_INTERFACE = 0,
        TEXTURE_LIBRARY_ADD_REF = 1,
        TEXTURE_LIBRARY_RELEASE = 2,
        TEXTURE_LIBRARY_SLOT6 = 6,
        TEXTURE_LIBRARY_SLOT28 = 28,
    };

    // IMaterialBatcher2 — flush-adjacent slots 9/10; "Flush" is not an FDUMP name.
    enum MaterialBatcherSlot
    {
        MATERIAL_BATCHER_QUERY_INTERFACE = 0,
        MATERIAL_BATCHER_ADD_REF = 1,
        MATERIAL_BATCHER_RELEASE = 2,
        MATERIAL_BATCHER_SLOT9 = 9,
        MATERIAL_BATCHER_SLOT10 = 10,
    };

    // IRenderer / IRenderer2 — one vtable @ g_RenderManager+4, 23 slots. Only 0–2 named.
    enum RendererSlot
    {
        RENDERER_QUERY_INTERFACE = 0,
        RENDERER_ADD_REF = 1,
        RENDERER_RELEASE = 2,
        RENDERER_SLOT3 = 3,
        RENDERER_SLOT4 = 4,
        RENDERER_SLOT5 = 5,
        RENDERER_SLOT6 = 6,
        RENDERER_SLOT7 = 7, // mesh submit used by exe; no FDUMP name
        RENDERER_SLOT8 = 8,
        RENDERER_SLOT9 = 9,
        RENDERER_SLOT10 = 10,
        RENDERER_SLOT11 = 11,
        RENDERER_SLOT12 = 12,
        RENDERER_SLOT13 = 13,
        RENDERER_SLOT14 = 14,
        RENDERER_SLOT15 = 15,
        RENDERER_SLOT16 = 16,
        RENDERER_SLOT17 = 17,
        RENDERER_SLOT18 = 18,
        RENDERER_SLOT19 = 19,
        RENDERER_SLOT20 = 20,
        RENDERER_SLOT21 = 21,
        RENDERER_SLOT22 = 22,
        RENDERER_SLOT_COUNT = 23,
    };

    // IRenderComponent — 18 slots. No official method strings.
    enum RenderComponentSlot
    {
        RENDER_COMPONENT_QUERY_INTERFACE = 0,
        RENDER_COMPONENT_ADD_REF = 1,
        RENDER_COMPONENT_RELEASE = 2,
        RENDER_COMPONENT_SLOT3 = 3, // claim/create from IFileSystem
        RENDER_COMPONENT_SLOT4 = 4,
        RENDER_COMPONENT_SLOT5 = 5, // destroy instance
        RENDER_COMPONENT_SLOT6 = 6,
        RENDER_COMPONENT_SLOT7 = 7,
        RENDER_COMPONENT_SLOT8 = 8,
        RENDER_COMPONENT_SLOT9 = 9,
        RENDER_COMPONENT_SLOT10 = 10,
        RENDER_COMPONENT_SLOT11 = 11,
        RENDER_COMPONENT_SLOT12 = 12,
        RENDER_COMPONENT_SLOT13 = 13,
        RENDER_COMPONENT_SLOT14 = 14,
        RENDER_COMPONENT_SLOT15 = 15,
        RENDER_COMPONENT_SLOT16 = 16, // submit/draw-adjacent; name not in binary
        RENDER_COMPONENT_SLOT17 = 17,
        RENDER_COMPONENT_SLOT_COUNT = 18,
    };

    // IBigImage2 / CIBigImage — 12 slots, same this. Names from docs/re/render.md / client.
    enum BigImage2Slot
    {
        BIG_IMAGE_QUERY_INTERFACE = 0,
        BIG_IMAGE_ADD_REF = 1,
        BIG_IMAGE_RELEASE = 2,
        BIG_IMAGE_SLOT3 = 3, // reserved RET 0xC, no xrefs
        BIG_DRAW = 4,
        BIG_IMAGE_SLOT5 = 5, // width/height out
        BIG_SET_ALPHA = 6,
        BIG_SET_COLOR = 7,
        BIG_IMAGE_SLOT8 = 8, // tile count
        BIG_GET_TILE = 9,
        BIG_SET_FROM_BUFFER = 10,
        BIG_IMAGE_SLOT11 = 11, // UV recalc
        BIG_IMAGE_SLOT_COUNT = 12,
    };

    // IFLAppearance — slots 3–13 have no method strings. Exe hits 6–8.
    enum FLAppearanceSlot
    {
        FL_APPEARANCE_QUERY_INTERFACE = 0,
        FL_APPEARANCE_ADD_REF = 1,
        FL_APPEARANCE_RELEASE = 2,
        FL_APPEARANCE_SLOT3 = 3,
        FL_APPEARANCE_SLOT4 = 4,
        FL_APPEARANCE_SLOT5 = 5,
        FL_APPEARANCE_SLOT6 = 6,
        FL_APPEARANCE_SLOT7 = 7,
        FL_APPEARANCE_SLOT8 = 8,
        FL_APPEARANCE_SLOT9 = 9,
        FL_APPEARANCE_SLOT10 = 10,
        FL_APPEARANCE_SLOT11 = 11,
        FL_APPEARANCE_SLOT12 = 12,
        FL_APPEARANCE_SLOT13 = 13,
    };
}
