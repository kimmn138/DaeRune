# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Response Language

**Always answer the user in Korean only (한국어로만 답한다).** This applies to every reply and progress update, even when the user writes in another language or the work involves English code, logs, or docs. Code identifiers, file paths, commands, and quoted log/error text stay as they are.

## Project Overview

DaeRune is a multiplayer cooperative PvE action game built with Unreal Engine 5.5, using the Gameplay Ability System (GAS) for combat mechanics. The game features a 2-phase mission structure: players first secure a Cleanser Site and install parts, then defend it against enemy waves.

## Building and Running

### Build Commands
- **Generate Project Files**: Right-click `DaeRune.uproject` → "Generate Visual Studio project files"
- **Build from Visual Studio**: Open `DaeRune.sln` and build the "DaeRune" project (Development Editor configuration)
- **Build from Unreal Editor**: Open `DaeRune.uproject`, Editor will compile on launch if needed

### Running
- **Editor**: Launch `DaeRune.uproject` with Unreal Editor 5.5
- **Play in Editor (PIE)**: Use Editor's Play button, select "Net Mode" for multiplayer testing
- **Standalone**: Package via File → Package Project → Windows

### Testing Multiplayer
- In Editor: Play → Number of Players → Set to 2+ for local multiplayer testing
- Use "Listen Server" for hosting, additional instances auto-connect as clients
- TestMap1.umap is the primary development map

## Core Architecture

### Phase System
The game progresses through a phase-based mission structure managed by `ADRStageGameMode`:

**Phase Hierarchy** (2 phases; class names are legacy and do NOT match runtime phase indices):
- `UDRPhaseBase` (abstract) - Base class with lifecycle methods (`Initialize`, `OnPhaseStart`, `OnPhaseEnd`)
- `UDRPhase1` (phase index 0) - Secure the single Cleanser Site AND collect/install 2 parts (secure + collect merged)
- `UDRPhase3` (phase index 1) - Defend the site by clearing all waves (acts as the "new Phase 2")
- `UDRPhase2` - Legacy, unused in the current 2-phase structure (part collection was merged into `UDRPhase1`)

Completion conditions live in `ADRStageGameMode::ValidatePhaseCompletion()` (case 0: 2 parts installed + site activated, case 1: all waves cleared).

The first phase does **not** start in `BeginPlay`: it starts when the stage start intro ends (`FinishStageIntro`, see "Stage Start Intro"), so every player is present and Phase1's `InitialPlayerCount` (Phase3 wave size) counts all of them.

**Key Patterns**:
- GameMode orchestrates phase transitions via `TransitionToNextPhase()`
- GameState (`ADRStageGameState`) replicates phase data to all clients
- Each phase manages enemy spawning using `TWeakObjectPtr<AActor>` arrays
- CleanserSite actors persist across phases, changing state (Inactive → Active → Operational)

### Gameplay Ability System (GAS)

**Ownership Model**:
- PlayerState owns `UAbilitySystemComponent` for players (persists through respawn)
- Enemies own ASC directly on character
- CleanserSites create ASC in constructor (Minimal replication mode); its AttributeSet is only used for health tracking in Phase 3

**Attribute Sets**:
- `UDRPlayerAttributeSet` - Container health system, corruption mechanics
- `UDREnemyAttributeSet` - Enemy health, water rewards
- `UDRCleanserSiteAttributeSet` - Cleanser Site health (created at construction, used in Phase 3 only)

**Custom Systems**:
- Water resource parallel to health (used for ability costs via `ExecCalc_WaterCost`)
- Tag-driven debuff system (fire, lightning, arcane, physical, bleed)
- Container-based damage for players (4 containers, overflow between containers)

### Character Hierarchy
```
ADRCharacterBase (implements IAbilitySystemInterface, ICombatInterface)
├── ADRCharacter - Players with container health, corruption, part carrying
└── ADREnemy - AI with water rewards, part drops, wall stun mechanics
```

**Key Features**:
- Replicated debuff states with Niagara VFX (stun, burn, shock)
- Multicast death handling for synchronized effects
- Tagged animation montages for abilities
- Move speed bound to attributes via CharacterMovement component
- Players use `UDRCharacterMovementComponent` (set in `ADRCharacter`'s constructor): while airborne from their own jump (`JumpCurrentCount > 0`) and not above move speed, holding a direction turns the velocity to it at once (`bInstantAirTurnWhileJumping`). Launches (knockback, recoil, ledge falls) keep engine inertia. Gate on predicted move state only — a client-only flag would cause repeated server corrections

### UI System (MVC Pattern)
```
ADRHUD
├── Creates UOverlayWidgetController
│   ├── Observes ADRStageGameState (phase objectives)
│   ├── Observes UAbilitySystemComponent (attributes)
│   └── Broadcasts to UDRUserWidget (Blueprint)
└── Manages widget lifecycle
```

**Important**: Widget controllers are cached singletons. Always use `ADRHUD::GetOverlayWidgetController()` to access.

**Phase objective** (`WBP_PhaseObjective`): once a title is shown, a new objective is only held as pending and appears when the "complete" animation finishes (`OnObjectiveCompleted`). All three Play Animation nodes (first `StartAnim`, `CompleteAnim`, next `StartAnim`) use PlaybackSpeed 1.25 (2026-11-26, user: switch 1.25× faster — complete 2.9 → 2.32 s, start 1.7 → 1.36 s); set pin defaults with `UDRBlueprintMaintenanceTools::SetPinDefaultValue`. Phase ends trigger it via `Multicast_ObjectiveCompleted`; for a title change inside the same `PhaseNumber` (Stage2 sub-objectives) `UOverlayWidgetController::HandlePhaseObjectiveChanged` triggers it itself. One player can see a different objective than the rest (`UDRPhaseBase::SetupPlayerObjectiveByRow` → `ADRStageGameState::SetPlayerObjectiveOverride`, shared progress, cleared by the next `SetPhaseObjective`) — used for the Stage2 room 4 (mole) player. Stage2 zone banners follow phase numbers (rooms 3+4 = zone 3, room 5 = 4, room 6 = 5). The phase skip cheat (`DRSkipPhase` / BP 0 key → `ServerCheatSkipToNextPhase`) ends the phase through `ADRStageGameMode::EndCurrentPhase` like a real clear — calling `TransitionToNextPhase` directly skips the complete animation and leaves the old title on screen. Layout: the box is 300 wide and its height follows the content — the title wraps at 264 (`WrapTextAt` = `MinDesiredWidth`), the content `VerticalBox` and the widget's slot in `WBP_StageOverlay`/`WBP_TutorialOverlay` are `AutoSize`, and the two background `Border` slots are not (their 1378x288 texture would become the widget size). A single-line title keeps the old 67 height; the progress row keeps its height (Spacer 19) when its texts are collapsed. **Progress text** (2026-12-03): `ADRStageGameState::SetObjectiveProgressText` (replicated `FText`, cleared by `SetPhaseObjective` — set it after the objective) replaces "current / max". The controller sends it last (`OnObjectiveProgressTextChanged`) and `UDRPhaseObjectiveWidget` (C++ parent of `WBP_PhaseObjective`, BP graph unchanged) writes it into `TextBlock_CurrentCount` and collapses `Slicer`/`MaxCount`. While the shown title differs from the latest one (a pending objective), it keeps the old text — the BP applies the new objective's count visibility immediately — and applies the new text after `CompleteAnim` finishes (bound after the BP's own binding). Stage2 room 2 shows the known safe digits: "- - -" → "- 4 -" (switch) → "0 4 -" (8-puzzle); digit order 1 = 8-puzzle, 2 = switch, 3 = CCTV, which is never shown.

**HUD tilt**: in `WBP_StageOverlay`/`WBP_LobbyOverlay`/`WBP_TutorialOverlay`, the vitals (`WBP_HealthWaterBar`) and the skill icons (`SkillIconContainer`, or `WBP_SkillIcon_Tutorial` in the tutorial overlay) are slanted with Render Transform Shear Y -8 / +8, so both rise toward the screen center. Each overlay's `IntroAnim` keys the health bar's whole transform, including Shear.Y. If you change the tilt, change that key too, or the bar snaps back to its old tilt when the intro ends.

**Health ghost ring** (2026-11-26): `UDRHealthWaterBarWidget` (parent of `WBP_HealthWaterBar`) inserts a white copy of the HP ring (`Image_HpRingGhost`, same `M_UI_HP_RingFill` material with `Tint` > 1 because the ring texture is cyan) behind `Image_HpRingFull` at runtime, and after the BP's start gauge intro (`IsIntroShowed`) overwrites both rings' `CurrentHP` after the BP Tick. Damage: the HP ring drops at once, the white chip waits 0.25 s, then drains over 0.3 s. Heal: the white ring jumps ahead, the HP ring fills over 0.4 s, then flashes — only for heals of at least 10% of max HP, so the 1 s health regen ticks never flash. Health values come from the BP variables `Health` / `MaxHealth`; a max HP change (corruption, chips) snaps both rings without animation. UMG widgets tick in real time, so `slomo` does not slow these animations down.

**Hat shield on the HP circle** (2026-12-04, user: show that the hat effect is active): while the local player wears a BellBoy hat (`Buff.BellBoy.Hat`, Single or Double — allies can wear one too), `UDRHealthWaterBarWidget` shows `Image_HatShield` right above `Image_HpRingFull`. Like the ghost ring it is inserted at runtime with the ring's fill slot, scaled by `HatShieldScale` (1.2) so the band outside the ring fits. `M_UI_HatShield` (`UI/PlayerAttributeBar/Materials`, UI translucent, one Custom HLSL node, radii in image units) draws a translucent BellBoy-orange (#FB8647) band just outside the HP ring (`BandInner` 0.835 = ring outer edge, `BandOuter` 0.9) with an outer rim line and glow, a faint veil over the center disc, a slowly turning highlight and a slight pulse. It does not follow the HP segments (lost HP would look filled) and stays very faint over the cyan ring — orange over cyan turns it grey (the first version did). The state is polled each tick from the owning PlayerState's ASC (Mixed replication, so the owning client has the tag; checked in 2-player PIE). Fade: in 0.2 s, out 0.35 s through the material's `Opacity`. The material is set in the WBP class defaults (`HatShieldMaterial`).

**Damage vignette** (2026-11-26): `ADRHUD` creates a native `UDRDamageVignetteWidget` (no WBP: one full-screen `UImage` of `T_UI_DamageVignette` — white, alpha rising toward the edges — tinted red) together with the overlay. It sits below the HUD (`AddToViewport(-1)`) and listens to the same overlay controller's `OnHealthChanged`. A health drop pulses it (0.06 s in, 0.08 s hold, 0.5 s out); opacity 0.25 for small hits up to 0.45 at 25% of max HP. Drops in the same frame as a max HP change (corruption, chips) are ignored. Tunables are on `ADRHUD` (`UI|Damage Vignette`); the texture is loaded in the `ADRHUD` constructor, so its folder is in `DirectoriesToAlwaysCook`.

**Full-screen UI** (Settings, Upgrade, Wardrobe, StageSelect, SlidePuzzle, CharacterSelect) is owned by `ADRPlayerController`, not the HUD. All six go through `OpenScreen()` / `CloseScreen()` (`EDRScreen`): only one screen is open at a time, input mode switches to UIOnly on open and back via `RestoreDefaultInputMode()` on close, and the widgets are created in C++ from the widget classes set on `BP_DRPlayerController`. Screen keys (settings: A apply · R reset · ESC · M) are handled in each screen's `OnKeyDown`, so they only arrive while keyboard focus is inside that screen. Settings open animation (`WBP_SettingsScreen` `IntroAnim`, 20 fps, 26 frames; 2026-11-27 after "it looks awkward" feedback): the frame (`Image_FolderPanel`) starts at scale 1.08 → 1 (frame 15) so it is never smaller than its content (it used to start at X 0.735 and the content stuck out); title, scroll bar, left tabs, selected-tab background and the gameplay page all share the frame's Y curve (+83 → −13 at frame 10 → 0 at 26), so the content rises and settles back with the frame instead of only rising. Keys were edited with sequencer scripting (`IntroAnim` from `find_object(…WBP_SettingsScreen:IntroAnim)`, `channel.remove_key/add_key`, then compile + save). The settings dropdown list (`WBP_SciFiDropdownOptionList`) is added to the viewport, outside the settings screen: clicking an option leaves focus on a removed button, and `ADRPlayerController::KeepSettingsScreenFocus` (PlayerTick) puts it back once no dropdown is open.

**Wardrobe slot icons** (2026-11-26): `ADRCosmeticPreviewStage` photographs each skin mesh for the wardrobe slots and caches the result per robot (`SkinIcons`). Packaged builds don't draw a mesh until its PSOs are compiled (`r.PSOPrecache.ProxyCreationWhenPSOReady`), so capturing right after `SetStaticMesh` produced empty icons that stayed empty ("sometimes the wardrobe shows no meshes"). Capture is now a queue (`StartIconQueue` → `TickIconQueue`): one skin at a time, wait until `!IsPSOPrecaching()` and the scene proxy exists, then capture; after `IconReadyTimeout` (3 s) the skin is skipped and not cached, so the next open retries. The editor never precaches PSOs, so this only reproduces in a packaged build (log `[Cosmetic] … 기다린 뒤 찍었습니다`).

**Upgrade chip tooltip** (2026-11-27): hovering a chip card (`UDRUpgradeChipWidget`) or an occupied slot (`UDRUpgradeSlotWidget`) shows `UDRChipTooltipWidget` (no WBP — C++ builds the tree; the old empty `WBP_UpgradeToolTip` and the unbound `WBP_UpgradeChip.GetChipToolTip` are unused leftovers). `UDRUpgradeScreenWidget` owns one instance in the viewport (Z 60, above the HUD HP ring) and places it every tick next to the cursor: the visible frame (not the PNG's shadow) opens toward the screen center — left when the cursor is in the right half, up when in the lower half, decided once per hovered widget — then is clamped inside the screen. It hides while drag-dropping and when the source is no longer `IsHovered()` (list refresh). Content: chip icon in the illustration's icon square, `DisplayName` (title font), `EffectSummary` line + `Description` (the common ascension chips keep their main effect only in the summary), and one table row per modifier (`FDRChipViewModel::StatRows` ← `UDRUpgradeUILibrary::MakeStatRow`: stat name | value; a `DetailOverride` is split at its first numeric token, "피해 30 → 45" → "피해" | "30 → 45"; drawback values red). Assets `Upgrade_ChipTooltipPanel` (584x334) / `Upgrade_ChipTooltipRow` (274x49) are set in `DA_UpgradeUIStyle` (Tooltip: scale 1.25 — the mockup's text is 14 / 11.5 px at 1×, backing opacity, colors). Layout constants are panel-image px in `DRChipTooltipWidget.cpp` (measured from the 2.5× mockup). Long content stretches only panel rows 190–234 (Box brush; only vertical lines there). Rows are the row PNG as a Box brush at 0.58 like the mockup: the label cell stays 188 px incl. the divider (long labels wrap and the row grows), the value cell widens. The panel PNG body is only 80–96 % opaque, so chip cards showed through — a second copy is drawn underneath (`TooltipBackingOpacity`). Test hover in PIE without touching the OS cursor: `unreal.DRWardrobeEditorTools.simulate_cursor_in_pie(unreal.Vector2D(x, y), hold)` (normalized viewport position).

**Lobby character select** (2026-11-26): after Power On (FreeRoam) a player can change robots at the lobby's center console — `ADRCharacterSelectStation` (`BP_DRCharacterSelectStation`, interaction box only; the console itself is level meshes). The stage select portal (`BP_DRStageSelectActor`, host only) moved to the ceiling monitor behind it on the right (310, 80; its placeholder mesh was cleared). The screen `UDRCharacterSelectScreenWidget` has no WBP (C++ builds the tree, default class set in the `ADRPlayerController` constructor): the Tab character info widget of the viewed class in the middle, ←/→ (A/D, arrow buttons), Enter = select, Esc = back. Confirm → `ServerRequestSelectClass` (FreeRoam only, `CanChangeCharacterInLobby`: alive, not mounted / seated; a vacuum drops its rider first) → `ADRPlayerState::SetSelectedPlayerClass` → `ADRLobbyGameMode::RespawnPlayerWithClass` swaps the pawn in place keeping the view rotation. Things that had to follow the class on the same PlayerState/ASC: the HUD re-broadcasts skill icons / crosshair / abilities on `OnPlayerClassChanged` (remote clients can get the new pawn before the class value), `UDRAbilitySystemComponent::OnRep_ActivateAbilities` re-fires `AbilitiesGivenDelegate` when the ability class set changes, and `ClientRestart` re-applies 1P visibility in FreeRoam (the host's new pawn begins play before it is possessed). The waiting room keeps its own class cycling (`ServerRequestChangeClass`).

**Interaction prompt** ("[F] 부품 줍기" under the crosshair, plus the carried-part icon below it while carrying) is one screen widget owned by `UDRInteractionComponent` on the PlayerController — interactables no longer have world-space `WidgetComponent`s. See "Interaction Prompt UI" under Key Subsystems.

**UI sounds**: every UMG button (SButton) press in the game viewport plays `DA_SoundData.UIButtonClickSound` globally via `UDRUIClickSoundSubsystem` (a Slate input preprocessor), so do not set Pressed Sound on button styles — it would play twice. Clickables that are not buttons (stage select cards) call `UDRSoundDataAsset::Play2D(..., UIButtonClickSound)` themselves. The same preprocessor plays `UIHoverSound` (2026-12-03) once when a real mouse move enters a new hover target — the innermost `SButton` / `SCheckBox` / `SSlider` / `SSpinBox` under the cursor, or a UserWidget implementing `IDRHoverSoundTarget` (chip cards, stage cards, upgrade slots — slots only while a chip is in them, `WantsHoverSound`); a WBP that reacts to hover without a button can add the interface in Class Settings. Not while the mouse is captured or drag-dropping; Slate's synthetic moves don't reach preprocessors, so opening a screen under a still cursor is silent. Do not set Hovered Sound on button styles either. In the upgrade screen, `ChipEquipSound` plays on `UDRGameInstance::OnChipPlaced` (equip / swap / slot move), `ChipUnequipSound` on `OnChipRemoved` (unequip only) and `ChipSlotUnlockSound` on `OnSlotUnlocked`. `ADRPlayerController::OpenScreen` plays `UpgradeScreenOpenSound` / `StageSelectOpenSound`. PIE hover tests: `unreal.DRSoundEditorTools.send_mouse_move_in_pie(Vector2D(x, y))` (normalized; goes through the preprocessors — `simulate_cursor_in_pie` skips them).

**Fonts** (2026-11-20): English (Latin) body text is Montserrat in both languages; titles and large text keep their original fonts.
- **Body**: the two Korean fonts keep their Korean face as the default typeface (line height and baseline unchanged) and draw Latin ranges — Basic Latin incl. space, digits and punctuation, Latin-1/Extended, General Punctuation, currency — with an "English" sub-font: `HakgyoansimUndongjangL_Font` → Montserrat Bold, `Pretendard-SemiBold__1__Font` → Montserrat SemiBold (picked to match the Korean stroke width). Small English/number-only text that used BrunoAce SC or engine Roboto (HP, costs, chip values, wardrobe tabs, Room Code, tutorial buttons) uses `Montserrat/Montserrat_Font` directly (SemiBold/Bold; Hangul falls to a Pretendard sub-font).
- **Titles and large text** — screen/panel/card titles, character names, and anything ≥ 30pt (banners, alerts, loading text, main/tutorial menu buttons, damage numbers) — use `HakgyoansimUndongjangL_Title_Font` (same face, no sub-font, so Latin stays Hakgyoansim), or keep their original BrunoAce SC (slide puzzle title, unused container bars) / engine Roboto (slide puzzle code, Phase3 timer). New text follows the same split; the WBP generators use `DREditorToolCommon::TitleFontPath` for titles.
- UE renders only the default instance of a variable font (Montserrat VF = Thin), so the 9 faces are static instances made with fontTools `varLib.instancer`; their TTFs are not in git. Set the sub-font's `Cultures` to `en` to use Montserrat only in English. Montserrat is wider than Pretendard (~12%), so more English chip names shrink in their 100px ScaleBox. Character info titles get a horizontal scale measured from the font when the WBP is built (`DRCharacterInfoEditorTools::MakeTitle`) — if the title font changes, rebuild or recompute it, or the title runs into the stripes.

### Multiplayer Architecture

**Authority Distribution**:
- Server: Phase logic, enemy spawning, ability validation, part installation
- Client: Input prediction, VFX, UI updates

**Replication Patterns**:
- Property replication with RepNotify for state changes
- Server RPCs for player requests (pickup part, install part)
- Multicast RPCs for synchronized effects (death, VFX)

**Team System**:
- Players (TeamId 0) via `ADRPlayerController` implementing `IGenericTeamAgentInterface`
- AI (TeamId 1) via `ADRAIController`

## Gameplay Tag Structure

Tags are centrally managed in `FDRGameplayTags` singleton. Initialize via `InitializeNativeGameplayTags()`.

**Critical Tag Categories**:
- `Cost.Water` - Water resource costs
- `InputTag.*` - Input bindings (LMB, RMB, Q, E)
- `Damage.*` - Damage types (Fire, Lightning, Arcane, Physical, Bite)
- `Debuff.*` - Status effects with meta tags (Chance, Damage, Duration)
- `Abilities.*` - Ability identification and categorization
- `CombatSocket.*` - Animation socket locations (Weapon, RightHand, LeftHand, Tail)
- `State.*` - Player states (Corrupt, Carrying)

**Tag-to-Attribute Mapping**: Use `DamageTypesToDebuffs` map for automatic debuff application in `ExecCalc_Damage`.

## Key Subsystems

### CleanserSite Actor System
`ADRCleanserSite` actors are discovered automatically by "CleanserSite" actor tag in `ADRStageGameMode::BeginPlay()`.

**State Machine**: Inactive → Active → PartsCollected → Operational → Completed

**Phase-Specific Behavior**:
- Secure phase (`UDRPhase1`): a single site is kept and the others are destroyed (`UDRPhase1::KeepSingleCleanserSite()`); the remaining site is used for enemy spawning and accepts part installation (2 parts), triggering completion delegates. In Stage1 the site (center room 6) is visible from the start room through the open auto door (`ADRDoorManager::AutoDoor_Room1ToRoom6`), so the site enemies spawn only after that door has fully closed (`OnSiteViewDoorClosed`); without the door they spawn at phase start
- Defense phase (`UDRPhase3`): Health attributes initialized (ASC exists from construction), become damageable, broadcast health thresholds

### Part Collection System (secure phase, `UDRPhase1`)
`ADRCleanserPart` lifecycle:
1. Attached to enemy as PartMeshComponent
2. On enemy death, spawned at a ground point found by downward line trace +80uu (`ADREnemy::DropPart()`, no physics impulse). The point must be on the navmesh (`FindReachablePartDropGround`, 2026-11-26): if the traced floor isn't walkable (a narrow gap beside a Stage1 corridor ramp, where the part on the dog's back hung over the edge), the part goes to the walkable floor nearest the enemy's body instead (log `[Part] … 로 옮깁니다`)
3. Player detection via line trace (`UDRInteractionComponent` on the PlayerController — one view ray per tick interval)
4. Server-authoritative pickup via `ServerRequestPickupPart()`
5. Attached to player hand socket, disables move speed
6. Installation at CleanserSite via overlap + interact key

Carrying state (`bIsCarryingPart` + `State.Carrying` tag + visuals) is toggled server-side only through `ADRCharacter::SetCarryingState()`; clients sync the tag in `OnRep_bIsCarryingPart`. Part/Site prompts are local-only (no RPCs) — see "Interaction Prompt UI".

**Important**: Detection uses line trace, not collision, for precision.

### Interaction Prompt UI (`UDRInteractionComponent` + `WBP_InteractionPrompt`)
One screen widget per local player: `[key cap] text` centered under the crosshair, and the carried-part icon below it while carrying a part (mockup 2026-11-08).

- **What to show** is decided by `UDRInteractionComponent::BuildPrompt()` on every detection tick (0.1s), in the **same order as `ADRPlayerController::HandleInteract()`** — change both together: mounted → `[Space] 내리기` · carrying → site `부품 설치하기` / else `부품 떨어뜨리기` (hidden during `PartDropCooldown`, part icon always) · part · vacuum · train car · Stage2 prop · lobby exit door · station in range · seated on train → `[Space] 내리기` (only while the train is stopped). Hidden while a full screen is open, the HUD is hidden (`bShowHUD`), spectating, or during the lobby/stage start intro.
- **Texts** live on the targets: `IDRInteractable::GetInteractionPromptText(Interactor, bOutUsable)` returns `FText` UPROPERTYs set with `LOCTEXT` (namespace `DRInteraction`) in each constructor (`PickupPromptText`, `InstallPromptText`, `MountPromptText`, `PromptText`…). `bOutUsable=false` draws the text without a key (upgrade locked, wardrobe without skins, non-host at the stage select portal). Safe buttons build theirs from `ButtonType` (now set in the BP defaults of `BP_S2SafeButton_Delete/Enter/Reset`).
- **Lobby exit door** (2026-11-26): `ADRLobbyExitDoor` (`BP_DRLobbyExitDoor`, (-32, 1592, 166) yaw 90) is a thin box that blocks only Visibility in front of the double door behind the FreeRoam spawn slots (the door meshes have no collision). Aiming at it within the view ray (250) shows "메인 메뉴로 돌아가기" — for the host "(방이 닫힙니다)", because leaving destroys the session. F is handled locally (`ADRPlayerController::LeaveToMainMenu` → `UMultiplayerSessionsSubsystem::LeaveServer`: destroy session, then travel to the main menu); not while carrying a part.
- **Station body collision** (2026-11-26): `ADRLocalInteractStation` has a `CollisionBox` (BlockAll except Visibility/Camera, so the view ray and intro camera pass). With `bFitCollisionToMesh` it fits the root mesh's bounds (upgrade station: `StatUpgrader`, refit in OnConstruction and BeginPlay); a station without a mesh sets the box on its level instance (wardrobe: the level locker mesh `Cube_058`, which `BlockingVolume15` already blocked) or keeps it at 0 = no collision (character select console).
- **Stations** (upgrade · wardrobe · stage select portal) are not line-traced; they call `SetStationInRange()` from their box overlap (the portal handles overlaps on every machine so clients get the host-only text).
- **Widget**: `UDRInteractionPromptWidget` (C++) ← `WBP_InteractionPrompt` (`Content/Blueprints/UI/Interaction/`), class set on `BP_DRPlayerController > InteractionComponent > PromptWidgetClass`. The tree is rebuilt by `unreal.DRInteractionPromptEditorTools.build_interaction_prompt_widget()` (do not hand-edit). **Icons go in the WBP class defaults**: `KeyIcons` (key → texture: F → `UI/SkillIcon/f`) and `CarriedPartIcon` (`UI/SkillIcon/부품`, 401x317 → 94x74 at the default height = the mockup frame). A key without an icon (Space) is drawn as a text key cap, a missing part icon as a placeholder frame. Keys are read from `IMC_DRContext` (`GetInteractKey` / `GetJumpKey`).
- The view trace ignores `ABlockingVolume` (invisible movement blockers also block Visibility and hid the Stage2 safe keypad). Pawns that spawn already inside a vacuum's mount sphere are re-checked on the first detection tick (`ADRCharacter::RefreshNearbyInteractions`).
- **Install vs drop** (2026-12-03): the two carrying prompts differed only in text, so an installable site prompt gets `EDRInteractionPromptStyle::Install` (set in `BuildPrompt` when the site prompt has a key). The widget then draws the text in `InstallTextColor` (BellBoy orange-red #FB8647, the color of its crosshair/frame textures) and swaps in `InstallKeyIcons` (F → `UI/SkillIcon/f_Install`) and `InstallCarriedPartIcon` (`부품_Install`). Those two are the cyan icons recolored to that orange with PIL — tinting the cyan textures would give a muddy color. Like the other icons, they are set in the WBP class defaults.
- **Install aim target**: `ADRCleanserSite::InstallTargetComponents` (component names, empty = the whole site) limits which part of a site counts when the view ray hits it (`FindSite` → `IsInstallTarget`). `BP_S2InstallStation` (Stage2 room 4) lists only the table podium (`CleanserMesh`, `CleanserMesh1`..`8`). Before this, aiming at the big glowing cylinder behind the podium (`CleanserMesh9` / `WaterMesh`) also installed the part; now it shows the drop prompt.

### Wave System (defense phase, `UDRPhase3`)
The phase completes when all waves (`TotalWaves`) are cleared — there is no fixed defense timer. Wave levels (1-5) exist for difficulty scaling, but the escalation trigger (CleanserSite health below 50%) is currently commented out/disabled in `DRPhase3.cpp`.

**Wave Data Structure**: `FWaveData` with PlayDuration, RestDuration, SpawnInterval, MonstersPerPlayer

**Modifiers Per Level**: MonsterCountMultiplier, SpawnIntervalMultiplier, special enemy chances, environmental hazards, elite boss

**Spawning**: Enemies spawn around players (500-2000 units away), limited to 100 total (triggers game over)

### Water Resource System
Unique resource system for ability costs:

**Sources**:
- Enemy kills grant water in AoE radius (500 units, or global for bosses)
- Reduced per enemy attack (prevents farming same enemy)

**Uses**:
- Ability costs via `WaterCost` property on `UDRGameplayAbility`
- Cost validation in `CheckCost()`, execution via `ApplyCost()` using `ExecCalc_WaterCost`

**Container Integration**: Water affects corruption state in container health system

### Combat State Management
`ADRPlayerState` tracks combat state for health regeneration:

**State Machine**: Normal → (Take Damage) → In Combat → (10s) → Normal → (Auto Heal)

**Health Regen**: Applies infinite duration GE with `MMC_HealthRegen` calculation, removed on combat entry

### Debuff System
Tag-driven automatic debuff application:

1. Damage tagged with type (e.g., `Damage.Fire`)
2. `ExecCalc_Damage` reads chance/damage/duration from effect context
3. Maps damage type to debuff effect via `DebuffEffectMap`
4. Applies debuff GE with replicated cues
5. Character shows Niagara VFX via RepNotify (`OnRep_Stunned`, `OnRep_Burned`)

**Debuff Effects**: Burn (DoT), Stun (immobilize), Arcane (slow), Physical (armor break), Bleed (health drain)

### Upgrade Slots (shared across robots, 2026-11-26)
Chip slots are unlocked once per account, not per robot: `UDRSaveGame::SharedUnlockedSlots` / `SharedSlotSpentCurrency` hold the count and what was paid, and every `FDRClassUpgradeState::UnlockedSlots` just mirrors it (`SpentCurrency` stays 0). Chip loadouts stay per robot. `UDRGameInstance::GetUnlockedSlotCount` / `GetClassSpentCurrency` ignore their class argument; `UnlockSlot` / `RefundSlot` change the shared value and broadcast `OnUpgradesChanged` for every class (refund is refused while any robot has a chip in the last slot). Old saves are converted once on load (`SyncSharedSlotUnlocks`, marker `bSharedSlotUnlocks`, no SaveVersion bump): the most-unlocked robot's count wins and currency spent on the other robots is refunded. The currency budget check now needs one set of slot costs, not one per robot.

### External Tuning Files (`UDRTuningSubsystem`)
Designers change gameplay numbers in a packaged Development build without a rebuild (`Source/DaeRune/*/Tuning/`).

- **Sheet**: `<Build>/DaeRune/Tuning/튜닝.csv` (editor/`-game`: `<Project>/Tuning/`, `-TuningFolder=` overrides). Only rows with a `변경값` are applied, via reflection, onto BP CDOs, data assets, DataTable/CurveTable rows, BehaviorTree nodes, and level-placed actors. Asset files are never modified. Results: on-screen + `Tuning/_적용결과.txt`.
- **What gets listed** is configured in `DefaultGame.ini [/Script/DaeRune.DRTuningSubsystem]` (BP base classes, asset classes, maps, excluded paths, group labels). Top-level CDO properties are listed only if declared by DaeRune C++ or the BP; struct members, BT node values and whitelisted movement-component values are listed too.
- **List generation**: the `DaeRuneEditor` cook hook (`CookFinished`) writes `Content/Tuning/TuningCatalog.csv` (current values + C++ comment descriptions + Clamp ranges), staged as UFS (gitignored). Only packages that were actually cooked are loaded — loading orphaned broken BPs (e.g. `GA_TestAbility`) fails the cook. In the editor/`-game` the saved list is reused; `DRTuningExport` rebuilds it (slow: loads all listed BPs and maps).
- **Level-placed actors** (`Map.Map:PersistentLevel.Actor` targets) are not loaded; they are applied in `FWorldDelegates::OnWorldInitializedActors` (before BeginPlay) when that map opens. Only values that differ from the class default are listed.
- **Timing**: CDO changes apply to new spawns; granted ability instances are synced (deferred while active); live actors in game worlds get only component values synced (`CharacterMovement.AirControl` etc., first path segment is a component property — 2026-11-27: before that the pawn you were playing kept its value, so "✔ applied but nothing changes" was reported for air control); other actor values and placed actors keep their values until the map reloads; chip caches are rebuilt via `ADRPlayerState::RebuildUpgradeRuntime`. A live value that differs from the old CDO value (e.g. `MaxWalkSpeed` set by the MoveSpeed attribute) is left alone.
- **Multiplayer**: clients request the host's applied values (`ADRPlayerController::ServerRequestTuning`) and ignore their own file; host saves are re-broadcast.
- **Console**: `DRTuningReload`, `DRTuningRevert`, `DRTuningStatus`, `DRTuningExport`; editor: `DRTuningBake [path] [save] [clear]` writes sheet values into the real assets (undoable).
- **PIE**: off unless `dr.Tuning.ApplyInPIE 1`; reverted when PIE ends (a modified CDO would otherwise be saved into the BP). Not created in Shipping, with `-NoTuning`, or `bEnabled=False`.

### Interactable Outline (`UDROutlineHighlightComponent`)
Draws only the outer edge of an object to mark it as something to use (Stage2 room 2: switch puzzle, 8-puzzle terminal, CCTV board, safe).

- The component (on `ADRS2SwitchPuzzle` / `SlidePuzzle` / `CctvBoard` / `Safe`) is toggled by the server (`SetHighlighted`, replicated) and puts the owner's meshes plus linked actors into custom depth with **stencil 10** (enemy wave outline uses 1-5). `ADRS2InteractProp::BeginPlay` links each lever / safe button / terminal to its `OwnerPuzzle`'s component.
- The edge is painted by `MI_PP_InteractOutline` (`Content/Blueprints/VFX/InteractOutline/`, after tonemapping, color/width/pulse are parameters) — it must be in the map: Stage2 has an unbound `PPV_InteractOutline` with only that blendable. Hidden parts (behind walls or in front of the object) are not outlined.
- `UDRS2PuzzlePhase` turns all four on at phase start, a puzzle off when it is solved, and everything off when the safe opens or the phase ends.
- The switch puzzle outlines only its levers (`bOutlineOwnerMeshes = false` in its constructor, 2026-12-03): its own meshes are the bulbs and board, and outlined bulbs made players think the bulbs were usable.
- **Lobby** (2026-12-04): the wardrobe, upgrade station, character select console, stage select monitor and exit door are outlined while the lobby is in FreeRoam (off in the waiting room, whose camera sees the exit door, and during the Power On intro). They use `UDRLobbyOutlineComponent` (`OutlineHighlight` on `ADRLocalInteractStation` / `ADRStageSelectActor` / `ADRLobbyExitDoor`): not replicated — every machine follows `ADRLobbyGameState::OnLobbyStateChanged` itself, because most of these actors don't replicate. Their shapes are level meshes, listed per placed instance in `LevelOutlineActors` (soft refs, linked in BeginPlay): wardrobe `Cube_058`, monitor `Cube_052`, door `Cube_25` + `front_door2`, console = the 14 `Plane*` / `Cylinder_002/005/006` desk meshes; the upgrade station outlines its own `StationMesh`. LobbyMap got its own `PPV_InteractOutline`. The door sits ~30 uu behind the wall face, so its bottom edge (behind the floor step) is not drawn — top and sides read as a frame.

**Stage2 room 2 puzzle aids** (2026-12-03, playtest: players lacked information):
- CCTV hint screens: the five console screens (`BP_S2CCTVBoard` `HintMesh` = `stage2_computer_monitor`) share material slot 2, so slot 2 is overridden with `M_S2CctvHintPanels` (`DaeRuneAssets/Map/Stage2_v1/CCTV/`). It picks each screen by mesh-local X (`StartX` -786, `Pitch` 272.6) and shows, left to right: blank, the target (`BaseColorTexture`, still set by C++), "=", "?", blank (`P0`..`P4` codes). The "=" / "?" images (`T_S2CctvHint_Equals/Question`, 1920x1080 like the robot renders) were generated with PIL.
- Step crates for short characters: `S2_Room2_StepCrate_Switch/Safe/CCTV` (map crate `Cube_067` ×0.7 = 97×97×71, folder `Stage2/Room2_StepCrates`) in front of the levers, the safe keypad and the CCTV desk. Map meshes have no collision, so each has its own `BlockingVolume_Room2StepCrate_*` (a copy of `BlockingVolume66`, the 200 uu cube brush scaled to the crate). Jump apex is 90 uu, so all robots can jump on. The safe crate is larger (×0.8 = 111×111×81 — vending machine, vacuum and bellboy jump on at a run) and stands back from the safe (front face x 80, the safe's `BlockingVolume66` ends at −51): the vending machine's camera swings forward when it looks up (its `FollowCamera` hangs ~100 uu below the `CameraBoom` pivot — 31 uu ahead of the body at pitch 0, 128 at the max pitch 60), so on a crate right against the safe it looked into the safe and the screen went black. Now the keypad and the code display fit in one view from anywhere on the crate top, and walking forward drops you off the front edge before you touch the safe. Leaning over the front edge and looking up steeply can still put the camera into the safe. Real eye heights (the BP actors are scaled): gardener 145, bellboy 110, vacuum 89, vending machine 57. The switch crate sits on the visible floor (Z 1); `BlockingVolume5` along that wall is at 22.5.

**Stage2 room 4 mole game visuals** (2026-12-03):
- Floor hologram, so the moles do not pop out of a plain floor: while `ADRS2MoleGame::bActive` (now `OnRep_bActive`; all changes go through `SetGameActive`), `FloorHoloMesh` (engine Plane + `MI_DRFX_MoleFloorHolo` ← `M_DRFX_MoleFloorHolo`, set in `BP_DRMoleGame`) lies on top of `FloorHoloArea`. In the Stage2 instance that box is room 4's walkable floor (x 2305–3792, y −860–775) with its top at Z 45: above the central platform (14 / 29) and the cylinder base (36), below the lowest eye height (57).
  - The material is additive unlit After DOF. It rebuilds the surface under each plane pixel from `SceneDepth / PixelDepth` and draws only on up-facing surfaces, using their world XY. So the pattern sticks to every floor height, and mole bodies and legs (vertical sides) stay clean.
  - The pattern is a mole-blue grid (`Cell` 90, `LineW` 1.4, `Intensity` 0.38), plus cells that softly pulse, scanlines, a sweep band and a slight flicker. The glitch parts — bands that shifted sideways and flashed white, 7 uu block noise, tiles that switched on one by one — were removed on 2026-12-04 (user: they looked like a mosaic); don't add them back.
  - CPD 2 is the reveal: the whole floor fades in over 0.8 s and out over 0.6 s; the actor ticks only while fading.
- Kill effect: `ADRS2Mole::KillEffect` (`NS_DRFX_MoleHit`, a copy of the enemy death burst with `MI_DRFX_Mole_Star/Shard/BurstDyn/RingDyn` in the mole's hologram blue). It plays in `OnRep_bVanishing` only when `bKilledByPlayer` is true, i.e. the hit passed the 350 uu `AcceptsHitFrom` check, and the hologram mesh is hidden at the same moment. Moles that expire just vanish as before. To test without aiming, call `UDRAbilitySystemLibrary::ApplyDamageEffect` from the player's ASC to the mole's ASC: every attack enters through it, and so does the distance check.
- Doors use a different look: `ADRS2TeleportGate::SetGuideHighlight` (overlay material over the whole door, "go here") — see the gate header. While a gate shows that highlight (active && highlighted: room 2 door after room 1, room 4 door from room 3 entry), a neon chevron arrow on the floor in front of the door points at it (2026-12-03, `GuideArrowMesh` = engine Plane + `MI_GateGuideArrow` ← `M_GateGuideArrow` in `VFX/GateHighlight/`, set in the four `BP_TeleportGate_*`). Placed in BeginPlay on every machine: door normal = thinnest horizontal axis of the door mesh, front = the trigger box side, floor = Camera-channel complex trace. CPD 0/1 = length/width (uu), 2 = reveal (the actor ticks only while fading). Turning on, the three chevrons flicker on like a neon sign from the tail toward the door, then a chase runs toward the door. Additive unlit After DOF, emissive × `EyeAdaptationInverse`, amber like the door highlight; shape knobs are material parameters (`Margin` 60 is the glow room — the halo must fade before the plane edge or a lit trapezoid shows).

### Toy Style Post Process (`UDRToyStyleSubsystem`)
A global "toy" art style: `M_PP_ToyStyle` / `MI_PP_ToyStyle` (`Content/Blueprints/VFX/ToyStyle/`) is attached to every game view (PIE, packaged) and the level editor viewport by an engine subsystem + scene view extension (`Source/DaeRune/*/Rendering/`). No map, camera or BP is touched; scene captures (wardrobe icons/previews, reflections) and asset-editor previews are skipped.

- **Look**: re-lights opaque pixels from the GBuffer (base color, normal, depth) — soft toon key light with cool shadows, halftone dots in the light-to-shadow band (world triplanar; view space for the first-person arm), convex edge highlight / crease darkening, silhouette outline, toon specular. All logic is one Custom HLSL node; every number is a parameter on `MI_PP_ToyStyle` (`Strength 0` = original, `DebugView 1-5` shows each stage, `6` draws the level as bars). The MI overrides only `Strength 0.5` · `Saturation 1.1` (half of the full look, 2026-11-15) and `HalftoneStrength 0` (2026-11-26, user: the halftone dots on surfaces were distracting — 0 removes only the dots, the toon ramp stays); everything else is the material default.
- **Location**: `Scene Color Before DOF`, so After-DOF translucency (almost all VFX/widgets) is composed on top untouched; Before-DOF translucent materials get re-lit.
- **Brightness** is relative to the scene's own average lighting, never to exposure — dividing by exposure loops with auto exposure. Two reduction passes run first (`M_PP_ToyStyleLevelA` → UserSceneTexture `ToyStyleLevel` at 1/16, `M_PP_ToyStyleLevelB` → `ToyStyleLevel2` at 1/256; blendable priority -20/-19) and store the log-average of lighting/base color plus light tint over the whole view; the main pass reads that. A few point taps instead made the level jump 2-8% per frame and the whole screen flicker while moving. Post process outputs are clamped at 0, so the log is stored +32. SceneTexture node inputs and the output are pre-exposure-free; raw `SceneTextureLookup` of `PostProcessInput0` is not (multiply by `OneOverPreExposure`); the reduction passes disable pre-exposure scale. The cooker also compiles these materials for non-post-process shader types (base pass, ray tracing), so post-process-only identifiers in the Custom HLSL (`PostProcessOutput_*`) must sit inside `#if POST_PROCESS_MATERIAL` — otherwise the material falls back to the default material in packaged builds only (the editor never compiles those types).
- **Config**: `DefaultGame.ini [/Script/DaeRune.DRToyStyleSubsystem]` (`bEnabled`, `bApplyInEditorViewports`, `Material`, `LevelPassMaterials` — if any fails to load nothing is applied); the folder is in `DirectoriesToAlwaysCook` because only config references it. Console `dr.ToyStyle 0/1` for A/B. Cost ≈ 0.3 ms at ~1080p. `RealLightShift` must stay 0 (material default): it adds per-pixel Lumen GI brightness to the narrow toon threshold, so the GI noise next to emissive surfaces became a bright patch that flickered every frame while moving (worse at Epic and below, which have fewer GI probes). An earlier fix only claimed 0 — the asset kept 0.25 until 2026-11-15; check the saved value, not the commit message.

### Soft VFX Style (2026-12-04, Genshin-like) — the direction for new or reworked effects
User direction (2026-12-04): move away from the thick-outline, round-shape toon look (DRFX below) toward effects that sit in the soft-lit, textured 3D scenes. The user gives per-effect requests one at a time; the gardener water cannon was the first. The user's brief (original Korean wording), the rules that came out of their feedback and per-effect progress are in `Plan.md`.
- **Shapes**: big forms simple and readable from afar (a water stream, a leaf, a coin hit must be told apart at a glance); edges soft — the center stays crisp and the ends fade to transparent (no ink outline, no hard erosion cut).
- **Material told by motion**: water flows and splashes, leaves spin and scatter, metal sparks are short and fast.
- **Light only at points**: only the impact moment or the key shape of a skill is bright; never fill the screen with neon. Emission is multiplied by `EyeAdaptationInverse` so it reads the same under Stage1 auto exposure.
- **Bright scenes**: Stage1's start room is near-white, and white-only effects vanish there. Keep white for highlights and give the body a thin, slightly darker tinted rim (teal on the water cannon).
- **Master `M_DRFX_Soft`** (`DRFX/Materials`, translucent unlit After DOF, two-sided, Niagara sprites/ribbons/meshes): a gradient `ShapeTex` (G8) or `MaskTex` (R shape · G highlight, static switch `UseMaskTex`) cut with a *soft* threshold (`EdgeSoftness`) = transparent fading rim, plus a crisp core band (`CoreThreshold`/`CoreSoftness`); erosion from particle alpha (`ErodeFromAlpha`) or a dynamic parameter (`DynMask`); `Brightness` × EyeAdaptationInverse; optional noise and depth fade; `NearFadeStart/End` fades particles that come close to the camera (off when End ≤ Start). Instances `MI_DRFX_Soft_Water{Drop,Sheet,Burst,Mist,Ripple,Flash}`. Textures come from `Saved/DRFX/scripts/gen_water_tex.py` (local only): `T_DRFX_WaterDroplet` (RGB masks), `SplashBurst` (crown splash seen face-on), `SplashSheet` (velocity-aligned teardrop, head = up), `WaterFlow` (tiling; R/G stretched along U, B blobs), `MistSoft`, `RippleSoft`.

**Gardener water cannon** (2026-12-04; replaces the cone-mesh systems `WaterCannon_First/Third`, which are no longer referenced — `GA_WaterPump.WaterCannonEffect` and `ADRCharacter::WaterPumpEffectAsset` were removed from C++). Its tone request applies to this effect only, not to the common style (user, 2026-12-05): less blue area and emission; the form comes from translucent thickness, highlights and small droplets.
- `UDRWaterCannonVFXComponent` (`Combat/`, default subobject `WaterCannonVFX` on `ADRCharacter`) draws the stream every frame — 1P on the owner (`UDRWaterPump::StartBeamEffect`, aim = own camera ray) and 3P on everyone else (`ADRCharacter::OnRep_WaterPumpActive`, aim = replicated `WaterPumpBeamEndPoint`, interpolated). It ticks in `TG_PostUpdateWork` (after the camera / 1P arms move) and its Niagara components tick `ForceTickLast`, so parameters are used in the same frame.
- **Always straight**: the stream goes from the muzzle along the aim and stops at the first visible surface (`TraceVisual`: Camera channel with complex collision — map meshes have no simple collision — plus Visibility for hitboxes, nearer wins; a BlockingVolume counts only when no visible surface lies within 40 uu behind it — the lobby wardrobe mesh has no collision and is wrapped by a volume, so the stream used to pass through it and splash on the wall behind; start-penetrating hits are ignored; the pierce chip skips characters). Damage is still the straight, instant trace in `UDRWaterPump`. ★A far end that lagged behind the aim (the stream bent while turning) was tried on 2026-12-04 and removed — user: "bending is ugly". Don't add it back.★ The Niagara side still takes the stream as a Bezier (Beam modules, `SampleBezierSpline`); the C++ passes handles at 1/3 and 2/3 of the straight line.
- **`NS_DRFX_WaterCannon`** (attached at the muzzle): `Core` = DynamicBeam emitter in local space drawn as a **tube ribbon** (`Shape Tube`, 14 subdivisions). `M_DRFX_WaterStream` shades it with the real normals so it reads as a round water column: faint tinted body, denser teal rim (fresnel = thickness), a highlight line on the upper side from a fixed light (`LightDir`), a deeper tint on the underside (`DeepColor`), thin white lines flowing along the length that wrap around the tube (contour lines of `T_DRFX_WaterFlow`), soft outer edge, end erosion when `EndBreakup`; depth fade only 2 uu (`MI_DRFX_WaterStream`) — at 10 uu the stream blotched where it passed close to a surface (shooting a wardrobe from right in front of it). ★A camera-facing flat band with a faked cross-section was tried the same day and looked flat (user: "the water column looks flat") — keep the tube. The "bottle neck" that prompted the band was really the width step below, not the tube.★ Width = Lerp(`WidthStart`, `WidthEnd`, |Particles.Position| / `BeamLength`) — **not** `RibbonLinkOrder`, which is not uniform along beams and made a step after the first segment. `WidthEnd` grows with length (`FirstPersonWidth` 3.2→56, `ThirdPersonWidth` 16→50 at `FullWidthLength` 600), so the 1P stream keeps ~60 px on screen (the 1P muzzle socket is ~33 uu in front of the camera). `SprayFine` (velocity-aligned droplets), `Blobs` (round drops that fall), `Mist` and `EndDrops` (only while the end is in the air, × `EndBreakup`) spawn along the stream through `SampleBezierSpline` — ★its handles are absolute positions and the names are shuffled: `P1 - Start Point` = start, `P0 - Start Handle` = handle 1, `P3 - End Handle` = handle 2, `P2 - End Point` = end★ (the beam modules instead take tangents: control point = start + `Beam Start Tangent`, end + `Beam End Tangent`). The 1P view skips spray within `FirstPersonSprayNearCut` (70 uu) of the nozzle.
- **`NS_DRFX_WaterCannonImpact`** (world space, placed at the hit point with +X = surface normal, `TranslucentSortPriority 1` so it draws over the stream end): `Splat` (white water core, `T_DRFX_SplashSplat`, 30/s) + `Burst` (radial crown sprite, 20/s, 0.1–0.16 s) at the point, `SplashDrops` (340/s, whiter `MI_DRFX_Soft_WaterSplashDrop`) and `Spray` (320/s tiny fast drops, 80° cone) around `SplashAxis` (= normal + 0.8 × reflected direction), `SplashSheets` (56/s chunks), `Flash` (the only bright element), `ImpactMist`, `Ripple` (local-space engine Plane mesh rotated Pitch 90 = lies on the surface). Camera offsets keep the core sprites in front of the wall. Spawn rates × `ImpactRate` (0 while the stream ends in the air), sizes × `ImpactScale` (= distance / 400, min 0.3). Drops flying at the 1P camera fade out by `NearFadeStart/End` (a `M_DRFX_Soft` option, e.g. 25→80 uu) — without it a close wall filled the screen with giant drops.
- User parameter names are constants at the top of `DRWaterCannonVFXComponent.cpp` — change them together with the assets. `dr.WaterCannon.Debug 1` draws the stream (cyan), the aim line (yellow) and the impact normal (green).
- Right after an editor restart the first fire can show nothing for a few seconds while both systems compile (log `Compiling System … NS_DRFX_WaterCannon`); packaged builds are precompiled.

**Gardener seed bomb — hit targets** (2026-12-05, user: damaged targets get short sharp thorns / dirt shards and a small orange flash, healed targets get soft lime light gathering into the body and small sprouts / leaves rising — the effect differs by damage vs heal). The explosion itself (`NS_Explosion`, still toon) only lost its red: its two smoke blob emitters (`Fountain`, `Fountain001`, mesh `Untitled`) used `MI_DRFX_Fire_BlobSolid`, whose orange-red main / dark red edge showed as cracks while the blobs eroded; they now use `MI_DRFX_Seed_SmokeBlob` (same values, beige main `#D8CCAF`, grey-taupe edge `#9A907F`). The fire MI is unused now but kept.
- **Damage** — `NS_DRFX_SeedHitDamage` (`ADRSeedProjectile::DamageTargetEffect`, set on `BP_SeedProjectile`), world space, +X = body surface facing the blast: `Thorns` (9 velocity-aligned `T_DRFX_Thorn` spikes, dark olive-brown with a pale tip, 700–1100 uu/s with drag 9 so they jab out and stop, 0.13–0.22 s), `DirtShards` (10 spinning `T_DRFX_DirtShard` soil chunks with a lit top edge, gravity), `Dust` (3 faint puffs), `Flash` (small orange `T_DRFX_HitFlash`, 0.08–0.1 s, the only bright element, camera offset 25 so it draws in front of the body). It replaces the tier spark of the enemy hit cue — see Hit Feedback (`HitVFX`). The hit side comes from `HitOrigin` = the explosion point.
- **Heal** — `NS_DRFX_SeedHitHeal` (`HealTargetEffect`), attached to each healed ally's capsule by `MulticastExplodeAtLocation` (now sent after the damage/heal loop with the healed actors; `ApplyEffectToActor` collects them). `Motes` (local space: 18 thin lime streaks from a cylinder shell around the body flowing into its center), `BodyGlow` (local, from 0.22 s: one soft lime glow, camera offset 60 so it lies in front of the body — at the body center the opaque mesh hid it), `Sprouts` (world space, stay on the floor: 4 `T_DRFX_Sprout` sprites, pivot at the bottom, velocity-aligned with a tiny upward velocity = upright cylindrical billboard, grow with a small overshoot then fade), `Leaves` (6 spinning `T_DRFX_LeafSoft` rising from the feet). Body size comes in as User parameters computed in `ADRSeedProjectile::PlayHealTargetEffect` (names in `DRSeedHealVFX` at the top of `DRSeedProjectile.cpp`): `MoteRingRadius` (capsule radius + 70), `MoteHeight`, `GlowSize`, `FeetOffset` (to the visible floor: Camera-channel complex trace, because the movement floor is a BlockingVolume), `SproutRingRadius`, `SproutCount` (0 while not on the ground). The healed player's own 1P view only shows the sprouts — motes and glow fade by `NearFadeStart/End`.
- Materials `MI_DRFX_Soft_Seed{Thorn,Dirt,Dust,Flash,HealMote,HealGlow,Sprout,Leaf}` (`M_DRFX_Soft`), textures from `Saved/DRFX/scripts/gen_seed_tex.py`; materials and both systems are rebuilt by `build_seed_mats.txt` / `build_seed_hit.txt` there (remote-exec files; the system builder empties and refills the existing assets so the BP reference survives, never while PIE is running).
- Checked in lobby PIE: 1P throw at the tutorial dummy (direct hit and from the side), 2-player PIE (host throws, client healed — host view and the client's own 1P). Not checked: Stage1/Stage2 rooms, packaged build, the bellboy / vacuum / vending machine body sizes, many enemies at once.

**Vending machine coin impact** (2026-12-05, user: a small gold flash at the hit, a few thin angular metal sparks skidding along the surface that die out fast, the coin briefly bouncing off / tumbling down). The jackpot capsules have their own effects (next paragraph); the old `NS_Basic_3_Coin` is unused now but kept.
- `NS_DRFX_CoinImpact` (`BP_Coin.ImpactEffect`), +X = struck surface normal, no User parameters (the enemy hit cue spawns it too): `Flash` (local, 1 `T_DRFX_CoinGlint` 4-point star, 34–44 uu, 0.07–0.09 s, the only bright element; `CameraOffset` 40 — the bouncing coin starts 12 uu in front of the hit point and hid the flash at 15), `Sparks` (local, 7 velocity-aligned `T_DRFX_MetalSpark` thin diamonds, 650–1250 uu/s, drag 6.5, 0.09–0.16 s; a Ring/Disc lying on the surface + `From Point` velocity with `Origin Offset` (-1,0,0) = along the surface, lifted 18°), `Coin` (world, the projectile's own `coin` mesh at 0.2 with `MI_DRFX_SoftDebris_CoinGold/Mark` = the projectile's glTF factor values; out of the surface in a 45° cone 150–260 + world up 210 (second `AddVelocity`, Rotation Mode None), gravity −1200, `UpdateMeshOrientation` 2.2–3.6 rev/s, shrinks to 0 after 72 % of 0.55–0.7 s; no collision, so a floor hit can sink slightly at the very end).
- `M_DRFX_SoftDebris` (`DRFX/Materials`, opaque lit two-sided, Niagara mesh usage; BaseColor × particle color, Metallic, Roughness, EmissiveColor): the coin's own materials derive from the engine-plugin glTF `M_Default`, which lacks the Niagara-mesh usage flag (packaged builds would draw the default material). Spark MI is deep amber `#E07A10`, brightness 1.5, thin white core (CoreThreshold 0.7): the first light gold at 2.2 washed out to pale yellow lines in Stage1's white start room.
- Placement: `ADRProjectile::bImpactOnSurface` (set on `BP_Coin`). On the server's overlap the hit point and normal come from the movement sweep's contact (`SweepResult` when `bFromSweep`; otherwise a trace back along the flight path against the overlapped component); for map hits a visible surface (Camera channel complex, skipping BlockingVolumes and characters) within 40 uu in front of / behind that point wins. Then `MulticastSurfaceImpact` (Reliable) plays sound + effect on every machine; clients no longer play the impact in `Destroyed` (a coin that expires shows nothing). A live `ADREnemy` instead gets `DamageEffectParams.HitVFX` = the effect + `HitLocation` = the contact point, so the enemy hit cue draws it on each machine's visible mesh (see Hit Feedback) and the multicast only marks the hit.
- Assets are rebuilt by `Saved/DRFX/scripts/gen_coin_tex.py` (textures), `build_coin_mats.txt`, `build_coin_impact.txt` (empties and refills the system so `BP_Coin` keeps its reference; never while PIE is running).
- Checked: lobby PIE (wall, floor, tutorial dummy), Stage1 start-room wall, 2-player PIE (host's wall / dummy hits seen in the client window; a client's hit spawned at the same point in both worlds). Not checked: packaged build, Stage2, heavy fire with attack speed buffs or the size chip, other enemy bodies.

**Vending machine jackpot capsule impact** (2026-12-06, user: unlike the coin hit, the capsule's own fragments burst out; bronze = small fragments + a short flash only, silver = wider fragments + sparks once more, gold = a big gold flash + a short shockwave; opening speed, fragment count, flash size and duration grow by tier, but even gold ends quickly so the target is not hidden). `NS_DRFX_CapsuleImpact_Bronze/Silver/Gold` on `BP_Bronze/Silver/GoldCapsule` (`ImpactEffect` + `bImpactOnSurface`, same placement and enemy-cue path as the coin; the old `NS_Basic_3_Bronze/Silver/Gold` are unused but kept).
- Every tier: `ShellTop` / `ShellBottom` (world-space mesh particles of the projectile's own `capsule_<tier>` mesh at 0.2, oriented like the system, start 22 uu off the surface, fly apart ±Z at the tier's opening speed (170 / 270 / 390) + outward, tip open around their Y axis, shrink from half their life), `Shards` (`T_DRFX_ShellShard` curved shell pieces with a glossy convex edge, spreading **along the surface** — a Ring/Disc on the surface + `From Point` velocity whose origin sits behind the ring center, lift 40° / 30° / 25°, 5 / 9 / 14 pieces; a cone out of the surface sent big pieces straight at the 1P camera), `Flash` (the round `T_DRFX_HitFlash`, not the coin's 4-point star; 30 / 43 / 75 uu, 0.06 / 0.08 / 0.11 s, `CameraOffset` 70 so the opening halves don't hide it). Silver adds `Sparks` + `Sparks2` (spawn time 0.07 = the second burst); gold adds `Sparks` and `Shock` (`T_DRFX_ShockRing`, a thin hollow ring 33 → 115 uu in 0.15 s, translucent gold — the first white-cored version read as a thick white ring). Totals ≈ 0.3 / 0.45 / 0.5 s. Tier numbers are the `TIERS` table in `Saved/DRFX/scripts/build_capsule_impact.txt`.
- Halves = one capsule mesh drawn twice through `M_DRFX_SoftShellHalf` (masked lit two-sided, Niagara mesh usage): it clips by the mesh-space height `PreSkinnedPosition.Z` (the Niagara mesh vertex factory passes the raw mesh vertex as the pre-skinned position; vertex shader only → `VertexInterpolator`) against `ClipZ`, keeping `Z ≥ ClipZ` when the particle's dynamic parameter x = +1 and `Z ≤ ClipZ` when −1 (0 = whole mesh; the node default is 0). Material slots could not do it: the gold shell is one section. `MI_DRFX_ShellHalf_*` copy the capsule glTF values (base × factor, metallic, roughness, emissive = factor × `EmissiveStrength`). The bronze / silver meshes sit 600 / 300 mesh units off their origin, so the mesh renderer's `PivotOffset` (mesh space, added to the vertex and scaled with the particle) is minus the bounds center.
- Silver's shards / sparks / flash are a dark steel blue-grey (`#56728C` / `#46689E` / `#6A93C8`): the capsule's own mint silver washed out in Stage1's white start room. Assets: `gen_capsule_tex.py`, `build_capsule_mats.txt`, `build_capsule_impact.txt`.
- Testing a given tier in PIE without editing assets: the ability instance is `<PlayerState>.GA_VendingMachineBasicAttack_C_0` — set `MaxJackpotStacks` 1 and `BronzeCapsuleChance` / `SilverCapsuleChance` with `import_property_text` (1/0 bronze, 0/1 silver, 0/0 gold); the second shot is then that capsule. Checked: lobby PIE walls (all tiers), the tutorial dummy (gold, ~2 m), Stage1 start-room wall (silver, gold). Not checked: packaged build, Stage2, 2-player PIE (same code path as the coin), the twin-capsule chip, floor hits.

**Vending machine attack speed buff** (2026-12-06, user: the light around the port gets brighter step by step as stacks build and stays until the stacks are gone, visible in both 1P and 3P; the existing buff effect toned to the common style; effect speed rises with each stack up to 1.5× at max). All on `ADRCharacter` (`VFX|Buff`, `VFX|Buff|Port`; the port values are set only on `BP_VendingMachine`).
- **Stacks reach everyone**: GE stack counts go only to the owner (Mixed replication), so the server polls `UDRAbilitySystemLibrary::GetAttackSpeedBuffStacks` (own `Buff.VendingMachine.AttackSpeed` + `Buff.AttackSpeed.Shared`, stacks and stack limits summed) every 0.1 s while either tag is present (timer started in `AttackSpeedBuffTagChanged`) into replicated `AttackSpeedBuffStacks` / `AttackSpeedBuffMaxStacks`; `OnRep` → `ApplyAttackSpeedBuffLevel` (also from `RefreshTagDrivenVFX`). Step = (stacks − 1) / (max − 1).
- **Speed**: `SetCustomTimeDilation` on the body effect and the port glow = Lerp(1, `AttackSpeedBuffMaxPlayRate` 1.5, step) (checked: 0.31 vs 0.46 s particle age after 0.3 s).
- **Port glow** `NS_DRFX_AttackSpeedPort` (`Glow` = local pulsing `T_DRFX_Dot` sprite, `Motes` = world-space rising dots; User `PortGlowSize` / `PortGlowColor` (brightness in RGB) / `PortMoteRate`, names in `DRAttackSpeedPortVFX` in `DRCharacter.cpp`): 3P on `TestLeftHand` (OwnerNoSee), and for the locally controlled pawn a second one on the 1P mesh `CapsuleGun` + `AttackSpeedPortFirstPersonOffset` (0, 8.5, 14) at ×0.35 (OnlyOwnerSee) — the socket itself is above the screen, the offset puts it at the visible lower rim of the barrel ring.
- **Port light**: one `UPointLightComponent` per machine where that machine's view needs it — owner on the 1P socket + offset (8, radius 60: lights the ring only), others on the 3P port (2.5, radius 100). Indirect lighting 0 (Lumen bounce washed the whole room, and lingered 1–2 s after turning it off), `InverseExposureBlend` 1 (intensity ÷ exposure, like `EyeAdaptationInverse` — fixed candelas were several times stronger in Stage1 and burned the body yellow). Brightness and glow brightness rise geometrically with step (`GeometricLerp`, light from 10 % at 1 stack): linear steps jumped at 1 stack and then flattened under tonemapping.
- The barrel ring's yellow band (`VendingMachine_YellowLight`, `EmissiveStrength` 2) is already saturated on screen — tripling it changed nothing visible, so it is not touched.
- **Body effect** `NE_Buff`: shapes and motion unchanged; renderers now use `MI_DRFX_Soft_BuffChevron` / `MI_DRFX_Soft_BuffStreak` (`M_DRFX_Soft`, translucent gold, fading edges), chevrons 45–70 → 36–56. Assets: `Saved/DRFX/scripts/build_attackspeed_vfx.txt` (never while PIE is running).
- Testing: apply `GE_AttackSpeedBuff` (20 s, refreshed per application, limit 10) to the pawn's ASC from Python; for a 3P view summon a second `BP_VendingMachine` and set its `AttackSpeedBuffStacks` / `AttackSpeedBuffMaxStacks` with `import_property_text` + `call_on_next_tick(d, 'OnRep_AttackSpeedBuffStacks')`. Checked: lobby 1P/3P steps 1–10, Stage1 start room at max, 2-player PIE (client's own 1P light, host view of the client's 3P glow, a 4-stack shared buff on the gardener = body effect 1.17×). Not checked: packaged build, Stage2, the real E skill and the decay chip, wardrobe costumes on the port.

**Building Niagara from Python** (`UDRVFXEditorTools`, 2026-12-04 — Python itself cannot add modules or link inputs): `CreateEmptyNiagaraSystem`, `AddNiagaraModule(System, Emitter, Stage, Script, Index, Name)` (returns the node name; `Stage` = ParticleSpawn / ParticleUpdate / EmitterSpawn / EmitterUpdate / SystemSpawn / SystemUpdate), `ListNiagaraStack`, `DescribeNiagaraNodeInputs` (static switches with their enum options, each input's value / link / dynamic input / data interface), `SetNiagaraInputValue` (constants and static switches, enums by value or display name), `LinkNiagaraInput` (`User.X`, `Particles.X`, …), `SetNiagaraInputDynamic` (returns the dynamic input node; address its own inputs with that name), `SetNiagaraInputDataInterface` (+ `SetNiagaraCurveKeys`), `ResetNiagaraInput`, `AddNiagaraUserParameter`, `Add/RemoveNiagaraRenderer`, `SetNiagaraEmitterLocalSpaceByName`, `RenameNiagaraEmitter`. Pitfalls: bool and enum inputs are never rapid-iteration constants (the compile deletes them), so the tool writes the override pin; `SetDynamicInputForFunctionInput` links the dynamic input's **first** output pin, so multi-output scripts feed the wrong value (`VectorLength` gives its vector — use `VectorLengthSafe`); suggested node names are ignored (use the returned name); reading a Vector attribute into a Position input needs `ConvertVectorToPosition` (compile warning "defined as both position and vector"); ★vector values (inputs and user parameter defaults) are comma-separated `5,26` / `0,0,-980` — `X=5 Y=26` (the format `DescribeNiagaraNodeInputs` prints) is read as 0 and still returns true★; a random dynamic input in Particle Update re-rolls every frame — for a fixed per-particle value (spin rate) feed `Particles.MaterialRandom` through `ScaleAndBiasFloat` (its input is named `Float`); `SetNiagaraCurveKeys` takes the curve property `Curve`; building from the engine `OmnidirectionalBurst` template logs "호출 그래프의 입력 노드를 찾지 못했습니다" for every intermediate compile — only the final recompile counts; ★`ShapeLocation` Rotation Mode *Axis Angle*: `Rotation Axis` becomes the shape's normal (a ring with axis (1,0,0) lies in the YZ plane), not a rotation axis★; `UpdateMeshOrientation` (V3) `Rotation Rate` is in revolutions per second; Python has no `NiagaraDataInterfaceCurve` / `NiagaraMeshRendererProperties` classes — use `unreal.load_class(None, '/Script/Niagara.<Name>')`; the `FloatFromCurve` dynamic input's curve input is named `FloatCurve`; `DynamicMaterialParameters` inputs are `Index 0 Param 1`..`4` (index 0 is written by default); `AddVelocity` *From Point* in a **world-space** emitter uses `Velocity Origin` = (0,0,0) = the world origin — link it to `Engine.Owner.Position` and give `Origin Offset` in Local space; `InitialMeshOrientation` mode *System* = the system's rotation; the material node for the pre-skinned position is `MaterialExpressionPreSkinnedPosition` in Python. To check directions and speeds numerically: spawn the system in the editor world, `advance_simulation`, then `DumpNiagaraParticles(Component, Emitter, ["Position", "Velocity", …])` (CPU emitters; local-space emitters give local values; a system right after an editor restart has no instance until it compiles — `FinishShaderCompilation` and retry). Materials and the stream rebuild: `Saved/DRFX/scripts/build_soft_water.py`, `rebuild_stream_mat.py` (never while PIE is running).

### Toon VFX Style (DRFX)
New or reworked effects follow **Soft VFX Style** above; this section describes the existing toon effects.
Every gameplay VFX shares one stylized look (2026-11-20, reference: Far Far West): hard-edged graphic shapes, three flat color bands (core / main / dark edge), shapes that **erode** away instead of fading, ink-colored debris as accents. Assets live in `Content/Blueprints/VFX/DRFX/`; the 22 Niagara systems in use (`Basic_VFX`, `Blueprints/VFX`) only had renderer materials, curves, constants and a few emitters changed, so every BP/montage/C++ reference to them is untouched. Unreferenced demo systems (`NS_Basic_1..15`, `BasicHit*`, `NS_WaterBeam`, `Cannon`) were left as they were.

- **Masters**: `M_DRFX_Toon` (translucent unlit, sprites/ribbons/meshes) cuts a grayscale gradient shape texture (`ShapeTex`, 1 = core, 0 = edge) at an erosion threshold. Erosion = 1 − particle alpha (`ErodeFromAlpha`), or a Dynamic Material Parameter channel picked by `DynMask` (`ErodeFromDynamic`), so an emitter's existing *Scale Alpha* curve becomes the dissolve. Options: noise breakup, screen-space lobe shading for puffs (`SpriteShadeWeight`), fresnel shell (`FresnelWeight`, domes and the vacuum dash shell), `SwapUV` / U tapers for meshes, 2-band mesh shading, `SolidShape`; MIs override the blend mode to Masked for opaque debris. The HLSL guards `fwidth`/`ddx` with `RAYHITGROUPSHADER` because `r.RayTracing=True`. `M_DRFX_ToonDecal` is the same for ground decals, plus a pulsing fill disc. `M_DRFX_ToonLitSolid` (masked, lit) is for rock debris so the world lighting and the toy style post process shade them like props.
- **Global knobs**: `MPC_DRFX` — `EmissiveScale 0.1`, `CoreScale 0.45`, `EdgeAdd 0.035`, `Saturation 1.05`, plus (2026-11-26, user: "too cartoony, outlines too thick/dark" → then "one step weaker") `EdgeScale 0.25` (edge band width multiplier), `EdgeStrength 0.15` (0 = edge band takes the main color, 1 = full ink `EdgeColor`), `Softness 0.05` (band transitions; the silhouette softens only inward so sprite quads never show). All 1/1/0 + Saturation 1.3 = the original hard toon look. Tuned in Stage1 PIE (auto exposure inflated emissive so much that tan dust rendered white; at 0.25+ the colors washed out). Live A/B in PIE: `unreal.MaterialLibrary.set_scalar_parameter_value(world, mpc, name, v)`. Editing the MPC dirties both toon masters (MPC state id) — save them too.
- **Instances**: `MI_DRFX_<Element>_<Shape>`; palettes per element (water cyan, wind mint, dust beige, earth brown, ink, gold/silver/bronze/coin, buff yellow, taunt red, nature lime, electric yellow, poison lime + purple edge, corrupt purple, laser pink, enemy slash orange-red, claw pale green, warn red). New effects should reuse these, not additive soft glows. The wind blade keeps `Opacity 0.6` (earlier user request to keep it half transparent).
- **Textures** `T_DRFX_*` (puff, flame, star, burst, crack, spark, dot, ring, band, crescent, swoosh, drop, chunk, leaf, bolt, exclaim, chevron, crown, beam, hole, decal ring, noise): procedurally generated gradient shapes, G8 linear, sampler *Linear Grayscale*. Generator and all conversion scripts: `Saved/DRFX/scripts/` (local only, `Saved` is gitignored); before/after sheets: `Saved/DRFX/`.
- **Wiring that changed**: the electric field no longer shares the poison gas system — `BP_DRElectricField.FieldNiagaraSystem` = `NS_DRFX_ElectricField` (copy of `NS_Basic_9`); decal materials per hazard (`BP_PosionGas` → `MI_DRFX_Decal_Poison`, `BP_DRElectricField` → `_Electric`, `BP_DRGroundWarning` → `_Warn`); `BP_DRVacuumCleaner` DashVFXMesh → `MI_DRFX_Wind_Shell`. Mole `DustCloud_NE` (GPU, its size constants never reached the sprites) is disabled and replaced by `ToonDust` emitters from the engine `OmnidirectionalBurst` template. The dragonfly laser (a 10-unit dot flying at 2000/s) got a larger head and a `TrailDots` emitter (`Fountain` template) — the engine `LocationBasedRibbon` template only spawns from another emitter's location events.
- **Reverted to the original look** (2026-11-26, user request): the water source and cleanser part effects — `WaterSource/NE_drop_effects03` (used by both `BP_WaterSource` and `BP_Part`) and `WaterSource/NS_Basic_7` (`BP_WaterSource`) — are back to their pre-DRFX versions (soft additive glow beam/dome). Don't re-toon them; their `MI_DRFX_Water_*` instances stay for other effects.
- **Vacuum air shot / dash** (2026-11-26): `BP_VacuumAirProjectile.ImpactEffect` = `NS_DRFX_AirShotImpact` (copy of the vending machine coin impact `NS_Basic_3_Coin` with the wind MIs, bigger because the blade is ±75 wide; it plays on walls and enemies through `ADRProjectile::OnHit`). Dash: `ADRRobotVacuumCharacter` has two Niagara components on the capsule, switched by `UpdateDashTrailVFX` (from `RefreshTagDrivenVFX` and Tick while dashing) — `DashDustVFX` (`NS_DRFX_DashDust`, world space, behind the body at floor height, only while `IsMovingOnGround`) and `DashSpeedLinesVFX` (`NS_DRFX_DashSpeedLines`, local space, velocity-aligned `MI_DRFX_Wind_Streak` = thin tapered `T_DRFX_Streak` streaming front to back, OwnerNoSee because they pass the 1P camera). Dash impact: `MulticastPlayDashImpactSound` also spawns `DashImpactEffect` (`NS_DRFX_DashImpact`, a bigger copy of the death burst) one capsule radius in front, facing back. Assets are referenced only by C++ (DRFX/Systems is in `DirectoriesToAlwaysCook`). Dash speed comes from a buff, so testing needs forward input; the 3P look was checked with a CameraActor view target (the local 3P body itself stays hidden).
- **Stage2 mole boss** (2026-11-26): `Dig_NS` / `Burrow_NS` (the `DRAnimNotify_GroundNiagara` notifies in `AM_Mole_Dig_Ambush` / `AM_Mole_Dig_Hide_Anim`) were scaled to the boss body (capsule radius ≈ 320, body ≈ 420 wide): sizes and spread ×2.5, velocities ×1.6, hole decal ×2.2 — the notify `Scale` does not scale sprites. When the boss breaks a track rock, `ADRS2TrainObstacle::BreakByBoss` multicasts `BreakEffect` = `NS_DRFX_RockBreak` (a copy of the original `Dig_NS`: 34 chunks in `MI_DRFX_Stone_RockLit` (a grey copy of the toon lit rock MI — the obstacle material `Material_004` has an engine-plugin parent that would need the Niagara-mesh usage flag), 0.9-2.4× `Rock_Round_m_08`, thrown from the whole rock, bouncing on the floor then shrinking; big dust) at the mesh bounds bottom before the mesh is hidden; late joiners only see the rock gone. Obstacles are `bAlwaysRelevant` because their actor sits at the world origin.
- **Mole boss claw / burrow feel** (2026-11-26): `AM_Mole_BasicAttack` (strikes at 0.58 s right hand, 1.14 s left hand) has a `ClawTrail` track — six engine *Timed Niagara Effect* notifies (`NS_DRFX_MoleClawTrail`, world-space ribbon from a disabled-down copy of `NS_Basic_14`, `MI_DRFX_MoleClaw_Trail`) on `Finger_002/003/004_R|L` (the three claws; bone +Z runs along the claw) with `LocationOffset` Z 100 = claw tip — and a `ClawGlow` track of `UDRAnimNotifyState_LimbGlow` (Finger_003, BoneOffset Z 60, radius 150) that tints the claws red through the hit flash overlay (see Hit Feedback). Underground rumble: `UDRS2MoleBurrowStrike::BeginBurrowPhase` → `ADRS2MoleBoss::PlayBurrowRumble` (Unreliable multicast) shakes local cameras with `UDRRumbleCameraShake` for warning + erupt delay (1.2 s), full strength within 1500 of the erupt point, down to 0.35 at 6000 (`MoleBoss|Burrow|Rumble`).
- **Stage2 boss segment barriers** (2026-11-26): the six `BP_S2Barrier` walls (train phase, rear/forward of each boss segment) show a hologram while enabled instead of being invisible: `ADRS2Barrier::HoloMesh` (engine `Plane`, `M_DRFX_HoloBarrier` — additive unlit After DOF, emissive × `EyeAdaptationInverse`, one Custom HLSL node: cyan hex grid, rising scanlines, sweep band, edge frame, floor glow, red diagonal "no entry" band at 95 uu, red grid + ripples within `ProximityRadius` 350 of the camera). `FitHologramToPassage` (BeginPlay, every machine) sizes it to the passage with Camera-channel complex traces left/right/down/up, capped at `HoloMaxHeight` 750 above the floor; Custom Primitive Data 0/1 = width/height in uu, 2 = reveal (it draws in / out from the floor over `HoloFadeDuration` 0.6 s, actor ticks only while fading). The plane's UVs come in swapped/flipped (`SwapUV 1`, `FlipV 1` on the material). The barriers' `BlockBox` X extent was thinned 100 → 15 in the Stage2 map so players stop at the visible wall.
- **Water cannon**: replaced on 2026-12-04 — see **Soft VFX Style** above. The old cone-mesh systems `WaterCannon_First/Third`, `SM_DRFX_WaterBeamCone_1P/_3P` and `MI_DRFX_Water_BeamMesh/BeamOuter/RingLine` are no longer used by the water cannon (the 3P skeleton socket `TestRightHand` still sits at the nozzle tip — the new stream starts there).
- **Editor tools** (`UDRVFXEditorTools`; module-level authoring: see **Building Niagara from Python** above): `DescribeNiagaraSystemDetailed` (renderer/DI object paths, which module input each curve feeds), `SetNiagaraModuleConstants`, `SetNiagaraModulesEnabled`, `SetNiagaraCurveKeys`, `RecompileNiagaraSystem`, `Copy/AddNiagaraEmitter(Asset)`, `RemoveNiagaraEmitter`, `SetNiagaraEmitterGPU`, `FinishShaderCompilation`. Renderer properties are edited with `DRWardrobeEditorTools.import_property_text` (`Material`, `bOverrideMaterials` + `OverrideMaterials`, `Alignment`, `bIsEnabled`).
- **Preview pitfalls**: a SceneCapture in the editor world never shows Niagara — capture in Simulate (game world). Desired-age seeking skipped spawn-rate emitters (bellboy taunt looked empty) — play in real time. New MI permutations compile asynchronously and render nothing until done — run a warm-up pass, then `FinishShaderCompilation`. Judge colors in Stage1 PIE, not in a fixed-exposure studio.

### Hit Feedback (`UDRGameplayCue_EnemyHit`, `Source/DaeRune/*/Combat/`)
Every time an enemy takes damage, one gameplay cue gives the hit its feel (2026-11-20). Before this there was only a dog hit sound for every enemy: no hit stop, no gameplay camera shake, no hit flash.

- **Flow**: `UDREnemyAttributeSet::HandleIncomingDamage` executes `GameplayCue.Enemy.Damage` after all damage multipliers (and before the tutorial dummy's early return) with `UDRGameplayCue_EnemyHit::MakeCueParameters`: `Location`/`Normal` = approximate hit point (capsule face toward the attacker's eye; each machine snaps it onto its own mesh physics bodies), `NormalizedMagnitude` = hit tier (`EDRHitImpact` / 3), `RawMagnitude` = final damage, `Instigator` = attacker pawn. `GC_Enemy_Damage` is now a BP child of this class (its `Sound` = `SC_DogHit` stays the fallback).
- **On every machine**: per-enemy hit sound (`ADREnemy::HitSound`, empty = the cue's `Sound`), a hit spark per tier, and the enemy flash. **Only where `Instigator` is the local pawn**: hit stop + camera shake (`UDRHitFeedbackSubsystem`). Verified in 2-player PIE: the attacking client freezes and shakes, the host only sees the flash.
- **Tiers**: `UDRDamageGameplayAbility::HitImpact` (default Normal; `GA_WaterPump` and `GA_VendingMachineBasicAttack` coins Light, `GA_SeedCannon` and `GA_VacuumJetJump` Heavy; in code: enhanced air shot Heavy, jackpot capsules at least Normal and gold Heavy). It travels in `FDamageEffectParams` → `FDRGameplayEffectContext::HitImpact` (set only by `ApplyDamageEffect`, so DoT contexts are None). Per-tier values live in `GC_Enemy_Damage` (`Spark`, `FlashStrength`, `HitStopDuration`, `ShakeScale`): Normal 0.05 s / 1.0, Heavy 0.09 s / 2.0, Light and DoT none.
- **Own hit effect / blast side** (2026-12-05, seed bomb): `FDamageEffectParams::HitVFX` replaces the tier spark with the ability's own system, and `HitOrigin` + `bHasHitOrigin` picks the side facing that point (an explosion) instead of the attacker's eye — at the height of the visible mesh bounds center, horizontal only; a blast right under the body falls back to the attacker side. Both ride in `FDRGameplayEffectContext` **server-side only (not net-serialized)**; `HandleIncomingDamage` passes them to `MakeCueParameters`, which sends the system to clients as `FGameplayCueParameters::SourceObject` (an asset, resolved by path). Flash, hit stop, shake and sound still follow the tier. The capsule axis was not usable for blasts: the tutorial dummy's capsule is a sphere (radius = half height 112), so the axis height is the top of its head and the effect floated above it. `HitLocation` + `bHasHitLocation` (2026-12-05, vending machine coin) is the exact point a projectile touched (capsule / hitbox face): the cue's normal then runs from the capsule axis through that point, so each machine's `SnapToMesh` finds the visible body right under where the coin struck.
- **Hit stop** sets `GlobalAnimRateScale` 0 on the attacker's `FirstPersonMesh` and the victim's skeletal meshes, then restores the saved value. Not `CustomTimeDilation`: that also stops movement prediction and causes server corrections.
- **Camera shake** `UDRHitCameraShake` (rotation-only wave, one per frame, the strongest one). ★`UWaveOscillatorCameraShakePattern`'s constructor sets `RotationAmplitudeMultiplier = 0` (location-only by default) — without setting it to 1 the shake started and ended but never moved the camera.★ Shake instances are built by the C++ constructor (and reused from a pool), so changing the CDO from Python does not affect them.
- **Flash**: `M_HitFlashOverlay` (`Content/Blueprints/VFX/HitFlash/`, in `DirectoriesToAlwaysCook` because only C++ references it) is put on every native skeletal mesh of an `ADREnemy` in `PreRegisterAllComponents` (game worlds only). Never call `SetOverlayMaterial` on a registered mesh: packaged builds hide the mesh until the new PSO compiles (same issue as the Stage2 gate highlight). The flash is driven by Custom Primitive Data[0] (`HitFlash`, `UDRHitFeedbackSubsystem::HitFlashDataIndex`), decays as (1 − t)² over 0.12 s; CPD[1..10] are a second channel, *limb glow* (`UDRHitFeedbackSubsystem::PlayLimbGlow`, driven by `UDRAnimNotifyState_LimbGlow`): two world-space spheres around bones (strength A/B, radius A/B, centers A/B, updated every frame), colored by the material's `LimbGlowColor` / `LimbGlowOpacity` (0.28) / `LimbGlowBrightness`; translucent unlit After DOF (the toy style does not re-light it), emissive × `EyeAdaptationInverse` (without it Stage1's auto exposure bloomed the flash past the silhouette), `OverlayMaterialMaxDrawDistance` 6000.
- **Sparks** `NS_DRFX_HitSpark_Light` / `NS_DRFX_HitSpark` / `NS_DRFX_HitSpark_Heavy` (copies of `NS_Basic_3_Silver`, MIs `MI_DRFX_Hit_*`: white core, warm yellow, ink edge; Heavy also has the ring). Sized for first-person melee range: the capsule-impact sizes covered half the screen, and the velocity-aligned sparks take their size from `MakeFloatFromVector2d.Vector 2D` (not `RandomRangeVector2D`).
- **Hit sounds**: dog = `SC_DogHit`; armadillo (both BPs) and the tutorial dummy = `SC_ArmadilloHit` (the metal impact waves, `SA_Short`, volume 0.5, pitch 1.15). The bear, dragonfly and mole have no suitable source sound yet and still use `SC_DogHit`.
- **Console**: `dr.HitFeedback 0/1` (everything except the hit sound; also turns off the kill feedback below), `dr.HitFeedback.HitStopScale`, `dr.HitFeedback.ShakeScale`.
- **Editor pitfall**: do not rebuild a material graph while PIE is using it — `MaterialEditingLibrary.DeleteAllMaterialExpressions` hit `!IsRooted()` and crashed the editor. Add nodes outside PIE instead.

**Kill feedback** (2026-11-20; before this a dead enemy played its death animation and simply vanished after `LifeSpan`, and the water reward had no visual at all). Defaults are set in the `ADREnemy` constructor (`DRFX/Systems` is in `DirectoriesToAlwaysCook`); emptying a property removes only that part.
- **Death burst** `NS_DRFX_DeathBurst` (Heavy spark + ink chunks + ring) in `ADREnemy::MulticastHandleDeath_Implementation` (the armadillo and dragonfly overrides reach it through `Super`). It is pushed out of the body toward each machine's own camera by the mesh bounds' depth in that direction — at the body center (and even one capsule radius out) the opaque body hid the stars. A non-replicated flag makes it play once per machine.
- **Corpse poof**: `ADREnemy::LifeSpanExpired` (server) does not destroy right away: it sends `MulticastCorpsePoof` (dust `NS_DRFX_CorpseDust` + `UDRHitFeedbackSubsystem::PlayCorpseShrink`, visible skeletal meshes scale to 0 over `CorpsePoofDuration` 0.25 s, then hide) and calls `SetLifeSpan(CorpsePoofDuration)` for the real destroy. The server decides the moment because lifespans differ (the dragonfly re-arms its lifespan after it lands). `NS_DRFX_CorpseDust` is a copy of the death burst with only the dust left — a copy of the mole's `Dig_NS` with the other emitters removed rendered nothing.
- **Dying in the air** (2026-11-27): `ADRCharacterBase::MulticastHandleDeath` disables movement and capsule collision, so an enemy killed while launched / knocked back froze in mid-air. `ADREnemy::MulticastHandleDeath_Implementation` checks the movement mode *before* `Super` (not on ground, not `MOVE_None`, `GravityScale > 0`) and then keeps falling with its velocity (`MOVE_Falling`, capsule blocks only `WorldStatic` = the BlockingVolumes); `OnDeathFallLanded` stops it and turns the capsule off. The dragonfly (`ADRFlyingEnemy`, own fall + post-landing lifespan) sets `bFallWhenKilledInAir = false`; the mole boss is `MOVE_None` with gravity 0, so it is skipped. Corpses do not trigger wall stun (`OnHit` returns when `bDead`).
- **Water reward droplets**: `ADREnemy::GrantWaterToPlayers` collects the players that actually received water and sends `MulticastPlayWaterReward` (Reliable). Every machine flies `WaterRewardOrbCount` (4, bosses ×2) `NS_DRFX_WaterOrb` components (a copy of the dragonfly laser: head + world-space trail dots, moved by code) from the body to each recipient on a quadratic Bezier (smoothstep, 0.45–0.6 s, staggered). Your own droplets end in front of the camera at the HUD water gauge (bottom left; offsets in `GetWaterOrbTarget`) and play `DA_SoundData.WaterGainSound` once; other players' droplets end at their body with `NS_DRFX_WaterPop`.
- **Testing pitfall**: killing an enemy by applying a GE from editor Python runs every RPC inside it locally (the server's multicasts never reach clients), so client-side death effects look missing. Kill with real input (`Input.+key LeftMouseButton`) when checking clients.

### Lobby Waiting Room → Start Intro
`ADRLobbyGameMode::PowerOn` (host's Power On) moves the lobby WaitingRoom → Transitioning → FreeRoam: display characters are replaced by real pawns at the slots facing the waiting-room camera (= toward the lobby), `ClientSetRotation` sends that facing, `ClientStartCameraTransitionToCharacter` starts the intro, and FreeRoam follows after `LobbyIntroDuration + 0.3s`.

- **Intro** (`ADRPlayerController`, tunables `Lobby|Intro Camera` on `BP_DRPlayerController`): a local transient `ACameraActor` is the view target, flying from the waiting-room camera past the face, over the shoulder, to above the eye, then down into the 1P eye; the 3P body is hidden once it is below the frame, the view target switches to the pawn at the end and the 1P arms rise in. Move/Look/Jump/Interact/ability input is ignored and the HUD overlay is deferred until it ends (`IsPlayingStartIntro()`). The camera flight (`BeginIntroCamera` → `TickIntroCamera` → `FinishIntroCamera`, path in `IntroPath`) is shared with the stage start intro; the path shape values (`LobbyIntroOverheadClearance/FrontDistance`, arm raise) apply to both.
- **Never blend the view target to the pawn here**: while the pawn is the (pending) view target, owner-see rules apply — the 3P mesh (`OwnerNoSee`) vanishes and only the floating 1P arms (`OnlyOwnerSee`) show. Rotation is keyframed, not look-at every frame (that swung ~800°/s near the head).
- **Remote clients**: the server's possession pushes `ClientSetViewTarget(pawn)`, so `bClientSimulatingViewTarget` is on during the waiting room/intro; `OnRep_Controller → OnRep_Pawn` arrives before the pawn's `BeginPlay` (whose `UpdateMeshVisibility` would re-hide the 3P body), so the intro waits until the pawn has begun play.
- **PIE testing**: a UFunction called from editor Python runs every RPC locally (`GAllowActorScriptExecutionInEditor`) — trigger Power On via `DRWardrobeEditorTools.call_on_next_tick(pc, 'OnPowerOnButtonPressed')`; hold a key with `Input.+key W` / `Input.-key W`.

### Stage Start Intro (all players loaded → camera flies in → 1P)
Entering a stage (`ADRStageGameMode`), every client keeps input/HUD blocked and the loading screen up until **all** players have loaded, then each plays a camera flight from far in front of its own character into its 1P eye; the first phase and the stage BGM start only after that.

- **Flow**: client (`ADRPlayerController::TickStageIntro`, steps `EDRStageIntroStep`) waits for its pawn to have begun play → puts the intro camera at the start view (`StageIntroStartDistance` ahead + `StageIntroStartHeight`, offset 1/10 toward the side with fewer nearby players so the over-the-shoulder pass avoids them) → waits for render readiness (PSO precaching, packaged only, ≤ `StageIntroMaxRenderWaitTime`) → `ServerNotifyStageLoaded`. Server (`TryStartStageIntro`) waits until every PlayerController reported (max `StageIntroMaxWaitTime` 30s; late players get a solo intro) → GameState `EDRStageStartState::Intro`. Clients then `FinishLoadingScreen`, hold the start shot until the loading screen is fully gone (≥ `StageIntroHoldTime`), fly `StageIntroDuration` (3s), restore input/HUD and `ServerNotifyStageIntroFinished`. When all players that started together finished (or a fallback timer), the server sets `Started` → `ADRBGMActor` (Stage slot) plays and `StartPhase(0)` runs.
- **Remote clients get no `OnLevelEntered` after seamless travel** (engine calls `APlayerController::PostSeamlessTravel` only on the server; the PC class is the same so it is kept) — the step machine restarts by noticing `GetWorld()` changed. Before the GameState replicates, "is this a stage" is read from the map's World Settings GameMode (`IsStageWorld`), so `InitAbilityActorInfo` defers the HUD (`WBP_StageOverlay` closes the loading screen on Construct).
- The start-point trace uses the **Camera channel with complex collision** (stage meshes have no simple collision); object-type traces stopped at door/room trigger boxes. Don't hold off the flight with a fixed timer: the loading screen's minimum display (1.5s) + outro (0.5s) hid the first second of the approach in PIE, and a fixed server timer started BGM/phase before the intros ended.
- Edge cases: a late joiner (after the 30s wait, or PIE started directly in a stage with 2+ players) hears BGM that is already playing during its own intro.

### Sound Hookup (2026-12-03, `D:\Additional Sounds (26_11_27)`)
Cues follow the existing convention (`SC_SFX` class, volume 0.75, 3D = `SA_Short`); multi-wave cues are Random (without replacement), some with a small pitch Modulator. Cue graphs are built with `unreal.DRSoundEditorTools.set_sound_cue_waves(cue, waves, looping, pitch_var, volume_var)` (Python cannot touch cue nodes). Quiet sources were gained before import (BellBoy walk ×4.5, `Chip_Use` ×3, vacuum charge loops ×3, taunt tings peak-normalized); the processed waves are the imported assets.
- **BellBoy**: TP montage / anim `PlaySound` notifies on a `Sound` track (TP meshes tick for their owner, so the owner hears them too; FP montages have no sound notifies): suitcase = basic attack hit event (`AM_BB_BasicAttack_Left` 0.399, `_Right` 0.267), hat throw 0.31 (`AM_BB_ThrowCap`), taunt bell = the two `CapButton` presses in `BB_Taunt` (0.41 / 0.61, attached to `CapButton`, `SA_Medium`), walk 0.367 / 0.867 in all four `BB_Walk_*`. Hat wear: `TryEquipBellBoyHat` executes `GameplayCue.BellBoy.HatWear` (`GC_BellBoy_HatWear`) — not the Hat.Single/Double cue start, which also fires when a double hat drops to single.
- **Heal** (`PlayerHealSound`): `ADRCharacter` watches the Health attribute on every machine and plays at the body (`SA_Short`). Rises in the same frame as a MaxHealth change (chips, corruption, top-off) and rises from 0 (init / respawn) are not heals; evaluated next tick because the server's top-off arrives before the MaxHealth notify. Heals ≥ 10% max HP always play (0.3 s min gap); smaller ones only after 2 s without any heal, so 1 s regen ticks play once when regen starts (`Sound|Heal` on the character).
- **Cleanser site damage**: `GameplayCue.Cleanser.Damage` now fires on every hit (it used to need the elite debuff), throttled on the server by `ADRCleanserSite::DamageSoundMinInterval` (0.3 s); `SC_CleanserDamage` overrides attenuation (inner 450 ≈ site radius, falloff 1050 → silent 15 m from the center) and allows 2 instances.
- **Vacuum dash**: `bIsDashChargeFull` (set by `UDRVacuumDash::TickCharge` at max gauge, cleared with `SetDashCharging(false)`) swaps `DashChargingSound` for the looping `DashFullChargeSound` until release. Change both flags before updating the sound once, or the charging loop blips on release.
- **Water source**: `ADRWaterSource::LoopAudioComponent` plays `WaterSourceLoopSound` while `bIsAvailable` (fades out when used, back in when recharged); `SC_WaterSourceLoop` attenuation inner 150 / falloff 1100 (clear within ~4 m, gone past ~12 m).
- **Python pitfall**: `get_editor_property('struct')` returns a reference into the object — editing a struct read from `SA_Short` changed the shared asset. Copy values into the target's own struct instead.

## Important Implementation Details

### Stage Lighting and Graphics Quality
Stage1 and Stage2 have no light actors: they are lit only by emissive materials through Lumen GI. The engine's `BaseScalability.ini` turns Lumen GI off at GI quality 0-1 (graphics quality Low/Medium), which made everything except emissives black. `Config/DefaultScalability.ini` keeps Lumen GI on at those levels with the engine's GI quality 2 (High) Lumen values, except the screen probe gather at Low/Medium/High uses Epic's `DownsampleFactor 16` and `StochasticInterpolation 0`: the High values (1/32 probes, stochastic interpolation) made the emissive-only GI sparkle every frame while moving (+0.18 ms at 720p).

**Map material gloss (2026-11-26)**: the map materials are glTF Interchange instances of `MI_Default_Opaque_DS` (`RoughnessFactor` / `MetallicFactor`). The near-mirror ones (Stage1 blue pipes `Material_012` roughness 0.08, floor, Stage2 floors / metal / walls 0.12-0.3 with metallic up to 0.63) showed realistic Lumen reflections of the emissive strips, which clashed with the toy style. They are now matte plastic: roughness 0.6, metallic 0 (Stage2 `stage2_gold_M` keeps metallic 0.35, roughness 0.5). New map materials should follow the same rule. Reimporting the source glTF resets these values. Lobby and Tutorial materials were left as they were.

### BGM Virtualization
BGM sound cues (`DA_SoundData` BGM fields) must use Virtualization Mode **Play When Silent**. With the default (Restart), music/master volume 0 makes the engine stop the inaudible sound: looping tracks restart from the beginning when the volume comes back, and stage playlist tracks (not looping) count as finished, so `ADRBGMActor` moves on to the next track — for everyone when the host does it. `UDRSoundDataAsset::IsDataValid` warns about BGM entries without it.

### Container Health System
Players have 4 health containers (100 HP each by default):

**Damage Handling**:
- Damage current container first
- If damage > 10% of current container health, overflow to next container
- Corruption state bypasses containers, damages health directly with 1.5x elite modifier

**Corruption**:
- Triggered when water depletes completely
- Affects damage taken, team visibility, communication
- Can be purified via excess healing

### Wall Stun Mechanic (Enemies)
Enemies can be stunned by knockback into walls:

**Requirements**:
- Velocity >= `MinSpeedForStun` (typically from knockback abilities)
- Hit actor tagged "Wall" or similar
- Not currently stun-immune

**Execution**: `ADREnemy::OnHit()` callback applies stun GE via ASC

### Enemy Projectile Hit Detection
Player projectiles (`ADRProjectile`: vacuum air shot, etc.) hit enemies only through **overlap**, and an overlap needs `GenerateOverlapEvents` on **both** components. `ADRCharacterBase` sets the mesh to overlap `Projectile` but turns its overlap events off, so every enemy needs one of: `Hitbox`-tagged shapes (dogs, tutorial dummy — `ADREnemy::SetupHitboxComponents`), a capsule that blocks `Projectile` with overlap events on (armadillo, dragonfly, bear BPs), or mesh overlap events on. The Stage2 mole boss (`ADRS2MoleBoss`) has its capsule ignoring projectiles (radius ≈320, half buried), so its constructor turns mesh overlap events on — before 2026-11-26 air shots went straight through it. Check this when adding an enemy.

Wall checks for area effects (seed cannon explosion line of sight, mole slash wave) use `UDRAbilitySystemLibrary::LineTraceWorldGeometry`: a `WorldStatic` channel trace that only blocks on `WorldStatic` objects that block that channel (`BlockingVolume`s). Stage2's room triggers (`BP_Room*Trigger`, teleport gate `TriggerBox`) are room-sized `WorldStatic` boxes that ignore the channel; until 2026-11-26 the trace was an object-type query, which hit them, so every seed cannon target inside a Stage2 room counted as behind a wall (Stage1 worked).

### Enemy Facing (AI focus → `ADREnemy::Tick`)
Enemies turn only on the server: `ADREnemy::Tick` moves the actor yaw toward the AI ControlRotation (`RotationInterpSpeed` proportional step, capped at `MaxTurnRate` deg/s = 720 so a 180° turn is not a one-frame snap). They do not turn at all while stunned. ControlRotation follows the AI focus priorities: Gameplay (taunt, first attacker, the DragonFly/Mole services, BT tasks) > Move (path following while moving) > Default.

- **Default focus = combat target**: every tick `ADRAIController::UpdateCombatFacingFocus` (from `UpdateControlRotation`) puts BB `TargetToFollow` (or Phase3 `TargetCleanserSite` when there is none) in the Default slot. It clears the slot while `ADREnemy::ShouldFaceCombatTarget()` is false: dead, stunned, or an `Abilities.Attack/Skill1/Skill2` ability active. The attack direction is fixed when the attack starts, so side-stepping still dodges. Before 2026-11-20 nothing was focused once the target was inside the "Get Close" MoveTo radius (`BTT_Attack_*` call `SetFocus` and `ClearFocus` in the same frame, and the attack montages have no motion-warping window), so a dog with the player at its back kept biting forward.
- **Turn before attacking**: `UDRBTTask_FaceTarget` ("Face Target (DR)", Precision 30°, MaxDuration 1s) sits between "Get Close" and the melee attack task in the player and site branches of `BT_EnemyBehaviorTree_Dog/Armadillo/Armadillo_Phase1/Phase3_Common/Phase3_Elite`. On timeout it fails, so the tree picks again instead of attacking the air. New melee BTs need it too. Insert it with `unreal.DRBehaviorTreeEditorTools.insert_task_before` (Python cannot create BT graph nodes).
- The mole boss (`RotationInterpSpeed` 4, Gameplay focus from its service) and dragonflies behave as before. `BTT_RotateToFaceTarget` is an old broken BP that calls removed C++ functions and is used by no BT.

### Character Class System
Two separate class enums (both in `AbilitySystem/Data/CharacterClassInfo.h`):

- **Players** use `EPlayerCharacterClass` (Gardener, VendingMachine), initialized via `UDRAbilitySystemLibrary::InitializePlayerDefaultAttributes()` with player class info data
- **Enemies** use `ECharacterClass` (Elementalist, Warrior, Ranger, Bear, PartEnemy) with the `UCharacterClassInfo` data asset

**Per-Class Data**:
- Primary Attributes GE (MaxHealth, MaxWater, MoveSpeed)
- Vital Attributes GE (initializes Health/Water)
- StartupAbilities array

**Initialization Flow**: `UDRAbilitySystemLibrary::InitializeDefaultAttributes()` (enemies) / `InitializePlayerDefaultAttributes()` (players) → Lookup class info → Apply GEs → Grant abilities

### Input System
Enhanced Input System with GAS integration:

**Binding Pattern**:
1. `UDRInputConfig` data asset maps InputTags to InputActions
2. PlayerController binds actions to Started/Triggered/Completed events
3. Events call `ASC::AbilityInputTagPressed/Held/Released()`
4. ASC iterates ability specs, activates matching abilities

**Important**: Input tags must match `StartupInputTag` on ability classes.

## Common Development Patterns

### Adding a New Ability
1. Create ability class inheriting from `UDRGameplayAbility` or subclass
2. Set `StartupInputTag` to match input config (e.g., `InputTag.Q`)
3. Set `WaterCost` if applicable
4. Override `ActivateAbility()` for ability logic
5. Add to character class info's StartupAbilities or CommonAbilities array
6. Create GE for damage/healing if needed with appropriate tags

### Adding a New Phase
1. Create class inheriting from `UDRPhaseBase`
2. Override `OnPhaseStart()` for initialization logic
3. Override `OnPhaseEnd()` for cleanup
4. Implement enemy spawning using `SpawnedEnemies` tracking array
5. Bind to enemy death delegate for progress tracking
6. Add to `PhaseClasses` array in `BP_DRStageGameMode`
7. Add objective data to `DT_PhaseObjective` DataTable

### Adding Status Effect UI
1. Create delegate in `UOverlayWidgetController` for new effect
2. Bind to ASC's `OnGameplayEffectAppliedDelegateToSelf` in `BindCallbacksToDependencies()`
3. Filter by effect tag in callback
4. Broadcast to widget with effect data (duration, stacks, etc.)
5. Widget Blueprint implements visual representation

### Creating New Attribute
1. Add `FGameplayAttributeData` property to appropriate AttributeSet
2. Use `ATTRIBUTE_ACCESSORS` macro for getters/setters
3. Add to `GetLifetimeReplicatedProps()` with `DOREPLIFETIME_CONDITION_NOTIFY`
4. Handle in `PreAttributeChange()` for clamping
5. Handle in `PostGameplayEffectExecute()` for side effects
6. Create gameplay tag in `FDRGameplayTags`
7. Add to `TagsToAttributes` map if needed for dynamic lookup

## Code Location Reference

### Core Systems
- Game Mode/State: `Source/DaeRune/Public/Game/`
- Phase System: `Source/DaeRune/Public/Phase/`
- Characters: `Source/DaeRune/Public/Character/`
- Player/AI Controllers: `Source/DaeRune/Public/Player/`, `Source/DaeRune/Public/AI/`

### GAS
- Abilities: `Source/DaeRune/Public/AbilitySystem/Abilities/`
- Attribute Sets: `Source/DaeRune/Public/AbilitySystem/`
- Execution Calcs: `Source/DaeRune/Public/AbilitySystem/ExecCalc/`
- Gameplay Tags: `Source/DaeRune/Public/DRGameplayTags.h`

### UI
- HUD: `Source/DaeRune/Public/UI/HUD/`
- Widget Controllers: `Source/DaeRune/Public/UI/WidgetController/`
- Widgets (Blueprint): `Content/Blueprints/UI/`

### Editor Tools
- Editor-only module `DaeRuneEditor`: `Source/DaeRuneEditor/` (WBP generators incl. `UDRInteractionPromptEditorTools`, texture/VFX tools, `UDRBlueprintMaintenanceTools` for BP graph cleanup and unlinked pin defaults, `UDRBehaviorTreeEditorTools` for inserting BT task nodes — called from editor Python)
- Console cheats (`DR*` commands): `UDRCheatManager` (`Source/DaeRune/Public/Player/DRCheatManager.h`), development builds only

### Actors
- CleanserSite: `Source/DaeRune/Public/Actor/DRCleanserSite.h`
- CleanserPart: `Source/DaeRune/Public/Actor/DRCleanserPart.h`

### Blueprints
- Game Mode: `Content/Blueprints/Game/BP_DRStageGameMode.uasset`
- Characters: `Content/Blueprints/Character/`
- Abilities: `Content/Blueprints/AbilitySystem/`
- UI: `Content/Blueprints/UI/`
- Phases: `Content/Blueprints/Phase/`

## Critical Files
- `DRGameplayTags.h/.cpp` - Gameplay tag definitions, modify for new tags
- `DRAbilitySystemLibrary.h/.cpp` - Static helper functions for GAS
- `DRStageGameMode.h/.cpp` - Phase orchestration, game flow
- `DRStageGameState.h/.cpp` - Replicated game state, objective tracking
- `OverlayWidgetController.h/.cpp` - UI data binding hub
- `DRAttributeSet.h/.cpp` - Base attribute logic, debuff system
- `DRCharacterBase.h/.cpp` - Character foundation, debuff visuals

## Plugin Dependencies
- **GameplayAbilities** - Core GAS framework (required)
- **MultiplayerSessions** - Custom multiplayer plugin for session management
- **OnlineSubsystemSteam** - Steam integration (enabled but may not be fully configured)
- **MotionWarping** - Character animation warping
- **EnhancedInput** - Modern input system
- **Niagara** - VFX system for debuffs and effects

## Debugging Tips

### Phase Issues
Check `ADRStageGameMode::TransitionToNextPhase()` logs, verify phase completion conditions in respective phase classes

### Ability Not Activating
1. Verify InputTag matches in InputConfig and Ability class
2. Check ASC initialization (client vs server timing)
3. Verify water cost with `CheckCost()` override
4. Check ability tags not blocked by active effects

### Replication Issues
1. Ensure property has `UPROPERTY(Replicated)` or `ReplicatedUsing`
2. Verify `GetLifetimeReplicatedProps()` includes property
3. Check server authority before modifying (use `HasAuthority()`)
4. Use `ROLE_Authority` checks in multicast RPCs

### Cleanser Site Not Responding
1. Verify actor has "CleanserSite" tag
2. Check phase index and site state
3. Verify health attribute initialization in Phase 3 (ASC itself is created in the constructor)
4. Check interaction box overlap events

### Widget Not Updating
1. Verify widget controller binding in HUD
2. Check delegate broadcasting in widget controller
3. Verify RepNotify functions calling delegates
4. Check GameState replication of phase data

## Development Branch Structure
- `main` - Main development branch
- Feature branches like `feat/PlayExpo` (current) are branched off `main`

Use descriptive branch names like `feat/`, `fix/`, `refactor/` for clear intent.
