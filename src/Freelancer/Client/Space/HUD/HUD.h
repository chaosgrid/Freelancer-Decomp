// The HUD element registry, the CHUDItem base class every HUD panel derives from, the
// CHudfactory<T> self-registering factories, and CHUD_Steer (the mouse-flight steering arrow).
//
// Retail: freelancer.exe, Client\space\HUD.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Common/Watchable.h"
#include "Common/FixedString.h"
#include "Interface/EventHandler.h"

class INIReader;
struct IObjRW;
struct CSpaceCamera;
struct SpaceCommand;
struct TextureRef;

// -------------------------------------------------------------------------------------------
// CHUDItem: the base of every HUD element. The registry keeps the live elements in a list
// linked through Next and broadcasts the virtuals below to them: SetViewport() with the view
// rectangle the HUD camera just applied, Init() once (false deletes the element), Shutdown()
// before the elements are deleted.
//
// Slot7() and Slot8() receive the command record the space command dispatch hands the active
// camera (SpaceCommand, whose first dword is the command id; CHUD_Button::MouseEvent() builds
// one). No HUD element overrides Slot7() to Slot10(), and only CHUD_Steer overrides Slot1();
// their purpose is not known.
// -------------------------------------------------------------------------------------------

class CHUDItem  // retail: HUDItem
{
public:
    CHUDItem();
    virtual ~CHUDItem();

    virtual bool Slot1();
    virtual void SetViewport(int const* viewRect4);
    virtual bool Init();
    virtual void Shutdown();
    // Watch the target's Watchable, or nothing.
    virtual void SetTarget(IObjRW* target);
    virtual void Render(CSpaceCamera* camera, float deltaSeconds);
    virtual bool Slot7(SpaceCommand* command);
    virtual bool Slot8(SpaceCommand* command);
    virtual bool Slot9(SpaceCommand* command);
    virtual void Slot10();

    // With a tool-tip id set, feed the tool-tip window with a rich-text copy of that string.
    // CHUD_Button::Update() calls it while the button is hovered.
    void ShowToolTip();


protected:
    FixedString<32> m_Name;
    BaseWatcher m_Target;
    int m_ToolTipIDs;            // "tool_tip_id" in the CHUD_Button ini section

public:
    CHUDItem* Next;             // active-list link

private:
    CHUDItem(CHUDItem const&) = delete;
    CHUDItem& operator=(CHUDItem const&) = delete;
};

// -------------------------------------------------------------------------------------------
// CHUDItemFactory: one link of the factory chain LoadHUDElementsFromINI() offers each hud.ini
// section to; CHudfactory<T> builds a T. The constructor appends to the chain, the destructor
// (not virtual) unlinks.
// -------------------------------------------------------------------------------------------

class CHUDItemFactory  // retail: HUDItem_Factory
{
public:
    explicit CHUDItemFactory(char const* sectionName);
    ~CHUDItemFactory();

    // Build the element for the [m_SectionName] section the reader sits on.
    virtual CHUDItem* Create(INIReader& reader);
    // Never overridden and never called; its purpose is not known.
    virtual CHUDItem* Slot1(void* arg);

    CHUDItemFactory* GetNext() const { return m_Next; }
    FixedString<32> const& GetSectionName() const { return m_SectionName; }

private:
    // Append to the factory chain's tail.
    void AddToFactoryList();
    // Unlink from the factory chain (no-op if not present).
    void RemoveFromFactoryList();

    CHUDItemFactory* m_Next;
    FixedString<32> m_SectionName;

private:
    CHUDItemFactory(CHUDItemFactory const&) = delete;
    CHUDItemFactory& operator=(CHUDItemFactory const&) = delete;
};

// Create() builds a T from the reader and returns its CHUDItem base, which is not the object's
// address when CHUDItem is not T's first base (CHUD_Receiver).
template <class T>
class CHudfactory : public CHUDItemFactory
{
public:
    explicit CHudfactory(char const* sectionName) : CHUDItemFactory(sectionName) {}

    CHUDItem* Create(INIReader& reader) override
    {
        T* const element = new T(reader);
        return element;
    }
};

// -------------------------------------------------------------------------------------------
// CHUD_Steer / [Steer]: the mouse-flight steering arrow, a row of arrow segments from the
// screen centre towards the cursor.
// -------------------------------------------------------------------------------------------

struct CHUD_Steer : public CHUDItem  // retail: HUD_Steer
{
    explicit CHUD_Steer(INIReader& reader);
    ~CHUD_Steer() override;

    // Returns m_Byte38
    bool Slot1() override;
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

private:
    // The port leaves out the unused members noted below.
    unsigned char m_Byte38;          // zeroed by the constructor, never set; Slot1() returns it
    float m_Radius;                  // "radius", 40.0f
    float m_Range;                   // "range", 200.0f
    // The original has a float here that the constructor sets to 0.2f; nothing reads it.
    // The original has a byte here that the constructor zeroes; nothing reads it.
    CClientMeshHolder m_MeshHolder;  // interface\hud\HUD_steeringarrow.3db
};

// The factory whose Create() builds a CHUD_Steer.
class CHUD_SteerFactory : public CHUDItemFactory
{
public:
    explicit CHUD_SteerFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    CHUDItem* Create(INIReader& reader) override;
};

// -------------------------------------------------------------------------------------------
// Registry functions.
// -------------------------------------------------------------------------------------------

// Zero the factory-chain head/tail.
void HUDElementFactoryListInit();

// Zero the active-element list head/tail.
void HUDElementListInit();
// CHUDItem::SetTarget() on every active element.
void HUDElementListSetTarget(IObjRW* target);
// CHUDItem::SetViewport() on every active element.
void HUDElementListSetViewport(int const* viewRect4);
// CHUDItem::Render() on every active element, bracketed by the material batcher's bin order
// (1, -1) / (1, 1). Its one caller is the HUD camera's draw.
void HUDElementListRender(CSpaceCamera* camera, float deltaSeconds);
// True at the first active element whose Slot7(command) is true.
bool HUDElementListAnySlot7(SpaceCommand* command);
// The same over Slot8().
bool HUDElementListAnySlot8(SpaceCommand* command);
// Release the static_txm texture, Shutdown() on every element, delete every element, empty
// the list, then clear the HUD ShapeDB. Called by the space teardown.
void HUDElementListShutdown();

// CProgressCB's `HUD = ...` key stores the resolved path (at most 0x103 characters).
void SetHUDINIPath(char const* path);

// Open the stored hud.ini; [HUD] loads shapes / static_txm / static_blend,
// every other section is offered to each factory in chain order until one builds an element;
// an element whose Init() is false is deleted, a section nobody builds is FDUMPed. Then the
// mouse-flight state is reset. Called by the space init.
void LoadHUDElementsFromINI();

// [HUD] static_blend: how the comm window's static noise is blended, named by the source and
// destination factors the draw selects. Other values draw no static.
enum HUDStaticBlend : int
{
    HUD_STATIC_BLEND_SRCALPHA_INVSRCALPHA = 1,
    HUD_STATIC_BLEND_SRCALPHA_ONE = 2,
    HUD_STATIC_BLEND_SRCCOLOR_INVSRCALPHA = 3,
    HUD_STATIC_BLEND_SRCCOLOR_ONE = 4,
    HUD_STATIC_BLEND_ONE_INVSRCALPHA = 5,
    HUD_STATIC_BLEND_ONE_ONE = 6,       // at half brightness
    HUD_STATIC_BLEND_OPAQUE = 7,        // blending off
};

// The [HUD] static_txm texture and static_blend, read by the comm window's static-noise draw.
TextureRef* GetHUDStaticTexture();
HUDStaticBlend GetHUDStaticBlend();

// out = in * (1 / length).
void HUDVec3ScaleByInverse(Vector* out, Vector const* in, float length);

// The three rotation helpers on a row-major 3x3 matrix.
// Rotation about Y: [ cos 0 sin ; 0 1 0 ; -sin 0 cos ].
void HUDMatrixRotationY(Matrix* m, float angle);
// Rows 1 and 2 turned column by column:
//   row1 = row1 * cos - sin * row2;  row2 = row1 * sin + cos * row2.
void HUDMatrixRotateRows12(Matrix* m, float angle);
// Rows 0 and 1 turned the same way.
void HUDMatrixRotateRows01(Matrix* m, float angle);

// The angle of (x, y) measured from the +y axis: 0 for (0, 0);
// with |x| > |y| it is atan(y / |x|) -/+ pi/2, otherwise atan(-x / |y|), shifted by +/- pi
// when y < 0 (sign chosen by the sign of that arctangent).
float HUDVectorAngle(float x, float y);
