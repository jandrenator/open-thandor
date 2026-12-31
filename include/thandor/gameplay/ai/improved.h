/*
 * Open Thandor
 * File: include/thandor/gameplay/ai/improved.h
 * Improved AI for the Thandor remake (not part of the original game).
 */

#ifndef THANDOR_GAMEPLAY_AI_IMPROVED_H
#define THANDOR_GAMEPLAY_AI_IMPROVED_H

#include <stdint.h>
#include <thandor/gameplay/ai/types.h>
#include <thandor/gameplay/army/types.h>

/* Three independent switches, read from ki.ini (next to thandor.ini; see AiImproved_LoadSettings) at the start of
   every session. A networked session always runs the original AI with none of them: every client computes the AI
   itself, and a setting that differs between clients would desynchronise the game.

   1. AI level (ki.ini "stufe", 0..9):
        0, 1  original AI. The mission page's "Einstellung der Computergegner" slider (80..120 % AI extraction) is
              the original's only difficulty; 0 and 1 run the same code, 1 with a 20 minute grace period.
        2..5  improved AI: easy, normal, hard, very hard (4 and up: a second headquarters and a second power plant
              in reserve; 5 and up: at least one heavy factory)
        6     extreme (as 5 with alarm radius 26 and 30 % more armour against the player)
        7     hell (twice the armour against the player, attack groups from 12 units, no unit
              limit but the 64 the AI can track)
        8     inferno (Hell's limits doubled, the research up to stage I given at the start)
        9     apocalypse (all research given, no tower limit, endless Energy, never a grace period, no bonus for
              the player's mines)
        v18n: the extraction of levels 1..9 is ki.ini "foerderung" (x1.25 .. x12, AiImproved_ScaleAiExtraction).
   2. AI repairs (ki.ini "reparaturen", default on): fixes of original AI faults that stall the AI (units that never
      attack again, attack groups sent without a route after a rally move, units that keep shooting walls or
      unreachable targets, the pioneer vehicle that waits forever, mines in a foreign base, a purchase dearer than
      the storage that blocks all others, no factory or power plant rebuilt under lasting fire, two reading faults of
      the original). They apply to every AI faction of a single player
      session, also with the original AI (levels 0 and 1).
   3. Grace period (ki.ini "schonfrist_minuten"): for this many minutes of game time the AI sends no attack groups
      against human players and its units leave the players' buildings alone; its defence stays active. What the
      player puts up inside the AI's own base is the exception and may be attacked throughout. It ends early for an
      AI faction once a human player hits one of its buildings, brings an armed unit into its base, or puts up a
      building there (taking the deposit the faction was going to mine).
      -1 (default) = by level: 0 for level 0, 20 for level 1, 60 for levels 2 to 4, 30 for 5 and 6, 10 for 7, 5 for 8; levels 9 and 10 never have one (the
      user's plan of 05.11.2026: the harder the level, the sooner the AI comes; before, it grew with the level up to
      120 minutes).
      A savegame without the improved AI's state (the original game's) counts its time from the game's own step
      counter, so a game saved at the start of a mission still gets the full grace period.

   Environment variables override ki.ini (for the test tools): OPEN_THANDOR_AI_LEVEL, OPEN_THANDOR_AI_REPAIRS (0/1),
   OPEN_THANDOR_AI_GRACE_MINUTES, OPEN_THANDOR_AI_LOG (0/1). With level 0 and repairs off the original AI runs bit for
   bit (determinism tests). */
inline constexpr int AI_IMPROVED_LEVEL_ORIGINAL = 0;
inline constexpr int AI_IMPROVED_LEVEL_ORIGINAL_HARD = 1;
inline constexpr int AI_IMPROVED_LEVEL_FIRST_IMPROVED = 2;
inline constexpr int AI_IMPROVED_LEVEL_HELL = 7;
/* from here on the AI uses every producer each round and every deposit it can reach (Jan, 29.12.2026: level 5 too weak) */
inline constexpr int AI_IMPROVED_LEVEL_FULL_ECONOMY = 5;
/* placing the buildings (kept places, doors, the search in steps, the last resort) works the same on every improved
   level: below 5 a faction in a narrow base stood without its light factory all game (Massiver Angriff, faction 4) */
inline constexpr int AI_IMPROVED_LEVEL_FULL_PLACING = AI_IMPROVED_LEVEL_FIRST_IMPROVED;
/* the second mine and pump early (from three minutes on, the pioneer again after one) */
inline constexpr int AI_IMPROVED_LEVEL_EARLY_DEPOSITS = 3;
inline constexpr int AI_IMPROVED_LEVEL_INFERNO = 8;
inline constexpr int AI_IMPROVED_LEVEL_APOCALYPSE = 9;
inline constexpr int AI_IMPROVED_LEVEL_TWILIGHT = 10; /* "Ragnaroek" */
inline constexpr int AI_IMPROVED_LEVEL_MAXIMUM = 10;

/* Per-faction AI behaviour doctrine (active from level 2 to 10; independent of difficulty level). */
enum AiBehaviour : int {
  AI_BEHAVIOUR_BALANCED = 0,
  AI_BEHAVIOUR_SUPPLY_HUNTER,
  AI_BEHAVIOUR_FORTRESS,
  AI_BEHAVIOUR_BLITZKRIEG,
  AI_BEHAVIOUR_ECONOMY_TECH,
  AI_BEHAVIOUR_AIR_LORD,
  AI_BEHAVIOUR_SIEGE,
  AI_BEHAVIOUR_TANK_SPEC,
  AI_BEHAVIOUR_WALKER_SPEC,
  AI_BEHAVIOUR_GLIDER_SPEC,
  AI_BEHAVIOUR_RANDOM,
  AI_BEHAVIOUR_COUNT
};

/* Configured default behaviour for faction colour 1..8 (Ares..Golrathen) from thandor.ini [ki]. */
AiBehaviour AiImproved_ConfiguredBehaviourForColor(int colorIndex);
/* Session behaviour override set on the "Partei auswaehlen" screen for faction slot 1..7 (-1 clears all overrides). */
void AiImproved_ClearFrontendBehaviours();
void AiImproved_SetFrontendBehaviour(int factionSlot, AiBehaviour behaviour);
AiBehaviour AiImproved_GetFrontendBehaviour(int factionSlot, int colorIndex);
/* Effective resolved behaviour for faction 1..7 in the active session (never returns RANDOM; BALANCED below level 2). */
AiBehaviour AiImproved_FactionBehaviour(FactionRuntimeIndex factionIndex);
/* Level 8..10 weapon/unit/tower tier filter: true when assetId is allowed at the current AI level. */
bool AiImproved_AssetAllowedForLevel(uint32_t assetId);
/* Behaviour-specific unit score multiplier in percent (100 = neutral, >100 preferred, <100 deprioritized). */
int AiImproved_BehaviourUnitScorePercent(FactionRuntimeIndex factionIndex, uint32_t assetId, int chassisClass);
/* Target count of Xenite silos (tritium=false) or Tritium tanks (tritium=true) for level >= 2:
   min(level * extractorCount, 20), 0 below level 2. */
uint32_t AiImproved_StorageTargetCount(bool tritium);
/* Level- and behaviour-adjusted attack pause between completed attack sequences (in ticks). */
uint32_t AiImproved_AttackPauseTicksForFaction(FactionRuntimeIndex factionIndex);
/* Behaviour-adjusted aircraft & laser-coil quota for a specific faction. */
uint32_t AiImproved_AirAndCoilQuotaForFaction(FactionRuntimeIndex factionIndex, bool aircraft);
/* True when the behaviour allows building the airport even before a heavy factory. */
bool AiImproved_BehaviourEarlyAirport(FactionRuntimeIndex factionIndex);

/* ArmyRuntimeSlot.aiUnitFlags bit of the improved AI: the unit is retreating to the base to repair. The original
   uses only bit 0 (AI_UNIT_STATE94_GROUP_ASSIGNED). */
inline constexpr uint32_t AI_IMPROVED_UNIT_FLAG_RETREATING = 0x2;

/* Retreat below 40 % of the hierarchy condition, rejoin the attack groups from 75 %. */
inline constexpr int AI_IMPROVED_RETREAT_CONDITION_Q12 = 0x666;  /* 0.40 */
inline constexpr int AI_IMPROVED_REJOIN_CONDITION_Q12 = 0xC00;   /* 0.75 */

/* ---- settings and session ---- */

/* Reads ki.ini (current directory, then the executable directory) and the environment overrides. Called at every
   session start; writes a commented ki.ini with the defaults when none exists. */
void AiImproved_LoadSettings();

/* Session hooks: a new level (state reset) or a loaded savegame (the persistent state comes from the save). Both
   are called once the world is built, before the first simulation step. */
void AiImproved_OnSessionStart(bool loadedFromSave);

/* Once per simulation step (InGameTick_RunSimulationStep): advances the AI game clock by the step's ticks. */
void AiImproved_OnSimulationStep(uint32_t stepTicks);

/* A new army was created in this slot (ArmyRuntime_CreateInstanceFromAsset): forget what the slot's previous
   unit left in the improved AI's unit memory. */
void AiImproved_OnArmyCreated(ArmyRuntimeSlot *armyRuntime);

/* A hostile shot hit targetModelRuntime (ShotRuntime_ApplyArmyHitRelationAndNotifications, pair already hostile,
   after the alarm anchor moved to the hit): a human hit on a building of an AI faction ends that faction's grace
   period; for the improved AI a shooter firing from at least 6 world units becomes the anchor's response point. */
void AiImproved_OnHostileHit(ModelRuntimeSlot *targetModelRuntime,ArmyRuntimeSlot *shooterArmy);

/* Improved AI: where the defenders of an alarm drive (AiUnitCommand_AssignFactionAnchorPoint) instead of the
   anchor: the position of a shooter that hit from afar during the last 30 s. False when there is none. */
bool AiImproved_ResponsePoint(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY);

/* Alarm response radius (AiUnitBehavior_ScoreFactionAnchorPoint): the knowledge data's 8 world units for the
   original AI, 12 / 16 / 20 / 24 / 26 / 28 for levels 2..7. */
uint32_t AiImproved_AnchorResponseBiasQ12(uint32_t originalBiasQ12);

int AiImproved_Level();
void AiImproved_SetLevel(int level);
/* The improved AI (level 2 and up) runs. */
bool AiImproved_IsActive();
/* The AI repairs run (single player). */
bool AiImproved_RepairsActive();
/* the part of the repairs the base stands on; also with the improved AI alone */
bool AiImproved_BaseRepairsActive();
/* Making way in narrow places runs (ki.ini "ausweichen", single player): a standing vehicle of the own or an
   allied faction steps aside for a unit that runs into it. See gameplay/army/evade.h. */
bool AiImproved_EvasionActive();
/* v17s (ki.ini "ausweichen_verbuendete"): units of mutually friendly factions make way for each other like own
   ones (the yielding of the improved pathing, world/pathing/improved/yield.cpp, knows only the own faction).
   Single-player only, never with "Original Thandor". */
bool AiImproved_AllyYieldActive();
/* v17t: the own pathing (gameplay/army/lines.h), ki.ini "linien", "hintereinander", "nicht_wegschieben",
   "zuruecksetzen"; single player only, never with "Original Thandor", every level (as the evasion) */
bool AiImproved_LinesActive();
bool AiImproved_SingleFileActive();
bool AiImproved_NoPushActive();
bool AiImproved_ReverseActive();
/* Taken over from Open Thandor Rust (ki.ini / wegfindung.ini "kolonne", default on): vehicles sent by one march order
   (goals within 12 fields of each other, driving the same way) are one column: they are never oncoming traffic for
   each other in a narrow section, the one behind waits instead of side-stepping, and a re-plan does not at once go
   round a member of the own column (Lines_SameMarch). Single player only, never with "Original Thandor". */
bool AiImproved_ColumnActive();
/* Taken over from Open Thandor Rust (gefecht.ini "buendnis_halten", default on): a hit on an allied party (relation
   state 8 and up) never starts a war; with any other party only when the shooter was ordered to attack that party, not
   from a stray shot (ShotRuntime_ApplyArmyHitRelationAndNotifications). Single player only, never with "Original
   Thandor". */
bool AiImproved_KeepAllianceActive();
/* diplomatie.ini: the switch of one DiplomacyPart (gameplay/ai/diplomacy.h) in the order ki_diplomatie,
   kapitulation, verrat, verbuendete_helfen, rohstoffe_schenken, diplomatie_filme. Single player and AI level 1 on, never with "Original
   Thandor". */
bool AiImproved_DiplomacyPartActive(int part);
/* Taken over from Open Thandor Rust (spielhilfen.ini "punkte_fenster", default on): the faction points (key O) stand in
   a small window like the objective, the faction colours lightened towards white and the text with a dark outline,
   so that dark colours stay readable (hud.cpp, objective_overlay.cpp). Also in network games (display only), never
   with "Original Thandor". */
bool AiImproved_ScoreWindowActive();
/* Taken over from Open Thandor Rust (spielhilfen.ini "maus_im_fenster", default on): in a windowed battle the pointer
   stays inside the game window while it has the focus, so edge scrolling works on every edge even with a second monitor
   beside it; free in the game menu and its windows, while paused, at the end movie and after Alt-Tab
   (UpdateMouseConfinement, platform/sdl3/input.cpp). Never with "Original Thandor". */
bool AiImproved_KeepMouseActive();
/* Jan, 23.12.2026 (both versions, as in Open Thandor Rust): in the "Nimm 2" campaign (level\nimm2\) the grey third
   party (colour index 8, the Golrathen look) plays in purple (7), so that purple has a part too; only when no active
   party is purple already (NewLevel_ApplyPlayerSlots). Single player only, never with "Original Thandor". */
bool AiImproved_Nimm2PurpleActive();

/* spielhilfen.ini "kampagne_farbwahl" (ui/frontend/campaign_factions.h) */
bool AiImproved_CampaignColoursActive();
/* Taken over from Open Thandor Rust (mod "grafik", mods\grafik.ini, both default on in the file, off without it):
   "glaettung" draws every 3D scene at twice the width and height and averages it down (supersampling), "konturen"
   darkens the nearer side of depth steps. Display only, also in network games, never with "Original Thandor"; Vulkan
   and DirectX 12 only (platform/sdl3/gpu_renderer.cpp, RecordGrafikScene). */
bool AiImproved_GrafikSmoothingActive();
bool AiImproved_GrafikOutlinesActive();
/* Mod "grafik", "texturfilter" (as Open Thandor Rust samples its textures; default on in the file, off without it):
   the 3D scenes' textures are filtered - bilinear between texels, mip levels and anisotropic taps in the distance -
   instead of the nearest texel. Display only; Vulkan and DirectX 12 only (gpu_renderer.cpp, "texture filter"). */
bool AiImproved_GrafikTextureFilterActive();
/* Mod "grafik", group "umgebung" (as the mod "Grafik" of Open Thandor Rust; default on in the file, off without it):
   "boden" lays the ground's pictures over the world instead of mirrored on every triangle, "wasser" lets two layers of
   the water picture drift, "himmel" shows a dim evening sky beyond the map edge. Display only; Vulkan and DirectX 12
   only (gpu_renderer.cpp, "terrain tiles"). */
bool AiImproved_GrafikGroundActive();
bool AiImproved_GrafikWaterActive();
bool AiImproved_GrafikSkyActive();
/* "haenge" (with "boden"): steep ground takes the ground picture from the side as well, so it is not stretched */
bool AiImproved_GrafikSlopesActive();
/* "modelldetails": models are drawn with their near geometry at every distance (model_draw.cpp); display only, with
   every renderer */
bool AiImproved_GrafikModelDetailActive();
/* Grafik Ultra (mod "grafik", mods\grafik.ini; Vulkan and DirectX 12 only, never with "Original Thandor"):
   ultra_glaettung = 3x SSAA, textur_relief = procedural micro-relief + CAS + subtle metallic sheen,
   kontaktschatten = Contact AO + live-sun directional cast shadows, bloom = half-res multi-pass bloom,
   atmosphaere = original-brightness-preserving contrast + subtle dusk horizon depth */
bool AiImproved_GrafikUltraSmoothingActive();
bool AiImproved_GrafikTextureReliefActive();
bool AiImproved_GrafikContactShadowsActive();
bool AiImproved_GrafikBloomActive();
bool AiImproved_GrafikAtmosphereActive();
/* v17u: the own core of driving (gameplay/army/drive_own.h), ki.ini "kurven", "warten", "ankommen", "gleiter";
   single player only, never with "Original Thandor", every level */
bool AiImproved_CurvesActive();
/* v17v: the own search of the route plans (world/pathing/own_search.h), ki.ini "astar" and "regionen", single
   player only, never with "Original Thandor"; ki.ini "bauplatz_streng" (AI building places: factory doors not
   towards a slope, parked units not built in), level 1 and up */
bool AiImproved_AStarActive();
bool AiImproved_RegionsActive();
/* ki.ini "mauern_umfahren" (needs "astar"), and whether a wall of one faction stays up for units of another */
bool AiImproved_RoundWallsActive();
bool AiImproved_WallClosedFor(int wallFactionIndex,int moverFactionIndex);
bool AiImproved_StrictSitesActive();
/* v17w: ki.ini "vorausschau" (several route points from one plan, gameplay/army/lookahead.h) and
   "ausweichen_fahrend" (moving units steer round each other, gameplay/army/avoid.h); single player only, never with
   "Original Thandor" */
bool AiImproved_LookaheadActive();
bool AiImproved_AvoidMovingActive();
/* v18: ki.ini "gegenseite" (the opposing side of a campaign mission, gameplay/session/enemy_side.h): 0 off, 1 the
   strongest opposing faction, 2..7 that faction; 0 in a network game and with "Original Thandor" */
int AiImproved_EnemySideSetting();
/* v18: shows text (Latin-1) in the local player's message window, wrapped to its width. */
void AiImproved_ShowPlayerMessage(const char *text);
/* v17u: single values of ki.ini for the settings page of the options menu (ui/frontend/ai_settings_panel.h). The
   value of key as written in the file (else in the default text), the default value, and writing one value (the
   line is changed in place, the comments stay; a missing key gets a line at the end). Writing makes the settings
   be read again at their next use. */
bool AiImproved_IniValue(const char *key,char *out,size_t size);
bool AiImproved_IniDefaultValue(const char *key,char *out,size_t size);
bool AiImproved_IniSetValue(const char *key,const char *value);
/* v18h: the mod files mods\<id>.ini (gameplay/ai/mod_catalog.h, mod index as there). Installed = the file is there;
   Value reads a key of the file ("aktiv" included; a missing line gives the default), SetValue writes one (only into
   an existing file). */
bool AiMods_Installed(int mod);
/* v18h: whether the mission page's opponent slider sets the AI level (single player, "Original Thandor" off), and the
   level ki.ini holds (0..7). */
bool AiImproved_LevelSliderActive();
/* v18i: the main mod mods\jdnr.ini is there and on; ki.ini is there; the pathing mod's choice (0 none - the checkbox
   "Verbesserte Wegfindung" of 1.0.8 decides, 1 Crankerer's improved pathing, 2 the own pathing). */
bool AiMods_MainActive();
bool AiImproved_KiInstalled();
/* v18l: registers the section [ki] of thandor.ini (the computer opponents' settings; no file ki.ini any more); call
   before PersistentSettings_Load, as KeyBindingsIni_Register. */
void AiKiSection_Register();
/* v18l: whether a mod (ModCatalog::MODS index) acts, and the effective value of one of its switches (gameplay/ai/
   mod_catalog.h); the sandbox reads its switches this way. */
bool AiMods_IsActive(int mod);
bool AiMods_EffectiveSwitch(const char *key);
int AiImproved_PathingChoice();
int AiImproved_ConfiguredLevel();
bool AiMods_Value(int mod,const char *key,char *out,size_t size);
bool AiMods_SetValue(int mod,const char *key,const char *value);
bool AiImproved_WaitActive();
/* ki.ini "stau_durchfahren" (gameplay/army/jam_pass.h) and "reparatur_vorfahrt" (gameplay/army/lines.h) */
bool AiImproved_JamPassActive();
bool AiImproved_RepairFirstActive();
bool AiImproved_ArriveActive();
bool AiImproved_GliderActive();
/* The two factions are different and friendly or allied toward each other, with the switch on. */
bool AiImproved_YieldPartners(int firstFactionIndex,int secondFactionIndex);
/* The faction is played by the computer in this session (an AI faction, or the local one with "zuschauen"). */
bool AiImproved_ComputerPlaysFaction(int factionIndex);
/* Protocol: 0 = a unit starts waiting behind an ally's unit, 1 = side step in oncoming traffic between allies,
   2 = a unit plans around an ally's unit after its wait. Summed up every 5 minutes. */
void AiImproved_NoteAllyYield(int kind);
/* Protocol (v17s): another unit's route plan gives this unit a new route point (EntityPathing_UpdateRouteSegment):
   call before the order is written. Summed up every 5 minutes. */
void AiImproved_NotePlanMovesUnit(ArmyRuntimeSlot *movedArmy,bool sideStep);
/* v17s (ki.ini "kaufliste"): true = the planning pass builds the candidate list anew instead of loading the three
   candidates kept from a pass without a purchase. Also notes for the protocol how long a kept list was in use
   (reused = the pass is about to load it). */
bool AiImproved_FreshCandidateList(FactionRuntimeIndex factionIndex);
void AiImproved_NoteCandidateListReuse(FactionRuntimeIndex factionIndex,bool reused);
/* Spreading a group's move target runs (ki.ini "aufstellung", single player): a widely spread selection is no
   longer sent to one and the same point. See gameplay/army/evade.h. */
bool AiImproved_FormationActive();
/* v17k (the user's wish of 20.11.2026): modules of the improved AI, each with its own ki.ini switch (default on).
   False for every module below level 1, with "Original Thandor" and in a networked game (AiImproved_IsActive). */
enum AiImprovedModule {
  AI_MODULE_AIRCRAFT,      /* flugzeuge */
  AI_MODULE_SPECIAL_LAB,   /* spezial_labor */
  AI_MODULE_LASER_COILS,   /* laserspulen */
  AI_MODULE_RADAR,         /* radar */
  AI_MODULE_REPAIR_UNITS,  /* reparaturfahrzeuge */
  AI_MODULE_WALLS,         /* mauern (needs kartendatei) */
  AI_MODULE_TOWER_RENEWAL, /* tuerme_erneuern */
  AI_MODULE_ARMOUR,        /* panzerbonus */
  AI_MODULE_MAP_FILE,      /* kartendatei */
  AI_MODULE_RIDGES,        /* huegelketten (v17p) */
  AI_MODULE_ENERGY,        /* energie (v17q) */
  AI_MODULE_GATHERING,     /* sammelplatz (v17q) */
  AI_MODULE_WALL_BORDER,   /* mauergrenze (v17r, needs huegelketten) */
  AI_MODULE_SEEN_ONLY,     /* nur_gesehenes (v17s): no use of the unseen hostiles (workspace 03) */
  AI_MODULE_FRESH_LIST,    /* kaufliste (v17s): the candidate list is rebuilt every pass */
  AI_MODULE_ALARM_NOW,     /* alarm_sofort (v17s): busy units are looked at again when an alarm starts */
  /* v18n (Ed's ideas and the user's wishes of 01.12.2026, claude/ki-18m-plan.md) */
  AI_MODULE_TOWER_LIMIT,   /* turmlimit: the level's towers per place, at most three times that number in all */
  AI_MODULE_PUMP_FIRST,    /* pumpe_zuerst: Tritium short for towers - the pump upgrades before other research */
  AI_MODULE_GUARDS,        /* wachen_statt_tuerme: a unit guards a tower place the Energy or the room is missing for */
  AI_MODULE_MAIN_FACTORY,  /* eine_hauptfabrik: one heavy factory per base, chosen and changed by what works */
  AI_MODULE_DROP_SHAPE,    /* tropfenform: a free drop-shaped lane in front of every factory door */
  AI_MODULE_ESCORT,        /* geleitschutz: armed escorts for the pioneer outside the own land */
  AI_MODULE_SECOND_BASE,   /* zweite_basis: after a defeated faction a second base in its land */
  AI_MODULE_RALLY_UNITS,   /* sammelpunkt_einheiten: new units drive to the gathering place */
  AI_MODULE_BOMBARD,       /* beschuss: artillery fires on seen towers before the group attacks */
  AI_MODULE_LOSS_COUNTER,  /* konter_verluste: the counter purchase also after losses */
  /* v18o (the open points of 18n) */
  AI_MODULE_DROP_SHAPE_EXIT, /* tropfenform_ausfahren: parked units leave the drop shape in front of a factory door */
};
bool AiImproved_Module(AiImprovedModule module);
/* Removes the candidates of switched-off modules from the planning round (before the purchase). */
void AiImproved_FilterModuleCandidates(FactionRuntimeIndex factionIndex);
/* v17q (ki.ini module "energie"): while Energy cannot grow, no factory, laboratory or airport beyond the Energy
   left over; while it is short, a laboratory with nothing left to research is pulled down. */
void AiImproved_BalanceEnergy(FactionRuntimeIndex factionIndex);
/* v17q: the gathering place gives way to a factory, laboratory or airport that finds no other place */
void AiImproved_KeepGatheringPlace(FactionRuntimeIndex factionIndex);

/* v17j: ki.ini "abstand = an" (with "ausweichen = an", single player): the gap to the unit ahead in narrow places */
bool AiImproved_SpacingActive();
/* The player's actions are recorded in a file of their own (ki.ini "aufzeichnung", single player). See
   gameplay/session/player_record.h. */
bool AiImproved_RecordActive();
/* Something of this module is switched on (improved AI, repairs or grace period). */
bool AiImproved_AnyActive();

bool AiImproved_IsHumanFaction(int factionIndex);
/* ki.ini "zuschauen = an" (or OPEN_THANDOR_AI_ALL=1), single player only: the computer also plays the local
   player's faction, every faction is computer controlled (AI against AI, to watch or test). */
bool AiImproved_ComputerPlaysLocalFaction();
/* ki.ini "zuschauen_alles" (default on) while spectating: the fog of war, the minimap and the visibility of
   units, buildings, shots and effects follow what any faction 1..7 sees or has explored, not only the local one.
   Only the display: the occupancy bytes and the factions' own visibility bits stay as they are, so no AI knows
   more than before. */
bool AiImproved_SpectatorSeesAll();
/* An active faction 1..7 without a player: run by the AI. */
bool AiImproved_IsAiFaction(int factionIndex);

/* AI game clock: game ticks since the start of the level (20 per second at normal speed; saved with the game). */
uint32_t AiImproved_GameTicks();

/* ---- planning hooks ---- */

/* Start of a planning pass of an AI faction, before its workspaces are rebuilt: collects the foreign buildings for
   the territory test of the site scans. */
void AiImproved_BeginFactionPlanning(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* After the faction's workspaces were rebuilt: grace period intrusion test. */
void AiImproved_AfterWorkspacesRebuilt(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* Repairs: the point lies in the territory of another faction (within the support radius of one of its buildings
   plus a margin), whatever the relation. The AI does not put resource or base buildings there. Uses the list of
   AiImproved_BeginFactionPlanning. */
bool AiImproved_InForeignTerritory(Q12 worldX,Q12 worldY);

/* v17p (ki.ini module "huegelketten"): whether a field is a base site of the planning faction - inside the support
   extent of one of its structures (the original test) and, with the module, in the faction's own land: the fields
   its headquarters reaches over the ground before any other headquarters, without a steep slope or water
   (AiImproved_RefreshTerritory). Without the module exactly the original test. */
bool AiImproved_BaseSiteInsideBase(Q12 worldX,Q12 worldY);
/* the same for workspace 10 (the large sites); counts the large sites the gathering place takes */
bool AiImproved_LargeBaseSiteInsideBase(Q12 worldX,Q12 worldY);
/* v17p: the module "huegelketten" works (level 1 and up, single player); whether a field lies in the land of the
   faction (true without the module and for a faction without a headquarters or pioneer base). */
bool AiImproved_TerritoryRuleActive();
bool AiImproved_InOwnLand(int factionIndex,Q12 worldX,Q12 worldY);
/* v18e: the point lies in another faction's land (ki.ini "huegelketten"); false with the module off, in nobody's land
   or without land of the faction. The wall rows and towers of the map file stay out of it. */
bool AiImproved_InForeignLand(int factionIndex,Q12 worldX,Q12 worldY);
/* v17p: the same, and the land comes from a headquarters, not from a pioneer base (for a second headquarters) */
bool AiImproved_InOwnHeadquartersLand(int factionIndex,Q12 worldX,Q12 worldY);
/* v17q: the field lies in the faction's core land (within 40 % of the way from its main headquarters to the
   nearest other faction; true without the module), and the buildings that keep to it (headquarters, factories,
   airport, laboratories); the field lies in the faction's gathering place, widened by marginQ12. */
bool AiImproved_InCoreLand(int factionIndex,Q12 worldX,Q12 worldY);
bool AiImproved_NeedsCoreLand(PckArmyAssetIdCatalog armyAssetId);
bool AiImproved_InGatheringPlace(int factionIndex,Q12 worldX,Q12 worldY,int64_t marginQ12);

/* ---- grace period ---- */

/* The faction's grace period runs: no attack groups against human players. */
bool AiImproved_GraceActive(int factionIndex);

/* The grace period covers this faction's objects too (the user's wish of 05.11.2026): an AI faction that is
   friendly or allied (relation 4 and up) with a human player. In the side campaigns the player's ally was
   overrun while the player himself was spared, and the mission was lost with it.
   The truce holds on both sides: an AI faction that itself stands on the player's side spares an AI opponent
   as long as that opponent still keeps its own grace period (else the ally tore down bases that were not allowed
   to strike back at its buildings). Once the opponent's grace period is over, the ally is free as well.
   False for the AI faction's own objects and when nothing is spared at all. */
bool AiImproved_GraceProtectsFaction(int aiFactionIndex,int targetFactionIndex);

/* The mission itself runs a countdown (a level script condition of kind COUNTDOWN_ELAPSED with time left, the one
   the side panel shows). The user's wish of 10.11.2026: in "Zeitbombe" and "Flucht nach vorne" a grace period
   makes no sense, because the mission is the race against the clock. So no AI faction keeps one while such a
   countdown runs, whatever ki.ini says, and that holds for every timed mission instead of a list of names.
   Checked once a second in AiImproved_OnSimulationStep. */
bool AiImproved_MissionCountdownRunning();

/* Seconds of the grace period still to run, 0 when none is running. The side panel's countdown display shows them
   while the mission has no countdown of its own (InGameUiRoot_UpdateCountdownText), so the player reads the
   remaining time where the timed missions show theirs. */
uint32_t AiImproved_GraceSecondsLeft();
/* v17i: bit f set for every computer faction f (1..7) whose grace period still runs; 0 when the counter is hidden.
   The counter shows the colours of these factions in turn (the user's wish of 19.11.2026). */
uint32_t AiImproved_GraceFactionMask();

/* Minutes of the grace period still to run for the human player's view (the shortest of the AI factions'), -1
   when none is running. The in-game message line names them (AiImproved_OnSimulationStep: every five minutes,
   then every minute in the last three, and once when it is over), so the player can see how long he has, as the
   timed missions do. */
int AiImproved_GraceMinutesLeft();

/* The user's wish of 05.11.2026: Ctrl+Alt+S ends the grace period of every AI faction at once, for a player who
   does not want to wait (ui/ingame/key_commands.cpp). Says in the message line what happened; does nothing
   without a running grace period. */
void AiImproved_EndGraceForAll();

/* ki.ini "zusammenschluss" (default off, from level 1 on): two AI factions whose relation has drifted to state 10
   do not merge into one (GameFactionRuntime_AdvancePairwiseRelationState). The user saw factions 2 and 3 of a
   mission disappear into one that way, which is the original's behaviour but takes two opponents out of the game.
   Level 0 always keeps the original, and a merge with a human player's faction is untouched. */
bool AiImproved_FactionMergeAllowed(int firstFactionIndex,int secondFactionIndex);
/* Level 7 (the user's wish of 05.11.2026): an AI faction in Hell never makes peace with a human player, so the
   relation drift may not lift the pair above war. What a mission sets at its start (an ally of the player) stays:
   only a rise is blocked. */
bool AiImproved_RelationMayRise(int firstFactionIndex,int secondFactionIndex);
/* ki.ini "forschung_teilen" (default on, from level 1 on): better research sharing with allies. The original
   swaps only from relation state 8, only when both sides have something the other lacks, and only one technology
   per direction and pass (GameFactionRuntime_SynchronizeTechnologiesForRelationStates8To10), so an ally often got
   nothing at all. With this on (v18k), allies (state 8..10) get everything the other has, also one-sidedly; friendly
   factions (4..7) share nothing, as in the original (up to 18j they did). */
bool AiImproved_ShareResearchImproved();

/* ---- unit behaviour (repairs and improved AI) ---- */

/* Repairs, per AI unit and planning pass (AiUnitBehavior_UpdateOwnUnits): position and target progress tracking.
   A unit whose target has not lost 1 % of its condition for 20 s while in reach, or for 30 s while the unit stood
   still out of reach, gives the target up (dropped command; the target is ignored by this unit for 2 minutes and,
   when it was the group target, by the faction's attack groups for 3 minutes). Returns true when the unit lost its
   order and needs nothing else this pass. */
bool AiImproved_TrackUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);

/* Repairs: called before the group-assigned test of AiUnitBehavior_CollectUnassignedEntity. A unit stays marked
   as group-assigned for ever in the original (only exploration and alarm orders clear the mark), so once its target
   is destroyed it is never collected for an attack again. Clears the mark when the group target is gone and the
   unit is not fighting, or when the target lives but the unit has had no attack order and stood still for 30 s. */
void AiImproved_ReleaseStaleGroupAssignment(ArmyRuntimeSlot *armyRuntime);

/* Repairs: game ticks since the unit last moved more than one world unit (its movement is noted by this call). */
int32_t AiImproved_UnitTicksStandingStill(ArmyRuntimeSlot *armyRuntime);
/* Repairs: the unit got a new move order; its "standing still" clock starts again. */
void AiImproved_RestartMovementClock(ArmyRuntimeSlot *armyRuntime);

/* Repairs / grace period: adjusts the per-step target score of AiCombatTarget_SelectBestCandidate for a unit of an
   AI faction. 0 rejects the candidate. */
uint32_t AiImproved_AdjustTargetScore(ArmyRuntimeSlot *sourceArmyRuntime,ArmyRuntimeSlot *candidateArmyRuntime,
                                      uint32_t candidateScore);

/* Repairs / grace period / improved AI: true when the per-step target choice of this army needs
   AiImproved_AdjustTargetScore (an AI faction's army). The improved AI also gives unarmed intruders near its base
   (radar, scouts) their full score instead of the original's quarter. */
bool AiImproved_AdjustsTargetsOf(const ArmyRuntimeSlot *sourceArmyRuntime);

/* Repairs / grace period: the group target filter of AiUnitGroup_AssignCollectedEntitiesToBestTarget. */
bool AiImproved_GroupTargetAllowed(FactionRuntimeIndex factionIndex,ModelRuntimeSlot *targetModelRuntime);

/* Repairs: the original places its ordinary buildings (factories, power plants, storage, ARM < 340 other than mines,
   pumps and Tritium storage) only while none of its buildings has been hit for 60 s (primaryAnchorCooldown 0). Under
   lasting fire, e.g. a hostile group shooting from beyond a cliff, it then built only towers, never replaced a lost
   factory or power plant and hoarded its Xenite with finished buildings waiting. BuildDuringAlarm is true once the
   alarm has lasted 90 s without a break; the placement then skips cells within 12 units (|dx| + |dy|) of the last
   hit (AlarmKeepsCellFree). */
bool AiImproved_BuildDuringAlarm(FactionRuntimeIndex factionIndex);
bool AiImproved_AlarmKeepsCellFree(FactionRuntimeIndex factionIndex,Q12 cellWorldX,Q12 cellWorldY);

/* Repairs: path check before a group attack. A dry run of the route planning for the group's ground or water unit
   nearest to the target (aircraft are not checked): false when the route would end farther than weapon range + 4
   units from the target (a base on a plateau, across water); the target's area is then avoided for 10 minutes like
   one a group gave up on, so the next choice skips it. True without repairs. */
bool AiImproved_GroupCanReachTarget(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,
                                    uint32_t collectedCount,ModelRuntimeSlot *targetModelRuntime);

/* Repairs: how many of the collected armies have a weapon that damages the target's class (the original sends a
   group also against targets none of its units can hurt, e.g. aircraft without anti-air). */
uint32_t AiImproved_CountGroupUnitsDamaging(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount,
                                           ModelRuntimeSlot *targetModelRuntime);

/* Repairs: memory of a pioneer vehicle (class 18) for the repaired behaviour in AiUnitBehavior_UpdatePioneerVehicle
   (units.cpp): the site it drives to or waits at, and up to four sites where it waited in vain. */
inline constexpr int AI_IMPROVED_PIONEER_FAILED_SITES = 4;
struct AiImprovedPioneerMemory {
    uint32_t hasSite;
    Q12 siteX;
    Q12 siteY;
    uint32_t waitSinceTick;   /* game tick the pioneer reached the site, 0 = not yet */
    uint32_t reparked;        /* the pioneer was moved off the site once */
    Q12 failedX[AI_IMPROVED_PIONEER_FAILED_SITES];
    Q12 failedY[AI_IMPROVED_PIONEER_FAILED_SITES];
    uint32_t failedUntilTick[AI_IMPROVED_PIONEER_FAILED_SITES];
    /* a faction without any building (Paradis: every faction starts with a pioneer and its headquarters still to
       place): whether the pioneer is on its way to an unexplored place, and where that is */
    uint32_t exploreDirectionPlusOne;
    Q12 exploreX;
    Q12 exploreY;
    uint32_t exploreExhausted;   /* nothing unexplored left in reach: any deposit will do */
    uint32_t exploreCellPlusOne; /* field cell of the place it explores (scout: to see when it came into sight) */
    uint32_t siteAssetId;        /* v17g: the extractor of the site it drives to (0 = not known) */
};
/* Distances of the repaired pioneer (world units in Q12): it parks this far from the deposit (out of the mine's
   footprint, within its own support radius 3.66), counts as "at the site" within the second, and is moved off the
   site when it stopped closer than the third. */
inline constexpr int AI_IMPROVED_PIONEER_PARK_DISTANCE_Q12 = 2 * 0x1000;
inline constexpr int AI_IMPROVED_PIONEER_AT_SITE_DISTANCE_Q12 = 5 * 0x1000;
inline constexpr int AI_IMPROVED_PIONEER_FAR_SITE_Q12 = 26 * 0x1000; /* v17h: a far second deposit within this Manhattan distance of the headquarters */
inline constexpr int AI_IMPROVED_PIONEER_TOO_CLOSE_Q12 = 0x1A00;   /* 1.6 */
/* Game ticks a pioneer waits at its site for the building that turns it into a pioneer base, and how long a site
   where it waited in vain is avoided. */
inline constexpr uint32_t AI_IMPROVED_PIONEER_WAIT_TICKS = 3 * 60 * 20;
inline constexpr uint32_t AI_IMPROVED_PIONEER_FAILED_SITE_TICKS = 10 * 60 * 20;
/* A pioneer that has a move order but has not moved for this long is stopped and gives its site up. */
inline constexpr uint32_t AI_IMPROVED_PIONEER_BLOCKED_TICKS = 60 * 20;

AiImprovedPioneerMemory *AiImproved_PioneerMemory(ArmyRuntimeSlot *armyRuntime);
void AiImproved_PioneerRememberFailedSite(AiImprovedPioneerMemory *memory,Q12 worldX,Q12 worldY);
bool AiImproved_PioneerSiteFailed(const AiImprovedPioneerMemory *memory,Q12 worldX,Q12 worldY);

/* ---- improved AI (level 2 and up) ---- */

/* Purchase limit: own units (workspace 01) must be below this count (the original tests < 11). */
uint32_t AiImproved_ArmyUnitLimit();
uint32_t AiImproved_ArmyUnitLimitForFaction(FactionRuntimeIndex factionIndex);
bool AiImproved_CheatsDisabled();
/* Levels 8 to 10: only a few repeated route plans of AI units per simulation step, the others wait one step. True:
   this one waits. Counts the call. A unit that was only pushed a little since its last plan waits its pause as well. */
bool AiImproved_RouteRetryMustWait(int factionIndex,int slotIndex,Q12 worldX,Q12 worldY);
/* Levels 8 to 10: the pause before the next repeated plan of an AI unit that has not got away since the last ones: twice,
   then three times as long. The other units and levels: the game's pause. */
int AiImproved_RouteRetryPause(int factionIndex,int slotIndex,Q12 worldX,Q12 worldY);

/* From level 4 on: with a full Xenite storage the idle factories get a unit of their own
   (AiArmyCandidate_AddIdleFactoryAssets). False below level 4 and in a network game. */
bool AiImproved_IdleFactoriesActive();
/* From level 2 on: the base army. Until the faction has this many units (the level's attack group plus two: 5, 6, 8,
   10, 10, 14 on levels 2..7) its idle factories get a unit ahead of towers, further factories, the airport and
   research (AiArmyCandidate_AddIdleFactoryAssets). 0 below level 2 and in a network game. */
uint32_t AiImproved_BaseArmyUnits();
/* The improved AI passes over this candidate when it cannot pay it, instead of stopping the purchase round to save
   up for it: the reserve headquarters (see AiPurchasePlanner_ExecuteAffordableCandidates). */
bool AiImproved_PurchasePassesOver(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind);
/* Protocol: the idle-factory rule proposed this unit (at most one line a minute per faction); baseArmy says which
   of its two reasons applied. */
void AiImproved_NoteIdleFactoryCandidate(FactionRuntimeIndex factionIndex,uint32_t armyAssetId,bool baseArmy);

/* Group attack threshold in hierarchy condition units (256 = one intact unit; the original uses 0x200): the
   level's group, raised to a third of the faction's army (at most twice the level's group) so a big army does not
   trickle out four units at a time, and lowered again when the faction has not attacked for three minutes. */
uint32_t AiImproved_GroupAttackStrength(FactionRuntimeIndex factionIndex,uint32_t ownUnitCount);

/* Extraction scale of an AI faction: the game speed times the level's extraction percentage. */
uint32_t AiImproved_ScaleAiExtraction(uint32_t gameSpeedQ8);
/* v18n "foerderung": whether the AI's extraction is scaled (single player, level 1 and up, not "Original Thandor"),
   and the share of a human faction's mine or pump after its upgrades ("ausgleich": each upgrade +35/50/75/100 %
   by level instead of the original's +12.5..25 %). */
bool AiImproved_ExtractionScaled();
uint32_t AiImproved_HumanExtractionShare(int factionIndex,uint32_t share,bool tritium);

/* Shots one firing of a weapon definition launches together: the largest number of shot points (class 2) in one
   node of its model, 1..12. The original purchase score ignores it (one shot per reload). */
int AiImproved_WeaponShotsPerReload(const ModelDefinition *weaponDefinition);

/* Retreat handling of a military unit, called before the busy test of AiUnitBehavior_UpdateOwnUnits.
   Below 40 % it drops its target and drives to the base (first own structure); at the base it gets no new
   orders until 75 %, but still defends itself. Returns true when the unit must not get another order now. */
bool AiImproved_HandleDamagedUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);

/* True when the unit may join an attack group (not retreating, condition at least 75 %). */
bool AiImproved_UnitReadyForAttack(ArmyRuntimeSlot *armyRuntime);

/* True while the unit retreats; its own target search is skipped then. */
bool AiImproved_UnitRetreating(const ArmyRuntimeSlot *armyRuntime);

/* Group target of the improved AI: the class base score of each candidate (workspace 07, else the unseen
   hostiles of workspace 03 read with their real stride) reduced by its distance to the group's centre and by the
   armed hostiles standing near it, and multiplied by four for a hostile building within 16 world units of one of
   the faction's own buildings (a mine on its deposit, a tower at its gate: the original left those standing for
   the rest of the game). Returns NULL when nothing scores. */
ModelRuntimeSlot *AiImproved_SelectGroupTarget(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,
                                               uint32_t collectedCount,const uint32_t *classBaseScores);

/* Improved AI: share (Q8, 256 = all) of a weapon's damage the purchase score counts against a target class: a
   ballistic or lead-aimed shot of launch speed s hits units of speed v (the fastest of that class the faction has
   had in sight) with s / (s + 3 v); straight-line shots, fixed-range beams and guided missiles, buildings and
   classes it has not seen count fully. So the AI answers fast light units (Moskito, Wiesel, Delfin) with fast
   shots instead of ion weapons. */
uint32_t AiImproved_ShotHitFactorQ8(FactionRuntimeIndex factionIndex,const ShotDefinition *shotDefinition,int targetClass);

/* Repairs and improved AI: bridge rule. A deposit of workspace 08 that the base cannot reach yet, at most 8 world
   units (Manhattan) from the nearest base site and without a hostile in sight near it, gets a chain of at most 3
   cheap storage buildings (ARM 333) toward it, one at a time at the base site nearest to it; then the mine
   candidate builds the mine. The short reach is deliberate: a deposit beyond a mountain slope is not bridged with
   buildings, it is reached with the pioneer vehicle. Each building has to come at least one world unit closer than
   every building so far, so a chain that leads nowhere ends after one wasted building; the deposit is then given
   up for 10 minutes. The chain waits a minute for a closer site before giving up, because the storage building
   just placed has to finish before its support area opens the ground beyond it. Xenite before Tritium. */
void AiImproved_AddBridgeCandidate(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);
/* The deposit the planning faction's storage chain grows toward (false: none). */
bool AiImproved_BridgeTarget(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY);
/* A storage building of the chain was placed. */
void AiImproved_OnBridgeStoragePlaced(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
/* Manhattan distance from worldX/worldY to the nearest building of the planning faction (INT64_MAX: none); valid
   during its planning pass. A chain step must come at least one world unit closer to the deposit than that. */
int64_t AiImproved_NearestOwnStructureManhattanQ12(Q12 worldX,Q12 worldY);
/* No base site brings the chain closer to its deposit: after a minute of that, the deposit is given up for 10
   minutes. */
void AiImproved_BridgeNoProgress(FactionRuntimeIndex factionIndex);

/* Repairs: the extractor for a pioneer that waits at its deposit. The original only proposes a mine or pump when the
   one workspace cell of a deposit passes the placement test; the placement (repair) can also put it on another
   cell of the deposit beside the pioneer - but only a mine that was bought. So the pioneer waited in vain at a
   deposit whose workspace cell lies on a slope (Deja Vu, 11.11.2026: the ally's pioneer stood three minutes at its
   first deposit with 1550 Xenit in the storage, and no mine was ever on the list). When the list holds no
   candidate for this extractor, none waits for its place and a cell beside a standing pioneer takes it, the
   extractor is proposed at the weight the original would give it. */
void AiImproved_AddPioneerExtractorCandidate(uint32_t baseWeight,PckArmyAssetIdCatalog armyAssetId,
                                             FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* Improved AI: without a standing Xenite mine (all destroyed, or none yet) the candidates on the way to one (mine,
   bridge storage, pioneer vehicle and its research) get four times their weight, so the purchase planner buys them
   before army and research. Called on the fresh candidate list, before the purchase. */
void AiImproved_BoostXeniteRecovery(FactionRuntimeIndex factionIndex);

/* Improved AI from level 2 (the user's wish of 09.11.2026): the AI answers what it has found in the player's base.
   The original counts pressure only from the units it has in sight (256 per unit and planning round, decaying by a
   quarter), so it learns of tanks when the first one drives up to its base. A building tells it beforehand: a tank
   factory means tracked vehicles, an airport means aircraft. Here every hostile building the faction has seen adds
   the pressure of the class it produces, so the purchase and research scores answer with rockets before the first
   tank rolls out and with anti-air before the first aircraft (the scores of weapons, towers and the technologies
   that lead to them all read the same pressure values).
   Returns the target class (1 wheeled, 2 tracked, 3 walker, 4 glider, 5 aircraft, 6 ship) and the pressure to add,
   0 for every other building. Only called while the improved AI runs, so level 0 and 1 stay as they were. */
int AiImproved_SeenBuildingPressureClass(uint32_t armyAssetId,uint32_t *outPressure);
/* The two factions are friendly or allied (relation state 4 and up). The pressure of a seen production building
   only counts for factions that are not: the tank factory of the player's own ally is no reason to buy rockets. */
bool AiImproved_FactionsFriendly(int firstFactionIndex,int secondFactionIndex);

/* Improved AI from level 2 (the user's wishes of 08.11.2026 and the finding of Deja Vu): the order of the economy.
   Called on the fresh candidate list of a planning round, after the original candidates.
   1. A power plant also without a pump: the original proposes one only while the baseline supply plus the Tritium
      extraction rate exceeds the generation capacity (AiResourceCandidate_AddPowerPlant), so a faction without a
      pump never builds one, has no Energy, produces nothing, sends no scout and never finds a pump site. The
      allied faction of Deja Vu stood like that for 137 minutes with 1750 Tritium in store. Here a faction short of
      Energy proposes a power plant as soon as it has Tritium in store or a pump of its own, at the mine's weight.
   2. The pump before a second mine: the knowledge data's fixed weights (mine 65536, pump 53248) let the mine win
      every time, also when one already stands. With a mine standing and no pump the pump candidate is lifted just
      above the mine, so the faction gets both resources instead of a full Xenite store.
   3. Energy before luxury: with the Xenite store at least 90 % full and Energy short, power plant and pump count
      four times, so the round does not spend the money on research or another tank first.
   4. A faction that mines Xenite without a pump and knows no Tritium deposit buys the pioneer vehicle and its
      technology at three times their weight, up to two pioneers (it carries its own building area and explores:
      AiUnitBehavior_ExplorePioneer).
   0. Power plants by demand: with two standing and the generation AI_IMPROVED_POWER_RESERVE_Q4 above the whole
      demand, the original's power plant candidate is taken off the list (it follows the Tritium income, not the
      demand, and built seven power plants for a demand of 118 out of 390).
   The power plant of rule 1 is only proposed where the mission allows the building. */
void AiImproved_BalanceResourceCandidates(FactionRuntimeIndex factionIndex);
/* Power plants by demand (rule 0 of AiImproved_BalanceResourceCandidates): no further power plant while two stand
   and the generation exceeds the whole demand by this much. 100 Energy are two power plants' worth, in the Q4
   units of the faction record. */
inline constexpr uint32_t AI_IMPROVED_POWER_RESERVE_Q4 = 100 * 16;
/* The faction has too little Energy: a demand no generation covers ("zu wenig" of the status line), or its whole
   generation is taken up. */
bool AiImproved_EnergyShort(FactionRuntimeIndex factionIndex);
/* The planning faction has seen a Tritium deposit (a workspace 08 site for the pump). */
bool AiImproved_KnowsTritiumSite();
/* Improved AI: the pioneer of a faction that is short of Energy and knows no Tritium deposit has no site to drive
   to: it explores instead of standing in the base, so the faction finds a deposit at all (the search the ally of
   Deja Vu never made). Also true while a Xenite mine stands. */
bool AiImproved_PioneerShouldSearchTritium(FactionRuntimeIndex factionIndex);

/* Improved AI (the user's log of 10.11.2026): the faction mines Xenite and has no Tritium pump, so a Tritium
   deposit outranks another Xenite one when the pioneer and the storage bridge pick where to go. Both of them took
   the nearest deposit, and the nearest is almost always Xenite, so the ally of Deja Vu built a power plant and a
   second mine but walked past its Tritium again and again. True while a mine stands (or Energy is short) and no
   pump does; the usual order holds once a pump stands, because Xenite pays for everything. */
bool AiImproved_NeedsTritiumSource(FactionRuntimeIndex factionIndex);

/* Improved AI from level 3: a reserve Xenite mine. With a mine already standing and none waiting, the AI also buys
   one more (a quarter of the mine weight); the planner places it at once where a deposit is free, so a destroyed
   mine is replaced without the build time. */
void AiImproved_AddReserveMineCandidate(FactionRuntimeIndex factionIndex);

/* Improved AI from level 4: the base keeps a second headquarters and a second power plant in reserve, so losing
   one does not stop the faction (without a headquarters the AI cannot build at all). The power plant comes as soon
   as the first Xenite mine stands, the headquarters (2500 Xenite) once the storage can hold its price; the
   construction planner puts the second headquarters as far from the first and from the enemy as the base allows
   (AiImproved_ReserveHeadquartersCellScore). One of each at a time, and only while the faction has fewer than two. */
void AiImproved_AddReserveBaseCandidates(FactionRuntimeIndex factionIndex);
/* Placement score (lower is better) of a cell for the second headquarters: the original score is the Manhattan
   distance to the headquarters plus up to 16 world units of chance; this one subtracts twice the distance to the
   standing headquarters and once the distance to the nearest threat the faction has seen. False when the rule does
   not apply (no improved AI, no standing headquarters), and the original score stays. */
bool AiImproved_ReserveHeadquartersCellScore(FactionRuntimeIndex factionIndex,Q12 cellWorldX,Q12 cellWorldY,
                                             uint32_t randomBits,int *outScore);

/* v18o zweite_basis (the user's plan, 18n "noch nicht drin"): once a faction is out of the game, an AI faction
   from level 2 founds a second base where that faction's main headquarters stood - first the pioneer to a deposit
   there (with its mine or pump), then a headquarters next to it. Proposes the pioneer or the headquarters. */
void AiImproved_AddSecondBaseCandidates(FactionRuntimeIndex factionIndex);
/* v18o zweite_basis: the deposit lies in the land of the second base the faction's pioneer is wanted for */
bool AiImproved_SecondBaseDeposit(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
/* v18o zweite_basis: for a headquarters cell - 0 the usual rules, 1 a cell of the second base (the land rules of
   the main base do not apply to it), 2 not this cell (the headquarters is wanted for the second base) */
int AiImproved_SecondBaseHeadquartersCell(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
/* v18o zweite_basis: for a large base site of the planning faction - 0 no second base wanted, 1 in the land of the
   second base, 2 elsewhere (the list of large sites keeps room for the second base) */
int AiImproved_SecondBaseLargeSite(Q12 worldX,Q12 worldY);

/* Improved AI from level 5: once Arms Factories is researched, a faction without a heavy factory (tank, walker or
   glider factory, ARM 302..304) proposes the one the terrain suits best among those it may build, at three times
   the factory weight and past the planning capacity, so it never fights with light vehicles alone. */
void AiImproved_AddHeavyFactoryCandidate(FactionRuntimeIndex factionIndex,RuntimeToken terrainChoice);

/* From level 1 on: the airport (ARM 306) takes part in the factory choice. The original scores it but drops the
   score (AiStrategicClass_SelectTerrainSuitedBuilding), so it only wins over a negative best score, which never
   happens: the AI never built an airport and never had aircraft. */
bool AiImproved_ScoresAirport();

/* From level 1 on (the user's wish of 06.11.2026, also for the original AI of level 1; level 0 stays the
   original): the AI keeps aircraft and laser coils, 2 of each on level 1 and one more on each level above (8 in
   Hell), and researches more. False in a network game and on level 0. */
bool AiImproved_ExtrasActive();
/* Planning round, after the original candidates: the airport once Arms Factories is researched and another
   factory stands (factory weight); besides the round's best research the cheapest technology an own structure
   offers now (walls excepted), at the research weight x (level + 3) / 8, so below the army: over the game the AI
   researches everything it can. */
void AiImproved_AddLevelExtrasCandidates(FactionRuntimeIndex factionIndex);
/* Aircraft (ARM 240..249, on the map, queued or in production) / laser coils (ARM 345, standing, planned or
   bought) still missing to the level's number; 0 without extras. Laser coils one at a time: 0 while one waits for
   its place. */
uint32_t AiImproved_AircraftWanted(FactionRuntimeIndex factionIndex);
uint32_t AiImproved_LaserCoilsWanted(FactionRuntimeIndex factionIndex);
/* A bought laser coil is placed also in peacetime (AiConstructionPlanner_PlaceExtendedAssetNearFactionAnchor)
   while fewer than the level's number stand. */
bool AiImproved_LaserCoilPlacementWanted(PckArmyAssetIdCatalog armyAssetId);
uint32_t AiImproved_RadarTowerQuota(void);
bool AiImproved_RadarTowerPlacementWanted(PckArmyAssetIdCatalog armyAssetId);
/* No aircraft or no laser coil can be bought yet: the technology that opens one (the cheapest of Kraehe, Habicht,
   Adler offered by the airport; Laserspule TEC 186), at 1.5 times the research weight. */
void AiImproved_AddQuotaResearch(FactionRuntimeIndex factionIndex,bool needAircraftType,bool needLaserCoil,
                                 bool needRadarUnit);
/* Improved AI (v17, the user's wish of 13.11.2026): the search for a resource the faction lacks.
   A faction "lacks" a resource when it has no extractor of that kind and knows no free deposit for one (workspace
   08 only holds deposits on ground the faction has explored): Tritium once a mine stands or Energy runs short,
   Xenite while it has no mine; in Hell also whenever no free deposit of a kind is known, so the faction keeps taking
   new ones. Returns ARM 330, ARM 332 or 0. Only valid during the faction's planning pass. */
uint32_t AiImproved_MissingSourceAsset(FactionRuntimeIndex factionIndex);
/* A Jeep Wiesel (ARM 1..3) or PSW Dingo (ARM 10..19): the units that scout. */
bool AiImproved_IsScoutAsset(uint32_t armyAssetId);
/* Unit update: true when this unit is the faction's scout now. One scout per faction; it is taken out of the
   attack groups and explores (units.cpp) until the deposit is found or everything in reach is seen. */
bool AiImproved_ScoutClaim(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* The scout's work is over: exhausted = it has seen everything it can get to (the search pauses for a while). */
void AiImproved_ScoutRelease(FactionRuntimeIndex factionIndex,bool exhausted);
/* A scout is at work for the planning faction. */
bool AiImproved_FactionHasScout(FactionRuntimeIndex factionIndex);
/* The faction lacks a resource and has neither a scout nor a Wiesel or Dingo that could become one: the purchase
   proposes one (purchasing.cpp). */
bool AiImproved_ScoutPurchaseWanted(FactionRuntimeIndex factionIndex);
void AiImproved_NoteScoutProposed(FactionRuntimeIndex factionIndex,uint32_t armyAssetId);
/* The pioneer of a faction without a base has looked everywhere in its reach (it then takes any deposit). */
void AiImproved_NoteExploreExhausted(FactionRuntimeIndex factionIndex);
bool AiImproved_ExploreExhausted(FactionRuntimeIndex factionIndex);

/* Improved AI from level 3 (the user's wish of 06.11.2026): radar Goliaths (ARM 104) for reconnaissance, 1 on
   levels 3 and 4, 2 on 5 and 6, 3 in Hell; missing ones (on the map, queued or in production) to that number. */
uint32_t AiImproved_RadarUnitsWanted(FactionRuntimeIndex factionIndex);
/* Unit update of a radar Goliath: once the faction has seen a hostile, the unit holds a post 40 % of the way from
   the base toward the nearest one it sees (at most 24 units out) instead of joining attacks; before that it
   explores like any scout (false). True when it took care of the unit. */
bool AiImproved_HandleRadarUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);

/* v17f: the units with a repair module instead of a weapon (Wolf ARM 38, Panther 88, Orang 139, Hornisse 207,
   Orkan 274). */
bool AiImproved_IsRepairAsset(uint32_t armyAssetId);
/* v17g: a pioneer of the planning faction leaves for this deposit (pioneerSlot = its army slot). */
void AiImproved_NotePioneerSent(FactionRuntimeIndex factionIndex,int pioneerSlot,Q12 siteX,Q12 siteY);
/* v17g: two different pioneers of the faction were sent to this deposit within 20 minutes and it is still free (the
   first did not get there): no third one for 20 minutes after the last. */
bool AiImproved_PioneerSiteBlocked(FactionRuntimeIndex factionIndex,Q12 siteX,Q12 siteY);
/* Improved AI from level 3: the repair rules hold (repair units only by this quota, never in attacks). */
bool AiImproved_RepairRulesActive();
/* Repair units the faction still wants (2 on levels 3 and 4, 4 on 5 and 6, 6 in Hell, from an army of six units
   on), counted on the map, at most one purchase every two minutes; 0 below level 3. */
uint32_t AiImproved_RepairUnitsWanted(FactionRuntimeIndex factionIndex);
/* Unit update of a repair unit: repairs the most damaged own unit or building in the base (or near it), stays at
   the base otherwise and never takes an order against another faction (its beam would repair the enemy). True when
   it took care of the unit. */
bool AiImproved_HandleRepairUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* Protocol: an aircraft or laser coil candidate of the quota (logged once per count). */
void AiImproved_NoteQuotaCandidate(FactionRuntimeIndex factionIndex,uint32_t armyAssetId,uint32_t own,uint32_t quota);
/* Unit phase of a planning round, from level 1 on: an airport whose hangar holds parked aircraft and has no launch
   under way sends them all (as the player's pad command does, lane by aircraft type) against the nearest hostile
   building the faction sees, else the nearest hostile unit; not against a human player during the grace period.
   At most one air strike per faction a minute. Without this the AI never launched an aircraft: finished aircraft
   wait in the hangar until a pad command sends them. */
void AiImproved_LaunchAircraft(FactionRuntimeIndex factionIndex);
/* From level 1 on: an aircraft or laser coil candidate past the level's number (counted afresh in the purchase round,
   the candidate list may come from the cache), so the purchase skips it. */
bool AiImproved_PurchaseOverQuota(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind);
/* Protocol: a purchase was carried out (research, aircraft, laser coils, airport, headquarters). */
void AiImproved_OnPurchase(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind,uint32_t costQ4);

/* Building placement (single player only, a network game keeps the original's rule), both tested in
   ArmyPlacementCollision_TestBuildingAgainstRuntimeList:
   AiImproved_WallChainFor: a wall (class 23) of the player next to a wall counts both with at most
   ARMY_PLACEMENT_WALL_CHAIN_RADIUS_Q12, so the high wall (radius 0.49) can be built piece to piece like the wall
   and the tank trap; independent of "dicht_bauen".
   AiImproved_TightBuildingFor: ki.ini "dicht_bauen = an" (default) and a building of the player (under
   "zuschauen" only what the user places by hand, not what the computer builds for the local faction): building next to building (walls and towers included, wall next to wall excepted)
   with 3/4 of both radii, so they can touch. The AI's own buildings keep the original's spacing; driving and the
   path grids keep the full radius either way. */
bool AiImproved_WallChainFor(uint32_t ownerFactionIndex);

/* Marks a faction's planning turn for its lifetime: what is placed then is the computer's, not the user's. */
struct AiImprovedPlanningTurn {
  AiImprovedPlanningTurn();
  ~AiImprovedPlanningTurn();
  AiImprovedPlanningTurn(const AiImprovedPlanningTurn &) = delete;
  AiImprovedPlanningTurn &operator=(const AiImprovedPlanningTurn &) = delete;
};
bool AiImproved_TightBuildingFor(uint32_t ownerFactionIndex);

/* v17i, ki.ini "tuerme_nur_einheiten = an" (default; single player, never with "Original Thandor"): a tower's own
   target search (AiCombatTarget_SelectBestCandidate) leaves buildings that cannot fire back alone - mines, stores,
   factories, walls. Units and towers stay targets, and an ordered attack on a building is not affected. The user's
   wish of 19.11.2026, after his laser coil shot down the AI's mine at the same place twenty times. */
bool AiImproved_TowerSkipsTarget(const ArmyRuntimeSlot *sourceArmyRuntime,const ArmyRuntimeSlot *candidateArmyRuntime);
/* v18c (ki.ini "gegenseite"): true when targetArmyRuntime is a building of a computer faction whose grace period
   runs and sourceFactionIndex is the player leading the opposing side - its hits do nothing and its units do not
   take it as a target of their own. */
bool AiImproved_GraceShieldsBuilding(FactionRuntimeIndex sourceFactionIndex,const ArmyRuntimeSlot *targetArmyRuntime);
/* v17l, ki.ini "zielwahl = an" (default; single player, never with "Original Thandor"): the automatic target choice of
   every unit and tower, the player's included (the user's wish of 20.11.2026: units shot at buildings for a long time
   and did not turn to the vehicles attacking them). Orders are not affected.
   - TargetChoiceScore (AiCombatTarget_EvaluateCandidateScore): in tiers - the shooter of the last 10 s, then armed
     units and towers, then unarmed units, then buildings that cannot fire back; a target the unit gave up 0.
   - TargetChoiceHoldTicks: an unarmed target that stays the best is held 32 ticks (1.6 s) instead of 512.
   - TargetChoiceNoteHit (shot impact): remembers the shooter and lets an unarmed automatic target go at once.
   - TargetChoiceCheckProgress: a unit outside the AI's own tracking gives up an automatic target it has not hurt in
     reach for 20 s (or one and a half reloads), e.g. one too steep above or below it; true when it gave up. */
bool AiImproved_TargetChoiceActive();
/* v17m (ki.ini "mauern_oeffnen", "mauer_tempofix"; single player, never with "Original Thandor"; the user's wish of
   21.11.2026: at a wall a unit should have the wall open or turn back, not stand and block the way)
   - WallOpensFor (drive_common.cpp, ArmyRuntime_HandleCollisionPartner): a wall or tank trap also lowers for a unit
     of a faction friendly or allied with the wall's owner both ways (the original: own faction only).
   - WallBackOff (move_orders.cpp): when a march ends without getting nearer (AiImproved_MarchMakesNoProgress) and
     a wall that does not open for the unit stands within 1.75 on the target's side, the unit drives 3 units back
     instead of parking in the passage; true with that point.
   - WallTempoFixActive (class_updates.cpp): lowering and raising stop exactly at the end points (the step grows with
     the game speed and could jump over 0 when the speed changed, the wall then rose for ever); a wall already above
     0 drops back. */
bool AiImproved_WallTempoFixActive();
/* ki.ini "auswahl_einheiten": the selection box picks no buildings when it holds units */
bool AiImproved_BoxUnitsOnlyActive();

/* spielhilfen.ini "karte_aufdecken" (ab Werk aus), single player only, never with "Original Thandor": no fog, the
   whole map and everything on it is on view, whoever plays. Only the display: no occupancy byte and no visibility
   history changes, so without it the map looks as explored as before, the save is the same, and the AI and the
   building rules (only on explored ground) do not notice it. */
bool AiImproved_MapRevealed();
/* Ctrl+Alt+A: turns that on or off in the running game, with a message; false when the mod does not act here. */
bool AiImproved_ToggleMapRevealed();

/* spielhilfen.ini "zeitraffer", single player only, never with "Original Thandor": key G raises the number of
   normal simulation steps per timer step (gameplay/session/tick.h, TimeLapse_*) instead of the length of a step. */
bool AiImproved_TimeLapseActive();
/* The message for a changed game speed (1 = normal). */
void AiImproved_ShowTimeLapse(uint32_t factor);

/* ki.ini "mauern_durchfahrt" (gameplay/army/wall_gate.h) */
bool AiImproved_WallPassageActive();
/* v17n (ki.ini "tritium_tempofix"; single player, never with "Original Thandor"): the Tritium burn of one economy step
   (energy above the baseline >> 4, times the game speed) stops at the stock instead of wrapping the unsigned stock to
   about 268 million, which the next step capped at the storage limit (a full store from an empty one). */
bool AiImproved_TritiumTempoFixActive();
/* v17o (ki.ini "boden_angleichen", the user's wish of 22.11.2026; single player, never with "Original Thandor"): the
   ground under a building may differ by up to 2048 (1/2 unit) instead of 1024 from its height; the original's ground
   stamp of a placed structure (FieldGrid_ApplyHeightAtWorldPointAndRefreshNeighbors) then levels it. */
bool AiImproved_GroundLevelingActive();
/* The version of the AI patch (KI-Patch / test packages), in the log ("KI-Patch 17n") and in the main menu after the
   game's version. v18k: the menu says "Open Thandor 1.0.8 + Jdnr 18k", and "+ KI" only while the main mod and ki.ini
   (the computer opponents of this edition) are there (the user's wish of 30.11.2026: a neutral name for players who
   took only the mods). */
#define AI_IMPROVED_VERSION_STRING "18o"
#define AI_IMPROVED_VERSION_TEXT "Jdnr " AI_IMPROVED_VERSION_STRING

/* v18m: the Jdnr Demo build (CMake THANDOR_JDNR_DEMO, the user's wish of 01.12.2026): one file ki.ini next to the
   game holds the computer opponents (level 0 "Original" or 2), their parts, the fixes of the
   game core (Mauer, Tritium), the protocol and Gefecht (Kein Eigenbeschuss, Zielwahl); no mods folder, no tab "Jdnr",
   no own pathing (Crankerer's of 1.0.8), no Spielhilfen, no Gegenseite, no Sandkasten. The user named it
   "Jdnr Demo". */
#ifdef THANDOR_JDNR_DEMO
inline constexpr bool AI_IMPROVED_DEMO = true;
#else
inline constexpr bool AI_IMPROVED_DEMO = false;
#endif
/* v17n (ki.ini "wege_teilen", level >= 1 with a map file): split routes of an attack group (the user's idea of
   19.11.2026: with Ed's route network every unit gets another route to the target, so the crowd does not jam).
   - PlanSplitRoutes (combat.cpp, send_group): for a group of 4 or more units and a target at least 20 fields away,
     up to two detours through the map file's route network (AiMapSites_AlternativeRoutes, 2 from 6 units on);
     returns their number and fills outRoutes.
   - QueueGroupOrderVia: like QueueGroupOrder, but the unit first drives through the one or two points of its detour
     (when its wave is due) and attacks once it is near the last point, has stopped, is under fire, or after 150 s. */
struct AiMapRouteVia;
bool AiImproved_SplitRoutesActive();
int AiImproved_PlanSplitRoutes(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **armies,uint32_t armyCount,
                               ModelRuntimeSlot *targetModelRuntime,AiMapRouteVia *outRoutes);
bool AiImproved_QueueGroupOrderVia(ArmyRuntimeSlot *armyRuntime,GameEntityRuntime *targetRuntime,
                                   ModelRuntimeSlot *targetModelRuntime,uint32_t delayTicks,const AiMapRouteVia *via);
bool AiImproved_WallOpensFor(ArmyRuntimeSlot *wallArmyRuntime,int moverFactionIndex);
bool AiImproved_WallBackOff(WorldRuntimeContext *worldRuntime,int factionIndex,Q12 positionX,Q12 positionY,
                            Q12 targetX,Q12 targetY,Q12 *outX,Q12 *outY);
int32_t AiImproved_TargetChoiceScore(ArmyRuntimeSlot *sourceArmyRuntime,ArmyRuntimeSlot *candidateArmyRuntime,
                                     int32_t candidateScore);
uint32_t AiImproved_TargetChoiceHoldTicks(ArmyRuntimeSlot *targetArmyRuntime,uint32_t originalTicks);
void AiImproved_TargetChoiceNoteAutoTarget(ArmyRuntimeSlot *armyRuntime,ArmyRuntimeSlot *targetArmyRuntime);
void AiImproved_TargetChoiceNoteHit(ArmyRuntimeSlot *hitArmyRuntime,ArmyRuntimeSlot *shooterArmyRuntime);
bool AiImproved_TargetChoiceCheckProgress(ArmyRuntimeSlot *armyRuntime);
/* ki.ini "bau_abstand" (per cent of the original spacing, 50..100, default 75): how close "dicht_bauen" lets the
   player's buildings stand. The user's wish of 09.11.2026 is storage buildings side by side ("Sechseck an
   Sechseck"); how close that is depends on the building, so the number is his to set instead of fixed at 3/4.
   100 is the original spacing; below about 70 the models of large buildings start to overlap on screen.
   Driving and the path grids keep the full radius either way. */
uint32_t AiImproved_TightBuildingPercent();

/* ki.ini "golrathen" (default on, single player only, the user's wish of 05.11.2026): the eighth faction of the
   faction setup page can always be chosen. The original offers it only after Ctrl+F1 (bit 0 of the player's
   colourCycleFlags), which has to be pressed again in every lobby. A network game keeps the original, where the
   number of faction colours has to match between the clients. */
bool AiImproved_GolrathenAlwaysAvailable();

/* ki.ini "baumenue_alle" (default on, single player only, the user's wish of 05.11.2026): the build catalog shows
   every variant of a weapon or tower side by side instead of replacing one with the next. The original hides an
   asset as soon as a linked one is unlocked and buildable (ArmyAssetRecord_HasFactionUnlockedLinkedDefinition), so
   the MK tower disappeared behind the twin cannon and the Taifun's ion gun behind its radar. */
bool AiImproved_ShowAllBuildVariants();

/* Improved AI levels 6 and 7: armour of the AI factions against the player. A hit by a human player's weapon (in
   "zuschauen" the local faction counts as the player) on an object of an AI faction does 100 / armorPercent of its
   damage: 77 % on level 6 (30 % more armour), 50 % in Hell (double armour). Hits between AI factions and repairs
   are unchanged. Called for every share of a shot's damage (ArmyRuntime_ApplyImpactDamageToRuntimeAndParent). */
int32_t AiImproved_ScaleDamageFromPlayer(FactionRuntimeIndex sourceFactionIndex,ModelRuntimeSlot *targetModelRuntime,
                                         int32_t impactValue);
/* v18b: the value AiImproved_ScaleDamageFromPlayer would return, for a display: no protocol line, nothing changed. */
int32_t AiImproved_PreviewDamageFromPlayer(FactionRuntimeIndex sourceFactionIndex,
                                           const ModelRuntimeSlot *targetModelRuntime,int32_t impactValue);
/* v18b: ki.ini "schadensklappe" - the damage flap of the side panel (ui/ingame/damage_flap.h); single player only,
   never with "Original Thandor". */
bool AiImproved_DamageFlapActive();
/* v18c: ki.ini "zielplatz" - every unit of a group its own spot at the target, and the waypoint marker of a selected
   unit at the end of its march instead of at the route point the pathing steers to; single player only, never
   with "Original Thandor". */
bool AiImproved_TargetSlotActive();
/* v18d: ki.ini "friedensvertrag" - the peace treaty of the diplomacy panel: every computer faction still in its grace
   period gets a symbol there, a right click on it ends that faction's grace period (AiImproved_EndPeaceTreaty);
   single player only, never with "Original Thandor". */
bool AiImproved_PeaceTreatyActive();
/* v18g: ki.ini "eigenbeschuss" - "an" as the original (a shot hits the first model in its way, the own ones too),
   "aus" (default) a damaging shot flies through the shooter's own units and buildings, "verbuendete" also through
   those of factions the shooter counts as friends or allies. Single player only, never with "Original Thandor". */
bool AiImproved_FriendlyFireOff();
/* v18g: a damaging shot of shooterArmy flies through candidateArmy (see above); never through the shooter's command
   target, never for armies without a faction. */
bool AiImproved_ShotPassesArmy(const ArmyRuntimeSlot *shooterArmy,const ArmyRuntimeSlot *candidateArmy);
/* v18d: the computer factions (bit 1 << faction) whose peace treaty the diplomacy panel shows: in their grace period
   while the countdown runs; 0 with ki.ini "friedensvertrag = aus". */
uint32_t AiImproved_PeaceTreatyMask();
/* v18d: the player ended the peace treaty with factionIndex in the diplomacy panel: its grace period is over (the
   others keep theirs), with a message. False when there was none. */
bool AiImproved_EndPeaceTreaty(int factionIndex);

/* Units of this asset the planning faction has (workspace 01: on the map, queued or in production). */
uint32_t AiImproved_CountOwnUnitsOfAsset(PckArmyAssetIdCatalog armyAssetId);

/* Defence buildings (ARM 340..379) of the planning faction. The improved AI places up to ProactiveTowerLimit of
   them without an attack (5 / 7 / 9 / 11 / 13 / 15 for levels 2..7; the original only places them where an attack
   happens) at the edge of its base facing the nearest hostile building it has seen (else the map centre), and stops
   buying more in peacetime once placed plus pending ones reach the limit + 2 (the spare ones wait for the next
   attack, as in the original). */
uint32_t AiImproved_ProactiveTowerLimit(FactionRuntimeIndex factionIndex);
/* v18n turmlimit (ki.ini "turmlimit"): all towers together at most three times the level's number (radar tower and
   laser coils count extra), also in an alarm; the Energy of each tower must be there before it is bought. */
uint32_t AiImproved_TowerCap();
/* Entries of the lists of own structures (workspace 00) and units (01): the original's, twice as many on levels 8, 9, more on 10 */
uint32_t AiImproved_StructureListCapacity();
uint32_t AiImproved_UnitListCapacity();
/* Aircraft and laser coils a faction keeps: level + 1, 16 on level 8, no limit from level 9 on */
uint32_t AiImproved_AirAndCoilQuota();
/* From level 9: this AI faction never lacks Energy and burns no Tritium for it. */
bool AiImproved_EndlessEnergy(int factionIndex);
/* Levels 5 and up: the faction has no pump, but Tritium in store or from a friend, so its power plants run */
bool AiImproved_PlantsRunFromStock(FactionRuntimeIndex factionIndex);
/* Levels 5 and up: the faction has neither Tritium nor a pump, its factories come before every other consumer. */
bool AiImproved_FactoriesGetEnergyFirst(int factionIndex);
/* the stock a faction of level 10 is topped up to at every step */
inline constexpr uint32_t AI_IMPROVED_ENDLESS_STOCK_Q4 = 50000u << 4;
/* The time a building or unit takes: for the AI half on level 8, a third on 9, a quarter on 10. */
uint32_t AiImproved_ScaleBuildTicks(int factionIndex,uint32_t buildTicks);
/* How far an army sees at this place: its visibilityRadius, on level 10 more for the AI and less for the player. */
uint32_t AiImproved_SightRadius(const ArmyRuntimeSlot *army,Q12 worldX,Q12 worldY);
/* Level 10: this AI faction's Xenite and Tritium never run out, whatever its storage limit. */
bool AiImproved_EndlessResources(int factionIndex);
bool AiImproved_TowerCapReached(FactionRuntimeIndex factionIndex);
bool AiImproved_TowerEnergyFits(FactionRuntimeIndex factionIndex,const ArmyAssetRecordPrefix *asset);
/* v18n pumpe_zuerst: the pump improvements 1 and 2 come first, while Energy is short for want of Tritium */
bool AiImproved_PumpUpgradeWanted(FactionRuntimeIndex factionIndex);
/* v18n wachen_statt_tuerme: a tower found no place at this point (base side) */
void AiImproved_NoteTowerNoPlace(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
/* v18n wachen_statt_tuerme: one unit guards the place of a tower that waits for Energy or found no place.
   True when the unit is that guard (the caller then leaves it alone). */
bool AiImproved_HandleGuardUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* diplomatie.ini "verbuendete_helfen": a free unit drives to the place where an ally is attacked, stays while the fight
   lasts and returns to its duty. Returns true while the unit helps. */
bool AiImproved_HandleAllyHelpUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* Levels 8 and up: true while the unit holds a mine, a pump or a free deposit outside the base. */
bool AiImproved_HandleGarrisonUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* v18n eine_hauptfabrik: an army of sourceFactionIndex destroyed victimArmy (gameplay/army/damage.cpp) */
void AiImproved_OnKill(int sourceFactionIndex,ArmyRuntimeSlot *victimArmy);
/* v18n sammelpunkt_einheiten: a new unit drives once to the gathering place. True when it was sent. */
bool AiImproved_HandleRallyUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* v18n beschuss: an AI artillery unit's seen hostile tower in reach, nullptr = none */
ArmyRuntimeSlot *AiImproved_BombardTarget(ArmyRuntimeSlot *armyRuntime);
/* v18n geleitschutz: the unit escorts the pioneer (or guards its new site). True when it is part of the escort. */
bool AiImproved_HandleEscortUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);
/* v18n tropfenform: the drop shape in front of factory doors stays free (construction.cpp) */
bool AiImproved_DropShapeActive();
/* v18o tropfenform_ausfahren: a parked unit of the AI inside the drop shape of one of its factory doors drives out
   of it. True when it was sent. */
bool AiImproved_HandleDropShapeUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime);

/* Improved AI from level 2 (the user's wish of 09.11.2026): remote sources are protected too. The towers of the
   improved AI stand at the edge of the base facing the enemy, so a mine or a pump at the other end of the map was
   free for the taking (the user himself puts a flak and a gun tower at every mine).
   AiImproved_UnprotectedRemoteSource: a mine or pump of the planning faction farther than
   AI_IMPROVED_REMOTE_SOURCE_Q12 from the base centre with no defence building of its own within
   AI_IMPROVED_SOURCE_GUARD_Q12 (the nearest such source first). The tower placement puts the next defence
   building there instead of at the base edge, and the level's tower limit grows by one for each uncovered source
   (at most AI_IMPROVED_SOURCE_TOWER_EXTRA), so the base keeps the towers it had. Which tower it is follows the
   purchase scores as everywhere: against aircraft the faction has seen, that is a flak.
   AiImproved_RemoteSourceUnderAttack: the faction's alarm point lies at such a source, so the defenders drive
   out to it (AiUnitBehavior_ScoreFactionAnchorPoint doubles the level's response radius for it; without that a
   mine beyond the radius was never defended).
   Walls are deliberately left out (the user's wish of 09.11.2026: no walled-up base entrances). */
inline constexpr int64_t AI_IMPROVED_REMOTE_SOURCE_Q12 = 16 * 0x1000;
inline constexpr int64_t AI_IMPROVED_SOURCE_GUARD_Q12 = 8 * 0x1000;
inline constexpr int64_t AI_IMPROVED_SOURCE_TOWER_Q12 = 6 * 0x1000;
inline constexpr uint32_t AI_IMPROVED_SOURCE_TOWER_EXTRA = 4;
bool AiImproved_UnprotectedRemoteSource(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY);
/* The tower placement found no building cell near this source: it is left out for five minutes, and the tower
   goes to the base edge as before (AiConstructionPlanner_PlaceDefenceTowardThreat). Without this a bought tower
   stayed unplaced for good and blocked the next purchase. */
void AiImproved_NoteSourceGuardFailed(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
bool AiImproved_RemoteSourceUnderAttack(FactionRuntimeIndex factionIndex);
/* Improved AI: a mine or pump of the faction was destroyed and its deposit is free again: the extractor is built
   again before research and army (twice its weight), until the faction has as many as it once had. */
void AiImproved_BoostLostSourceRebuild(FactionRuntimeIndex factionIndex);

/* Improved AI: defence mode. When the faction has seen (workspace 02, never the unseen hostiles of workspace 03) a
   hostile army of at least 6 units that beats its own army on numbers or on armour by a factor of two (a swarm of
   cheap light vehicles wins on numbers long before it wins on armour), it reacts for three minutes after that
   sighting: AiImproved_ProactiveTowerLimit grows by 4, defence buildings are bought with
   AiImproved_DefenceWeightFactor times their weight, and no attack group leaves the base, so the collected units
   hold their guard posts instead (the counter the towers carry is the one the purchase scores pick against the
   classes it has seen: machine guns against a swarm of light vehicles, not a rocket ramp). */
bool AiImproved_DefenceMode(FactionRuntimeIndex factionIndex);
uint32_t AiImproved_DefenceWeightFactor(FactionRuntimeIndex factionIndex);
uint32_t AiImproved_CountPlacedDefenceBuildings();
uint32_t AiImproved_CountPendingDefenceBuildings();
/* An own defence building stands within this Manhattan distance of the point. */
bool AiImproved_DefenceBuildingNear(Q12 worldX,Q12 worldY,int64_t radiusQ12);
/* Where the enemy is expected as far as the faction has seen (workspace 02 only, so nothing it never saw): the
   seen hostile building nearest to the point, else the nearest hostile in sight, else the centre of the map. */
bool AiImproved_NearestThreat(Q12 worldX,Q12 worldY,Q12 *outThreatX,Q12 *outThreatY);
/* The planning faction's headquarters (else its first structure). */
bool AiImproved_FactionBaseCentre(Q12 *outWorldX,Q12 *outWorldY);

/* Score of the research of a technology whose definition is neither a unit nor a ground vehicle class; the
   original returns the definition address there. */
uint32_t AiImproved_OtherTechnologyScore(uint32_t baseCandidateScore);

/* Improved AI: the collected idle units were not sent to an attack (too few, too weak, grace period, no target):
   the armed ground units and gliders among them take position on a ring around a guard post at the edge of the
   base facing the threat (AiImproved_NearestThreat: only what the faction has seen), up to 8 world units from the
   headquarters, instead of standing in a clump in the middle of the base. */
/* Levels 5 and up: a unit on the move that has no task but its place at home, fit for an attack. */
bool AiImproved_UnitOnlyAtHome(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *army);
void AiImproved_PositionIdleDefenders(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount);

/* Improved AI: a group attack leaves in waves, light units first. The original sends the whole group at once; a
   large group (up to a third of the army) then starts from its guard posts all in the same moment, and in a
   cramped base or a pass the units block each other (Asgard: 24 units at the gate for 40 minutes).
   AiImproved_SortGroupLightFirst puts the group in order (fastest first, among equally fast ones the lighter
   armour first), so the light units lead and screen the heavy ones that follow. AiImproved_AttackWaveDelay gives
   the delay of the unit at that place in the order: at least AI_IMPROVED_ATTACK_WAVE_SIZE units per wave and at
   most AI_IMPROVED_ATTACK_WAVE_COUNT waves (a large group has larger waves), one wave every
   AI_IMPROVED_ATTACK_WAVE_TICKS; the last wave thus leaves after 10 s, well before a held unit could count as
   stuck (AI_IMPROVED_STUCK_TICKS, 15 s). AiImproved_QueueGroupOrder holds back a unit's attack order for that long;
   false when the queue is full, and the caller sends it at once. The held orders go out in
   AiImproved_OnSimulationStep, unless the unit or the target is gone or the unit got another order meanwhile. */
inline constexpr uint32_t AI_IMPROVED_ATTACK_WAVE_SIZE = 4;
inline constexpr uint32_t AI_IMPROVED_ATTACK_WAVE_COUNT = 5;
inline constexpr uint32_t AI_IMPROVED_ATTACK_WAVE_TICKS = 50; /* 2.5 s */
void AiImproved_SortGroupLightFirst(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount);
uint32_t AiImproved_AttackWaveSize(uint32_t groupSize);
uint32_t AiImproved_AttackWaveDelay(uint32_t orderIndex,uint32_t groupSize);
bool AiImproved_QueueGroupOrder(ArmyRuntimeSlot *armyRuntime,GameEntityRuntime *targetRuntime,
                                ModelRuntimeSlot *targetModelRuntime,uint32_t delayTicks);

/* A group attack was sent (for the log and the attack bookkeeping; the units' "standing still" clocks restart,
   since they waited in the base until now). maxWaveDelayTicks is the delay until the final wave leaves. */
void AiImproved_OnGroupAttack(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,uint32_t unitCount,
                              ModelRuntimeSlot *targetModelRuntime,uint32_t maxWaveDelayTicks = 0);

/* True while the faction's previous attack wave sequence is still launching or its per-level post-wave pause
   has not elapsed yet. */
bool AiImproved_GroupAttackPaused(FactionRuntimeIndex factionIndex);
uint32_t AiImproved_AttackPauseTicks();

/* Cooldown in simulation ticks (20 TPS) for air-raid siren and aircraft bomb-impact alerts; UINT32_MAX = muted. */
uint32_t AiImproved_AirAlertCooldownTicks();

/* True when the shared static Flow Field for large armies (>6 units) is enabled. */
bool AiImproved_FlowFieldActive();

/* Briefing sliders (single-player only, ignored in network games and "Original Thandor"):
   - Aggression (50..200 %, default 100): scales AI post-wave pause, wave cadence, and group attack threshold.
   - Player extraction (50..250 %, default 100): scales human Xenite & Tritium extraction rate. */
uint32_t AiImproved_AggressionPercent();
uint32_t AiImproved_PlayerExtractionPercent();
void AiImproved_SetBriefingAggressionPercent(int percent, bool persist);
void AiImproved_SetBriefingPlayerExtractionPercent(int percent, bool persist);

/* Improved AI: a deposit that no building of the faction can ever reach (not placeable now and beyond the reach of
   the storage chain) is only opened by the pioneer vehicle, whose base carries its own building area. While such a
   deposit exists and the faction has no pioneer on the map, queued or waiting, the pioneer vehicle and its
   technology are bought at three times their weight, at most once every five minutes so that a deposit nobody can
   reach does not swallow one pioneer after the other. */
void AiImproved_BoostPioneerForFarDeposit(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);
void AiImproved_ExtractorsFirst(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* Squared distance between two world points (Q12), for the placement rules of the construction planner. */
int64_t AiImproved_DistanceSquaredQ12(Q12 ax,Q12 ay,Q12 bx,Q12 by);

/* Diagnostic log of AI decisions (ki.ini "protokoll = an"), written to thandor.log. */
bool AiImproved_LogEnabled();
/* v17, walls: the game's wall seed (16 bits, saved with the game, drawn when first asked for): which of a narrow
   place's rows a faction walls up is drawn from it, so the walls stand somewhere else in every game and stay where
   they are within one. OPEN_THANDOR_AI_WALL_SEED fixes it for tests. */
uint32_t AiImproved_WallSeed();
/* v17, walls: the faction may spend on walls now - an AI faction of the improved AI with a headquarters, a mine, a
   pump and a light factory, on a map with a site file. */
bool AiImproved_WallsAllowed(FactionRuntimeIndex factionIndex);
/* v17, walls: the cheapest wall technology a building of the faction offers now, 0 when none. */
uint32_t AiImproved_WallResearchOffered(FactionRuntimeIndex factionIndex);

/* v17: the faction buys no new aircraft for now (its hangar was full, AiImproved_AircraftWanted). */
bool AiImproved_AircraftLocked(FactionRuntimeIndex factionIndex);
/* v17: the vehicles of the attack candidate count one and a half times - during the aircraft lock and always on
   level 7. */
bool AiImproved_VehiclesCountMore(FactionRuntimeIndex factionIndex);
/* v17, ki.ini "baumenue_alle": an unarmed vehicle whose armed successor is on offer leaves the build menu again, as
   in the original (the user's wish of 12.11.2026); the other replaced variants stay. */
bool AiImproved_BuildVariantHidden(uint32_t armyAssetId);

/* v17 (the user's wish of 14.11.2026): nobody builds inside an opponent's base, the player neither. A place for a
   building of a human player (single player, improved AI) is refused when it lies in the building zone of a
   building of a faction that is not on the player's side and that building is nearer than every building of the
   player's own faction - the nearer base owns the place, so a base that reaches across a ridge keeps its side. */
bool AiImproved_PlayerPlacementInEnemyBase(FactionRuntimeIndex ownerFactionIndex,Q12 worldX,Q12 worldY,
                                           WorldRuntimeContext *worldRuntime);

void AiImproved_Log(const char *format, ...);

/* Path log (ki.ini "wege_protokoll", the user's wish of 05.11.2026): writes into the same protocol file what the
   route planning did, so a unit that does not arrive can be followed.
     aus        nothing (default)
     blockiert  only the cases that go wrong: a start cut off from its target (the route planning then looks for a
                substitute target) and a unit that has stood still for 15 s on its way
     alle       every route a unit of any faction plans, with start, target and outcome
   It only reads and writes text; the game runs the same with it on and off. */
enum AiImprovedPathLogLevel { AI_IMPROVED_PATH_LOG_OFF = 0, AI_IMPROVED_PATH_LOG_BLOCKED = 1,
                              AI_IMPROVED_PATH_LOG_ALL = 2 };
int AiImproved_PathLogLevel();
bool AiImproved_PathLogBlocked();   /* level blockiert or alle */
bool AiImproved_PathLogAll();       /* level alle */
void AiImproved_LogPath(const char *format, ...);

/* Repairs: a march that makes no progress ends. The original's movement step plans the route again every time a
   unit reaches the end of its route without standing within one field of its target. When the target is cut off
   (a building went up around the unit, the target lies behind a wall), the route planning sends the unit to the
   cell of its own region nearest to the target - where it already stands - and the step starts over, about three
   times a second for the rest of the game, each time flooding the whole reachable map (level-7 run of
   10.11.2026: 760 such requests in four minutes for one tank behind a new tower).
   The movement step calls this right before it would plan again: true when the unit asked for the same target
   three times in a row within a few seconds without having come half a field nearer to it. The march then ends
   where the unit stands. A march that gets nearer step by step (a far target on a large map) is left alone. */
bool AiImproved_MarchMakesNoProgress(const void *unitKey,int factionIndex,Q12 targetWorldX,Q12 targetWorldY,
                                     Q12 positionWorldX,Q12 positionWorldY);

/* Protocol of a purchase round (AiPurchasePlanner_ExecuteAffordableCandidates) while the faction's Xenite storage is
   at least 90 % full, at most every 5 minutes per faction: Begin returns true when this round is logged, Note
   records one candidate in sort order (outcome 0 bought, 1 no free producer, 2 not affordable: saves up,
   3 dearer than the storage: skipped, 4 not affordable with full storage: skipped), End writes the line.
   Reads only; the game runs the same with and without it. */
bool AiImproved_PurchaseLogBegin(FactionRuntimeIndex factionIndex);
void AiImproved_PurchaseLogNote(uint32_t weightedScoreAndKind,uint32_t entityIdAndMultiplicity,uint32_t costQ4,
                                int outcome);
void AiImproved_PurchaseLogEnd(FactionRuntimeIndex factionIndex);

#endif /* THANDOR_GAMEPLAY_AI_IMPROVED_H */
