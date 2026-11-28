# Client configuration: window definitions, HUD and UI lookup tables

This page documents the INI files that lay out and drive the client's 3D user-interface windows: the window-definition format (`navbar.ini` and the control classes it can instantiate), the HUD element file `hud.ini`, and the small lookup tables for rollover help, info cards, knowledge and button icons. Keyboard, options, display, fonts, cursors, cameras and start-up files are in [client-ui-config.md](client-ui-config.md); shape databases (`[Texture]`/`[Shape]`) in [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape).

## File location / how it is found

All files are read through `INI_Reader` ([parsers.md](parsers.md)); section and key names are case-insensitive; repeated keys are delivered in file order. Conventions are the same as in [client-ui-config.md](client-ui-config.md#file-location--how-it-is-found): *Type* names the getter (*string*, *int*, *number* = `get_value_float`, *bool*); a **flag** key is true when `get_value_float(0) != 0` (so `1` is on, `0` or an empty value is off, and the words `true`/`false` are not understood); a **vector** key `x, y, z` is three numbers in that order; the Default column is the value the control's constructor leaves in place when the key is absent. "Not validated" means the code does not check the value.

Paths are relative to the Data path (`[Freelancer] data path` in `Freelancer.ini`, default `..\Data`) unless stated. The shipped files are binary `BINI`; text files with the same sections work identically.

| File | Located by | Read by | Section |
|---|---|---|---|
| `interface\baseside\navbar.ini` | fixed name, relative to Data | `NavBar::Create` → `WinControl::LoadIni` | 1, 2, 3 |
| `hud.ini` | `[Data] HUD = ...` in `Freelancer.ini` | `LoadHudElementsFromIni` | 4 |
| `interface\Rollover.ini` | fixed name | `NnRolloverControl::LoadRolloverTable` | 5.1 |
| `interface\InfocardMap.ini` | fixed name | `FInfocardMap::Load` | 5.2 |
| `interface\KnowledgeMap.ini` | fixed name | `FKnowledgeMap::Load` | 5.3 |
| `interface\ButtonMontage.ini` | fixed name | `LoadButtonMontage` | 5.4 |

The scripts that drive the same windows (`PAGE_*` text files, character and base screens) are not INI and are not covered here.

---

## 1. Window definition format (`WinControl::LoadIni`)

Source: [wincontrol_base.cpp:329](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L329). The only window-definition INI the client opens by name is `interface\baseside\navbar.ini` (opened by [nav_bar.cpp:341](../../src/freelancer/Client/GameFlow/nav_bar.cpp#L341)); the loader itself is generic (any `WinControl` can run it on a path), and the control sections below are what it understands.

Layout of a definition file:

```ini
[BaseFrame]            ; the window itself
mesh   = interface\hud\example_frame.cmp
offset = 0.0, 0.1, -0.5

[SomeChild]            ; any other section creates one child control
class_name = ButtonControl
mesh   = interface\hud\example_button.3db
offset = 0.1, 0.0, 0.0
tooltip = 1234
```

Rules:

* The file is opened with `open(path, false)`: a missing file or a missing `[BaseFrame]` section ends loading silently.
* `[BaseFrame]` is found with `find_header` and must be the section whose values are read first. Its keys configure the window itself (table 1.1).
* **Every later section** (in file order) creates a child control. The section **name becomes the child's name** (truncated to 31 characters). The scan looks for a `class_name` value in the section; the first one found selects the class and the factory is invoked with the reader positioned *after* that line, so **`class_name` must be the first key of the section**: any key written before it is skipped, any key after it is read by the control's own parser (section 2). Sections without `class_name` (for example `[NavBar]`, section 3) create nothing.
* `class_name` is matched **case-sensitively** against the registered window factories (below). An unknown class name is silently ignored (no child, no message).

Registered `class_name` values (`WINFACTORY` statics): `BlockingDialog`, `ButtonControl`, `CargoBarControl`, `ChatControl`, `ChatTextInputDisplay`, `EditControl`, `MissionLogMoveFromNNWindow`, `MissionLogMoveToNNWindow`, `MissionObjectiveWindow`, `MsgWin`, `NN_ArrivalText`, `NN_CommodityByBase`, `NN_Confirm`, `NN_Dealer`, `NN_Error`, `NN_Exit`, `NN_GroupControl`, `NN_Help`, `NN_Inventory`, `NN_LoadSave`, `NN_MainButton`, `NN_MissionVendor`, `NN_NetworkOperation`, `NN_News`, `NN_OfferDialog`, `NN_Pause`, `NN_PlayerInfo`, `NN_Preferences`, `NN_Prompt`, `NN_Repair`, `NN_Scanner`, `NN_ShipTrader`, `NN_Trade`, `NavBar`, `NeuroNetMissionMessage`, `NeuroNetNavMap`, `NeuroNetStoryStar`, `RichTextButtonControl`, `RichTextEditWin`, `RichTextWin`, `RichTextWireButtonControl`, `Rollover`, `ScrollControl`, `ServerFilterDialog`, `ShipViewControl`, `StaticControl`, `TextControl`, `ToggleButtonControl`, `ToolTip`, `UICycle`, `UIFastTable`, `UIListBox`, `UIRichTextWin`, `UIScroll`, `UIScrollTable`, `UIShipViewControl`, `UIStaticText`, `UITable`, `UITextEdit`, `UITextMsgButton`, `UIWinDeform`, `UIWinObject`, `WinControl`, `WireButtonControl`, `WireStaticControl` (each is a `WINFACTORY<T>` static, see [win_factory.h](../../src/freelancer/Client/Interface/win_factory.h); the case-sensitive lookup is `WinFactoryCreate` in [win_factory.cpp](../../src/freelancer/Client/Interface/win_factory.cpp#L72)).

Only the classes in section 2 read keys from the definition section. All other classes ignore the payload and build their content in code; naming them in `class_name` creates the object but the remaining keys of that section have no effect.

### 1.1 `[BaseFrame]` keys

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | 3D model (`.3db`/`.cmp`) of the window frame. | [wincontrol_base.cpp:340](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L340) |
| `offset` | vector | `0, 0, 0` | Position of the window relative to its parent. | [wincontrol_base.cpp:345](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L345) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the mouse hit box. | [wincontrol_base.cpp:365](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L365) |
| `no_z_enable` | flag | off | Draw without depth testing. | [wincontrol_base.cpp:375](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L375) |
| `z_order` | number → unsigned | Win3D default (unchanged) | Draw layer. Not validated. | [wincontrol_base.cpp:380](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L380) |
| `tooltip` | number → int | `0` | String-resource id of the hover tooltip; `0` = none. | [wincontrol_base.cpp:385](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L385) |
| `behavior`, `subcontrol`, `class_name` | – | – | Recognised/ignored in `[BaseFrame]` (no effect). | [wincontrol_base.cpp:338](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L338), [wincontrol_base.cpp:363](../../src/freelancer/Client/Interface/wincontrol_base.cpp#L363) |

---

## 2. Control sections

Each class below is created when a section has `class_name = <Class>`; keys after it are read until the end of the section. All unknown keys are ignored. `hardpoint = <name>` in every class means: attach to the hardpoint called `<name>` on the **parent** control's mesh (the control's position follows that hardpoint); a parent that is not a window control, or a hardpoint that does not exist, leaves the attachment at the identity transform.

### 2.1 `ButtonControl`, `ToggleButtonControl`, `RichTextButtonControl`

All three use the same parser ([nn_button_control.cpp:365](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L365)); `ToggleButtonControl` additionally uses `mesh2` as its second (toggled) model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Button model. The same string (case-insensitive) is the key into `ButtonMontage.ini` (section 5.4): if a tile of that name exists the button is drawn from the icon montage. | [nn_button_control.cpp:377](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L377), [nn_button_control.cpp:494](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L494) |
| `mesh2` | string | empty | Second model (used by `ToggleButtonControl`). | [nn_button_control.cpp:382](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L382) |
| `button_sound` | string | none | Name of a UI sound slot played by the button; an empty value is ignored; not validated. | [nn_button_control.cpp:387](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L387) |
| `event` | string | none | Ties the button to a game command. Recognised values (case-insensitive): `tractor`, `next`, `prev`, `next_subtarget`, `prev_subtarget`. Other values give the button no command and no tooltip. A recognised value also sets the tooltip. | [nn_button_control.cpp:396](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L396), [nn_button_control.cpp:227](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L227) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent (or hardpoint). | [nn_button_control.cpp:408](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L408) |
| `hardpoint` | string | none | See above. | [nn_button_control.cpp:428](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L428) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the click box. | [nn_button_control.cpp:452](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L452) |
| `no_mesh_render` | flag | off | Do not draw the model (the montage icon or code draws instead). | [nn_button_control.cpp:462](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L462) |
| `action_button` | flag | off | Marks the button as an action button. | [nn_button_control.cpp:468](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L468) |
| `no_color_change` | flag | off | Do not tint the button on hover/press. | [nn_button_control.cpp:474](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L474) |
| `no_z_enable` | flag | off | Draw without depth test. | [nn_button_control.cpp:480](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L480) |
| `tooltip` | number → int | `0` | String-resource id of the tooltip. | [nn_button_control.cpp:485](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L485) |
| `tooltip2` | number → int | `0` | Second tooltip id (alternate state). | [nn_button_control.cpp:490](../../src/freelancer/Client/NeuroNet/Controls/nn_button_control.cpp#L490) |

### 2.2 `StaticControl`

[nn_static_control.cpp:264](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L264). A (possibly rotating) model with no interaction.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [nn_static_control.cpp:276](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L276) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hit box. | [nn_static_control.cpp:281](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L281) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [nn_static_control.cpp:291](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L291) |
| `hardpoint` | string | none | See above. | [nn_static_control.cpp:303](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L303) |
| `no_z_enable` | flag | off | Draw without depth test. | [nn_static_control.cpp:331](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L331) |
| `zclear` | flag | off | Clear the depth buffer before drawing. | [nn_static_control.cpp:336](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L336) |
| `no_mesh_render` | flag | off | Do not draw the solid model. | [nn_static_control.cpp:341](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L341) |
| `no_wire_render` | flag | off | Do not draw the wireframe. | [nn_static_control.cpp:346](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L346) |
| `no_coloring` | flag | off | Do not apply the HUD colour tint. | [nn_static_control.cpp:351](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L351) |
| `render_to_window` | flag | off | Render the model into the window's own viewport. | [nn_static_control.cpp:356](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L356) |
| `no_clear_render` | flag | **on** | Do not clear the target before rendering (default is on; set `0` to clear). | [nn_static_control.cpp:361](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L361) |
| `force_radius` | number | `0` | Override of the bounding radius used to fit the model in view. | [nn_static_control.cpp:366](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L366) |
| `rotation_speed` | number | `0` | Rotation speed; `0` = does not rotate. | [nn_static_control.cpp:371](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L371) |
| `enable_rotation` | flag | off | Allow rotation by the user. | [nn_static_control.cpp:376](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L376) |
| `starting_yaw_pitch_roll` | number ×3 | `0, 0, 0` | Initial orientation: yaw, pitch, roll (units as consumed by the rotation code; not validated). | [nn_static_control.cpp:381](../../src/freelancer/Client/NeuroNet/Controls/nn_static_control.cpp#L381) |

### 2.3 `TextControl` and `EditControl`

[nn_text_control.cpp:200](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L200). `EditControl` inherits the same parser (no override).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `font` | string | system default | Font nickname from the `fonts` file ([client-ui-config.md](client-ui-config.md#51-fonts-file-truetype)); an unknown nickname leaves the current font. | [nn_text_control.cpp:210](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L210) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [nn_text_control.cpp:217](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L217) |
| `hardpoint` | string | none | See above. | [nn_text_control.cpp:227](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L227) |
| `width` | number | `0` | Text box width. | [nn_text_control.cpp:252](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L252) |
| `height` | number | `0` | Text box height. | [nn_text_control.cpp:256](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L256) |
| `font_scale` | – | – | Recognised and skipped (no effect). | [nn_text_control.cpp:260](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L260) |
| `stringID` | number → int | none | String-resource id of the displayed text. | [nn_text_control.cpp:264](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L264) |
| `justification` | number → int | `0` | Horizontal alignment: `1` = centre, `2` = right, anything else = left. | [nn_text_control.cpp:268](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L268), [font_string.h](../../src/freelancer/Client/Common/Fonts/font_string.h#L321) |
| `tooltip` | number → int | `0` | Tooltip string-resource id; a non-zero value also makes the text box hoverable. | [nn_text_control.cpp:272](../../src/freelancer/Client/NeuroNet/Controls/nn_text_control.cpp#L272) |

### 2.4 `ScrollControl`

[scroll_control.cpp:594](../../src/freelancer/Client/Interface/scroll_control.cpp#L594). A scroll bar made of four parts (*back*, *next button*, *prev button*, *thumb*). Each part has the same group of keys with a prefix: `back_`, `nextb_`, `prevb_`, `thumb_`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `back_mesh`, `nextb_mesh`, `prevb_mesh`, `thumb_mesh` | string | none | Model of the part. | [scroll_control.cpp:607](../../src/freelancer/Client/Interface/scroll_control.cpp#L607) |
| `back_offset`, `nextb_offset`, `prevb_offset` | vector | `0, 0, 0` | Part position relative to its hardpoint. | [scroll_control.cpp:611](../../src/freelancer/Client/Interface/scroll_control.cpp#L611) |
| `thumb_offset0`, `thumb_offset1` | vector | `0, 0, 0` | Thumb position at the start and end of the track. | [scroll_control.cpp:684](../../src/freelancer/Client/Interface/scroll_control.cpp#L684) |
| `back_hp`, `nextb_hp`, `prevb_hp`, `thumb_hp0`, `thumb_hp1` | string | identity | Hardpoint name on the parent the control is created for; the part is attached to it. | [scroll_control.cpp:617](../../src/freelancer/Client/Interface/scroll_control.cpp#L617) |
| `back_mouse`, `nextb_mouse`, `prevb_mouse`, `thumb_mouse` | vector | `0, 0, 0` | Half-extents of the part's click box. | [scroll_control.cpp:624](../../src/freelancer/Client/Interface/scroll_control.cpp#L624) |
| `back_no_mesh_render`, `nextb_no_mesh_render`, `prevb_no_mesh_render`, `thumb_no_mesh_render` | flag | off | Do not draw the part's model. | [scroll_control.cpp:628](../../src/freelancer/Client/Interface/scroll_control.cpp#L628) |
| `min_range` | number → int | `0` | Lowest value. | [scroll_control.cpp:716](../../src/freelancer/Client/Interface/scroll_control.cpp#L716) |
| `max_range` | number → int | `0` | Highest value. | [scroll_control.cpp:720](../../src/freelancer/Client/Interface/scroll_control.cpp#L720) |
| `page_size` | number → int | `1` | Value step for a page click. | [scroll_control.cpp:724](../../src/freelancer/Client/Interface/scroll_control.cpp#L724) |
| `slider_behavior` | flag | off | Behave as a slider (thumb jumps/drag) instead of a scroll bar. | [scroll_control.cpp:728](../../src/freelancer/Client/Interface/scroll_control.cpp#L728) |
| `no_z_enable` | flag | off | Draw without depth test. | [scroll_control.cpp:732](../../src/freelancer/Client/Interface/scroll_control.cpp#L732) |

### 2.5 `CargoBarControl`

[cargo_bar_control.cpp:175](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L175). The cargo capacity bar. Note: `mesh` does not `continue`, so the same line is also tested against the keys that follow it (no practical effect).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [cargo_bar_control.cpp:185](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L185) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [cargo_bar_control.cpp:190](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L190) |
| `hardpoint` | string | none | See above. | [cargo_bar_control.cpp:200](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L200) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hover box. | [cargo_bar_control.cpp:215](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L215) |
| `horizontal` | flag | off | Bar fills horizontally instead of vertically. | [cargo_bar_control.cpp:225](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L225) |
| `tooltip` | flag | off | Enable the hover tooltip. | [cargo_bar_control.cpp:230](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L230) |
| `tooltip2` | number → int | `0` | Tooltip string-resource id; also turns the tooltip on. | [cargo_bar_control.cpp:235](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L235) |
| `color` | number ×4 | `0, 0, 0, 0` | R, G, B, A of the bar, each **`0 ... 255`** (truncated to a byte; not scaled). | [cargo_bar_control.cpp:241](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L241) |
| `color_highlight` | number ×4 | `255, 255, 0, 255` | R, G, B, A of the highlighted (used) part, each `0 ... 255`. | [cargo_bar_control.cpp:255](../../src/freelancer/Client/Interface/cargo_bar_control.cpp#L255) |

### 2.6 `ShipViewControl`

[ship_view_control.cpp:388](../../src/freelancer/Client/Interface/ship_view_control.cpp#L388). The rotating ship preview. Every key is tested independently (a line may be matched by more than one test, but key names are distinct, so this has no effect).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `rot_speed` | vector | `0, 0, 0` | Rotation speed per axis. | [ship_view_control.cpp:400](../../src/freelancer/Client/Interface/ship_view_control.cpp#L400) |
| `offset` | vector | `0, 0, 0` | View offset. | [ship_view_control.cpp:409](../../src/freelancer/Client/Interface/ship_view_control.cpp#L409) |
| `object_ypr` | vector | identity orientation | Initial yaw, pitch, roll of the ship. Units as consumed by the orientation builder; not validated. | [ship_view_control.cpp:418](../../src/freelancer/Client/Interface/ship_view_control.cpp#L418) |
| `viewSize` | vector | `0, 0, 0` | Size of the preview area. | [ship_view_control.cpp:428](../../src/freelancer/Client/Interface/ship_view_control.cpp#L428) |
| `hardpoint` | string | none | See above. | [ship_view_control.cpp:437](../../src/freelancer/Client/Interface/ship_view_control.cpp#L437) |
| `show_rect` | flag | off | Draw the frame rectangle. | [ship_view_control.cpp:457](../../src/freelancer/Client/Interface/ship_view_control.cpp#L457) |
| `show_wireframe` | flag | off | Draw the wireframe overlay. | [ship_view_control.cpp:462](../../src/freelancer/Client/Interface/ship_view_control.cpp#L462) |
| `rect_color` | number ×4 | HUD chrome colour | R, G, B, A, each **`0 ... 1`** (multiplied by 255 and truncated). | [ship_view_control.cpp:467](../../src/freelancer/Client/Interface/ship_view_control.cpp#L467) |
| `wire_color` | number ×4 | HUD chrome colour | R, G, B, A, each `0 ... 1`. | [ship_view_control.cpp:479](../../src/freelancer/Client/Interface/ship_view_control.cpp#L479) |

Note the colour convention differs between controls: `CargoBarControl` colours are `0 ... 255`, `ShipViewControl` colours are `0 ... 1`.

---

## 3. `[NavBar]` (in `navbar.ini`)

The navigation bar on base screens ([nav_bar.cpp:341](../../src/freelancer/Client/GameFlow/nav_bar.cpp#L341)). After `LoadIni`, the same file is opened again and the section `[NavBar]` is read ([nav_bar.cpp:345](../../src/freelancer/Client/GameFlow/nav_bar.cpp#L345)): **every key is stored** as a pair *hotspot name → mesh path*. The key is the name of a hotspot (room object) in the current room; the value is the 3D model used for that hotspot's navigation button (value buffer is 128 bytes, the code copies without a length check — keep values below 127 characters). A hotspot with no entry uses `interface\baseside\unknown.3db` and the game remembers that choice for the session. There are no fixed key names and no validation.

---

## 4. `hud.ini`

Located by `[Data] HUD = <path>` in `Freelancer.ini` (the path is stored at start-up and the file is read when the player enters space; [cockpit_load.cpp:104](../../src/freelancer/Client/Space/cockpit_load.cpp#L104), [hud_element_list.cpp:440](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L440)). A missing file logs `hud file not found`. Sections other than `[HUD]` each create one HUD element; the section name selects the element type (case-insensitive).

### 4.1 `[HUD]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shapes` | string | none | Shape database (`[Texture]`/`[Shape]` file, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) holding the HUD textures, relative to Data. | [hud_element_list.cpp:457](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L457) |
| `static_txm` | string | none | Texture used for the HUD static/noise overlay. | [hud_element_list.cpp:461](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L461) |
| `static_blend` | number → int | `2` | Blend mode id of the static overlay. Not validated. | [hud_element_list.cpp:465](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L465) |

### 4.2 Element sections

| Section | Element | Keys read |
|---|---|---|
| `[Button]` | HUD button | `action`, `object`, `object_pos`, `tool_tip_id` (4.3) |
| `[Receiver]` | comm receiver / chat portrait | 4.4 |
| `[Maneuvers]` | maneuver button bar | `maneuver` (4.5) |
| `[Steer]` | steering arrow | `radius`, `range` (4.6) |
| `[ContactList]`, `[CruiseProgress]`, `[DamageIndicator]`, `[Core]`, `[Status]`, `[Target]`, `[Targetable_Objects]`, `[Waypoint]` | the corresponding HUD elements | **no keys are read**; the section only has to exist for the element to be created |

A section name that no element accepts logs `HUD - unknown INI entry` and is skipped. If several sections of the same name exist, one element is created for each. An element whose `Init` fails is discarded.

### 4.3 `[Button]`

[hud_button.cpp:250](../../src/freelancer/Client/Space/HUD/hud_button.cpp#L250).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `action` | string | empty | Command triggered by the button. Exact words (case-sensitive): `radio`, `status`, `zoom`, `navmap`, `toggle_manuevers` (sic, spelled as in the code). Any other value logs `unknown HUD_Button action` and the button has no command. | [hud_button.cpp:265](../../src/freelancer/Client/Space/HUD/hud_button.cpp#L265) |
| `object` | string | none | Button model. | [hud_button.cpp:283](../../src/freelancer/Client/Space/HUD/hud_button.cpp#L283) |
| `object_pos` | vector | `0, 0, -5` | Button position. | [hud_button.cpp:287](../../src/freelancer/Client/Space/HUD/hud_button.cpp#L287) |
| `tool_tip_id` | number → int | `0` | Tooltip string-resource id. | [hud_button.cpp:301](../../src/freelancer/Client/Space/HUD/hud_button.cpp#L301) |

### 4.4 `[Receiver]`

[hud_comm.cpp:1573](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1573). The comm window keys (`corner` ... `static`) apply to the **first** comm channel's window only.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `corner` | string | none | Model of the comm-window corner frame; tinted with the HUD colour. | [hud_comm.cpp:744](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L744) |
| `btn_pos` | vector | `0, 0, -2` | Position of the comm button. | [hud_comm.cpp:754](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L754) |
| `win_pos` | vector | `0.3, 0.3, -1` | Window position. Parsed, but the first channel's window position is afterwards overwritten with a fixed `-1.068, 0.65, -2.392`, so the key has no effect there. | [hud_comm.cpp:765](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L765), [hud_comm.cpp:1671](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1671) |
| `win_size` | number, number | `0.2, 0.2` | Window width and height. | [hud_comm.cpp:775](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L775) |
| `fly_time` | number | `0.5` | Fly time of the window opening animation (stored as given; not validated). | [hud_comm.cpp:781](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L781) |
| `static` | flag | on | Show the static/noise overlay on the portrait. | [hud_comm.cpp:786](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L786) |
| `speaker_offset` | – | – | Obsolete: logs a warning telling to use the two keys below; no effect. | [hud_comm.cpp:1604](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1604) |
| `male_speaker_offset` | vector | `0, 0, 0` | Position of a male speaker's head model. | [hud_comm.cpp:1611](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1611) |
| `female_speaker_offset` | vector | `0, 0, 0` | Position of a female speaker's head model. | [hud_comm.cpp:1620](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1620) |
| `speaker_rotate` | number ×3 | zero rotation | Euler angles of the speaker model (units as consumed by `EulerMatrix`; not validated). | [hud_comm.cpp:1629](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1629) |
| `video_fovx` | number | camera default | **Half** horizontal field of view, in degrees, of the speaker-portrait camera (note: `fovx` in `cameras.ini` is the *full* angle). | [hud_comm.cpp:1638](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1638) |
| `backdrop` | string | none | Texture drawn behind the speaker. | [hud_comm.cpp:1642](../../src/freelancer/Client/Space/HUD/hud_comm.cpp#L1642) |

### 4.5 `[Maneuvers]`

[hud_maneuvers.cpp:190](../../src/freelancer/Client/Space/HUD/hud_maneuvers.cpp#L190). One `maneuver` line per button, in order.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `maneuver` | **repeated**; 5 positional parameters | none | `maneuver = <name>, <tooltip ids>, <ids2>, <mesh>, <gray mesh>` — `name`: behaviour name (resolved to a behaviour id by `BehaviorTypes::get_behavior_id`; names `Dock`, `Goto`, `Formation`, `FreeFlight` (case-insensitive) additionally bind the button to a fixed command, others have no command); `tooltip ids`, `ids2`: string-resource ids (numbers); `mesh`: model of the enabled button; `gray mesh`: model of the disabled button. Both mesh strings are also looked up (case-insensitive) in `ButtonMontage.ini` (section 5.4). Not validated. | [hud_maneuvers.cpp:197](../../src/freelancer/Client/Space/HUD/hud_maneuvers.cpp#L197), [hud_maneuvers.cpp:57](../../src/freelancer/Client/Space/HUD/hud_maneuvers.cpp#L57) |

### 4.6 `[Steer]`

[hud_element_list.cpp:549](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L549).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `radius` | number | `40` | Radius of the steering-arrow circle. | [hud_element_list.cpp:570](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L570) |
| `range` | number | `200` | Mouse-flight range. | [hud_element_list.cpp:572](../../src/freelancer/Client/Space/HUD/hud_element_list.cpp#L572) |

---

## 5. Lookup tables

All four tables are tiny and share a shape: one section with a repeated `map` key. A missing file leaves the table empty.

### 5.1 `interface\Rollover.ini` — `[RolloverTable]`

Maps a hover tooltip's string id to the id of the longer "rollover" help text ([nn_rollover.cpp:146](../../src/freelancer/Client/NeuroNet/Controls/nn_rollover.cpp#L146)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `a, b` | none | `a` = string id of the tooltip being shown (the hovered control's `tooltip` value), `b` = string id of the rollover text shown instead. Both are converted to integers. A repeated `a` keeps its **first** line. | [nn_rollover.cpp:163](../../src/freelancer/Client/NeuroNet/Controls/nn_rollover.cpp#L163) |

### 5.2 `interface\InfocardMap.ini` — `[InfocardMapTable]`

Extends object info cards ([infocard_map.cpp:12](../../src/freelancer/Client/NeuroNet/Economy/infocard_map.cpp#L12), semantics in [infocard_map.h](../../src/freelancer/Client/NeuroNet/Economy/infocard_map.h)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, extra [, a, b, c]` | none | `key` = the object's `ids_info`; `extra` = a second string id appended to that object's info card; `a`, `b`, `c` = switches (default `1`) for the equipment list, the commodity lists and the ships-for-sale list shown in the card. All values are converted to integers. A repeated `key` keeps its **first** line. Not validated. | [infocard_map.cpp:30](../../src/freelancer/Client/NeuroNet/Economy/infocard_map.cpp#L30) |

### 5.3 `interface\KnowledgeMap.ini` — `[KnowledgeMapTable]`

Makes reading a text reveal objects ([knowledge_map.cpp:54](../../src/freelancer/Client/NeuroNet/Missions/knowledge_map.cpp#L54)): when the text whose string id is `key` is shown, every object listed under the key gets its visit flags raised.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, nickname, flags` | none | `key` = string id of the text (integer); `nickname` = object nickname (hashed with `CreateID`); `flags` = visit flags byte (low 8 bits of the integer). If `flags & 0x40` the nickname is interpreted as a **faction** nickname and resolved with `Reputation::get_id`. Several lines with the same `key` are all kept (newest first). | [knowledge_map.cpp:72](../../src/freelancer/Client/NeuroNet/Missions/knowledge_map.cpp#L72) |

### 5.4 `interface\ButtonMontage.ini` — `[Montage]`

Describes the icon atlas that button models are drawn from ([nn_montage_draw.cpp:37](../../src/freelancer/Client/NeuroNet/Controls/nn_montage_draw.cpp#L37)). The textures themselves come from `Interface\ButtonTextures.ini`, a shape database ([client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), whose shapes `Montage32`, `Montage64`, `HUD_targetingelement` and `HUD_talkelement` are looked up by name.

Within each `[Montage]` section the keys are processed in order:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `size` | int | `0` | Tile edge in pixels of the 256-pixel atlas page; tiles per row = `256 / size` (4 if `size <= 0`). Resets the tile cursor to the page origin. Selects the shape: `32` → `Montage32`, `64` → `Montage64`. | [nn_montage_draw.cpp:72](../../src/freelancer/Client/NeuroNet/Controls/nn_montage_draw.cpp#L72) |
| `texture` | int | `0` | Atlas selector: `2` → `HUD_targetingelement`, `3` → `HUD_talkelement` (tile step fixed at `0.5`); any other value picks the shape by `size`. | [nn_montage_draw.cpp:82](../../src/freelancer/Client/NeuroNet/Controls/nn_montage_draw.cpp#L82) |
| `num_pages` | int | – | Read and discarded. | [nn_montage_draw.cpp:86](../../src/freelancer/Client/NeuroNet/Controls/nn_montage_draw.cpp#L86) |
| *any other key* | `<anything> [, scale]` | – | The **key name is a tile name**: it is matched (case-insensitively) against the button's `mesh` string (or a maneuver's mesh strings). Tiles are assigned to atlas cells in file order, left to right then top to bottom (a page wraps back to the start after the last row). The first parameter is ignored; the optional second parameter is the icon scale (default `0`). | [nn_montage_draw.cpp:90](../../src/freelancer/Client/NeuroNet/Controls/nn_montage_draw.cpp#L90) |

Because the tile name must equal a mesh path, `mesh = interface\...\example.3db` in a button section uses the montage tile named `interface\...\example.3db` when one exists.
