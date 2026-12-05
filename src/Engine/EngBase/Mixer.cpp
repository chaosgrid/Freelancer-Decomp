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

// FDUMP arguments at 06615553: flags 0x100000, line 0x3D0 and retail's __FILE__
// (.data:0662a208, read from the PE bytes).
const int MIXER_FDUMP_FATAL = 0x100000;
const char* const g_MixerFdumpFile =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Anim\\AnimComponent.cpp";

// DAT_06629508, double 0x3F893B352540C735 (pi / 255).
const double MIXER_EASE_STEP = 0x1.93B352540C735p-7;

// DAT_0662acf8 float[256] and its ready byte DAT_0662b0fc.
float g_MixerEaseTable[0x100];
unsigned char g_MixerEaseReady = 0;

// MSVCRT _ftol: truncation to a 64-bit integer; the callers keep EAX only.
long MixerFtol(double value)
{
    return (long)((long long)(value));
}

// The joint-type table FUN_066152d0 and FUN_0661d5b0 share: IEngine+0xC4's first dword to the
// number of floats the joint's parameters take.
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

// FUN_0661d050: the ease table, built on first use, indexed without a range check.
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

// FUN_0661d460: vec3 lerp, then 3DMath +0x58 slerp of the quaternions at +0xC into a local,
// copied to Out+3.
void MixerBlendPosQuat(float* out, const float* a, const float* b, float t)
{
    PosQuatSample* const outPose = reinterpret_cast<PosQuatSample*>(out);
    const PosQuatSample* const poseA = reinterpret_cast<const PosQuatSample*>(a);
    const PosQuatSample* const poseB = reinterpret_cast<const PosQuatSample*>(b);
    float local[4];
    local[0] = (float)(((double)(poseB->pos.x) - poseA->pos.x) * t + poseA->pos.x);
    local[1] = (float)(((double)(poseB->pos.y) - poseA->pos.y) * t + poseA->pos.y);
    local[2] = (float)(((double)(poseB->pos.z) - poseA->pos.z) * t + poseA->pos.z);
    outPose->pos = {local[0], local[1], local[2]};
    CI3DMathEngine* math = Acquire3DMathEngine();                 // DAT_0662b0f8
    math->QuatSlerp(*reinterpret_cast<Quaternion*>(local),
                    poseA->quat,
                    poseB->quat, t);
    outPose->quat = {local[0], local[1], local[2], local[3]};
}

// FUN_0661d510: both quaternions go through locals before the slerp.
void MixerSlerpQuat(float* out, const float* a, const float* b, float t)
{
    Quaternion localB;
    Quaternion localA;
    Quaternion result;
    std::memcpy(&localB, b, sizeof(localB));
    std::memcpy(&localA, a, sizeof(localA));
    CI3DMathEngine* math = Acquire3DMathEngine();                 // DAT_0662b0f8
    math->QuatSlerp(result, localA, localB, t);
    std::memcpy(out, &result, sizeof(result));
}

// Tail append, inline in FUN_06616090 and FUN_066152d0.
void MixerAppend(MixerList* list, CMixerNode* node)
{
    CMixerNode* tail = list->m_Tail;
    list->m_Tail = node;
    if (tail == nullptr)
        list->m_Head = node;
    else
        tail->m_Next = node;
    node->m_Next = nullptr;
    node->m_Prev = tail;
    list->m_Count += 1;
}

// Insert before Where, inline in FUN_066152d0 and FUN_06615ec0. A null Where makes the node
// the tail.
void MixerInsertBefore(MixerList* list, CMixerNode* where, CMixerNode* node)
{
    CMixerNode* before = nullptr;
    if (where == nullptr)
    {
        before = list->m_Tail;
        list->m_Tail = node;
    }
    else
    {
        before = where->m_Prev;
        where->m_Prev = node;
    }
    if (before == nullptr)
        list->m_Head = node;
    else
        before->m_Next = node;
    node->m_Next = where;
    node->m_Prev = before;
    list->m_Count += 1;
}

// Sets m_PlayFlags (+0x34) bit 1 on a leaf that is about to be dropped.
void MixerMarkDropped(CMixerNode* node)
{
    if (node->m_Type == MIXER_LEAF_NODE)
        static_cast<CMixerLeaf*>(node)->m_Typed->m_PlayFlags |= CHANNEL_BLEND_FLAG;
}
} // namespace

// FUN_0661d0b0. No bound check in retail.
void MixerStack::Push(CMixerNode* node)
{
    m_Nodes[m_Count] = node;
    m_Count += 1;
}

// FUN_0661d0d0: 0 when empty.
CMixerNode* MixerStack::Pop()
{
    if (m_Count == 0)
        return nullptr;
    m_Count -= 1;
    return m_Nodes[m_Count];
}

// FUN_0661d0f0: pop, then tail-jump into the node's Evaluate, reusing the Kind argument slot
// for the stack pointer. Kind is never read.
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

// LAB_0661d110: tail-jumps to FUN_0661b420.
unsigned long CMixerLeaf::Tick(float dt)
{
    return m_Typed->Tick(dt);
}

// LAB_0661d120: typed slot 0x18. The stack argument is not read.
void CMixerLeaf::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    m_Typed->CopySampled(out);
}

// LAB_06616400: tail-jumps to typed slot 0x34.
void CMixerLeaf::UpdateDeltaRate(float dt)
{
    m_Typed->UpdateDeltaRate(dt);
}

// FUN_06616410: typed slot 0x38.
Vector* CMixerLeaf::SampleDisplacement(Vector* out, float dt)
{
    m_Typed->Step(out, dt);
    return out;
}

// LAB_0661d130: the unrounded sum is compared; "less" and unordered answer 0, so only
// Sum >= Duration answers 1.
unsigned long CMixerBlend::Tick(float dt)
{
    const double sum = (double)(dt) + (double)(m_Time);
    m_Time = (float)(sum);
    if (sum >= (double)(m_Duration))
        return 1;
    return 0;
}

// LAB_0661d160.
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
    if (m_Duration > 0.0f)
    {
        weightIndex = MixerFtol(std::floor((double)(m_InvDuration) *
                                           (double)(m_Time) * 255.0));
    }
    const float weight = MixerEase(weightIndex);

    // The right-hand node if it is a leaf, else the left-hand one if that is.
    CMixerNode* leaf = nullptr;
    if (right->m_Type == MIXER_LEAF_NODE)
        leaf = right;
    else if (left->m_Type == MIXER_LEAF_NODE)
        leaf = left;

    if (leaf != nullptr)
    {
        CTypedChannel* typed = static_cast<CMixerLeaf*>(leaf)->m_Typed;
        // Typed slot 0x0C.
        typed->InterpolatePose(out, leftValue, rightValue,
                                             (double)(weight));
        if ((m_Flags & MIXER_FLAG_POSE) == 0)
            return;

        // One axis of the result survives the pose curve, picked by the channel's LoopFlags
        // bits 3/4/5.
        const unsigned long axis = typed->m_LoopFlags;
        float kept = 0.0f;
        if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
            kept = out[0];
        else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
            kept = out[1];
        else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
            kept = out[2];

        // The float/double split follows retail's rounding points: float locals are spilled
        // to the stack, double ones stay on the FPU.
        const double inv = (double)(m_InvDuration);
        const double now = (double)(m_Time);
        const double ctrl0 = (double)(m_PoseCtrl.x) * 0.5;
        const double ctrl1 = (double)(m_PoseCtrl.y) * 0.5;
        const float ctrl2 = (float)((double)(m_PoseCtrl.z) * 0.5);
        const float ctrl0Inv = (float)(ctrl0 * inv);
        const double ctrl1Inv = ctrl1 * inv;
        const double ctrl2InvNow = (double)(ctrl2) * inv * now;
        const float term0 = (float)((double)(ctrl0Inv) * now);
        const float term1 = (float)(ctrl1Inv * now);
        const double rate0 = (double)(term0) + m_PoseRate.x;
        const float rate1 = (float)((double)(term1) + m_PoseRate.y);
        const float rate2 = (float)(ctrl2InvNow + m_PoseRate.z);
        const double pos0 = rate0 * now;
        const double pos1 = (double)(rate1) * now;
        const float pos2 = (float)((double)(rate2) * now);
        out[0] = (float)(pos0 + m_PoseStart.x);
        out[1] = (float)(pos1 + m_PoseStart.y);
        out[2] = (float)((double)(pos2) + m_PoseStart.z);

        // Put the kept axis back. With none of the three bits set retail discards it.
        if ((axis & LOOP_FLAG_POSE_AXIS_X) != 0)
            out[0] = kept;
        else if ((axis & LOOP_FLAG_POSE_AXIS_Y) != 0)
            out[1] = kept;
        else if ((axis & LOOP_FLAG_POSE_AXIS_Z) != 0)
            out[2] = kept;
        return;
    }

    // Two overlays, switched on the left one's value count.
    if (left->m_Type != MIXER_OVERLAY_NODE || right->m_Type != MIXER_OVERLAY_NODE)
        return;
    const CMixerOverlay* leftOverlay = static_cast<const CMixerOverlay*>(left);
    const CMixerOverlay* rightOverlay = static_cast<const CMixerOverlay*>(right);
    const double w = (double)(weight);
    switch (leftOverlay->m_Count)
    {
    case MIX_KIND_SCALAR:
        out[0] = (float)(
            ((double)(rightOverlay->m_Values[0]) - leftOverlay->m_Values[0]) * w +
            leftOverlay->m_Values[0]);
        break;
    case MIX_KIND_VEC3:
    {
        float lerped[3];
        unsigned long index = 0;
        while (index < 3)
        {
            lerped[index] = (float)(
                ((double)(rightOverlay->m_Values[index]) - leftOverlay->m_Values[index]) *
                    w +
                leftOverlay->m_Values[index]);
            index += 1;
        }
        out[0] = lerped[0];
        out[1] = lerped[1];
        out[2] = lerped[2];
        break;
    }
    case MIX_KIND_QUAT:
        MixerSlerpQuat(out, leftOverlay->m_Values, rightOverlay->m_Values, weight);
        break;
    case MIX_KIND_POS_QUAT:
        MixerBlendPosQuat(out, leftOverlay->m_Values, rightOverlay->m_Values, weight);
        break;
    default:                                                     // 2, 5, 6 and out of range
        break;
    }
}

// FUN_0661ad30: empty.
void CMixerBlend::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// LAB_066156d0: forwards to the predecessor.
Vector* CMixerBlend::SampleDisplacement(Vector* out, float dt)
{
    m_Prev->SampleDisplacement(out, dt);
    return out;
}

// FUN_0661d5b0.
CMixerOverlay::CMixerOverlay(const AnimBindOut* desc)
{
    m_Next = nullptr;
    m_Prev = nullptr;
    m_Remove = 0;
    m_Type = MIXER_OVERLAY_NODE;
    if (desc->kind == BIND_KIND_JOINT)
    {
        const EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative((InstanceIndex)desc->instance);
        if (relative != nullptr)
        {
            m_Count = MixerJointValueCount(relative->type);
            g_AnimEngine->GetJointParams((InstanceIndex)desc->instance, 0, m_Values);
        }
        // Relative == null leaves Count as operator new handed it over; retail writes nothing
        // there either.
        return;
    }
    if (desc->kind == BIND_KIND_OBJECT)
    {
        m_Count = MIX_KIND_POS_QUAT;
        const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)desc->instance); // IEngine+0x90
        m_Values[0] = position->x;
        m_Values[1] = position->y;
        m_Values[2] = position->z;
        const Matrix* orientation = g_AnimEngine->GetInstanceOrientation((InstanceIndex)desc->instance); // +0x98
        CI3DMathEngine* math = Acquire3DMathEngine();             // DAT_0662b0f8
        Quaternion quat;
        math->MatrixToQuaternion(quat,
                                 *orientation); // +0x50
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
        return;
    }
    m_Count = 0;
}

// FUN_0661d700: returns 0.
unsigned long CMixerOverlay::Tick(float dt)
{
    (void)dt;
    return 0;
}

// LAB_0661d710: Count dwords from +0x18.
void CMixerOverlay::Evaluate(float* out, MixerStack* stack)
{
    (void)stack;
    if (m_Count != 0)
        std::memcpy(out, m_Values, m_Count * sizeof(float));
}

// FUN_0661ad30: empty.
void CMixerOverlay::UpdateDeltaRate(float dt)
{
    (void)dt;
}

// LAB_06612170: zero three floats.
Vector* CMixerOverlay::SampleDisplacement(Vector* out, float dt)
{
    (void)dt;
    *out = {0.0f, 0.0f, 0.0f};
    return out;
}

// FUN_06612b20 (this = Left). Kind and Instance compare signed, Sink unsigned.
bool AnimBindLess::operator()(const AnimBindOut& left, const AnimBindOut& right) const
{
    if (left.kind != right.kind)
        return (long)(left.kind) < (long)(right.kind);
    if (left.kind == BIND_KIND_JOINT || left.kind == BIND_KIND_OBJECT)
        return (ptrdiff_t)(left.instance) < (ptrdiff_t)(right.instance);
    if (left.kind == BIND_KIND_ROOT)
        return (size_t)(left.sink) < (size_t)(right.sink);
    return false;
}

// ---------------------------------------------------------------------------------------------
// List primitives
// ---------------------------------------------------------------------------------------------

// FUN_066281d0: operator delete. The node classes have no destructor in retail's vtables.
void MixerFreeNode(CMixerNode* node)
{
    ::operator delete(node);
}

// FUN_06617220.
void MixerList::Unlink(CMixerNode* node)
{
    if (node->m_Prev == nullptr)
        m_Head = node->m_Next;
    else
        node->m_Prev->m_Next = node->m_Next;
    if (node->m_Next == nullptr)
        m_Tail = node->m_Prev;
    else
        node->m_Next->m_Prev = node->m_Prev;
    m_Count -= 1;
}

// FUN_06617260.
void MixerList::UnlinkAndFree(CMixerNode* node)
{
    Unlink(node);
    MixerFreeNode(node);
}

// FUN_066172c0: the head is read once, then each successor is taken before its node goes.
void MixerList::FreeList()
{
    CMixerNode* node = m_Head;
    while (m_Count != 0)
    {
        CMixerNode* next = node->m_Next;
        Unlink(node);
        MixerFreeNode(node);
        node = next;
    }
}

// FUN_066156f0: drop the blend, what it was fading from and, with bOuter, what it was fading
// to. A blend two back is unwound the same way, recursively.
void MixerList::UnlinkParentBlend(CMixerNode* node, unsigned char outerFlag)
{
    CMixerNode* inner = node->m_Prev;
    CMixerNode* outer = inner->m_Prev;
    if (outer->m_Type == MIXER_BLEND_NODE)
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

// FUN_06614f70: lower_bound on the signed key plus the equality check; null on a miss.
MixerDescMap* CAnimationObject::MixerFindKey(long key)
{
    MixerKeyMap::iterator it = m_Mixers->find(key);
    if (it == m_Mixers->end())
        return nullptr;
    return &it->second;
}

// FUN_06614e20: find-or-insert, returns the inner map.
MixerDescMap* CAnimationObject::MixerFindOrAddKey(long key)
{
    return &(*m_Mixers)[key];
}

// The +0x3C half of FUN_06616d90: FUN_06618760 erases every outer node, which runs every
// list's destructor FUN_066172c0. The port also frees the map object here (retail holds it in
// place).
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

// FUN_066152d0: snapshot one bind key's node list, then tick every node and finish the blends
// that complete. Retail overruns the 0x140-slot stack snapshot for a longer list (066152f0); the
// port takes a heap copy then.
void CAnimationObject::MixerWalkPlayback(const AnimBindOut* desc, MixerList* list, float dt)
{

    // Retail (066152f0) copies the list into the 0x140-slot stack array with no bound test, so a
    // longer list overruns the stack. The port moves to a heap copy once the list is longer; up to
    // 0x140 nodes the stack array is used as in retail.
    CMixerNode* stackSnapshot[0x140];
    std::vector<CMixerNode*> longSnapshot;
    long snapshotCount = 0;
    CMixerNode* cursor = list->m_Head;
    while (cursor != nullptr)
    {
        if (snapshotCount == 0x140)
            longSnapshot.assign(stackSnapshot, stackSnapshot + 0x140);
        if (snapshotCount >= 0x140)
            longSnapshot.push_back(cursor);
        else
            stackSnapshot[snapshotCount] = cursor;
        snapshotCount += 1;
        cursor = cursor->m_Next;
    }
    CMixerNode* const* const snapshot = snapshotCount > 0x140 ? longSnapshot.data() : stackSnapshot;

    long index = 0;
    while (index < snapshotCount)
    {
        CMixerNode* node = snapshot[index];
        if (node->Tick(dt) == 1)
        {
            if (node->m_Type == MIXER_BLEND_NODE)
            {
                CMixerBlend* blend = static_cast<CMixerBlend*>(node);
                if ((blend->m_Flags & MIXER_FLAG_POSE) != 0)
                {
                    CTypedChannel* prevTyped = static_cast<CMixerLeaf*>(blend->m_Prev)->m_Typed;
                    const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)desc->instance);
                    prevTyped->SetOverlayPos(position);
                }
                if ((blend->m_Flags & MIXER_FLAG_KEEP) != 0)
                {
                    CMixerNode* outer = blend->m_Prev->m_Prev;
                    if (outer->m_Type == MIXER_BLEND_NODE)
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
            else if (node->m_Type == MIXER_LEAF_NODE)
            {
                CMixerLeaf* leaf = static_cast<CMixerLeaf*>(node);
                CMixerNode* next = node->m_Next;
                if (next != nullptr)
                {
                    if (next->m_Type == MIXER_BLEND_NODE || (next->m_Next != nullptr && next->m_Next->m_Type == MIXER_BLEND_NODE))
                        leaf->m_Typed->ApplyFromArchetype();
                    else
                    {
                        list->Unlink(node);
                        MixerFreeNode(node);
                    }
                }
                else
                {
                    CMixerNode* before = node->m_Prev;
                    if (before == nullptr)
                    {
                        leaf->m_Typed->ApplyFromArchetype();
                        node->m_Remove = 1;
                    }
                    else
                    {
                        // A blend back from this leaf to what precedes it.
                        CMixerBlend* back = new CMixerBlend;
                        back->m_Next = nullptr;
                        back->m_Duration = list->m_BlendDuration;
                        back->m_Prev = nullptr;
                        back->m_Time = 0.0f;
                        back->m_Remove = 0;
                        back->m_Type = MIXER_BLEND_NODE;
                        // (byte & 0xFD) | 1 on memory operator new did not clear: bit 1 off,
                        // bit 0 on; bits 2..7 are never read, so the port stores them as zero.
                        back->m_Flags = 1;
                        back->m_InvDuration = (float)(1.0 / (double)(back->m_Duration));
                        leaf->m_Typed->ApplyFromArchetype();
                        list->Unlink(node);
                        MixerInsertBefore(list, before, node);
                        MixerAppend(list, back);
                    }
                }
            }
        }
        index += 1;
    }

    // Every node, head first, onto a zeroed stack.
    MixerStack stack;
    std::memset(&stack, 0, sizeof(stack));
    cursor = list->m_Head;
    while (cursor != nullptr)
    {
        stack.Push(cursor);
        cursor = cursor->m_Next;
    }

    if (stack.m_Count != 0)
    {
        unsigned long kind = 0;
        if (desc->kind == BIND_KIND_JOINT)
        {
            const EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative((InstanceIndex)desc->instance);
            if (relative != nullptr)
                kind = MixerJointValueCount(relative->type);
        }
        else if (desc->kind == BIND_KIND_OBJECT)
            kind = MIX_KIND_POS_QUAT;
        else if (desc->kind == BIND_KIND_ROOT)
            kind = 0;
        else
        {
            FdumpAt(MIXER_FDUMP_FATAL, g_MixerFdumpFile, 0x3D0,
                    "Unknown data type!\n");
            kind = (unsigned long)(index);            // retail reuses the loop counter's register
        }

        float out[7];
        stack.Evaluate(out, kind);

        if (desc->kind == BIND_KIND_JOINT)
            g_AnimEngine->SetJointParams((InstanceIndex)desc->instance, 0, out);
        else if (desc->kind == BIND_KIND_OBJECT)
        {
            const PosQuatSample* const pose = reinterpret_cast<const PosQuatSample*>(out);
            g_AnimEngine->SetInstancePosition((InstanceIndex)desc->instance, &pose->pos); // IEngine+0x8C
            Matrix mat;
            CI3DMathEngine* math = Acquire3DMathEngine();                   // DAT_0662ace8
            math->QuaternionToMatrix(mat,
                                     pose->quat); // +0x54
            g_AnimEngine->SetInstanceOrientation((InstanceIndex)desc->instance, &mat); // IEngine+0x94
        }
    }

    // Drop the nodes flagged in the first pass.
    CMixerNode* walk = list->m_Head;
    while (walk != nullptr)
    {
        CMixerNode* next = walk->m_Next;
        if (walk->m_Remove != 0)
        {
            list->Unlink(walk);
            MixerFreeNode(walk);
        }
        walk = next;
    }
}

// FUN_06616090.
void CAnimationObject::MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags)
{
    MixerDescMap* inner = MixerFindOrAddKey(typed->MixerKey());
    if (inner == nullptr)                                        // retail tests it
        return;

    AnimBindOut* desc = typed->BindDesc();
    MixerDescMap::iterator entry = inner->find(*desc);          // FUN_06618fa0
    if (entry == inner->end())
    {
        // The list's +0xC word is copied from an uninitialised stack slot in retail; the port
        // starts it at 0.
        MixerList empty;
        empty.m_Head = nullptr;
        empty.m_Tail = nullptr;
        empty.m_Count = 0;
        empty.m_BlendDuration = 0.0f;
        entry = inner->insert(MixerDescMap::value_type(*desc, empty)).first;
    }
    MixerList* list = &entry->second;

    CMixerNode* walk = list->m_Head;
    while (walk != nullptr)
    {
        if (walk->m_Type == MIXER_LEAF_NODE && static_cast<CMixerLeaf*>(walk)->m_Typed == typed)
            return;
        walk = walk->m_Next;
    }

    CMixerNode* anchor = nullptr;
    unsigned char blendFlag = 0;
    // "Equal", "less" and unordered skip the blend; only Duration > 0 falls through.
    if (duration > 0.0f)
    {
        blendFlag = 1;
        if (list->m_Count == 0)
        {
            flags &= ~LOOP_FLAG_KEEP_OUTGOING;
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            MixerAppend(list, overlay);
            anchor = overlay;
        }
        else
            anchor = list->m_Tail;
    }
    else
    {
        if (list->m_Count != 0)
        {
            walk = list->m_Head;
            while (walk != nullptr)
            {
                MixerMarkDropped(walk);
                walk = walk->m_Next;
            }
            walk = list->m_Head;
            while (list->m_Count != 0)
            {
                CMixerNode* next = walk->m_Next;
                list->Unlink(walk);
                MixerFreeNode(walk);
                walk = next;
            }
        }
    }

    CMixerLeaf* leaf = new CMixerLeaf;
    leaf->m_Typed = typed;
    leaf->m_Next = nullptr;
    leaf->m_Prev = nullptr;
    leaf->m_Remove = 0;
    leaf->m_Type = MIXER_LEAF_NODE;
    MixerAppend(list, leaf);
    if (blendFlag == 0)
        return;

    CMixerBlend* blend = new CMixerBlend;
    blend->m_InvDuration = (float)(1.0 / (double)(duration));
    blend->m_Next = nullptr;
    blend->m_Prev = nullptr;
    blend->m_Remove = 0;
    blend->m_Type = MIXER_BLEND_NODE;
    blend->m_Time = 0.0f;
    blend->m_Duration = duration;
    // (byte & 0xFD) | 1 on uncleared memory; bits 2..7 are never read, stored as zero here.
    blend->m_Flags = MIXER_FLAG_KEEP;
    if ((signed char)(flags & 0xFF) < 0)              // Flags bit 7: keep the outgoing side
        blend->m_Flags &= ~MIXER_FLAG_KEEP;
    MixerAppend(list, blend);
    list->m_BlendDuration = duration;

    if (typed->m_BindOut.kind != BIND_KIND_OBJECT)
        return;
    if ((flags & (LOOP_FLAG_POSE_AXIS_X | LOOP_FLAG_POSE_AXIS_Y | LOOP_FLAG_POSE_AXIS_Z)) == 0)
        return;

    Vector predicted;
    leaf->SampleDisplacement(&predicted, duration);
    blend->m_Flags |= MIXER_FLAG_POSE;
    const Vector* start = g_AnimEngine->GetInstancePosition((InstanceIndex)typed->m_BindOut.instance);
    blend->m_PoseStart = *start;
    Vector anchorOut;
    const Vector* rate = anchor->SampleDisplacement(&anchorOut, duration);
    blend->m_PoseRate = *rate;

    // Scaled1/Scaled2 are spilled to float; component 0 stays on the FPU.
    const double inv = (double)(blend->m_InvDuration);
    blend->m_PoseRate.x = (float)(inv * blend->m_PoseRate.x);
    blend->m_PoseRate.y = (float)(inv * blend->m_PoseRate.y);
    blend->m_PoseRate.z = (float)(inv * blend->m_PoseRate.z);
    const float scaled1 = (float)((double)(predicted.y) * inv);
    const float scaled2 = (float)((double)(predicted.z) * inv);
    blend->m_PoseCtrl.x =
        (float)((double)(predicted.x) * inv - blend->m_PoseRate.x);
    blend->m_PoseCtrl.y = (float)((double)(scaled1) - blend->m_PoseRate.y);
    blend->m_PoseCtrl.z = (float)((double)(scaled2) - blend->m_PoseRate.z);
}

// FUN_06615ec0.
void CAnimationObject::MixerUnbindTyped(CTypedChannel* typed)
{
    MixerDescMap* inner = MixerFindKey(typed->MixerKey());
    if (inner == nullptr)
        return;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return;
    MixerList* list = &entry->second;

    CMixerNode* leaf = list->m_Head;
    while (leaf != nullptr)
    {
        if (leaf->m_Type == MIXER_LEAF_NODE && static_cast<CMixerLeaf*>(leaf)->m_Typed == typed)
            break;
        leaf = leaf->m_Next;
    }

    if (leaf != nullptr)
    {
        CMixerNode* after = leaf->m_Next;
        if (after != nullptr && after->m_Next != nullptr && after->m_Next->m_Type == MIXER_BLEND_NODE)
        {
            // The leaf is what a later blend fades FROM. Freeze its value in an overlay where
            // the leaf was and let that blend drop the overlay when done.
            CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
            MixerInsertBefore(list, leaf->m_Next, overlay);
            if (overlay->m_Next != nullptr)
                static_cast<CMixerBlend*>(overlay->m_Next->m_Next)->m_Flags |= 1;
        }
        else if (after != nullptr && after->m_Type == MIXER_BLEND_NODE)
        {
            // The leaf is what After fades TO.
            CMixerNode* afterNext = after->m_Next;
            if (afterNext != nullptr && afterNext->m_Next != nullptr && afterNext->m_Next->m_Type == MIXER_BLEND_NODE)
            {
                CMixerOverlay* overlay = new CMixerOverlay(&entry->first);
                MixerInsertBefore(list, after->m_Next, overlay);
            }
            CMixerNode* outer = after->m_Prev->m_Prev;               // no null check
            if (outer->m_Type == MIXER_BLEND_NODE)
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

    if (list->m_Count == 0)                                        // FUN_06618ad0
        inner->erase(entry);
}

// LAB_06616800 (IAnimation2+0x6C): walk every mixer list under one bind key -- a playback's
// root, or the cookie an IChannel caller bound with. Not a playback id.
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
        if (entry->second.m_Count == 0)
            entry = inner->erase(entry);                         // FUN_06618ad0
        else
            ++entry;
    }
    if (inner->empty())
        m_Mixers->erase(key);
    return 0;
}

// LAB_066157f0 (IAnimation2+0x70): every mixer list, then every playing channel no mixer leaf
// ticked.
unsigned long DACOM_API CAnimationObject::MixerWalkAll(float dt)
{
    // Clear bit 2 ("ticked this frame") on every channel.
    TypedChannelSet::iterator channel = m_Channels->begin();
    while (channel != m_Channels->end())
    {
        (*channel)->m_PlayFlags &= ~CHANNEL_HOLD_FLAG;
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
            if (entry->second.m_Count == 0)
                entry = inner.erase(entry);                      // FUN_06618ad0
            else
                ++entry;
        }
        if (inner.empty())
            outer = m_Mixers->erase(outer);             // FUN_066181e0
        else
            ++outer;
    }

    // Tick every playing channel no mixer leaf ticked; a channel that runs out stops playing
    // and leaves its mixer.
    channel = m_Channels->begin();
    while (channel != m_Channels->end())
    {
        CTypedChannel* typed = *channel;
        if ((typed->m_PlayState & PLAY_STATE_PLAYING) != 0 && ((typed->m_PlayFlags >> 2) & 1) == 0)
        {
            if (typed->Tick(dt) == 1)
            {
                typed->m_PlayState &= ~PLAY_STATE_PLAYING;
                MixerUnbindTyped(typed);
            }
        }
        ++channel;
    }
    return 0;
}

// FUN_06612a70.
void AnimPlayback::WriteOverlayPos(const Vector* pos, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        typed->SetOverlayPos(pos);
        if (typed->m_BindOut.kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.m_Head;
                while (node != nullptr)
                {
                    if (node->m_Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->m_Values[0] = pos->x;
                        overlay->m_Values[1] = pos->y;
                        overlay->m_Values[2] = pos->z;
                    }
                    node = node->m_Next;
                }
            }
        }
        index += 1;
    }
}

// FUN_06612b80: the orientation goes to the channels as the matrix it came in as and to the
// overlays as a quaternion, converted once up front.
void AnimPlayback::WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner)
{
    CI3DMathEngine* math = Acquire3DMathEngine();                 // DAT_0662ace0
    Quaternion quat;
    math->MatrixToQuaternion(quat,
                             *mat);
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        typed->SetOverlayExtra(mat);
        if (typed->m_BindOut.kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.m_Head;
                while (node != nullptr)
                {
                    if (node->m_Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->m_Values[3] = quat.w;
                        overlay->m_Values[4] = quat.x;
                        overlay->m_Values[5] = quat.y;
                        overlay->m_Values[6] = quat.z;
                    }
                    node = node->m_Next;
                }
            }
        }
        index += 1;
    }
}

// FUN_06612c60.
void AnimPlayback::AddOverlayPos(const Vector* delta, MixerDescMap* inner)
{
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        typed->AddOverlayPos(delta);
        if (typed->m_BindOut.kind == BIND_KIND_OBJECT)
        {
            MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
            if (entry != inner->end())
            {
                CMixerNode* node = entry->second.m_Head;
                while (node != nullptr)
                {
                    if (node->m_Type == MIXER_OVERLAY_NODE)
                    {
                        CMixerOverlay* overlay = static_cast<CMixerOverlay*>(node);
                        overlay->m_Values[0] = (float)((double)(delta->x) + overlay->m_Values[0]);
                        overlay->m_Values[1] = (float)((double)(delta->y) + overlay->m_Values[1]);
                        overlay->m_Values[2] = (float)((double)(delta->z) + overlay->m_Values[2]);
                    }
                    node = node->m_Next;
                }
            }
        }
        index += 1;
    }
}
