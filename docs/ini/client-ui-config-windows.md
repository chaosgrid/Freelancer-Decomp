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

Source: [WinControl.cpp:306](../../src/Freelancer/Client/Interface/WinControl.cpp#L306). The only window-definition INI the client opens by name is `interface\baseside\navbar.ini` (opened by [NavBar.cpp:341](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L341)); the loader itself is generic (any `WinControl` can run it on a path), and the control sections below are what it understands.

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

Registered `class_name` values (`WINFACTORY` statics): `BlockingDialog`, `ButtonControl`, `CargoBarControl`, `ChatControl`, `ChatTextInputDisplay`, `EditControl`, `MissionLogMoveFromNNWindow`, `MissionLogMoveToNNWindow`, `MissionObjectiveWindow`, `MsgWin`, `NN_ArrivalText`, `NN_CommodityByBase`, `NN_Confirm`, `NN_Dealer`, `NN_Error`, `NN_Exit`, `NN_GroupControl`, `NN_Help`, `NN_Inventory`, `NN_LoadSave`, `NN_MainButton`, `NN_MissionVendor`, `NN_NetworkOperation`, `NN_News`, `NN_OfferDialog`, `NN_Pause`, `NN_PlayerInfo`, `NN_Preferences`, `NN_Prompt`, `NN_Repair`, `NN_Scanner`, `NN_ShipTrader`, `NN_Trade`, `NavBar`, `NeuroNetMissionMessage`, `NeuroNetNavMap`, `NeuroNetStoryStar`, `RichTextButtonControl`, `RichTextEditWin`, `RichTextWin`, `RichTextWireButtonControl`, `Rollover`, `ScrollControl`, `ServerFilterDialog`, `ShipViewControl`, `StaticControl`, `TextControl`, `ToggleButtonControl`, `ToolTip`, `UICycle`, `UIFastTable`, `UIListBox`, `UIRichTextWin`, `UIScroll`, `UIScrollTable`, `UIShipViewControl`, `UIStaticText`, `UITable`, `UITextEdit`, `UITextMsgButton`, `UIWinDeform`, `UIWinObject`, `WinControl`, `WireButtonControl`, `WireStaticControl` (each is a `WINFACTORY<T>` static, see [WinFactory.h](../../src/Freelancer/Client/Interface/WinFactory.h); the case-sensitive lookup is `WinFactoryCreate` in [WinFactory.cpp](../../src/Freelancer/Client/Interface/WinFactory.cpp#L72)).

Only the classes in section 2 read keys from the definition section. All other classes ignore the payload and build their content in code; naming them in `class_name` creates the object but the remaining keys of that section have no effect.

### 1.1 `[BaseFrame]` keys

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | 3D model (`.3db`/`.cmp`) of the window frame. | [WinControl.cpp:317](../../src/Freelancer/Client/Interface/WinControl.cpp#L317) |
| `offset` | vector | `0, 0, 0` | Position of the window relative to its parent. | [WinControl.cpp:322](../../src/Freelancer/Client/Interface/WinControl.cpp#L322) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the mouse hit box. | [WinControl.cpp:340](../../src/Freelancer/Client/Interface/WinControl.cpp#L340) |
| `no_z_enable` | flag | off | Draw without depth testing. | [WinControl.cpp:348](../../src/Freelancer/Client/Interface/WinControl.cpp#L348) |
| `z_order` | number → unsigned | Win3D default (unchanged) | Draw layer. Not validated. | [WinControl.cpp:353](../../src/Freelancer/Client/Interface/WinControl.cpp#L353) |
| `tooltip` | number → int | `0` | String-resource id of the hover tooltip; `0` = none. | [WinControl.cpp:358](../../src/Freelancer/Client/Interface/WinControl.cpp#L358) |
| `behavior`, `subcontrol`, `class_name` | – | – | Recognised/ignored in `[BaseFrame]` (no effect). | [WinControl.cpp:315](../../src/Freelancer/Client/Interface/WinControl.cpp#L315), [WinControl.cpp:338](../../src/Freelancer/Client/Interface/WinControl.cpp#L338) |

---

## 2. Control sections

Each class below is created when a section has `class_name = <Class>`; keys after it are read until the end of the section. All unknown keys are ignored. `hardpoint = <name>` in every class means: attach to the hardpoint called `<name>` on the **parent** control's mesh (the control's position follows that hardpoint); a parent that is not a window control, or a hardpoint that does not exist, leaves the attachment at the identity transform.

### 2.1 `ButtonControl`, `ToggleButtonControl`, `RichTextButtonControl`

All three use the same parser ([NNButtonControl.cpp:357](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L357)); `ToggleButtonControl` additionally uses `mesh2` as its second (toggled) model.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Button model. The same string (case-insensitive) is the key into `ButtonMontage.ini` (section 5.4): if a tile of that name exists the button is drawn from the icon montage. | [NNButtonControl.cpp:369](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L369), [NNButtonControl.cpp:473](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L473) |
| `mesh2` | string | empty | Second model (used by `ToggleButtonControl`). | [NNButtonControl.cpp:374](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L374) |
| `button_sound` | string | none | Name of a UI sound slot played by the button; an empty value is ignored; not validated. | [NNButtonControl.cpp:379](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L379) |
| `event` | string | none | Ties the button to a game command. Recognised values (case-insensitive): `tractor`, `next`, `prev`, `next_subtarget`, `prev_subtarget`. Other values give the button no command and no tooltip. A recognised value also sets the tooltip. | [NNButtonControl.cpp:388](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L388), [NNButtonControl.cpp:225](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L225) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent (or hardpoint). | [NNButtonControl.cpp:400](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L400) |
| `hardpoint` | string | none | See above. | [NNButtonControl.cpp:418](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L418) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the click box. | [NNButtonControl.cpp:432](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L432) |
| `no_mesh_render` | flag | off | Do not draw the model (the montage icon or code draws instead). | [NNButtonControl.cpp:440](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L440) |
| `action_button` | flag | off | Marks the button as an action button. | [NNButtonControl.cpp:446](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L446) |
| `no_color_change` | flag | off | Do not tint the button on hover/press. | [NNButtonControl.cpp:452](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L452) |
| `no_z_enable` | flag | off | Draw without depth test. | [NNButtonControl.cpp:459](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L459) |
| `tooltip` | number → int | `0` | String-resource id of the tooltip. | [NNButtonControl.cpp:463](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L463) |
| `tooltip2` | number → int | `0` | Second tooltip id (alternate state). | [NNButtonControl.cpp:468](../../src/Freelancer/Client/Interface/Controls/NNButtonControl.cpp#L468) |

### 2.2 `StaticControl`

[NNStaticControl.cpp:236](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L236). A (possibly rotating) model with no interaction.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [NNStaticControl.cpp:248](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L248) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hit box. | [NNStaticControl.cpp:253](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L253) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [NNStaticControl.cpp:261](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L261) |
| `hardpoint` | string | none | See above. | [NNStaticControl.cpp:271](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L271) |
| `no_z_enable` | flag | off | Draw without depth test. | [NNStaticControl.cpp:289](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L289) |
| `zclear` | flag | off | Clear the depth buffer before drawing. | [NNStaticControl.cpp:294](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L294) |
| `no_mesh_render` | flag | off | Do not draw the solid model. | [NNStaticControl.cpp:299](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L299) |
| `no_wire_render` | flag | off | Do not draw the wireframe. | [NNStaticControl.cpp:304](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L304) |
| `no_coloring` | flag | off | Do not apply the HUD colour tint. | [NNStaticControl.cpp:309](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L309) |
| `render_to_window` | flag | off | Render the model into the window's own viewport. | [NNStaticControl.cpp:314](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L314) |
| `no_clear_render` | flag | **on** | Do not clear the target before rendering (default is on; set `0` to clear). | [NNStaticControl.cpp:319](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L319) |
| `force_radius` | number | `0` | Override of the bounding radius used to fit the model in view. | [NNStaticControl.cpp:324](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L324) |
| `rotation_speed` | number | `0` | Rotation speed; `0` = does not rotate. | [NNStaticControl.cpp:329](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L329) |
| `enable_rotation` | flag | off | Allow rotation by the user. | [NNStaticControl.cpp:334](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L334) |
| `starting_yaw_pitch_roll` | number ×3 | `0, 0, 0` | Initial orientation: yaw, pitch, roll (units as consumed by the rotation code; not validated). | [NNStaticControl.cpp:339](../../src/Freelancer/Client/Interface/Controls/NNStaticControl.cpp#L339) |

### 2.3 `TextControl` and `EditControl`

[NNTextControl.cpp:197](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L197). `EditControl` inherits the same parser (no override).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `font` | string | system default | Font nickname from the `fonts` file ([client-ui-config.md](client-ui-config.md#51-fonts-file-truetype)); an unknown nickname leaves the current font. | [NNTextControl.cpp:207](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L207) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [NNTextControl.cpp:214](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L214) |
| `hardpoint` | string | none | See above. | [NNTextControl.cpp:222](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L222) |
| `width` | number | `0` | Text box width. | [NNTextControl.cpp:239](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L239) |
| `height` | number | `0` | Text box height. | [NNTextControl.cpp:243](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L243) |
| `font_scale` | – | – | Recognised and skipped (no effect). | [NNTextControl.cpp:247](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L247) |
| `stringID` | number → int | none | String-resource id of the displayed text. | [NNTextControl.cpp:251](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L251) |
| `justification` | number → int | `0` | Horizontal alignment: `1` = centre, `2` = right, anything else = left. | [NNTextControl.cpp:255](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L255), [FontString.h](../../src/Freelancer/Client/Common/Fonts/FontString.h#L317) |
| `tooltip` | number → int | `0` | Tooltip string-resource id; a non-zero value also makes the text box hoverable. | [NNTextControl.cpp:259](../../src/Freelancer/Client/Interface/Controls/NNTextControl.cpp#L259) |

### 2.4 `ScrollControl`

[ScrollControl.cpp:578](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L578). A scroll bar made of four parts (*back*, *next button*, *prev button*, *thumb*). Each part has the same group of keys with a prefix: `back_`, `nextb_`, `prevb_`, `thumb_`.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `back_mesh`, `nextb_mesh`, `prevb_mesh`, `thumb_mesh` | string | none | Model of the part. | [ScrollControl.cpp:591](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L591) |
| `back_offset`, `nextb_offset`, `prevb_offset` | vector | `0, 0, 0` | Part position relative to its hardpoint. | [ScrollControl.cpp:595](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L595) |
| `thumb_offset0`, `thumb_offset1` | vector | `0, 0, 0` | Thumb position at the start and end of the track. | [ScrollControl.cpp:668](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L668) |
| `back_hp`, `nextb_hp`, `prevb_hp`, `thumb_hp0`, `thumb_hp1` | string | identity | Hardpoint name on the parent the control is created for; the part is attached to it. | [ScrollControl.cpp:601](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L601) |
| `back_mouse`, `nextb_mouse`, `prevb_mouse`, `thumb_mouse` | vector | `0, 0, 0` | Half-extents of the part's click box. | [ScrollControl.cpp:608](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L608) |
| `back_no_mesh_render`, `nextb_no_mesh_render`, `prevb_no_mesh_render`, `thumb_no_mesh_render` | flag | off | Do not draw the part's model. | [ScrollControl.cpp:612](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L612) |
| `min_range` | number → int | `0` | Lowest value. | [ScrollControl.cpp:700](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L700) |
| `max_range` | number → int | `0` | Highest value. | [ScrollControl.cpp:704](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L704) |
| `page_size` | number → int | `1` | Value step for a page click. | [ScrollControl.cpp:708](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L708) |
| `slider_behavior` | flag | off | Behave as a slider (thumb jumps/drag) instead of a scroll bar. | [ScrollControl.cpp:712](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L712) |
| `no_z_enable` | flag | off | Draw without depth test. | [ScrollControl.cpp:716](../../src/Freelancer/Client/Interface/Controls/ScrollControl.cpp#L716) |

### 2.5 `CargoBarControl`

[CargoBarControl.cpp:160](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L160). The cargo capacity bar. Note: `mesh` does not `continue`, so the same line is also tested against the keys that follow it (no practical effect).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `mesh` | string | none | Model. | [CargoBarControl.cpp:170](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L170) |
| `offset` | vector | `0, 0, 0` | Position relative to the parent. | [CargoBarControl.cpp:175](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L175) |
| `hardpoint` | string | none | See above. | [CargoBarControl.cpp:183](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L183) |
| `mouse_size` | vector | `0, 0, 0` | Half-extents of the hover box. | [CargoBarControl.cpp:198](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L198) |
| `horizontal` | flag | off | Bar fills horizontally instead of vertically. | [CargoBarControl.cpp:206](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L206) |
| `tooltip` | flag | off | Enable the hover tooltip. | [CargoBarControl.cpp:211](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L211) |
| `tooltip2` | number → int | `0` | Tooltip string-resource id; also turns the tooltip on. | [CargoBarControl.cpp:216](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L216) |
| `color` | number ×4 | `0, 0, 0, 0` | R, G, B, A of the bar, each **`0 ... 255`** (truncated to a byte; not scaled). | [CargoBarControl.cpp:222](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L222) |
| `color_highlight` | number ×4 | `255, 255, 0, 255` | R, G, B, A of the highlighted (used) part, each `0 ... 255`. | [CargoBarControl.cpp:236](../../src/Freelancer/Client/Interface/Controls/CargoBarControl.cpp#L236) |

### 2.6 `ShipViewControl`

[ShipViewControl.cpp:367](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L367). The rotating ship preview. Every key is tested independently (a line may be matched by more than one test, but key names are distinct, so this has no effect).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `rot_speed` | vector | `0, 0, 0` | Rotation speed per axis. | [ShipViewControl.cpp:379](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L379) |
| `offset` | vector | `0, 0, 0` | View offset. | [ShipViewControl.cpp:387](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L387) |
| `object_ypr` | vector | identity orientation | Initial yaw, pitch, roll of the ship. Units as consumed by the orientation builder; not validated. | [ShipViewControl.cpp:393](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L393) |
| `viewSize` | vector | `0, 0, 0` | Size of the preview area. | [ShipViewControl.cpp:401](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L401) |
| `hardpoint` | string | none | See above. | [ShipViewControl.cpp:408](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L408) |
| `show_rect` | flag | off | Draw the frame rectangle. | [ShipViewControl.cpp:426](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L426) |
| `show_wireframe` | flag | off | Draw the wireframe overlay. | [ShipViewControl.cpp:431](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L431) |
| `rect_color` | number ×4 | HUD chrome colour | R, G, B, A, each **`0 ... 1`** (multiplied by 255 and truncated). | [ShipViewControl.cpp:436](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L436) |
| `wire_color` | number ×4 | HUD chrome colour | R, G, B, A, each `0 ... 1`. | [ShipViewControl.cpp:448](../../src/Freelancer/Client/Interface/Controls/ShipViewControl.cpp#L448) |

The colour convention differs between controls: `CargoBarControl` colours are `0 ... 255`, `ShipViewControl` colours are `0 ... 1`.

---

## 3. `[NavBar]` (in `navbar.ini`)

The navigation bar on base screens ([NavBar.cpp:341](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L341)). After `LoadIni`, the same file is opened again and the section `[NavBar]` is read ([NavBar.cpp:346](../../src/Freelancer/Client/GameFlow/NavBar.cpp#L346)): **every key is stored** as a pair *hotspot name → mesh path*. The key is the name of a hotspot (room object) in the current room; the value is the 3D model used for that hotspot's navigation button (value buffer is 128 bytes, the code copies without a length check — keep values below 127 characters). A hotspot with no entry uses `interface\baseside\unknown.3db` and the game remembers that choice for the session. There are no fixed key names and no validation.

---

## 4. `hud.ini`

Located by `[Data] HUD = <path>` in `Freelancer.ini` (the path is stored at start-up and the file is read when the player enters space; [CockpitLoad.cpp:95](../../src/Freelancer/Client/Space/CockpitLoad.cpp#L95), [HUD.cpp:434](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L434)). A missing file logs `hud file not found`. Sections other than `[HUD]` each create one HUD element; the section name selects the element type (case-insensitive).

### 4.1 `[HUD]`

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `shapes` | string | none | Shape database (`[Texture]`/`[Shape]` file, see [client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)) holding the HUD textures, relative to Data. | [HUD.cpp:451](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L451) |
| `static_txm` | string | none | Texture used for the HUD static/noise overlay. | [HUD.cpp:455](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L455) |
| `static_blend` | number → int | `2` | Blend mode id of the static overlay. Not validated. | [HUD.cpp:459](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L459) |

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

[HUDButton.cpp:245](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L245).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `action` | string | empty | Command triggered by the button. Exact words (case-sensitive): `radio`, `status`, `zoom`, `navmap`, `toggle_manuevers` (sic, spelled as in the code). Any other value logs `unknown HUD_Button action` and the button has no command. | [HUDButton.cpp:258](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L258) |
| `object` | string | none | Button model. | [HUDButton.cpp:276](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L276) |
| `object_pos` | vector | `0, 0, -5` | Button position. | [HUDButton.cpp:280](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L280) |
| `tool_tip_id` | number → int | `0` | Tooltip string-resource id. | [HUDButton.cpp:290](../../src/Freelancer/Client/Space/HUD/HUDButton.cpp#L290) |

### 4.4 `[Receiver]`

[HUDComm.cpp:1530](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1530). The comm window keys (`corner` ... `static`) apply to the **first** comm channel's window only.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `corner` | string | none | Model of the comm-window corner frame; tinted with the HUD colour. | [HUDComm.cpp:708](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L708) |
| `btn_pos` | vector | `0, 0, -2` | Position of the comm button. | [HUDComm.cpp:719](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L719) |
| `win_pos` | vector | `0.3, 0.3, -1` | Window position. Parsed, but the first channel's window position is afterwards overwritten with a fixed `-1.068, 0.65, -2.392`, so the key has no effect there. | [HUDComm.cpp:728](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L728), [HUDComm.cpp:1624](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1624) |
| `win_size` | number, number | `0.2, 0.2` | Window width and height. | [HUDComm.cpp:735](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L735) |
| `fly_time` | number | `0.5` | Fly time of the window opening animation (stored as given; not validated). | [HUDComm.cpp:741](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L741) |
| `static` | flag | on | Show the static/noise overlay on the portrait. | [HUDComm.cpp:746](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L746) |
| `speaker_offset` | – | – | Obsolete: logs a warning telling to use the two keys below; no effect. | [HUDComm.cpp:1560](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1560) |
| `male_speaker_offset` | vector | `0, 0, 0` | Position of a male speaker's head model. | [HUDComm.cpp:1567](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1567) |
| `female_speaker_offset` | vector | `0, 0, 0` | Position of a female speaker's head model. | [HUDComm.cpp:1574](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1574) |
| `speaker_rotate` | number ×3 | zero rotation | Euler angles of the speaker model (units as consumed by `EulerMatrix`; not validated). | [HUDComm.cpp:1581](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1581) |
| `video_fovx` | number | camera default | **Half** horizontal field of view, in degrees, of the speaker-portrait camera (note: `fovx` in `cameras.ini` is the *full* angle). | [HUDComm.cpp:1590](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1590) |
| `backdrop` | string | none | Texture drawn behind the speaker. | [HUDComm.cpp:1594](../../src/Freelancer/Client/Space/HUD/HUDComm.cpp#L1594) |

### 4.5 `[Maneuvers]`

[HUD_Maneuvers.cpp:180](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L180). One `maneuver` line per button, in order.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `maneuver` | **repeated**; 5 positional parameters | none | `maneuver = <name>, <tooltip ids>, <ids2>, <mesh>, <gray mesh>` — `name`: behaviour name (resolved to a behaviour id by `BehaviorTypes::get_behavior_id`; names `Dock`, `Goto`, `Formation`, `FreeFlight` (case-insensitive) additionally bind the button to a fixed command, others have no command); `tooltip ids`, `ids2`: string-resource ids (numbers); `mesh`: model of the enabled button; `gray mesh`: model of the disabled button. Both mesh strings are also looked up (case-insensitive) in `ButtonMontage.ini` (section 5.4). Not validated. | [HUD_Maneuvers.cpp:190](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L190), [HUD_Maneuvers.cpp:58](../../src/Freelancer/Client/Space/HUD/HUD_Maneuvers.cpp#L58) |

### 4.6 `[Steer]`

[HUD.cpp:543](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L543).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `radius` | number | `40` | Radius of the steering-arrow circle. | [HUD.cpp:564](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L564) |
| `range` | number | `200` | Mouse-flight range. | [HUD.cpp:566](../../src/Freelancer/Client/Space/HUD/HUD.cpp#L566) |

---

## 5. Lookup tables

All four tables are tiny and share a shape: one section with a repeated `map` key. A missing file leaves the table empty.

### 5.1 `interface\Rollover.ini` — `[RolloverTable]`

Maps a hover tooltip's string id to the id of the longer "rollover" help text ([NNRolloverControl.cpp:144](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp#L144)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `a, b` | none | `a` = string id of the tooltip being shown (the hovered control's `tooltip` value), `b` = string id of the rollover text shown instead. Both are converted to integers. A repeated `a` keeps its **first** line. | [NNRolloverControl.cpp:162](../../src/Freelancer/Client/Interface/Controls/NNRolloverControl.cpp#L162) |

### 5.2 `interface\InfocardMap.ini` — `[InfocardMapTable]`

Extends object info cards ([InfocardMap.cpp:12](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp#L12), semantics in [InfocardMap.h](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.h)).

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, extra [, a, b, c]` | none | `key` = the object's `ids_info`; `extra` = a second string id appended to that object's info card; `a`, `b`, `c` = switches (default `1`) for the equipment list, the commodity lists and the ships-for-sale list shown in the card. All values are converted to integers. A repeated `key` keeps its **first** line. Not validated. | [InfocardMap.cpp:30](../../src/Freelancer/Client/NeuroNet/Economy/InfocardMap.cpp#L30) |

### 5.3 `interface\KnowledgeMap.ini` — `[KnowledgeMapTable]`

Makes reading a text reveal objects ([KnowledgeMap.cpp:54](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp#L54)): when the text whose string id is `key` is shown, every object listed under the key gets its visit flags raised.

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `map` | **repeated**; `key, nickname, flags` | none | `key` = string id of the text (integer); `nickname` = object nickname (hashed with `CreateID`); `flags` = visit flags byte (low 8 bits of the integer). If `flags & 0x40` the nickname is interpreted as a **faction** nickname and resolved with `Reputation::get_id`. Several lines with the same `key` are all kept (newest first). | [KnowledgeMap.cpp:72](../../src/Freelancer/Client/NeuroNet/Missions/KnowledgeMap.cpp#L72) |

### 5.4 `interface\ButtonMontage.ini` — `[Montage]`

Describes the icon atlas that button models are drawn from ([ButtonMontage.cpp:37](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L37)). The textures themselves come from `Interface\ButtonTextures.ini`, a shape database ([client-audio-misc.md](client-audio-misc.md#5-shape-databases-texture-and-shape)), whose shapes `Montage32`, `Montage64`, `HUD_targetingelement` and `HUD_talkelement` are looked up by name.

Within each `[Montage]` section the keys are processed in order:

| Key | Type | Default | Meaning / allowed values | Source |
|---|---|---|---|---|
| `size` | int | `0` | Tile edge in pixels of the 256-pixel atlas page; tiles per row = `256 / size` (4 if `size <= 0`). Resets the tile cursor to the page origin. Selects the shape: `32` → `Montage32`, `64` → `Montage64`. | [ButtonMontage.cpp:72](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L72) |
| `texture` | int | `0` | Atlas selector: `2` → `HUD_targetingelement`, `3` → `HUD_talkelement` (tile step fixed at `0.5`); any other value picks the shape by `size`. | [ButtonMontage.cpp:82](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L82) |
| `num_pages` | int | – | Read and discarded. | [ButtonMontage.cpp:86](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L86) |
| *any other key* | `<anything> [, scale]` | – | The **key name is a tile name**: it is matched (case-insensitively) against the button's `mesh` string (or a maneuver's mesh strings). Tiles are assigned to atlas cells in file order, left to right then top to bottom (a page wraps back to the start after the last row). The first parameter is ignored; the optional second parameter is the icon scale (default `0`). | [ButtonMontage.cpp:90](../../src/Freelancer/Client/Interface/Controls/ButtonMontage.cpp#L90) |

Because the tile name must equal a mesh path, `mesh = interface\...\example.3db` in a button section uses the montage tile named `interface\...\example.3db` when one exists.
