// Declarations of the Csys sweep-test family: time-of-contact estimates between ledge features
// (vertex, edge, face) and balls, reached from IVP_Ledge_Mindist::RescheduleCollisionEvent.
//
// Layers, bottom up: nine distance evaluators, the three IVP_Ledge_Sweep_Evaluator solvers, the
// IVP_Sweep_Estimator_Context drivers and the 16-slot dispatch table. Details below.
//
// Retail: Common.dll (Ipion physics), Csys sweep tests.

#pragma once

// Layers, bottom up:
//   * evaluators: nine classes with Evaluate as their only virtual method, each
//     with its own fields. Evaluate takes the two candidate frames, pushes the
//     evaluator's local points through them (vmult4 for positions, vmult for
//     directions) and reduces to one scalar: point-vs-plane separation,
//     point-vs-point distance clamped to a projection, edge-vs-edge separation
//     and its parallel guard.
//   * solvers: IVP_Ledge_Sweep_Evaluator's three methods -- conservative
//     advancement plus regula falsi.
//   * drivers: IVP_Sweep_Estimator_Context's eight Estimate* methods.
//   * dispatch: four handlers and the 16-slot table.
//
// retail: Csys is the original's name for the frame type of the caches, which
// matches IVP_U_Matrix; it is unrelated to this project's own Csys (Csys.h).
//
// IVP_U_Point::normize returns a bool in the original (0 when too small to
// normalize); every caller here ignores it.

#include <cstddef>
#include <cstdint>

#include "../ivp_utility/ivp_math.h"

#include "../ivp_physics/ivp_core.h"

class IVP_Real_Object;
class IVP_Core;
class IVP_Compact_Edge;
class IVP_Compact_Ledge;
struct IVP_U_Float_Point;
class IVP_Ledge_Mindist;
class IVP_Environment;

// ============================================================================
// IVP_Sweep_Frame_Cache -- one object's world frames at the 21 grid times of a
// sweep interval; every driver keeps one per side on its stack. The original
// name is not known.
//   Object           whose get_m_world_f_object_at_transform the solvers call
//   Core             Object->core
//   LastRefreshTick  copied from the source slot
//   FrameAtSlot[21]  lazily-filled pointer table; slot 0 is always valid on
//                    entry (see Init)
//   FrameStorage[21] the frames FrameAtSlot[] points at once filled
// ============================================================================
// IVP_NarrowPhaseCacheSlot: the library's IVP_Cache_Object (ivp_real_object.h).
struct IVP_NarrowPhaseCacheSlot;

struct IVP_Sweep_Frame_Cache
{
    // The grid times of one sweep interval, 1/200 s apart.
    enum : int
    {
        SLOT_COUNT = 21,
        LAST_SLOT = SLOT_COUNT - 1,
    };

    IVP_Real_Object *Object;
    IVP_Core *Core;
    int Field_0x08;                     // Never written by Init nor read by the solvers.
    int Field_0x0c;                     // Never written by Init nor read by the solvers.
    int32_t LastRefreshTick;            // Init: `= Source->LastRefreshTick`.
    IVP_U_Matrix *FrameAtSlot[SLOT_COUNT];
    IVP_U_Matrix FrameStorage[SLOT_COUNT];

    // Never reads the old contents, so the drivers hand it uninitialized stack
    // memory. Source is non-const because the cache stores
    // &Source->WorldTransform into FrameAtSlot[] and aliases the source's storage.
    void Init(IVP_NarrowPhaseCacheSlot *Source);
};

// ============================================================================
// IVP_Ledge_Sweep_Evaluator -- abstract base of the distance evaluators, with
// the speed bound the solvers step by and the solvers themselves. The original
// name is not known.
//   IMaxRelativeSpeed  1.0f / MaxRelativeSpeed, set by every driver;
//                      SearchContactTimeFromContact divides by MaxRelativeSpeed,
//                      SearchContactTime multiplies by IMaxRelativeSpeed, so
//                      both take the same step
//
// Evaluate takes (frame of the first cache argument, frame of the second).
// ============================================================================
class IVP_Ledge_Sweep_Evaluator
{
public:
    // Deliberately NO virtual destructor: in the original, Evaluate is the
    // evaluators' only virtual method. The evaluators are stack locals and
    // never deleted through a base pointer.

    // Every evaluator returns its result unrounded (x87 extended) and the
    // solvers compare it unrounded, hence double.
    virtual double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const = 0;

    int SearchContactTime(float Threshold, float CurTimeBase, float CurTimeOffset,
                          float EndTimeBase, float EndTimeOffset, int StartSlot,
                          IVP_Sweep_Frame_Cache *CacheA, IVP_Sweep_Frame_Cache *CacheB,
                          const float *KnownDistance, IVP_Time *OutTime);

    int SearchContactTimeFromContact(float Threshold, float InnerThreshold,
                                     float CurTimeBase, float CurTimeOffset,
                                     float EndTimeBase, float EndTimeOffset,
                                     IVP_Sweep_Frame_Cache *CacheA, IVP_Sweep_Frame_Cache *CacheB,
                                     const float *KnownDistance, IVP_Time *OutTime);

    void RefineContactTime(IVP_Time *OutTime, float LoTimeBase, float LoTimeOffset,
                           float HiTimeBase, float HiTimeOffset, float Threshold,
                           float LoDistance, float HiDistance,
                           IVP_Real_Object *ObjectA, IVP_Real_Object *ObjectB);

    float MaxRelativeSpeed;
    float IMaxRelativeSpeed;
    int Field_0x0c;           // Never written by the drivers nor read by the solvers.
    int Field_0x10;           // Never written by the drivers nor read by the solvers.
};

// ============================================================================
// The driver layer.
// ============================================================================

// ----------------------------------------------------------------------------
// FIVP_Sweep_Ledge_Side -- one ledge side of a shape pair, resolved by a
// dispatcher on its stack and passed to a driver. The original name is not
// known.
//   Points -- the ledge's point array, already resolved, so the drivers index
//             it directly
//   Ledge  -- the containing compact ledge (GetCompactLedge of the feature edge)
//   Source -- the object's cache slot, fed to IVP_Sweep_Frame_Cache::Init
//   Object -- the object
// ----------------------------------------------------------------------------
struct FIVP_Sweep_Ledge_Side
{
    const IVP_U_Float_Point *Points;
    const IVP_Compact_Ledge *Ledge;
    IVP_NarrowPhaseCacheSlot *Source;
    IVP_Real_Object *Object;
};

// ----------------------------------------------------------------------------
// IVP_Sweep_Estimator_Context -- the drivers' `this`: the collision-time
// estimate request IVP_Ledge_Mindist::RescheduleCollisionEvent builds and
// passes through the dispatch table.
//     ClosingBound  -> most evaluators' MaxRelativeSpeed
//     Now*          -> interval start
//     Next*         -> interval end
//     OutCode       -> event code on a hit (EIVP_CollType)
//     OutEvent      -> the drivers' OutTime
// ----------------------------------------------------------------------------

// IVP_Sweep_Estimator_Context::OutCode, Ipion's IVP_COLL_TYPE: the high nibble names the
// feature pair (P point, F face, K edge), the low nibble the event; 0 in the low nibble is
// a collision, anything else a change of the closest features. RescheduleCollisionEvent
// stores it in the mindist's coll_type.
enum EIVP_CollType : int32_t
{
    IVP_COLL_NONE = 0x00,
    IVP_COLL_PP_COLL = 0x10,
    IVP_COLL_PP_PK = 0x11,
    IVP_COLL_PF_COLL = 0x20,
    IVP_COLL_PF_NPF = 0x21,
    IVP_COLL_PK_COLL = 0x30,
    IVP_COLL_PK_PF = 0x31,
    IVP_COLL_PK_KK = 0x32,
    IVP_COLL_KK_COLL = 0x40,
    IVP_COLL_KK_PARALLEL = 0x41,
    IVP_COLL_KK_PF = 0x42,
};

struct IVP_Sweep_Estimator_Context
{
    float SurfaceRotSpeedSum;   // Both cores' MaxSurfaceRotSpeed.
    float RelativeSpeed;        // Closing speed along the separating normal.
    float ClosingBound;
    float MaxSpeedSum;          // SurfaceRotSpeedSum + both CurrentSpeeds + 2e-10f.
    IVP_Ledge_Mindist *Mindist;
    IVP_Environment *Env;
    float NowBase;
    float NowOffset;
    float NextBase;
    float NextOffset;
    int32_t OutCode;
    IVP_Time OutEvent;

    // From IVP_SweepEstimate_BallVsLedge's face arm.
    void EstimateBallVsLedgeFaceContact(const IVP_Compact_Edge *FeatureEdge,
                                        IVP_NarrowPhaseCacheSlot *SourceA,
                                        FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_LedgeVsLedge's (vertex, face) arm.
    void EstimateLedgeVertexVsLedgeFaceContact(const IVP_Compact_Edge *FeatureEdgeA,
                                               const IVP_Compact_Edge *FeatureEdgeB,
                                               FIVP_Sweep_Ledge_Side *SideA,
                                               FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_LedgeVsLedge's (edge, edge) arm. The feature
    // edges are raw tagged compact edges.
    void EstimateLedgeEdgeVsLedgeEdgeContact(const IVP_Compact_Edge *FeatureEdgeA,
                                             const IVP_Compact_Edge *FeatureEdgeB,
                                             FIVP_Sweep_Ledge_Side *SideA,
                                             FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_LedgeVsLedge's (vertex, edge) arm. The only
    // ledge-ledge driver that reads MaxSpeedSum.
    void EstimateLedgeVertexVsLedgeEdgeContact(const IVP_Compact_Edge *FeatureEdgeA,
                                               const IVP_Compact_Edge *FeatureEdgeB,
                                               FIVP_Sweep_Ledge_Side *SideA,
                                               FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_BallVsBall. Takes both cache sources directly;
    // reads only their translations.
    void EstimateBallVsBallContact(IVP_NarrowPhaseCacheSlot *SourceA,
                                   IVP_NarrowPhaseCacheSlot *SourceB);

    // From IVP_SweepEstimate_LedgeVsLedge's (vertex, vertex) arm.
    void EstimateLedgeVertexVsLedgeVertexContact(const IVP_Compact_Edge *FeatureEdgeA,
                                                 const IVP_Compact_Edge *FeatureEdgeB,
                                                 FIVP_Sweep_Ledge_Side *SideA,
                                                 FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_BallVsLedge's vertex arm. ObjectA is read only
    // for ->core; SourceA is the ball's cache slot
    // passed directly; only SideB is a side record.
    void EstimateBallVsLedgeVertexContact(IVP_Real_Object *ObjectA,
                                          const IVP_Compact_Edge *FeatureEdgeB,
                                          IVP_NarrowPhaseCacheSlot *SourceA,
                                          FIVP_Sweep_Ledge_Side *SideB);

    // From IVP_SweepEstimate_BallVsLedge's edge arm. ObjectA is unused; kept
    // because the dispatcher passes the same four arguments as to
    // EstimateBallVsLedgeVertexContact.
    void EstimateBallVsLedgeEdgeContact(IVP_Real_Object *ObjectA,
                                        const IVP_Compact_Edge *FeatureEdgeB,
                                        IVP_NarrowPhaseCacheSlot *SourceA,
                                        FIVP_Sweep_Ledge_Side *SideB);
};

// ============================================================================
// The dispatch layer.
//
// IVP_Ledge_Mindist::RescheduleCollisionEvent (ivp_mindist.cpp) builds the
// context and calls IVP_InvokeSweepEstimator with
// `Index = ShapeType[j] + ShapeType[i] * 4`.
//
// THE TABLE (IVP_InitSweepEstimatorTable): the trap in all sixteen slots,
// then eleven explicit stores (eight storing the trap again, kept anyway):
//     slots 0, 1, 2, 5    -> IVP_SweepEstimate_LedgeVsLedge
//     slots 12, 13, 14    -> IVP_SweepEstimate_BallVsLedge
//     slot 15             -> IVP_SweepEstimate_BallVsBall
//     the other eight     -> IVP_SweepEstimate_Unreachable (the trap)
// With Index = ShapeB + ShapeA*4 that reads: ShapeA == 0 (ledge vertex) with
// ShapeB in {0,1,2}, and (1,1) (edge, edge), go to the ledge-vs-ledge handler;
// ShapeA == 3 (ball) with ShapeB in {0,1,2} goes to ball-vs-ledge; (3,3) goes
// to ball-vs-ball. Slots 3, 7, 11 are "ShapeB == 3 with a non-ball A", which
// never occurs because the ball is always put on side A.
// ivp_environment.cpp's IVP_InitSimUnitDispatchTable forwards to
// IVP_InitSweepEstimatorTable.
// ============================================================================

typedef void (*FIVP_Sweep_Estimator_Handler)(IVP_Sweep_Estimator_Context *Ctx);

void IVP_SweepEstimate_BallVsLedge(IVP_Sweep_Estimator_Context *Ctx);

void IVP_SweepEstimate_BallVsBall(IVP_Sweep_Estimator_Context *Ctx);

void IVP_SweepEstimate_LedgeVsLedge(IVP_Sweep_Estimator_Context *Ctx);

// A deliberate null store, asserting that this shape-pair
// index is never dispatched.
void IVP_SweepEstimate_Unreachable(IVP_Sweep_Estimator_Context *Ctx);

// Fills the 16-slot table.
void IVP_InitSweepEstimatorTable();

// Calls the table entry for TableIndex; used by
// IVP_Ledge_Mindist::RescheduleCollisionEvent.
void IVP_InvokeSweepEstimator(int TableIndex, IVP_Sweep_Estimator_Context *Ctx);
