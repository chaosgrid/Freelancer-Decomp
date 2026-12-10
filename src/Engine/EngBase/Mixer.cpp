// The animation mixer: linked leaf, blend and overlay nodes that evaluate channel values for a
// playback.
//
// Retail: EngBase.dll, Src\EngBase\Anim\AnimComponent.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"

#include <cmath>
#include <cstring>
#include <new>
#include <vector>

// Types and helpers local to this file.
namespace
{
static_assert(sizeof(Quaternion) == 4 * sizeof(float), "quaternion transport is four floats");
static_assert(sizeof(Matrix) == 9 * sizeof(float), "matrix transport is nine floats");

enum MixerNodeType : unsigned long
{
    MIXER_LEAF_NODE = 0,
    MIXER_BLEND_NODE = 1,
    MIXER_OVERLAY_NODE = 2
};

// The FDUMP flags and source path of MixerWalkPlayback's "Unknown data type!" report.
const int MIXER_FDUMP_FATAL = 0x100000;
const char* const g_MixerFdumpFile =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Anim\\AnimComponent.cpp";

// 3.14159 / 255.
const double MIXER_EASE_STEP = 0x1.93B352540C735p-7;

// The ease table and its ready byte.
float g_MixerEaseTable[0x100];
unsigned char g_MixerEaseReady = 0;

// Truncation to a 64-bit integer, of which the callers keep the low 32 bits.
long MixerFtol(double value)
{
    return (long)((long long)(value));
}

// The joint-type table MixerWalkPlayback and the CMixerOverlay constructor share: the joint
// type of GetInstanceRelative to the number of floats the joint's parameters take.
unsigned long MixerJointValueCount(unsigned long jointType)
{
    switch (jointType)
    {
    case JOINT_TYPE_PRIS:
    case JOINT_TYPE_REV:
        return 1;
    case JOINT_TYPE_CYL:
        return 2;
    case JOINT_TYPE_SPHERE:
        return 4;
    case JOINT_TYPE_TRANS:
        return 3;
    case JOINT_TYPE_LOOSE:
        return 7;
    default:
        return 0;
    }
}

// The ease table, built on first use, indexed without a range check.
// Retail: 0x0661d050
float MixerEase(long index)
{
    if (g_MixerEaseReady != 0)
        return g_MixerEaseTable[index];

    long step = 0;
    while (step < 0x100)
    {
        g_MixerEaseTable[step] = (float)(
            (1.0 - std::cos((double)(step) * MIXER_EASE_STEP)) * 0.5);
        step += 1;
    }
    g_MixerEaseReady = 1;
    return g_MixerEaseTable[index];
}

// Lerp of the positions, then QuatSlerp of the quaternions into a local, copied to the
// output's Quat.
// Retail: 0x0661d460
void MixerBlendPosQuat(float* out, const float* a, const float* b, float t)
{
    PosQuatSample* const outPose = reinterpret_cast<PosQuatSample*>(out);
    const PosQuatSample* const poseA = reinterpret_cast<const PosQuatSample*>(a);
    const PosQuatSample* const poseB = reinterpret_cast<const PosQuatSample*>(b);
    float local[4];
    local[0] = (float)(((double)(poseB->Pos.x) - poseA->Pos.x) * t + poseA->Pos.x);
    local[1] = (float)(((double)(poseB->Pos.y) - poseA->Pos.y) * t + poseA->Pos.y);
    local[2] = (float)(((double)(poseB->Pos.z) - poseA->Pos.z) * t + poseA->Pos.z);
    outPose->Pos = {local[0], local[1], local[2]};
    CI3DMathEngine* math = Acquire3DMathEngine();
    math->QuatSlerp(*reinterpret_cast<Quaternion*>(local),
                    poseA->Quat,
                    poseB->Quat, t);
    outPose->Quat = {local[0], local[1], local[2], local[3]};
}

// Both quaternions go through locals before the slerp.
// Retail: 0x0661d510
void MixerSlerpQuat(float* out, const float* a, const float* b, float t)
{
    Quaternion localB;
    Quaternion localA;
    Quaternion result;
    std::memcpy(&localB, b, sizeof(localB));
    std::memcpy(&localA, a, sizeof(localA));
    CI3DMathEngine* math = Acquire3DMathEngine();
    math->QuatSlerp(result, localA, localB, t);
    std::memcpy(out, &result, sizeof(result));
}

// Sets CHANNEL_BLEND_FLAG in PlayFlags on a leaf that is about to be dropped.
void MixerMarkDropped(CMixerNode* node)
{
    if (node->Type == MIXER_LEAF_NODE)
        static_cast<CMixerLeaf*>(node)->Typed->PlayFlags |= CHANNEL_BLEND_FLAG;
}
} // namespace

// Tail append, used by MixerBlendAttach and MixerWalkPlayback.
void MixerList::Append(CMixerNode* node)
{
    CMixerNode* tail = Tail;
    Tail = node;
    if (tail == nullptr)
        Head = node;
    else
        tail->Next = node;
    node->Next = nullptr;
    node->Prev = tail;
    Count += 1;
}

// Insert before Where, used by MixerWalkPlayback and MixerUnbindTyped. A null Where makes the
// node the tail.
void MixerList::InsertBefore(CMixerNode* where, CMixerNode* node)
{
    CMixerNode* before = nullptr;
    if (where == nullptr)
    {
        before = Tail;
        Tail = node;
    }
    else
    {
        before = where->Prev;
        where->Prev = node;
    }
    if (before == nullptr)
        Head = node;
    else
        before->Next = node;
    node->Next = where;
    node->Prev = before;
    Count += 1;
}

// No bound check, as in the original.
// Retail: 0x0661d0b0
void MixerStack::Push(CMixerNode* node)
{
    m_Nodes[m_Count] = node;
    m_Count += 1;
}

// 0 when empty.
// Retail: 0x0661d0d0
CMixerNode* MixerStack::Pop()
{
    if (m_Count == 0)
        return nullptr;
    m_Count -= 1;
    return m_Nodes[m_Count];
}

// Pop, then the node's Evaluate on this stack. Kind is never read.
// Retail: 0x0661d0f0
void MixerStack::Evaluate(float* out, unsigned long kind)
{
    (void)kind;
    CMixerNode* node = Pop();
    if (node == nullptr)
        return;
    node->Evaluate(out, this);
}

// ---------------------------------------------------------------------------------------------
// Node methods
// ---------------------------------------------------------------------------------------------

// CTypedChannel::Tick.
// Retail: 0x0661d110
unsigned long CMixerLeaf::Tick(float dt)
{
    return Typed->Tick(dt);
}

// CTypedChannel::CopySampled. The stack argument is not read.
// Retail: 0x0661d120
void CMixerLeaf::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    Typed->CopySampled(out);
}

// CTypedChannel::UpdateDeltaRate.
// Retail: 0x06616400
void CMixerLeaf::UpdateDeltaRate(float dt)
{
    Typed->UpdateDeltaRate(dt);
}

// CTypedChannel::Step.
// Retail: 0x06616410
Vector* CMixerLeaf::SampleDisplacement(Vector* out, float dt)
{
    Typed->Step(out, dt);
    return out;
}

// The unrounded sum is compared; "less" and unordered answer 0, so only
// Sum >= Duration answers 1.
// Retail: 0x0661d130
unsigned long CMixerBlend::Tick(float dt)
{
    const double sum = (double)(dt) + (double)(Time);
    Time = (float)(sum);
    if (sum >= (double)(Duration))
        return 1;
    return 0;
}

// Retail: 0x0661d160
void CMixerBlend::Evaluate(float* out, MixerStack* stack)
{
    CMixerNode* right = stack->Pop();
    CMixerNode* left = stack->Pop();
    float leftValue[7];
    float rightValue[7];
    left->Evaluate(leftValue, stack);
    right->Evaluate(rightValue, stack);

    // "Equal", "less" and unordered all keep 0xFF; only Duration > 0 computes an index.
    long weightIndex = 0xFF;
    if (Duration > 0.0f)
    {
        weightIndex = MixerFtol(std::floor((double)(InvDuration) *
                                           (double)(Time) * 255.0));
    }
    const float weight = MixerEase(weightIndex);

    // The right-hand node if it is a leaf, else the left-hand one if that is.
    CMixerNode* leaf = nullptr;
    if (right->Type == MIXER_LEAF_NODE)
        leaf = right;
    else if (left->Type == MIXER_LEAF_NODE)
        leaf = left;

    if (leaf != nullptr)
    {
        CTypedChannel* typed = static_cast<CMixerLeaf*>(leaf)->Typed;
        typed->InterpolatePose(out, leftValue, rightValue,
                                             (double)(weight));
        if ((Flags & MIXER_FLAG_POSE) == 0)
            return;

        // One axis of the result survives the pose curve, picked by the channel's LoopFlags
        // bits 3/4/5.
        const unsigned long axis = typed->LoopFlags;
        float kept = 0.0f;
        if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
            kept = out[0];
        else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
            kept = out[1];
        else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
            kept = out[2];

        // The float/double split keeps the original's rounding points: float locals are
        // rounded to float, double ones stay in double.
        const double inv = (double)(InvDuration);
        const double now = (double)(Time);
        const double ctrl0 = (double)(PoseCtrl.x) * 0.5;
        const double ctrl1 = (double)(PoseCtrl.y) * 0.5;
        const float ctrl2 = (float)((double)(PoseCtrl.z) * 0.5);
        const float ctrl0Inv = (float)(ctrl0 * inv);
        const double ctrl1Inv = ctrl1 * inv;
        const double ctrl2InvNow = (double)(ctrl2) * inv * now;
        const float term0 = (float)((double)(ctrl0Inv) * now);
        const float term1 = (float)(ctrl1Inv * now);
        const double rate0 = (double)(term0) + PoseRate.x;
        const float rate1 = (float)((double)(term1) + PoseRate.y);
        const float rate2 = (float)(ctrl2InvNow + PoseRate.z);
        const double pos0 = rate0 * now;
        const double pos1 = (double)(rate1) * now;
        const float pos2 = (float)((double)(rate2) * now);
        out[0] = (float)(pos0 + PoseStart.x);
        out[1] = (float)(pos1 + PoseStart.y);
        out[2] = (float)((double)(pos2) + PoseStart.z);

        // Put the kept axis back. With none of the three bits set it is discarded, as in the
        // original.
        if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
            out[0] = kept;
        else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
            out[1] = kept;
        else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
            out[2] = kept;
        return;
    }

    // Two overlays, switched on the left one's value count.
    if (left->Type != MIXER_OVERLAY_NODE || right->Type != MIXER_OVERLAY_NODE)
        return;
    const CMixerOverlay* leftOverlay = static_cast<const CMixerOverlay*>(left);
    const CMixerOverlay* rightOverlay = static_cast<const CMixerOverlay*>(right);
    const double w = (double)(weight);
    switch (leftOverlay->GetCount())
    {
    case MIX_KIND_SCALAR:
        out[0] = (float)(
            ((double)(rightOverlay->GetValues()[0]) - leftOverlay->GetValues()[0]) * w +
            leftOverlay->GetValues()[0]);
        break;
    case MIX_KIND_VEC3:
    {
        float lerped[3];
        unsigned long index = 0;
        while (index < 3)
        {
            lerped[index] = (float)(
                ((double)(rightOverlay->GetValues()[index]) - leftOverlay->GetValues()[index]) *
                    w +
                leftOverlay->GetValues()[index]);
            index += 1;
        }
        out[0] = lerped[0];
        out[1] = lerped[1];
        out[2] = lerped[2];
        break;
    }
    case MIX_KIND_QUAT:
        MixerSlerpQuat(out, leftOverlay->GetValues(), rightOverlay->GetValues(), weight);
        break;
    case MIX_KIND_POS_QUAT:
        MixerBlendPosQuat(out, leftOverlay->GetValues(), rightOverlay->GetValues(), weight);
        break;
    default:                                                     // 2, 5, 6 and out of range
        break;
    }
}

// Empty.
// Retail: 0x0661ad30
void CMixerBlend::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// Forwards to the predecessor.
// Retail: 0x066156d0
Vector* CMixerBlend::SampleDisplacement(Vector* out, float dt)
{
    Prev->SampleDisplacement(out, dt);
    return out;
}

// The pose tail of CAnimationObject::MixerBlendAttach.
void CMixerBlend::SetPoseCurve(const Vector* rate, const Vector& predicted)
{
    PoseRate = *rate;

    // Scaled1/Scaled2 are rounded to float; component 0 stays in double.
    const double inv = (double)(InvDuration);
    PoseRate.x = (float)(inv * PoseRate.x);
    PoseRate.y = (float)(inv * PoseRate.y);
    PoseRate.z = (float)(inv * PoseRate.z);
    const float scaled1 = (float)((double)(predicted.y) * inv);
    const float scaled2 = (float)((double)(predicted.z) * inv);
    PoseCtrl.x =
        (float)((double)(predicted.x) * inv - PoseRate.x);
    PoseCtrl.y = (float)((double)(scaled1) - PoseRate.y);
    PoseCtrl.z = (float)((double)(scaled2) - PoseRate.z);
}

// Retail: 0x0661d5b0
CMixerOverlay::CMixerOverlay(const AnimBindOut* desc)
{
    InitNode(MIXER_OVERLAY_NODE);
    if (desc->Kind == BIND_KIND_JOINT)
    {
        const EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative((InstanceIndex)desc->Instance);
        if (relative != nullptr)
        {
            m_Count = MixerJointValueCount(relative->Type);
            g_AnimEngine->GetJointParams((InstanceIndex)desc->Instance, 0, m_Values);
        }
        // A null Relative leaves Count unset, as in the original.
        return;
    }
    if (desc->Kind == BIND_KIND_OBJECT)
    {
        m_Count = MIX_KIND_POS_QUAT;
        const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)desc->Instance);
        m_Values[0] = position->x;
        m_Values[1] = position->y;
        m_Values[2] = position->z;
        const Matrix* orientation = g_AnimEngine->GetInstanceOrientation((InstanceIndex)desc->Instance);
        CI3DMathEngine* math = Acquire3DMathEngine();
        Quaternion quat;
        math->MatrixToQuaternion(quat,
                                 *orientation);
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
        return;
    }
    m_Count = 0;
}

// Returns 0.
// Retail: 0x0661d700
unsigned long CMixerOverlay::Tick(float dt)
{
    (void)dt;
    return 0;
}

// Copies m_Count floats from m_Values.
// Retail: 0x0661d710
void CMixerOverlay::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    if (m_Count != 0)
        std::memcpy(out, m_Values, m_Count * sizeof(float));
}

// Empty.
// Retail: 0x0661ad30
void CMixerOverlay::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// Zero three floats.
// Retail: 0x06612170
Vector* CMixerOverlay::SampleDisplacement(Vector* out, float dt)
{
    (void)dt;
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

// Kind and Instance compare signed, Sink unsigned.
// Retail: 0x06612b20
bool AnimBindLess::operator()(const AnimBindOut& left, const AnimBindOut& right) const
{
    if (left.Kind != right.Kind)
        return (long)(left.Kind) < (long)(right.Kind);
    if (left.Kind == BIND_KIND_JOINT || left.Kind == BIND_KIND_OBJECT)
        return (ptrdiff_t)(left.Instance) < (ptrdiff_t)(right.Instance);
    if (left.Kind == BIND_KIND_ROOT)
        return (size_t)(left.Sink) < (size_t)(right.Sink);
    return false;
}

// ---------------------------------------------------------------------------------------------
// List primitives
// ---------------------------------------------------------------------------------------------

// Operator delete. The node classes have no virtual destructor.
// Retail: 0x066281d0
void MixerFreeNode(CMixerNode* node)
{
    ::operator delete(node);
}

// Retail: 0x06617220
void MixerList::Unlink(CMixerNode* node)
{
    if (node->Prev == nullptr)
        Head = node->Next;
    else
        node->Prev->Next = node->Next;
    if (node->Next == nullptr)
        Tail = node->Prev;
    else
        node->Next->Prev = node->Prev;
    Count -= 1;
}

// Retail: 0x06617260
void MixerList::UnlinkAndFree(CMixerNode* node)
{
    Unlink(node);
    MixerFreeNode(node);
}

// The head is read once, then each successor is taken before its node goes.
// Retail: 0x066172c0
void MixerList::FreeList()
{
    CMixerNode* node = Head;
    while (Count != 0)
    {
        CMixerNode* next = node->Next;
        Unlink(node);
        MixerFreeNode(node);
        node = next;
    }
}

// Drop the blend, what it was fading from and, with OuterFlag, what it was fading
// to. A blend two back is unwound the same way, recursively.
// Retail: 0x066156f0
void MixerList::UnlinkParentBlend(CMixerNode* node, unsigned char outerFlag)
{
    CMixerNode* inner = node->Prev;
    CMixerNode* outer = inner->Prev;
    if (outer->Type == MIXER_BLEND_NODE)
        UnlinkParentBlend(outer, 1);
    else
    {
        MixerMarkDropped(outer);
        Unlink(outer);
        MixerFreeNode(outer);
    }
    if (outerFlag != 0)
    {
        MixerMarkDropped(inner);
        Unlink(inner);
        MixerFreeNode(inner);
    }
    Unlink(node);
    MixerFreeNode(node);
}

// ---------------------------------------------------------------------------------------------
// Maps
// ---------------------------------------------------------------------------------------------

// lower_bound on the signed key plus the equality check; null on a miss.
// Retail: 0x06614f70
MixerDescMap* CAnimationObject::MixerFindKey(long key)
{
    MixerKeyMap::iterator it = m_Mixers->find(key);
    if (it == m_Mixers->end())
        return nullptr;
    return &it->second;
}

// Find-or-insert, returns the inner map.
// Retail: 0x06614e20
MixerDescMap* CAnimationObject::MixerFindOrAddKey(long key)
{
    return &(*m_Mixers)[key];
}

// The mixer-map part of DestroyLists: every list is freed, then the map object itself (the
// original holds the map in place).
void CAnimationObject::MixerDestroyAll()
{
    MixerKeyMap::iterator outer = m_Mixers->begin();
    while (outer != m_Mixers->end())
    {
        MixerDescMap::iterator entry = outer->second.begin();
        while (entry != outer->second.end())
        {
            entry->second.FreeList();
            ++entry;
        }
        ++outer;
    }
    delete m_Mixers;
    m_Mixers = nullptr;
}

// Snapshot one bind key's node list, then tick every node and finish the blends that complete.
// Retail: 0x066152d0
void CAnimationObject::MixerWalkPlayback(const AnimBindOut* desc, MixerList* list, float dt)
{

    // The original copies the list into a 0x140-slot stack array with no bound test, so a longer
    // list overruns the stack. Here a longer list moves to a heap copy; up to 0x140 nodes the
    // stack array is used.
    CMixerNode* stackSnapshot[0x140];
    std::vector<CMixerNode*> longSnapshot;
    long snapshotCount = 0;
    CMixerNode* cursor = list->Head;
    while (cursor != nullptr)
    {
        if (snapshotCount == 0x140)
            longSnapshot.assign(stackSnapshot, stackSnapshot + 0x140);
        if (snapshotCount >= 0x140)
            longSnapshot.push_back(cursor);
        else
            stackSnapshot[snapshotCount] = cursor;
        snapshotCount += 1;
        cursor = cursor->Next;
    }
    CMixerNode* const* const snapshot = snapshotCount > 0x140 ? longSnapshot.data() : stackSnapshot;

    long index = 0;
    while (index < snapshotCount)
    {
        CMixerNode* node = snapshot[index];
        if (node->Tick(dt) == 1)
        {
            if (node->Type == MIXER_BLEND_NODE)
            {
                CMixerBlend* blend = static_cast<CMixerBlend*>(node);
                if ((blend->Flags & MIXER_FLAG_POSE) != 0)
                {
                    CTypedChannel* prevTyped = static_cast<CMixerLeaf*>(blend->Prev)->Typed;
                    const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)desc->Instance);
                    prevTyped->SetOverlayPos(position);
                }
                if ((blend->Flags & MIXER_FLAG_KEEP) != 0)
                {
                    CMixerNode* outer = blend->Prev->Prev;
                    if (outer->Type == MIXER_BLEND_NODE)
                    {
                        list->UnlinkParentBlend(outer, 1);
                        list->UnlinkAndFree(node);
                    }
                    else
                    {
                        MixerMarkDropped(outer);
                        list->Unlink(outer);
                        MixerFreeNode(outer);
                        list->UnlinkAndFree(node);
                    }
                }
                else
                {
                    list->Unlink(node);
                    MixerFreeNode(node);
                }
            }
            else if (node->Type == MIXER_LEAF_NODE)
            {
                CMixerLeaf* leaf = static_cast<CMixerLeaf*>(node);
                CMixerNode* next = node->Next;
                if (next != nullptr)
                {
                    if (next->Type == MIXER_BLEND_NODE || (next->Next != nullptr && next->Next->Type == MIXER_BLEND_NODE))
                        leaf->Typed->ApplyFromArchetype();
                    else
                    {
                        list->Unlink(node);
                        MixerFreeNode(node);
                    }
                }
                else
                {
                    CMixerNode* before = node->Prev;
                    if (before == nullptr)
                    {
                        leaf->Typed->ApplyFromArchetype();
                        node->Remove = 1;
                    }
                    else
                    {
                        // A blend back from this leaf to what precedes it.
                        CMixerBlend* back = new CMixerBlend;
                        back->InitNode(MIXER_BLEND_NODE);
                        back->Duration = list->BlendDuration;
                        back->Time = 0.0f;
                        // The original sets bit 0 and clears bit 1 of an uncleared byte; bits
                        // 2..7 are never read, so here they start at zero.
                        back->Flags = 1;
                        back->InvDuration = (float)(1.0 / (double)(back->Duration));
                        leaf->Typed->ApplyFromArchetype();
                        list->Unlink(node);
                        list->InsertBefore(before, node);
                        list->Append(back);
                    }
                }
            }
        }
        index += 1;
    }

    // Every node, head first, onto a zeroed stack.
    MixerStack stack;
    std::memset(&stack, 0, sizeof(stack));
    cursor = list->Head;
    while (cursor != nullptr)
    {
        stack.Push(cursor);
        cursor = cursor->Next;
    }

    if (stack.GetCount() != 0)
    {
        unsigned long kind = 0;
        if (desc->Kind == BIND_KIND_JOINT)
        {
            const EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative((InstanceIndex)desc->Instance);
            if (relative != nullptr)
                kind = MixerJointValueCount(relative->Type);
        }
        else if (desc->Kind == BIND_KIND_OBJECT)
            kind = MIX_KIND_POS_QUAT;
        else if (desc->Kind == BIND_KIND_ROOT)
            kind = 0;
        else
        {
            FdumpAt(MIXER_FDUMP_FATAL, g_MixerFdumpFile, 0x3D0,
                    "Unknown data type!\n");
            kind = (unsigned long)(index);            // the loop counter, as in the original
        }

        float out[7];
        stack.Evaluate(out, kind);

        if (desc->Kind == BIND_KIND_JOINT)
            g_AnimEngine->SetJointParams((InstanceIndex)desc->Instance, 0, out);
        else if (desc->Kind == BIND_KIND_OBJECT)
        {
            const PosQuatSample* const pose = reinterpret_cast<const PosQuatSample*>(out);
            g_AnimEngine->SetInstancePosition((InstanceIndex)desc->Instance, &pose->Pos);
            Matrix mat;
            CI3DMathEngine* math = Acquire3DMathEngine();
            math->QuaternionToMatrix(mat,
                                     pose->Quat);
            g_AnimEngine->SetInstanceOrientation((InstanceIndex)desc->Instance, &mat);
        }
    }

    // Drop the nodes flagged in the first pass.
    CMixerNode* walk = list->Head;
    while (walk != nullptr)
    {
        CMixerNode* next = walk->Next;
        if (walk->IsRemove())
        {
            list->Unlink(walk);
            MixerFreeNode(walk);
        }
        walk = next;
    }
}

// Retail: 0x06616090
void CAnimationObject::MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags)
{
    MixerDescMap* inner = MixerFindOrAddKey(typed->MixerKey());
    if (inner == nullptr)                                        // tested as in the original
        return;

    AnimBindOut* desc = typed->BindDesc();
    MixerDescMap::iterator entry = inner->find(*desc);
    if (entry == inner->end())
    {
        // The original copies the list's BlendDuration from an uninitialised local; here it
        // starts at 0.
        MixerList empty;
        empty.Reset();
        entry = inner->insert(MixerDescMap::value_type(*desc, empty)).first;
    }
    MixerList* list = &entry->second;

    CMixerNode* walk = list->Head;
    while (walk != nullptr)
    {
        if (walk->Type == MIXER_LEAF_NODE && static_cast<CMixerLeaf*>(walk)->Typed == typed)
            return;
        walk = walk->Next;
    }

    CMixerNode* anchor = nullptr;
    unsigned char blendFlag = 0;
    // "Equal", "less" and unordered skip the blend; only Duration > 0 falls through.
    if (duration > 0.0f)
    {
        blendFlag = 1;
        if (list->Count == 0)
        {
            flags &= ~LOOP_FLAG_KEEP_OUTGOING;
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            list->Append(overlay);
            anchor = overlay;
        }
        else
            anchor = list->Tail;
    }
    else
    {
        if (list->Count != 0)
        {
            walk = list->Head;
            while (walk != nullptr)
            {
                MixerMarkDropped(walk);
                walk = walk->Next;
            }
            walk = list->Head;
            while (list->Count != 0)
            {
                CMixerNode* next = walk->Next;
                list->Unlink(walk);
                MixerFreeNode(walk);
                walk = next;
            }
        }
    }

    CMixerLeaf* leaf = new CMixerLeaf;
    leaf->Typed = typed;
    leaf->InitNode(MIXER_LEAF_NODE);
    list->Append(leaf);
    if (blendFlag == 0)
        return;

    CMixerBlend* blend = new CMixerBlend;
    blend->InvDuration = (float)(1.0 / (double)(duration));
    blend->InitNode(MIXER_BLEND_NODE);
    blend->Time = 0.0f;
    blend->Duration = duration;
    // The original sets bit 0 and clears bit 1 of an uncleared byte; bits 2..7 are never read
    // and start at zero here.
    blend->Flags = MIXER_FLAG_KEEP;
    if ((signed char)(flags & 0xFF) < 0)              // LOOP_FLAG_KEEP_OUTGOING
        blend->Flags &= ~MIXER_FLAG_KEEP;
    list->Append(blend);
    list->BlendDuration = duration;

    if (typed->BindOut.Kind != BIND_KIND_OBJECT)
        return;
    if ((flags & (LOOP_FLAG_POSE_AXIS_X | LOOP_FLAG_POSE_AXIS_Y | LOOP_FLAG_POSE_AXIS_Z)) == 0)
        return;

    Vector predicted;
    leaf->SampleDisplacement(&predicted, duration);
    blend->Flags |= MIXER_FLAG_POSE;
    const Vector* start = g_AnimEngine->GetInstancePosition((InstanceIndex)typed->BindOut.Instance);
    blend->PoseStart = *start;
    Vector anchorOut;
    const Vector* rate = anchor->SampleDisplacement(&anchorOut, duration);
    blend->SetPoseCurve(rate, predicted);
}

// Retail: 0x06615ec0
void CAnimationObject::MixerUnbindTyped(CTypedChannel* typed)
{
    MixerDescMap* inner = MixerFindKey(typed->MixerKey());
    if (inner == nullptr)
        return;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return;
    MixerList* list = &entry->second;

    CMixerNode* leaf = list->Head;
    while (leaf != nullptr)
    {
        if (leaf->Type == MIXER_LEAF_NODE && static_cast<CMixerLeaf*>(leaf)->Typed == typed)
            break;
        leaf = leaf->Next;
    }

    if (leaf != nullptr)
    {
        CMixerNode* after = leaf->Next;
        if (after != nullptr && after->Next != nullptr && after->Next->Type == MIXER_BLEND_NODE)
        {
            // The leaf is what a later blend fades FROM. Freeze its value in an overlay where
            // the leaf was and let that blend drop the overlay when done.
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            list->InsertBefore(leaf->Next, overlay);
            if (overlay->Next != nullptr)
                static_cast<CMixerBlend*>(overlay->Next->Next)->Flags |= 1;
        }
        else if (after != nullptr && after->Type == MIXER_BLEND_NODE)
        {
            // The leaf is what After fades TO.
            CMixerNode* afterNext = after->Next;
            if (afterNext != nullptr && afterNext->Next != nullptr && afterNext->Next->Type == MIXER_BLEND_NODE)
            {
                CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
                list->InsertBefore(after->Next, overlay);
            }
            CMixerNode* outer = after->Prev->Prev;               // no null check
            if (outer->Type == MIXER_BLEND_NODE)
                list->UnlinkParentBlend(outer, 1);
            else
            {
                MixerMarkDropped(outer);
                list->Unlink(outer);
                MixerFreeNode(outer);
            }
            list->UnlinkAndFree(after);
        }
        list->Unlink(leaf);
        MixerFreeNode(leaf);
    }

    if (list->Count == 0)
        inner->erase(entry);
}

// Walk every mixer list under one bind key -- a playback's root, or the cookie an IChannel
// caller bound with. Not a playback id.
// Retail: 0x06616800
unsigned long DACOM_API CAnimationObject::MixerWalk(unsigned long inKey, float dt)
{
    const long key = (long)inKey;
    if (key == -1)
        return 0;
    MixerDescMap* inner = MixerFindKey(key);
    if (inner == nullptr)
        return 0;
    MixerDescMap::iterator entry = inner->begin();
    while (entry != inner->end())
    {
        MixerWalkPlayback(&entry->first, &entry->second, dt);
        if (entry->second.Count == 0)
            entry = inner->erase(entry);
        else
            ++entry;
    }
    if (inner->empty())
        m_Mixers->erase(key);
    return 0;
}

// Every mixer list, then every playing channel no mixer leaf ticked.
// Retail: 0x066157f0
unsigned long DACOM_API CAnimationObject::MixerWalkAll(float dt)
{
    // Clear CHANNEL_HOLD_FLAG ("ticked this frame") on every channel.
    TypedChannelSet::iterator channel = m_Channels->begin();
    while (channel != m_Channels->end())
    {
        (*channel)->PlayFlags &= ~CHANNEL_HOLD_FLAG;
        ++channel;
    }

    // Walk every list; drop lists that emptied, then roots with no lists left.
    MixerKeyMap::iterator outer = m_Mixers->begin();
    while (outer != m_Mixers->end())
    {
        MixerDescMap& inner = outer->second;
        MixerDescMap::iterator entry = inner.begin();
        while (entry != inner.end())
        {
            MixerWalkPlayback(&entry->first, &entry->second, dt);
            if (entry->second.Count == 0)
                entry = inner.erase(entry);
            else
                ++entry;
        }
        if (inner.empty())
            outer = m_Mixers->erase(outer);
        else
            ++outer;
    }

    // Tick every playing channel no mixer leaf ticked; a channel that runs out stops playing
    // and leaves its mixer.
    channel = m_Channels->begin();
    while (channel != m_Channels->end())
    {
        CTypedChannel* typed = *channel;
        if ((typed->PlayState & PLAY_STATE_PLAYING) != 0 && ((typed->PlayFlags >> 2) & 1) == 0)
        {
            if (typed->Tick(dt) == 1)
            {
                typed->StopPlaying();
                MixerUnbindTyped(typed);
            }
        }
        ++channel;
    }
    return 0;
}

// Retail: 0x06612a70
void AnimPlayback::WriteOverlayPos(const Vector* pos, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetOverlayPos(pos);
        if (typed->BindOut.Kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.Head;
                while (node != nullptr)
                {
                    if (node->Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->SetOverlayPos(pos);
                    }
                    node = node->Next;
                }
            }
        }
        index += 1;
    }
}

// The orientation goes to the channels as the matrix it came in as and to the
// overlays as a quaternion, converted once up front.
// Retail: 0x06612b80
void AnimPlayback::WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner)
{
    CI3DMathEngine* math = Acquire3DMathEngine();
    Quaternion quat;
    math->MatrixToQuaternion(quat,
                             *mat);
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetOverlayExtra(mat);
        if (typed->BindOut.Kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.Head;
                while (node != nullptr)
                {
                    if (node->Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->SetOverlayQuat(quat);
                    }
                    node = node->Next;
                }
            }
        }
        index += 1;
    }
}

// Retail: 0x06612c60
void AnimPlayback::AddOverlayPos(const Vector* delta, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->AddOverlayPos(delta);
        if (typed->BindOut.Kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.Head;
                while (node != nullptr)
                {
                    if (node->Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->AddOverlayPos(delta);
                    }
                    node = node->Next;
                }
            }
        }
        index += 1;
    }
}
