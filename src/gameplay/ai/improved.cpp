/*
 * Open Thandor
 * File: src/gameplay/ai/improved.cpp
 * Improved AI for the Thandor remake (not part of the original game): the settings (ki.ini), the AI repairs, the
 * grace period and the improved AI of levels 2..7 (see improved.h). With level 0 or 1, repairs off and no grace
 * period nothing here changes the original AI, and networked sessions always run that way.
 * Integer arithmetic only, so the decisions stay deterministic.
 */

#include <mutex>
#include <string>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vector>
#include <thandor/thandor.h>
#include <thandor/world/pathing/own_search.h>
#include <thandor/gameplay/ai/construction.h>
#include <thandor/gameplay/ai/improved.h>
#include <thandor/gameplay/ai/diplomacy.h>
#include <thandor/gameplay/ai/map_sites.h>
#include <thandor/gameplay/ai/base_reach.h>
#include <thandor/gameplay/ai/planning.h>
#include <thandor/assets/army/catalog.h>
#include <thandor/core/settings/original_mode.h>
#include <thandor/core/settings/persistent.h>
#include <thandor/gameplay/army/evade.h>
#include <thandor/gameplay/army/lines.h>
#include <thandor/gameplay/sandbox/sandbox.h>
#include <thandor/gameplay/session/enemy_side.h>
#include <thandor/gameplay/session/tick.h>
#include <thandor/gameplay/ai/territory_core.h>
#include <thandor/gameplay/ai/friendly_fire_core.h>
#include <thandor/gameplay/ai/mod_settings_core.h>
#include <thandor/platform/bootstrap/image.h>

/* ------------------------------------------------------------------------------------------------------------ */
/* Constants                                                                                                    */

/* game ticks per second at normal speed */
static constexpr uint32_t AI_IMPROVED_TICKS_PER_SECOND = 20;

/* A unit counts as moved when it is this far from the position it was last seen moving at. */
static constexpr int64_t AI_IMPROVED_MOVE_EPSILON_Q12 = Q12_ONE;
/* Target tracking: a condition drop of 1 % counts as progress. */
static constexpr Q12 AI_IMPROVED_PROGRESS_CONDITION_Q12 = Q12_ONE / 100;
/* No damage for 20 s (at least one and a half reloads + 5 s) although the target is in reach: give it up. */
static constexpr uint32_t AI_IMPROVED_STALL_IN_REACH_TICKS = 20 * AI_IMPROVED_TICKS_PER_SECOND;
/* Out of reach and standing still without damage for 30 s: give it up. */
static constexpr uint32_t AI_IMPROVED_STALL_OUT_OF_REACH_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;
/* A given-up target is ignored by the unit for 4 minutes (up to three at a time), by the faction's attack groups
   for 3 minutes. */
static constexpr uint32_t AI_IMPROVED_IGNORE_UNIT_TICKS = 4 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_IGNORE_FACTION_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* A group-assigned unit without a target order that has stood still for 30 s is free for a new group. */
static constexpr uint32_t AI_IMPROVED_GROUP_IDLE_RELEASE_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;
/* A unit that has not moved for 15 s on its way counts as stuck (it may then shoot the wall in its way). */
static constexpr uint32_t AI_IMPROVED_STUCK_TICKS = 15 * AI_IMPROVED_TICKS_PER_SECOND;
/* Grace period: an armed human unit this close to a core building of an AI faction is in its base. */
static constexpr int64_t AI_IMPROVED_GRACE_BASE_RADIUS_Q12 = 12 * (int64_t)Q12_ONE;
/* Foreign territory: the support radius of a foreign building plus this margin, where that building is nearer
   than every building of the planning faction. */
static constexpr int AI_IMPROVED_FOREIGN_MARGIN_Q12 = 2 * Q12_ONE;

/* Deposits the storage chain tried to reach and failed: the user's game showed the same deposit started 14 times
   and given up 11 times, always without a single building, while the faction's Tritium deposit stayed unused.
   A deposit that failed AI_IMPROVED_BRIDGE_FAILED_FOR_GOOD times is left alone for the rest of the game. */
static constexpr int AI_IMPROVED_BRIDGE_FAILED_SITES = 8;
static constexpr uint32_t AI_IMPROVED_BRIDGE_FAILED_FOR_GOOD = 2;
static constexpr int AI_IMPROVED_FACTION_IGNORED_TARGETS = 8;
/* Targets at which units stood within weapon range without doing any damage (a building behind a terrain edge, on
   a plateau, across lava): once this many different units of the faction have reported the same target, the whole
   faction leaves it alone for AI_IMPROVED_NO_DAMAGE_TICKS instead of each unit trying again every few minutes.
   Seen in the user's game: 284 reports, nearly all of them against one single building. */
static constexpr int AI_IMPROVED_NO_DAMAGE_TARGETS = 12;
static constexpr uint32_t AI_IMPROVED_NO_DAMAGE_REPORTS = 2;
static constexpr uint32_t AI_IMPROVED_NO_DAMAGE_TICKS = 20 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* Places a group could not reach (its units stood still out of reach): no group targets within this distance
   of one for 10 minutes. */
static constexpr int AI_IMPROVED_UNREACHABLE_AREAS = 6;
static constexpr int64_t AI_IMPROVED_UNREACHABLE_RADIUS_Q12 = 8 * (int64_t)Q12_ONE;
static constexpr uint32_t AI_IMPROVED_UNREACHABLE_TICKS = 10 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* Defence mode: the faction has seen a hostile army at least this many times its own strength (sum of the units'
   maximum health), with at least this many hostile units, and reacts for this long after the last such sighting. */
static constexpr uint32_t AI_IMPROVED_THREAT_FACTOR = 2;
static constexpr uint32_t AI_IMPROVED_THREAT_MIN_UNITS = 6;
static constexpr uint32_t AI_IMPROVED_THREAT_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* The AI waits at most this long for a big attack group; after that the level's group is enough. */
static constexpr uint32_t AI_IMPROVED_GROUP_WAIT_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* extra defence buildings allowed while the mode lasts, and the factor on their purchase weight */
static constexpr uint32_t AI_IMPROVED_THREAT_EXTRA_TOWERS = 4;
static constexpr uint32_t AI_IMPROVED_THREAT_TOWER_WEIGHT = 3;
static constexpr int AI_IMPROVED_CORE_POSITIONS = 48;
static constexpr int AI_IMPROVED_FOREIGN_STRUCTURES = 256;

/* A unit counts as at home within this distance of the home point. */
static constexpr int64_t AI_IMPROVED_HOME_RADIUS_Q12 = 12 * (int64_t)Q12_ONE;

/* Armed hostiles within this Manhattan distance of a group target count as its defence (the weapons reach 1..13
   world units, the Laserspule's shot about 13.4). */
static constexpr int64_t AI_IMPROVED_DEFENCE_RADIUS_Q12 = 14 * (int64_t)Q12_ONE;

/* Group target score = base * scale / (scale + distance in world units): DISTANCE_SCALE for buildings,
   MOBILE_DISTANCE_SCALE for units (they move away and are better left to the per-step target choice when far). */
static constexpr int64_t AI_IMPROVED_DISTANCE_SCALE = 48;
static constexpr int64_t AI_IMPROVED_MOBILE_DISTANCE_SCALE = 24;

/* A shooter at least this far from what it hit fires from afar (artillery, long-range towers): the defenders of
   the improved AI drive at it for AI_IMPROVED_RESPONSE_TICKS after its last hit. */
static constexpr int64_t AI_IMPROVED_DISTANT_SHOOTER_Q12 = 6 * (int64_t)Q12_ONE;
static constexpr uint32_t AI_IMPROVED_RESPONSE_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;

/* From these levels on: the second headquarters and power plant, at least one heavy factory. */
static constexpr int AI_IMPROVED_RESERVE_BASE_LEVEL = 4;
/* from this level on a full Xenite storage puts the idle factories to work (AiImproved_IdleFactoriesActive) */
static constexpr int AI_IMPROVED_IDLE_FACTORY_LEVEL = 4;
static constexpr int AI_IMPROVED_HEAVY_FACTORY_LEVEL = 5;
/* From this level on: aircraft, laser coils and the research sweep (also for the original AI of level 1). */
static constexpr int AI_IMPROVED_EXTRAS_LEVEL = 1;
/* The aircraft (ARM 240 Kraehe, 242 Habicht, 244 Adler). */
static constexpr uint32_t AI_IMPROVED_AIRCRAFT_FIRST_ASSET = 240;
static constexpr uint32_t AI_IMPROVED_AIRCRAFT_LAST_ASSET = 249;
/* Aircraft one airport's hangar holds (stock pads), and the pause between two air strikes of a faction. */
static constexpr uint32_t AI_IMPROVED_HANGAR_AIRCRAFT = 6;
static constexpr uint32_t AI_IMPROVED_AIRCRAFT_LAUNCH_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* At most one aircraft bought per faction in this time (lost aircraft are replaced, but the ground army keeps
   its share: in Hell a faction bought 62 Adler in two hours). */
static constexpr uint32_t AI_IMPROVED_AIRCRAFT_PURCHASE_TICKS = 120 * AI_IMPROVED_TICKS_PER_SECOND;
/* From this level on: air strikes on every kind of building; radar Goliaths for reconnaissance. */
static constexpr int AI_IMPROVED_AIR_ALL_BUILDINGS_LEVEL = 3;
static constexpr int AI_IMPROVED_RADAR_LEVEL = 3;
/* A radar Goliath's post: this share of the way from the base toward the nearest hostile it has seen, at most
   AI_IMPROVED_RADAR_POST_MAX_Q12 from the base; it drives again when it stands farther than the slack from it. */
static constexpr int64_t AI_IMPROVED_RADAR_POST_SHARE_PERCENT = 40;
static constexpr int64_t AI_IMPROVED_RADAR_POST_MAX_Q12 = 24 * (int64_t)Q12_ONE;
static constexpr int64_t AI_IMPROVED_RADAR_POST_SLACK_Q12 = 4 * (int64_t)Q12_ONE;

/* ------------------------------------------------------------------------------------------------------------ */
/* Settings                                                                                                     */

struct AiImprovedSettings {
  int level;          /* 0..7 */
  bool repairs;
  int graceMinutes;   /* -1 = by level */
  bool log;
  bool spectate;      /* the computer plays the local faction too */
  bool evade;         /* standing vehicles make way in narrow places (gameplay/army/evade.h) */
  bool formation;     /* a group's move target is spread over free spots instead of one point */
  bool record;        /* the player's actions in a file of their own (gameplay/session/player_record.h) */
  bool waves;         /* an AI group attack leaves in waves, light units first (AiImproved_AttackWaveDelay) */
  bool tightBuilding; /* the player's buildings may stand closer together (AiImproved_TightBuildingFor) */
  int tightPercent;   /* per cent of the original spacing for the player's buildings (AiImproved_TightBuildingPercent) */
  bool golrathen;     /* the eighth faction is always on offer (AiImproved_GolrathenAlwaysAvailable) */
  bool allBuildVariants; /* the build catalog shows every variant (AiImproved_ShowAllBuildVariants) */
  int pathLog;        /* path log: 0 off, 1 only blocked units, 2 every route (AiImproved_PathLogLevel) */
  bool factionMerge;  /* two AI factions may merge into one as in the original (AiImproved_FactionMergeAllowed) */
  bool shareResearch; /* better research sharing with allies (AiImproved_ShareResearchImproved) */
  bool spectateSeesAll; /* while spectating the view shows what any faction sees (AiImproved_SpectatorSeesAll) */
  /* v17k: modules (ki.ini, section "Module"); each one off takes that part of the improved AI away, level 1 and up */
  bool moduleAircraft;      /* flugzeuge: airport, aircraft, air strikes */
  bool moduleSpecialLab;    /* spezial_labor: the special research laboratory (ARM 320) */
  bool moduleLaserCoils;    /* laserspulen: the laser coil quota (ARM 345) */
  bool moduleRadar;         /* radar: radar Goliath, radar tower, AR-R silo */
  bool moduleRepairUnits;   /* reparaturfahrzeuge */
  bool moduleWalls;         /* mauern: the wall rows of the map file */
  bool moduleTowerRenewal;  /* tuerme_erneuern: outdated towers are pulled down for better ones */
  bool moduleArmour;        /* panzerbonus: levels 6 and 7, more armour against the player */
  bool moduleMapFile;       /* kartendatei: ki-plaetze (routes, wall rows, tower places, narrow places) */
  bool moduleRidges;        /* v17p huegelketten: base sites only in the own land (AiImproved_BaseSiteInsideBase) */
  bool moduleEnergy;        /* v17q energie: no consumer without Energy, finished laboratories go (AiImproved_BalanceEnergy) */
  bool moduleGathering;     /* v17q sammelplatz: a free gathering place in the base (AiImproved_ChooseGatheringPlace) */
  bool moduleWallBorder;    /* v17r mauergrenze: the own land ends at the own walls (AiImproved_CutLandAtOwnWalls) */
  bool moduleSeenOnly;      /* v17s nur_gesehenes: the unseen hostiles of workspace 03 are never used */
  bool moduleFreshList;     /* v17s kaufliste: the candidate list is rebuilt every planning pass */
  bool moduleAlarmNow;      /* v17s alarm_sofort: busy units are looked at again when an alarm starts */
  bool allyYield;           /* v17s ausweichen_verbuendete (AiImproved_AllyYieldActive) */
  /* v17t: the own pathing of the own edition (gameplay/army/lines.h), single player, never with "Original Thandor" */
  bool lines;               /* linien: long trips along Ed's route network, a group spread once over its lines */
  bool singleFile;          /* hintereinander: in a narrow place one direction at a time, one behind the other */
  bool noPush;              /* nicht_wegschieben: the plans of other units no longer send standing units away */
  bool reverse;             /* zuruecksetzen: a unit in the way backs off, a unit stuck backs off by itself */
  bool column;              /* kolonne (from Open Thandor Rust, 6.12.2026): vehicles of one march order are one column,
                               never oncoming traffic for each other (Lines_SameMarch) */
  /* v17u: the own core of driving (gameplay/army/drive_own.h), single player, never with "Original Thandor" */
  bool curves;              /* kurven: drive on while turning, a curve instead of turning on the spot */
  bool waitFor;             /* warten: a moving own or allied unit in the way is waited for, not planned around */
  bool jamPass;             /* stau_durchfahren: AI units long in a jam drive through their own (army/jam_pass.h) */
  bool repairFirst;         /* reparatur_vorfahrt: damaged AI units on the way home go first in narrow sections */
  bool gatherOutside;       /* sammeln_draussen: three of four new units gather beyond the first narrow section */
  bool arrive;              /* ankommen: next to a target friendlies occupy the unit has arrived */
  bool glider;              /* gleiter: a glider keeps its speed at a route point when the direction stays */
  bool spacing;         /* v17j: keep a gap to the unit ahead in narrow places (ArmyEvade_HoldForUnitAhead) */
  bool keepMouse;       /* maus_im_fenster (from Open Thandor Rust, 6.12.2026): in battle the pointer stays inside the
                           game window while it has the focus (platform/sdl3/input.cpp) */
  bool scoreWindow;     /* punkte_fenster (from Open Thandor Rust, 6.12.2026): the faction points (key O) in a small
                           window, lightened colours with a dark outline (objective_overlay.cpp, hud.cpp) */
  bool keepAlliance;    /* buendnis_halten (from Open Thandor Rust, 6.12.2026): a hit starts no war between allies,
                           with any other party only an explicit attack on it (ShotRuntime_ApplyArmyHit...) */
  bool diplomacy[6];    /* ki_diplomatie, kapitulation, verrat, verbuendete_helfen, rohstoffe_schenken, diplomatie_filme
                           (diplomacy.cpp) */
  bool grafikSmoothing; /* grafik.ini glaettung (from Open Thandor Rust): the battle drawn at twice the width and height
                           and averaged down (platform/sdl3/gpu_renderer.cpp, RecordGrafikScene) */
  bool grafikOutlines;  /* grafik.ini konturen (from Open Thandor Rust): dark contours at depth steps */
  bool grafikTextureFilter; /* grafik.ini texturfilter (as in Open Thandor Rust): textures filtered (bilinear, mip
                               levels, anisotropic) instead of the nearest texel (gpu_renderer.cpp, "texture filter") */
  bool grafikGround;    /* grafik.ini boden (as in Open Thandor Rust): the ground follows the world instead of the
                           triangles' mirrored texture coordinates, with a second layer and soft tone changes */
  bool grafikWater;     /* grafik.ini wasser (as in Open Thandor Rust): two layers of the water picture drift */
  bool grafikSky;       /* grafik.ini himmel (as in Open Thandor Rust): a dim evening sky beyond the map edge */
  bool grafikSlopes;    /* grafik.ini haenge (as in Open Thandor Rust): steep ground takes its texture from the side */
  bool grafikModelDetail; /* grafik.ini modelldetails (as in Open Thandor Rust): models keep their near geometry */
  bool grafikUltraSmoothing; /* grafik.ini ultra_glaettung: 3x supersampling (9 samples/pixel) */
  bool grafikTextureRelief;  /* grafik.ini textur_relief: procedural micro-relief + CAS + metallic sheen */
  bool grafikContactShadows; /* grafik.ini kontaktschatten: Contact AO + live-sun cast shadows */
  bool grafikBloom;          /* grafik.ini bloom: multi-pass half-res glow */
  bool grafikAtmosphere;     /* grafik.ini atmosphaere: balanced contrast + subtle horizon depth */
  bool towersOnlyUnits; /* v17i: towers pick units and armed buildings on their own, no other building
                           (AiImproved_TowerSkipsTarget) */
  bool wallsOpen;       /* v17m: walls lower for allied units too; a unit whose march ends at a wall that does not
                           open for it backs off (AiImproved_WallOpensFor, AiImproved_WallBackOff) */
  bool tritiumTempoFix; /* v17n: the Tritium burn of one economy step never exceeds the stock
                           (AiImproved_TritiumTempoFixActive, economy.cpp) */
  bool wallsPassage;    /* mauern_durchfahrt: a lowered wall lets every unit through it opens for (army/wall_gate.h) */
  bool wallTempoFix;    /* v17m: walls stop exactly at their end points at every game speed
                           (AiImproved_WallTempoFixActive) */
  bool targetChoice;    /* v17l: every unit's own target choice prefers armed targets, turns to its attacker and
                           gives up a target it cannot hurt (AiImproved_TargetChoice...) */
  bool splitRoutes;     /* v17n: an attack group spreads over several routes of the map file's route network
                           (AiImproved_PlanSplitRoutes) */
  bool groundLeveling;  /* v17o: buildings may stand on twice as uneven ground; the original's ground stamp of a
                           placed structure levels it (AiImproved_GroundLevelingActive, placement_tests.cpp) */
  /* v17v: the own search of the route plans (world/pathing/own_search.h) and stricter building places */
  bool aStar;           /* astar: the cost field with A* towards the mover instead of the flood in every direction */
  bool regions;         /* regionen: a target in another area of ground is replaced at once */
  bool roundWalls;      /* mauern_umfahren: the search drives round walls that do not open for the mover */
  bool strictSites;     /* bauplatz_streng: factory doors not towards a slope (up or down), parked units not built in;
                           only after a wait the old last step */
  /* v17w: look-ahead and mutual avoidance (gameplay/army/lookahead.h, avoid.h) */
  bool lookahead;       /* vorausschau: several route points from one plan, taken without stopping */
  bool avoidMoving;     /* ausweichen_fahrend: moving units steer round each other before they meet (RVO) */
  /* v18: the opposing side of a campaign mission (gameplay/session/enemy_side.h) */
  int enemySide;        /* gegenseite: 0 aus, 1 auto (the strongest opposing faction), 2..7 that faction */
  /* v18b: the damage flap of the side panel (ui/ingame/damage_flap.h) */
  bool damageFlap;      /* schadensklappe: the plate below the THANDOR logo opens while the pointer is on a target */
  /* v18c: the target slot of a move order (gameplay/selection/commands.cpp, ui/ingame/preview_markers.cpp) */
  bool targetSlot;      /* zielplatz: own spot for every unit of a group, the marker at the final target */
  bool campaignColours; /* kampagne_farbwahl: faction and colours before a mission of Nimm 2 and Luke */
  bool boxUnitsOnly;    /* auswahl_einheiten: the selection box leaves buildings and walls out when it holds units
                           (ui/ingame/world_input.cpp) */
  bool timeLapse;       /* zeitraffer: key G runs more normal steps, up to x20 (gameplay/session/tick.h) */
  bool mapRevealed;     /* karte_aufdecken: no fog, the whole map is on view (AiImproved_MapRevealed) */
  /* v18d: the peace treaty of the diplomacy panel (ui/ingame/hud.cpp) */
  bool peaceTreaty;     /* friedensvertrag: a symbol per faction in its grace period, right click ends it */
  /* v18g: friendly fire (world/shots/flight.cpp) */
  int friendlyFire;     /* eigenbeschuss: 0 an (original), 1 aus (own pass), 2 verbuendete (own and allies pass) */
  /* v18i: the pathing mod's choice (world/pathing/mode.cpp) */
  int pathChoice;       /* wegfindung: 0 none (the 1.0.8 checkbox decides), 1 crankerer, 2 jandrenator */
  /* v18n */
  int extractionSetting;    /* foerderung: -1 by level, else per cent (100 = as in the original) */
  bool humanUpgradeBonus;   /* ausgleich: the player's mine and pump upgrades bring more by level */
  bool moduleTowerLimit;    /* turmlimit */
  bool modulePumpFirst;     /* pumpe_zuerst */
  bool moduleGuards;        /* wachen_statt_tuerme */
  bool moduleMainFactory;   /* eine_hauptfabrik */
  bool moduleDropShape;     /* tropfenform */
  bool moduleEscort;        /* geleitschutz */
  bool moduleSecondBase;    /* zweite_basis */
  bool moduleRallyUnits;    /* sammelpunkt_einheiten */
  bool moduleBombard;       /* beschuss */
  bool moduleLossCounter;   /* konter_verluste */
  bool moduleDropShapeExit; /* tropfenform_ausfahren (v18o) */
  int maxUnitsSetting;      /* max_fahrzeuge: 0 = by level, else 15..256 */
  bool attackPause;         /* angriffspause: wait after all waves of a group launched */
  uint32_t attackPauseSeconds[AI_IMPROVED_LEVEL_MAXIMUM + 1]; /* angriffspause_1..10 */
  int airAlertSeconds;      /* flugzeug_alarm: seconds between air-raid alerts (-1 = off) */
  bool flowField;           /* stroemungsfeld: shared static flow field for large armies */
  int aggressionPercent;    /* ki_aggressivitaet: 50..200 % briefing slider (100 = level default) */
  int playerExtractionPercent; /* spieler_foerderung: 50..250 % briefing slider (100 = normal) */
  AiBehaviour behaviourByColor[8]; /* verhalten_1..8: configured per-color AI doctrine (level >= 2) */
};

/* The defaults of every setting in one place: AiImproved_LoadSettings starts from these, so a key that ki.ini
   does not mention keeps its default instead of silently becoming false. */
static constexpr AiImprovedSettings AI_IMPROVED_DEFAULT_SETTINGS = {
    AI_IMPROVED_LEVEL_ORIGINAL, /* level */
    true,                       /* repairs */
    -1,                         /* graceMinutes: by level */
    false,                      /* log */
    false,                      /* spectate */
    true,                       /* evade */
    true,                       /* formation */
    true,                       /* record */
    true,                       /* waves */
    true,                       /* tightBuilding */
    75,                         /* tightPercent */
    true,                       /* golrathen */
    true,                       /* allBuildVariants */
    AI_IMPROVED_PATH_LOG_OFF,   /* pathLog */
    false,                      /* factionMerge: no merge between AI factions */
    true,                       /* shareResearch */
    true,                       /* spectateSeesAll */
    true,                       /* moduleAircraft */
    true,                       /* moduleSpecialLab */
    true,                       /* moduleLaserCoils */
    true,                       /* moduleRadar */
    true,                       /* moduleRepairUnits */
    true,                       /* moduleWalls */
    true,                       /* moduleTowerRenewal */
    true,                       /* moduleArmour */
    true,                       /* moduleMapFile */
    true,                       /* moduleRidges */
    true,                       /* moduleEnergy */
    true,                       /* moduleGathering */
    true,                       /* moduleWallBorder */
    true,                       /* moduleSeenOnly */
    true,                       /* moduleFreshList */
    true,                       /* moduleAlarmNow */
    true,                       /* allyYield */
    true,                       /* lines */
    true,                       /* singleFile */
    true,                       /* noPush */
    true,                       /* reverse */
    true,                       /* column */
    true,                       /* curves */
    true,                       /* waitFor */
    true,                       /* jamPass */
    true,                       /* repairFirst */
    true,                       /* gatherOutside */
    true,                       /* arrive */
    true,                       /* glider */
    false,                      /* spacing: off by default, did not help in the Sumpfland test of 19.11.2026 */
    true,                       /* keepMouse */
    true,                       /* scoreWindow */
    true,                       /* keepAlliance */
    {true,true,true,true,true}, /* diplomacy */
    false,                      /* grafikSmoothing: only with mods\grafik.ini (its offValue without the file) */
    false,                      /* grafikOutlines */
    false,                      /* grafikTextureFilter */
    false,                      /* grafikGround */
    false,                      /* grafikWater */
    false,                      /* grafikSky */
    false,                      /* grafikSlopes */
    false,                      /* grafikModelDetail */
    false,                      /* grafikUltraSmoothing */
    false,                      /* grafikTextureRelief */
    false,                      /* grafikContactShadows */
    false,                      /* grafikBloom */
    false,                      /* grafikAtmosphere */
    true,                       /* towersOnlyUnits */
    true,                       /* wallsOpen */
    true,                       /* tritiumTempoFix */
    true,                       /* wallsPassage */
    true,                       /* wallTempoFix */
    true,                       /* targetChoice */
    false,                      /* splitRoutes: off by default, no better in the tests of 21.11.2026 */
    true,                       /* groundLeveling */
    true,                       /* aStar */
    true,                       /* regions */
    true,                       /* roundWalls */
    true,                       /* strictSites */
    true,                       /* lookahead */
    true,                       /* avoidMoving */
    0,                          /* enemySide */
    true,                       /* damageFlap */
    true,                       /* targetSlot */
    true,                       /* campaignColours */
    true,                       /* boxUnitsOnly */
    true,                       /* timeLapse */
    false,                      /* mapRevealed */
    true,                       /* peaceTreaty */
    1,                          /* friendlyFire: aus */
    0,                          /* pathChoice: the checkbox of 1.0.8 */
    -1,                         /* extractionSetting: by level */
    true,                       /* humanUpgradeBonus */
    true,                       /* moduleTowerLimit */
    true,                       /* modulePumpFirst */
    true,                       /* moduleGuards */
    true,                       /* moduleMainFactory */
    true,                       /* moduleDropShape */
    true,                       /* moduleEscort */
    true,                       /* moduleSecondBase */
    true,                       /* moduleRallyUnits */
    true,                       /* moduleBombard */
    true,                       /* moduleLossCounter */
    true,                       /* moduleDropShapeExit */
    0,                          /* maxUnitsSetting: by level */
    true,                       /* attackPause */
    {0, 120, 90, 75, 60, 45, 45, 30, 25, 20, 15}, /* attackPauseSeconds[0..10] */
    60,                         /* airAlertSeconds */
    true,                       /* flowField */
    100,                        /* aggressionPercent: 50..200 % */
    100,                        /* playerExtractionPercent: 50..250 % */
    {AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED,
     AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED, AI_BEHAVIOUR_BALANCED},
};

static AiImprovedSettings g_AiImprovedSettings = AI_IMPROVED_DEFAULT_SETTINGS;
static bool g_AiImprovedSettingsLoaded = false;
/* "Original Thandor" (core/settings/original_mode.h) as it was when the settings were loaded */
static bool g_AiImprovedSettingsOriginalMode = false;

struct AiImprovedLevelParameters {
  uint32_t armyUnitLimit;       /* own units must stay below this count */
  uint32_t groupAttackUnits;    /* intact units an attack group needs */
  uint32_t extractionPercent;   /* AI extraction scale up to 18m (v18n: s_AiImprovedLevelExtraction, "foerderung") */
  int graceMinutes;             /* default grace period */
  uint32_t responseUnits;       /* alarm response radius in world units (0 = the knowledge data's 8) */
  uint32_t proactiveTowers;     /* defence buildings placed without an attack */
  uint32_t armorPercent;        /* armour of the AI factions against the player's weapons (100 = as in the game) */
  const char *name;
};

/* The user's level plan of 05.11.2026: the grace period now shrinks with the level (level 1, the original AI,
   gets 20 minutes, 2 to 4 an hour, 5 and 6 half an hour, Hell 10 minutes), level 2 keeps five towers in peace,
   level 6 extracts 180 % with an alarm radius of 26 and 30 % more armour, Hell sends groups of 12 and has double
   armour. Levels 4 and up also keep a second headquarters and a second power plant (AiImproved_AddReserveBase-
   Candidates), levels 5 and up at least one heavy factory (AiImproved_AddHeavyFactoryCandidate).
   06.11.2026: towers in peace 5 on level 2 and two more on each level above (7, 9, 11, 13, 15); from level 1 on
   aircraft, laser coils and fuller research (AiImproved_AddLevelExtrasCandidates). */
static constexpr uint32_t AI_IMPROVED_TOWERS_UNLIMITED = 1000; /* above AI_WORKSPACE00_CAPACITY_HIGH */

static const AiImprovedLevelParameters g_AiImprovedLevelParameters[AI_IMPROVED_LEVEL_MAXIMUM + 1] = {
    /* 0 */ {11, 2, 100, 0, 0, 0, 100, "Draugr"},
    /* 1 */ {11, 2, 100, 20, 0, 0, 100, "Warg"},
    /* 2 */ {16, 3, 80, 60, 12, 5, 100, "Troll"},
    /* 3 */ {26, 4, 100, 60, 16, 7, 100, "Berserker"},
    /* 4 */ {36, 6, 130, 60, 20, 9, 100, "Einherjer"},
    /* 5 */ {51, 8, 160, 30, 24, 11, 100, "Walkuere"},
    /* 6 */ {51, 8, 180, 30, 26, 13, 130, "Joetunn"},
    /* 7 */ {AI_WORKSPACE01_CAPACITY, 12, 200, 10, 28, 15, 200, "Fenrir"},
    /* Jan's wish of 29.12.2026, levels above Hell. 8: every limit of Hell doubled, research up to stage I given.
       9: all research given, no tower limit, no lack of Energy, never a grace period, no bonus for the player. */
    /* 8 */ {AI_WORKSPACE01_CAPACITY_HIGH, 14, 200, 5, 30, 30, 250, "Joermungandr"},
    /* 9 */ {AI_WORKSPACE01_CAPACITY_HIGH, 16, 200, 0, 32, AI_IMPROVED_TOWERS_UNLIMITED, 300, "Surtur"},
    /* 10: like 9, and no limit on factories, endless Xenite and Tritium (AiImproved_EndlessResources) */
    /* 10 */ {AI_WORKSPACE01_CAPACITY_TOP, 18, 200, 0, 40, AI_IMPROVED_TOWERS_UNLIMITED, 400, "Ragnaroek"},
};

/* L"ki.ini" */
static uint16_t s_AiImprovedIniLeaf[] = {'k', 'i', '.', 'i', 'n', 'i', 0};

/* v18k: the text of a fresh ki.ini (gameplay/ai/mod_catalog.h: the computer opponents' keys and their groups) */
static const std::string &AiImproved_DefaultIniText()
{
  static const std::string s_Text = ModCatalog::DefaultText(ModCatalog::MODS[ModCatalog::MOD_KI]);
  return s_Text;
}

static bool AiImproved_SinglePlayer()
{
  return (g_SessionNetworkRoleFlags & SESSION_NETWORK_ROLE_NETWORKED_MASK) == SESSION_NETWORK_ROLE_LOCAL;
}

static bool AiImproved_IsSpace(char c)
{
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/* Lower-case ASCII copy of [begin, end) without surrounding blanks, cut to capacity - 1. */
static void AiImproved_CopyToken(const char *begin,const char *end,char *out,size_t capacity)
{
  while (begin < end && AiImproved_IsSpace(*begin)) begin++;
  while (end > begin && AiImproved_IsSpace(end[-1])) end--;
  size_t length = 0;
  for (; begin < end && length + 1 < capacity; begin++, length++) {
    char c = *begin;
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    out[length] = c;
  }
  out[length] = 0;
}

static bool AiImproved_ParseBool(const char *value,bool *out)
{
  if (!strcmp(value,"an") || !strcmp(value,"ja") || !strcmp(value,"1") || !strcmp(value,"true") ||
      !strcmp(value,"on") || !strcmp(value,"ein") || !strcmp(value,"yes")) {
    *out = true;
    return true;
  }
  if (!strcmp(value,"aus") || !strcmp(value,"nein") || !strcmp(value,"0") || !strcmp(value,"false") ||
      !strcmp(value,"off") || !strcmp(value,"no")) {
    *out = false;
    return true;
  }
  return false;
}

static bool AiImproved_ParseInt(const char *value,int *out)
{
  char *end = nullptr;
  long parsed = strtol(value,&end,10);
  if (end == value || (end != nullptr && *end != 0)) {
    return false;
  }
  *out = (int)parsed;
  return true;
}

static void AiImproved_ApplySetting(AiImprovedSettings *settings,const char *key,const char *value)
{
  int number;
  bool flag;

  if (!strcmp(key,"stufe") || !strcmp(key,"level")) {
    if (AiImproved_ParseInt(value,&number)) settings->level = number;
  }
  else if (!strcmp(key,"reparaturen") || !strcmp(key,"repairs")) {
    if (AiImproved_ParseBool(value,&flag)) settings->repairs = flag;
  }
  else if (!strcmp(key,"schonfrist_minuten") || !strcmp(key,"schonfrist") || !strcmp(key,"grace_minutes")) {
    if (AiImproved_ParseInt(value,&number)) settings->graceMinutes = number;
  }
  else if (!strcmp(key,"protokoll") || !strcmp(key,"log")) {
    if (AiImproved_ParseBool(value,&flag)) settings->log = flag;
  }
  else if (!strcmp(key,"zuschauen") || !strcmp(key,"spectate")) {
    if (AiImproved_ParseBool(value,&flag)) settings->spectate = flag;
  }
  else if (!strcmp(key,"zuschauen_alles") || !strcmp(key,"spectate_see_all")) {
    if (AiImproved_ParseBool(value,&flag)) settings->spectateSeesAll = flag;
  }
  else if (!strcmp(key,"ausweichen") || !strcmp(key,"evade")) {
    if (AiImproved_ParseBool(value,&flag)) settings->evade = flag;
  }
  else if (!strcmp(key,"aufstellung") || !strcmp(key,"formation")) {
    if (AiImproved_ParseBool(value,&flag)) settings->formation = flag;
  }
  else if (!strcmp(key,"aufzeichnung") || !strcmp(key,"record")) {
    if (AiImproved_ParseBool(value,&flag)) settings->record = flag;
  }
  else if (!strcmp(key,"wellen") || !strcmp(key,"waves")) {
    if (AiImproved_ParseBool(value,&flag)) settings->waves = flag;
  }
  else if (!strcmp(key,"dicht_bauen") || !strcmp(key,"tight_building")) {
    if (AiImproved_ParseBool(value,&flag)) settings->tightBuilding = flag;
  }
  else if (!strcmp(key,"flugzeuge")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleAircraft = flag;
  }
  else if (!strcmp(key,"spezial_labor")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleSpecialLab = flag;
  }
  else if (!strcmp(key,"laserspulen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleLaserCoils = flag;
  }
  else if (!strcmp(key,"radar")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleRadar = flag;
  }
  /* v18n: "foerderung = stufe | aus | <factor>" (1,5 or 1.5; 0.5 to 10) */
  else if (!strcmp(key,"foerderung")) {
    if (!strcmp(value,"stufe") || !strcmp(value,"an")) {
      settings->extractionSetting = -1;
    }
    else if (!strcmp(value,"aus")) {
      settings->extractionSetting = 100;
    }
    else {
      int whole = 0;
      int tenths = 0;
      int digitsAfter = 0;
      bool after = false;
      bool digits = false;
      for (const char *cursor = value; *cursor != 0; cursor++) {
        if (*cursor >= '0' && *cursor <= '9') {
          digits = true;
          if (!after) whole = whole * 10 + (*cursor - '0');
          else if (digitsAfter < 2) {
            tenths = tenths * 10 + (*cursor - '0');
            digitsAfter++;
          }
        }
        else if ((*cursor == ',' || *cursor == '.') && !after) {
          after = true;
        }
        else {
          digits = false;
          break;
        }
        if (whole > 100) break;
      }
      if (digits) {
        if (digitsAfter == 1) tenths *= 10;
        int percent = whole * 100 + tenths;
        if (percent < 50) percent = 50;
        if (percent > 1000) percent = 1000;
        settings->extractionSetting = percent;
      }
    }
  }
  else if (!strcmp(key,"ausgleich")) {
    if (AiImproved_ParseBool(value,&flag)) settings->humanUpgradeBonus = flag;
  }
  else if (!strcmp(key,"turmlimit")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleTowerLimit = flag;
  }
  else if (!strcmp(key,"pumpe_zuerst")) {
    if (AiImproved_ParseBool(value,&flag)) settings->modulePumpFirst = flag;
  }
  else if (!strcmp(key,"wachen_statt_tuerme")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleGuards = flag;
  }
  else if (!strcmp(key,"eine_hauptfabrik")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleMainFactory = flag;
  }
  else if (!strcmp(key,"tropfenform")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleDropShape = flag;
  }
  else if (!strcmp(key,"geleitschutz")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleEscort = flag;
  }
  else if (!strcmp(key,"zweite_basis")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleSecondBase = flag;
  }
  else if (!strcmp(key,"tropfenform_ausfahren")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleDropShapeExit = flag;
  }
  else if (!strcmp(key,"sammelpunkt_einheiten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleRallyUnits = flag;
  }
  else if (!strcmp(key,"beschuss")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleBombard = flag;
  }
  else if (!strcmp(key,"konter_verluste")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleLossCounter = flag;
  }
  else if (!strcmp(key,"reparaturfahrzeuge")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleRepairUnits = flag;
  }
  else if (!strcmp(key,"mauern")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleWalls = flag;
  }
  else if (!strcmp(key,"tuerme_erneuern")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleTowerRenewal = flag;
  }
  else if (!strcmp(key,"panzerbonus")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleArmour = flag;
  }
  else if (!strcmp(key,"max_fahrzeuge")) {
    if (!strcmp(value,"stufe") || !strcmp(value,"auto") || !strcmp(value,"aus")) {
      settings->maxUnitsSetting = 0;
    }
    else if (AiImproved_ParseInt(value,&number)) {
      if (number < 10) number = 10;
      if (number > (int)AI_WORKSPACE01_CAPACITY_TOP) number = (int)AI_WORKSPACE01_CAPACITY_TOP;
      settings->maxUnitsSetting = number;
    }
  }
  else if (!strcmp(key,"angriffspause")) {
    if (AiImproved_ParseBool(value,&flag)) settings->attackPause = flag;
  }
  else if (!strncmp(key,"angriffspause_",14)) {
    int lvl = 0;
    if (AiImproved_ParseInt(key + 14,&lvl) && lvl >= 1 && lvl <= (int)AI_IMPROVED_LEVEL_MAXIMUM &&
        AiImproved_ParseInt(value,&number)) {
      if (number < 0) number = 0;
      if (number > 600) number = 600;
      settings->attackPauseSeconds[lvl] = (uint32_t)number;
    }
  }
  else if (!strcmp(key,"flugzeug_alarm")) {
    if (!strcmp(value,"aus") || !strcmp(value,"off")) {
      settings->airAlertSeconds = -1;
    }
    else if (AiImproved_ParseInt(value,&number)) {
      if (number < 0) number = 0;
      if (number > 600) number = 600;
      settings->airAlertSeconds = number;
    }
  }
  else if (!strcmp(key,"stroemungsfeld")) {
    if (AiImproved_ParseBool(value,&flag)) settings->flowField = flag;
  }
  else if (!strcmp(key,"ki_aggressivitaet")) {
    if (AiImproved_ParseInt(value,&number)) {
      if (number < 50) number = 50;
      if (number > 200) number = 200;
      settings->aggressionPercent = number;
    }
  }
  else if (!strcmp(key,"spieler_foerderung")) {
    if (AiImproved_ParseInt(value,&number)) {
      if (number < 50) number = 50;
      if (number > 250) number = 250;
      settings->playerExtractionPercent = number;
    }
  }
  else if (!strncmp(key,"verhalten_",10)) {
    const int colorIdx = atoi(key + 10);
    if (colorIdx >= 1 && colorIdx <= 8) {
      static const char *const kNames[AI_BEHAVIOUR_COUNT] = {
          "ausgewogen","versorgungsjaeger","festungsbauer","blitzkrieg","wirtschaft",
          "himmelsherr","belagerer","panzer","walker","gleiter","zufall"};
      for (int b = 0; b < AI_BEHAVIOUR_COUNT; b++) {
        if (!strcmp(value,kNames[b])) {
          settings->behaviourByColor[colorIdx - 1] = (AiBehaviour)b;
          break;
        }
      }
    }
  }
  else if (!strcmp(key,"kartendatei")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleMapFile = flag;
  }
  else if (!strcmp(key,"huegelketten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleRidges = flag;
  }
  else if (!strcmp(key,"energie")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleEnergy = flag;
  }
  else if (!strcmp(key,"sammelplatz")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleGathering = flag;
  }
  else if (!strcmp(key,"mauergrenze")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleWallBorder = flag;
  }
  else if (!strcmp(key,"nur_gesehenes")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleSeenOnly = flag;
  }
  else if (!strcmp(key,"kaufliste")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleFreshList = flag;
  }
  else if (!strcmp(key,"alarm_sofort")) {
    if (AiImproved_ParseBool(value,&flag)) settings->moduleAlarmNow = flag;
  }
  else if (!strcmp(key,"ausweichen_verbuendete")) {
    if (AiImproved_ParseBool(value,&flag)) settings->allyYield = flag;
  }
  else if (!strcmp(key,"linien")) {
    if (AiImproved_ParseBool(value,&flag)) settings->lines = flag;
  }
  else if (!strcmp(key,"hintereinander")) {
    if (AiImproved_ParseBool(value,&flag)) settings->singleFile = flag;
  }
  else if (!strcmp(key,"nicht_wegschieben")) {
    if (AiImproved_ParseBool(value,&flag)) settings->noPush = flag;
  }
  else if (!strcmp(key,"zuruecksetzen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->reverse = flag;
  }
  else if (!strcmp(key,"kolonne")) {
    if (AiImproved_ParseBool(value,&flag)) settings->column = flag;
  }
  else if (!strcmp(key,"astar")) {
    if (AiImproved_ParseBool(value,&flag)) settings->aStar = flag;
  }
  else if (!strcmp(key,"regionen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->regions = flag;
  }
  else if (!strcmp(key,"mauern_umfahren")) {
    if (AiImproved_ParseBool(value,&flag)) settings->roundWalls = flag;
  }
  else if (!strcmp(key,"bauplatz_streng")) {
    if (AiImproved_ParseBool(value,&flag)) settings->strictSites = flag;
  }
  else if (!strcmp(key,"vorausschau")) {
    if (AiImproved_ParseBool(value,&flag)) settings->lookahead = flag;
  }
  else if (!strcmp(key,"ausweichen_fahrend")) {
    if (AiImproved_ParseBool(value,&flag)) settings->avoidMoving = flag;
  }
  else if (!strcmp(key,"gegenseite") || !strcmp(key,"enemy_side")) {
    if (!strcmp(value,"auto")) settings->enemySide = 1;
    else if (AiImproved_ParseInt(value,&number)) settings->enemySide = (number >= 1 && number <= 7) ? number : 0;
    else if (AiImproved_ParseBool(value,&flag)) settings->enemySide = flag ? 1 : 0;
  }
  else if (!strcmp(key,"zielplatz") || !strcmp(key,"target_slot")) {
    if (AiImproved_ParseBool(value,&flag)) settings->targetSlot = flag;
  }
  else if (!strcmp(key,"kampagne_farbwahl")) {
    if (AiImproved_ParseBool(value,&flag)) settings->campaignColours = flag;
  }
  else if (!strcmp(key,"auswahl_einheiten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->boxUnitsOnly = flag;
  }
  else if (!strcmp(key,"zeitraffer")) {
    if (AiImproved_ParseBool(value,&flag)) settings->timeLapse = flag;
  }
  else if (!strcmp(key,"karte_aufdecken")) {
    if (AiImproved_ParseBool(value,&flag)) settings->mapRevealed = flag;
  }
  else if (!strcmp(key,"friedensvertrag") || !strcmp(key,"peace_treaty")) {
    if (AiImproved_ParseBool(value,&flag)) settings->peaceTreaty = flag;
  }
  else if (!strcmp(key,"wegfindung")) {
    settings->pathChoice = !strcmp(value,"crankerer") ? 1 : !strcmp(value,"jandrenator") ? 2 : 0;
  }
  else if (!strcmp(key,"eigenbeschuss") || !strcmp(key,"friendly_fire")) {
    if (!strcmp(value,"verbuendete") || !strcmp(value,"allies")) settings->friendlyFire = 2;
    else if (!strcmp(value,"eigene") || !strcmp(value,"own")) settings->friendlyFire = 1; /* v18k */
    else if (AiImproved_ParseBool(value,&flag)) settings->friendlyFire = flag ? 0 : 1;
  }
  else if (!strcmp(key,"schadensklappe") || !strcmp(key,"klappe") || !strcmp(key,"damage_flap")) {
    if (AiImproved_ParseBool(value,&flag)) settings->damageFlap = flag;
  }
  else if (!strcmp(key,"kurven")) {
    if (AiImproved_ParseBool(value,&flag)) settings->curves = flag;
  }
  else if (!strcmp(key,"warten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->waitFor = flag;
  }
  else if (!strcmp(key,"stau_durchfahren")) {
    if (AiImproved_ParseBool(value,&flag)) settings->jamPass = flag;
  }
  else if (!strcmp(key,"reparatur_vorfahrt")) {
    if (AiImproved_ParseBool(value,&flag)) settings->repairFirst = flag;
  }
  else if (!strcmp(key,"sammeln_draussen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->gatherOutside = flag;
  }
  else if (!strcmp(key,"ankommen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->arrive = flag;
  }
  else if (!strcmp(key,"gleiter")) {
    if (AiImproved_ParseBool(value,&flag)) settings->glider = flag;
  }
  else if (!strcmp(key,"wege_teilen") || !strcmp(key,"split_routes")) {
    if (AiImproved_ParseBool(value,&flag)) settings->splitRoutes = flag;
  }
  else if (!strcmp(key,"abstand") || !strcmp(key,"spacing")) {
    if (AiImproved_ParseBool(value,&flag)) settings->spacing = flag;
  }
  else if (!strcmp(key,"mauern_oeffnen") || !strcmp(key,"walls_open")) {
    if (AiImproved_ParseBool(value,&flag)) settings->wallsOpen = flag;
  }
  else if (!strcmp(key,"boden_angleichen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->groundLeveling = flag;
  }
  else if (!strcmp(key,"tritium_tempofix") || !strcmp(key,"tritium_tempo_fix")) {
    if (AiImproved_ParseBool(value,&flag)) settings->tritiumTempoFix = flag;
  }
  else if (!strcmp(key,"mauern_durchfahrt")) {
    if (AiImproved_ParseBool(value,&flag)) settings->wallsPassage = flag;
  }
  else if (!strcmp(key,"mauer_tempofix") || !strcmp(key,"wall_tempo_fix")) {
    if (AiImproved_ParseBool(value,&flag)) settings->wallTempoFix = flag;
  }
  else if (!strcmp(key,"zielwahl") || !strcmp(key,"target_choice")) {
    if (AiImproved_ParseBool(value,&flag)) settings->targetChoice = flag;
  }
  else if (!strcmp(key,"maus_im_fenster")) {
    if (AiImproved_ParseBool(value,&flag)) settings->keepMouse = flag;
  }
  else if (!strcmp(key,"punkte_fenster")) {
    if (AiImproved_ParseBool(value,&flag)) settings->scoreWindow = flag;
  }
  else if (!strcmp(key,"buendnis_halten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->keepAlliance = flag;
  }
  else if (!strcmp(key,"ki_diplomatie")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[0] = flag;
  }
  else if (!strcmp(key,"kapitulation")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[1] = flag;
  }
  else if (!strcmp(key,"verrat")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[2] = flag;
  }
  else if (!strcmp(key,"verbuendete_helfen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[3] = flag;
  }
  else if (!strcmp(key,"rohstoffe_schenken")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[4] = flag;
  }
  else if (!strcmp(key,"diplomatie_filme")) {
    if (AiImproved_ParseBool(value,&flag)) settings->diplomacy[5] = flag;
  }
  else if (!strcmp(key,"glaettung")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikSmoothing = flag;
  }
  else if (!strcmp(key,"konturen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikOutlines = flag;
  }
  else if (!strcmp(key,"texturfilter")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikTextureFilter = flag;
  }
  else if (!strcmp(key,"boden")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikGround = flag;
  }
  else if (!strcmp(key,"wasser")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikWater = flag;
  }
  else if (!strcmp(key,"himmel")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikSky = flag;
  }
  else if (!strcmp(key,"haenge")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikSlopes = flag;
  }
  else if (!strcmp(key,"modelldetails")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikModelDetail = flag;
  }
  else if (!strcmp(key,"ultra_glaettung")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikUltraSmoothing = flag;
  }
  else if (!strcmp(key,"textur_relief")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikTextureRelief = flag;
  }
  else if (!strcmp(key,"kontaktschatten")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikContactShadows = flag;
  }
  else if (!strcmp(key,"bloom")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikBloom = flag;
  }
  else if (!strcmp(key,"atmosphaere")) {
    if (AiImproved_ParseBool(value,&flag)) settings->grafikAtmosphere = flag;
  }
  else if (!strcmp(key,"tuerme_nur_einheiten") || !strcmp(key,"towers_only_units")) {
    if (AiImproved_ParseBool(value,&flag)) settings->towersOnlyUnits = flag;
  }
  else if (!strcmp(key,"bau_abstand") || !strcmp(key,"tight_percent")) {
    if (AiImproved_ParseInt(value,&number)) settings->tightPercent = number;
  }
  else if (!strcmp(key,"golrathen")) {
    if (AiImproved_ParseBool(value,&flag)) settings->golrathen = flag;
  }
  else if (!strcmp(key,"baumenue_alle") || !strcmp(key,"baumenu_alle") || !strcmp(key,"all_build_variants")) {
    if (AiImproved_ParseBool(value,&flag)) settings->allBuildVariants = flag;
  }
  else if (!strcmp(key,"wege_protokoll") || !strcmp(key,"path_log")) {
    if (!strcmp(value,"alle") || !strcmp(value,"all")) settings->pathLog = AI_IMPROVED_PATH_LOG_ALL;
    else if (!strcmp(value,"blockiert") || !strcmp(value,"blocked")) settings->pathLog = AI_IMPROVED_PATH_LOG_BLOCKED;
    else if (!strcmp(value,"aus") || !strcmp(value,"off") || !strcmp(value,"nein")) settings->pathLog = AI_IMPROVED_PATH_LOG_OFF;
    else if (AiImproved_ParseInt(value,&number)) settings->pathLog = number;
  }
  else if (!strcmp(key,"zusammenschluss") || !strcmp(key,"faction_merge")) {
    if (AiImproved_ParseBool(value,&flag)) settings->factionMerge = flag;
  }
  else if (!strcmp(key,"forschung_teilen") || !strcmp(key,"share_research")) {
    if (AiImproved_ParseBool(value,&flag)) settings->shareResearch = flag;
  }
}

/* key = value lines; '#' and ';' start comments, [sections] are ignored, a UTF-8 byte order mark is skipped. */
static void AiImproved_ParseIni(AiImprovedSettings *settings,const char *text,uint32_t length)
{
  const char *cursor = text;
  const char *end = text + length;
  if (length >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) {
    cursor += 3;
  }
  while (cursor < end) {
    const char *lineEnd = cursor;
    while (lineEnd < end && *lineEnd != '\n') lineEnd++;
    const char *contentEnd = cursor;
    while (contentEnd < lineEnd && *contentEnd != '#' && *contentEnd != ';') contentEnd++;
    const char *equals = cursor;
    while (equals < contentEnd && *equals != '=') equals++;
    if (equals < contentEnd) {
      char key[40];
      char value[40];
      AiImproved_CopyToken(cursor,equals,key,sizeof key);
      AiImproved_CopyToken(equals + 1,contentEnd,value,sizeof value);
      AiImproved_ApplySetting(settings,key,value);
    }
    cursor = lineEnd + 1;
  }
}

/* ---- v18l: the computer opponents' settings in thandor.ini (section [ki]) instead of an own file ki.ini ----
   The user's choice of 30.11.2026 night: no ki.ini of its own, set only in the options (Optionen -> Jdnr ->
   Computergegner); the explanations are in the file Jdnr-Erklaerungen.txt. The section holds "installiert = an"
   (the computer opponents of this edition are installed) and the keys of ki.ini as "key = value" lines.
   The setup still brings a ki.ini: at the first start the game takes it into the section and removes the file (an
   older ki.ini of the player stays as ki.ini.alt). The setup takes the computer opponents away by writing
   "installiert = aus". */

static bool AiMods_ReadText(const uint16_t *leaf,std::string *text,uint16_t *outPath);
static bool AiMods_WriteText(const uint16_t *path,std::string text);

static std::string s_AiKiSection;      /* "key = value\r\n" lines of [ki], in file order */
static bool s_AiKiSectionLoading = false;
static bool s_AiKiSectionLoaded = false; /* thandor.ini was read (before that the section is not known yet) */

static void AiKiSection_BeginLoad()
{
  s_AiKiSectionLoading = true;
  s_AiKiSection.clear();
}

/* a key twice (e.g. the setup's "installiert=aus" next to the game's line): the later line wins */
static void AiKiSection_ParseLine(const char *key,const char *value)
{
  ModSettingsCore::SetValue(s_AiKiSection,key,value);
}

static void AiKiSection_EndLoad()
{
  s_AiKiSectionLoading = false;
  s_AiKiSectionLoaded = true;
  g_AiImprovedSettingsLoaded = false; /* read again at the next use */
}

static uint32_t AiKiSection_Format(char *out,uint32_t capacity)
{
  if (s_AiKiSection.empty() || capacity == 0) return 0;
  std::string text = "; Computergegner von Jandrenator (Jdnr " AI_IMPROVED_VERSION_STRING "): einstellen im Spiel unter Optionen -> Jdnr\r\n"
                     "; -> Computergegner. Erklaerungen: Jdnr-Erklaerungen.txt neben dem Spiel.\r\n";
  text += s_AiKiSection;
  if (text.size() + 1 > capacity) return 0;
  text.copy(out,text.size());
  out[text.size()] = 0;
  return (uint32_t)text.size();
}

static void AiKiSection_Save()
{
  if (s_AiKiSectionLoading) return;
  PersistentSettings_MarkDirty();
  PersistentSettings_Flush();
}

void AiKiSection_Register()
{
  PersistentSettings_RegisterSection("ki",AiKiSection_ParseLine,AiKiSection_Format,AiKiSection_BeginLoad,
                                     AiKiSection_EndLoad);
}

/* v18m: the Jdnr Demo build keeps the file ki.ini next to the game */
static bool AiDemo_KiText(std::string *text)
{
  uint16_t path[THANDOR_PATH_CAPACITY];
  return AiMods_ReadText(s_AiImprovedIniLeaf,text,path);
}

/* The computer opponents of this edition are installed ([ki] installiert = an). */
static bool AiKiSection_Installed()
{
  if (AI_IMPROVED_DEMO) {
    std::string text;
    return AiDemo_KiText(&text);
  }
  std::string value;
  return ModSettingsCore::GetValue(s_AiKiSection,"installiert",&value) && ModSettingsCore::IsOn(value);
}

/* text -> its "key = value" lines only (the comments of a ki.ini dropped) */
static std::string AiKiSection_KeyLines(const std::string &text)
{
  std::string out;
  size_t lineBegin = 0;
  while (lineBegin < text.size()) {
    size_t lineEnd = text.find('\n',lineBegin);
    if (lineEnd == std::string::npos) lineEnd = text.size();
    size_t cursor = lineBegin;
    while (cursor < lineEnd && (text[cursor] == ' ' || text[cursor] == '\t')) cursor++;
    const size_t equals = text.find('=',cursor);
    if (cursor < lineEnd && text[cursor] != '#' && text[cursor] != ';' && text[cursor] != '[' &&
        equals != std::string::npos && equals < lineEnd) {
      char key[48];
      AiImproved_CopyToken(text.data() + cursor,text.data() + equals,key,sizeof key);
      std::string value;
      if (key[0] != 0 && ModSettingsCore::GetValue(text.substr(lineBegin,lineEnd - lineBegin),key,&value)) {
        out += key;
        out += " = ";
        out += value;
        out += "\r\n";
      }
    }
    lineBegin = lineEnd + 1;
  }
  return out;
}

/* Replaces the section's keys (installiert first) and saves thandor.ini. */
static void AiKiSection_Store(const std::string &text,bool installed)
{
  std::string lines = AiKiSection_KeyLines(text);
  ModSettingsCore::SetValue(lines,"installiert",installed ? "an" : "aus");
  /* installiert in front */
  const std::string first = std::string("installiert = ") + (installed ? "an" : "aus") + "\r\n";
  size_t at = lines.find(first);
  if (at != std::string::npos) lines.erase(at,first.size());
  s_AiKiSection = first + lines;
  AiKiSection_Save();
}

/* A ki.ini next to the game (from the setup, or the player's own up to 18k): into the section, the file away. */
static void AiKiSection_ImportFile()
{
  static bool s_Checked = false;
  /* not before thandor.ini is read: the load would clear the section again, and the file would be gone */
  if (AI_IMPROVED_DEMO || s_Checked || !s_AiKiSectionLoaded) return;
  s_Checked = true;
  std::string fileText;
  uint16_t path[THANDOR_PATH_CAPACITY];
  if (!AiMods_ReadText(s_AiImprovedIniLeaf,&fileText,path)) return;
  std::string probe;
  const bool hasValues = ModSettingsCore::GetValue(s_AiKiSection,"stufe",&probe);
  if (hasValues) {
    /* the section has its values already: the file is the setup's fresh copy (installed again) */
    AiKiSection_Store(s_AiKiSection,true);
    Thandor_Log("ki.ini: Computergegner wieder installiert, Werte aus thandor.ini [ki] bleiben");
  }
  else {
    AiKiSection_Store(fileText,true);
    /* the player's own file stays as ki.ini.alt (an older .alt is kept) */
    uint16_t altPath[THANDOR_PATH_CAPACITY];
    std::string existing;
    size_t length = 0;
    for (; path[length] != 0 && length + 8 < THANDOR_PATH_CAPACITY; length++) altPath[length] = path[length];
    for (const char *suffix = ".alt"; *suffix != 0; suffix++) altPath[length++] = (uint16_t)*suffix;
    altPath[length] = 0;
    if (!AiMods_ReadText(altPath,&existing,nullptr)) AiMods_WriteText(altPath,fileText);
    Thandor_Log("ki.ini: Werte in thandor.ini [ki] uebernommen (alte Datei: ki.ini.alt)");
  }
  g_FileSystemDelete(0,path);
}

/* The computer opponents' settings (thandor.ini [ki]); false when they are not installed. */
static bool AiImproved_ReadIni(AiImprovedSettings *settings)
{
  if (AI_IMPROVED_DEMO) {
    std::string text;
    if (!AiDemo_KiText(&text)) return false;
    AiImproved_ParseIni(settings,text.data(),(uint32_t)text.size());
    return true;
  }
  if (!AiKiSection_Installed()) return false;
  AiImproved_ParseIni(settings,s_AiKiSection.data(),(uint32_t)s_AiKiSection.size());
  return true;
}

/* v17u: the settings page of the options menu (ui/frontend/ai_settings_panel.cpp) reads and writes single values;
   v18l: of the section [ki] (without it the defaults). */
static std::string AiImproved_IniText()
{
  std::string text;
  if (AI_IMPROVED_DEMO) return AiDemo_KiText(&text) ? text : AiImproved_DefaultIniText();
  return AiKiSection_Installed() ? s_AiKiSection : AiImproved_DefaultIniText();
}

/* The value part [begin, end) of the line "key = value" in text, false when the key has no line. */
static bool AiImproved_FindIniValue(const std::string &text,const char *key,size_t *outBegin,size_t *outEnd)
{
  size_t lineBegin = 0;
  while (lineBegin < text.size()) {
    size_t lineEnd = text.find('\n',lineBegin);
    if (lineEnd == std::string::npos) {
      lineEnd = text.size();
    }
    size_t cursor = lineBegin;
    while (cursor < lineEnd && (text[cursor] == ' ' || text[cursor] == '\t')) cursor++;
    const size_t equals = text.find('=',cursor);
    if (cursor < lineEnd && text[cursor] != '#' && text[cursor] != ';' && equals != std::string::npos && equals < lineEnd) {
      char lineKey[48];
      AiImproved_CopyToken(text.data() + cursor,text.data() + equals,lineKey,sizeof lineKey);
      if (!strcmp(lineKey,key)) {
        size_t valueBegin = equals + 1;
        while (valueBegin < lineEnd && (text[valueBegin] == ' ' || text[valueBegin] == '\t')) valueBegin++;
        size_t valueEnd = lineEnd;
        const size_t comment = text.find_first_of("#;",valueBegin);
        if (comment != std::string::npos && comment < valueEnd) valueEnd = comment;
        while (valueEnd > valueBegin && AiImproved_IsSpace(text[valueEnd - 1])) valueEnd--;
        *outBegin = valueBegin;
        *outEnd = valueEnd;
        return true;
      }
    }
    lineBegin = lineEnd + 1;
  }
  return false;
}

bool AiImproved_IniValue(const char *key,char *out,size_t size)
{
  size_t begin;
  size_t end;
  std::string text = AiImproved_IniText();
  if (!AiImproved_FindIniValue(text,key,&begin,&end)) {
    text = AiImproved_DefaultIniText();
    if (!AiImproved_FindIniValue(text,key,&begin,&end)) {
      return false;
    }
  }
  AiImproved_CopyToken(text.data() + begin,text.data() + end,out,size);
  return true;
}

bool AiImproved_IniDefaultValue(const char *key,char *out,size_t size)
{
  const std::string text = AiImproved_DefaultIniText();
  size_t begin;
  size_t end;
  if (!AiImproved_FindIniValue(text,key,&begin,&end)) {
    return false;
  }
  AiImproved_CopyToken(text.data() + begin,text.data() + end,out,size);
  return true;
}

bool AiImproved_IniSetValue(const char *key,const char *value)
{
  if (AI_IMPROVED_DEMO) {
    /* the Jdnr Demo build: into ki.ini next to the game (the level slider) */
    std::string text;
    uint16_t path[THANDOR_PATH_CAPACITY];
    if (!AiMods_ReadText(s_AiImprovedIniLeaf,&text,path)) return false;
    ModSettingsCore::SetValue(text,key,value);
    const bool ok = AiMods_WriteText(path,text);
    g_AiImprovedSettingsLoaded = false;
    Thandor_Log("ki.ini: %s = %s%s",key,value,ok ? "" : " - nicht geschrieben!");
    return ok;
  }
  if (!AiKiSection_Installed()) return false;
  ModSettingsCore::SetValue(s_AiKiSection,key,value);
  AiKiSection_Save();
  g_AiImprovedSettingsLoaded = false; /* read again at the next use */
  Thandor_Log("thandor.ini [ki]: %s = %s",key,value);
  return true;
}

/* ---- v18h: mods (gameplay/ai/mod_catalog.h) ----
   Each mod is a file mods\<id>.ini (in the working directory or next to the game, as ki.ini). */

/* L"mods\<id>.ini" */
static void AiMods_Leaf(int mod,uint16_t *out,size_t capacity)
{
  char name[64];
  if (ModCatalog::MODS[mod].file != nullptr) snprintf(name,sizeof name,"%s",ModCatalog::MODS[mod].file);
  else snprintf(name,sizeof name,"mods\\%s.ini",ModCatalog::MODS[mod].id);
  size_t length = 0;
  for (; name[length] != 0 && length + 1 < capacity; length++) out[length] = (uint16_t)(unsigned char)name[length];
  out[length] = 0;
}

/* The text of a file found as AiImproved_ReadIni finds ki.ini (working directory, then the game's directory), and
   its path (outPath, capacity THANDOR_PATH_CAPACITY); false when there is none. */
static bool AiMods_ReadText(const uint16_t *leaf,std::string *text,uint16_t *outPath)
{
  void *fileHandle;
  uint32_t fileSize;
  const uint16_t *path = leaf;
  if (g_FileSystemOpen(FileSystemOpenFlags::FILESYSTEM_OPEN_NONE,const_cast<uint16_t *>(leaf),&fileHandle) != 0) {
    WidePath_CombineDirectoryAndLeaf(g_FileSystemCombinedPathScratchUtf16,const_cast<uint16_t *>(leaf),
                                     g_ExecutableDirectoryUtf16);
    path = g_FileSystemCombinedPathScratchUtf16;
    if (g_FileSystemOpen(FileSystemOpenFlags::FILESYSTEM_OPEN_NONE,g_FileSystemCombinedPathScratchUtf16,&fileHandle) != 0) {
      return false;
    }
  }
  if (outPath != nullptr) {
    size_t length = 0;
    for (; path[length] != 0 && length + 1 < THANDOR_PATH_CAPACITY; length++) outPath[length] = path[length];
    outPath[length] = 0;
  }
  bool ok = g_FileSystemGetSize(fileHandle,&fileSize) && fileSize <= 0x10000;
  if (ok) {
    text->assign(fileSize,'\0');
    ok = fileSize == 0 || g_FileSystemReadExact(fileSize,&(*text)[0],fileHandle) == 0;
  }
  g_FileSystemClose(fileHandle);
  return ok;
}

static bool AiMods_WriteText(const uint16_t *path,std::string text)
{
  uint16_t pathCopy[THANDOR_PATH_CAPACITY];
  size_t length = 0;
  for (; path[length] != 0 && length + 1 < THANDOR_PATH_CAPACITY; length++) pathCopy[length] = path[length];
  pathCopy[length] = 0;
  return FileSystem_WriteBufferToPath((uint32_t)text.size(),text.empty() ? const_cast<char *>("") : &text[0],pathCopy) == 0;
}

static bool AiMods_FileText(int mod,std::string *text,uint16_t *outPath)
{
  if (AI_IMPROVED_DEMO) {
    /* v18m: no mods folder; what the Jdnr Demo has (the fixes of the game core, the protocol, Gefecht) comes from
       ki.ini; Wegfindung, Spielhilfen, Gegenseite and Sandkasten are missing, as in Open Thandor 1.0.8 */
    if (outPath != nullptr) outPath[0] = 0;
    std::string ki;
    const bool kiThere = AiDemo_KiText(&ki);
    if (mod == ModCatalog::MOD_JDNR) {
      *text = kiThere ? ki : std::string();
      ModSettingsCore::SetValue(*text,"aktiv","an");
      ModSettingsCore::SetValue(*text,"gruppe_protokolle","an");
      ModSettingsCore::SetValue(*text,"aufzeichnung","aus");
      ModSettingsCore::SetValue(*text,"wege_protokoll","aus");
      return true;
    }
    if (mod == ModCatalog::MOD_KI) {
      if (!kiThere) return false;
      *text = ki;
      return true;
    }
    if (mod == ModCatalog::ModById("gefecht")) {
      *text = kiThere ? ki : std::string();
      ModSettingsCore::SetValue(*text,"aktiv","an");
      return true;
    }
    return false;
  }
  if (mod == ModCatalog::MOD_KI) {
    /* v18l: the computer opponents live in thandor.ini [ki] */
    if (outPath != nullptr) outPath[0] = 0;
    if (!AiKiSection_Installed()) return false;
    *text = s_AiKiSection;
    return true;
  }
  uint16_t leaf[64];
  AiMods_Leaf(mod,leaf,64);
  return AiMods_ReadText(leaf,text,outPath);
}

bool AiMods_Installed(int mod)
{
  std::string text;
  return mod >= 0 && mod < ModCatalog::MOD_COUNT && AiMods_FileText(mod,&text,nullptr);
}

bool AiMods_Value(int mod,const char *key,char *out,size_t size)
{
  if (mod < 0 || mod >= ModCatalog::MOD_COUNT || size == 0) return false;
  std::string text;
  std::string value;
  const bool file = AiMods_FileText(mod,&text,nullptr);
  if (!strcmp(key,"aktiv")) {
    value = ModSettingsCore::Active(mod,file ? &text : nullptr) ? "an" : "aus";
  }
  else if (!file || !ModSettingsCore::GetValue(text,key,&value)) {
    /* the default of a setting or of a group switch (v18k) */
    int owner = -1;
    const ModCatalog::ModSetting *setting = ModCatalog::FindSetting(key,&owner);
    if (setting != nullptr && owner == mod) {
      value = setting->defaultValue;
    }
    else {
      const int group = ModCatalog::FindGroupKey(key,&owner);
      if (group < 0 || owner != mod) return false;
      value = ModCatalog::MODS[mod].groups[group].defaultActive ? "an" : "aus";
    }
  }
  snprintf(out,size,"%s",value.c_str());
  return true;
}

bool AiMods_SetValue(int mod,const char *key,const char *value)
{
  uint16_t path[THANDOR_PATH_CAPACITY];
  std::string text;
  if (AI_IMPROVED_DEMO) return false;
  if (mod < 0 || mod >= ModCatalog::MOD_COUNT || !AiMods_FileText(mod,&text,path)) return false;
  if (mod == ModCatalog::MOD_KI) return AiImproved_IniSetValue(key,value);
  ModSettingsCore::SetValue(text,key,value);
  const bool written = AiMods_WriteText(path,text);
  g_AiImprovedSettingsLoaded = false; /* read again at the next use */
  Thandor_Log("mods\\%s.ini: %s = %s%s",ModCatalog::MODS[mod].id,key,value,written ? "" : " (nicht geschrieben)");
  return written;
}

/* v18k: the one-time move of older files (gameplay/ai/mod_settings_core.h, Migrate): ki.ini up to 18g with every
   key, the ten mod files of 18h..18j, ki.ini of 18h..18j without the groups. Each old file stays as <name>.alt
   (an older .alt is kept); the files whose names are gone are deleted after that. */

/* path + suffix (".alt") */
static void AiMods_PathWithSuffix(const uint16_t *path,const char *suffix,uint16_t *out)
{
  size_t length = 0;
  for (; path[length] != 0 && length + 8 < THANDOR_PATH_CAPACITY; length++) out[length] = path[length];
  for (int index = 0; suffix[index] != 0; index++) out[length++] = (uint16_t)suffix[index];
  out[length] = 0;
}

/* The path of another file in the same directory as path (its last part replaced by leaf, "jdnr.ini"). */
static void AiMods_SiblingPath(const uint16_t *path,const char *leaf,uint16_t *out)
{
  size_t length = 0;
  size_t cut = 0;
  for (; path[length] != 0 && length + 1 < THANDOR_PATH_CAPACITY; length++) {
    out[length] = path[length];
    if (path[length] == '\\' || path[length] == '/') cut = length + 1;
  }
  length = cut;
  for (int index = 0; leaf[index] != 0 && length + 1 < THANDOR_PATH_CAPACITY; index++) out[length++] = (uint16_t)leaf[index];
  out[length] = 0;
}

static void AiMods_KeepAsAlt(const uint16_t *path,const std::string &text)
{
  uint16_t altPath[THANDOR_PATH_CAPACITY];
  std::string existing;
  AiMods_PathWithSuffix(path,".alt",altPath);
  if (!AiMods_ReadText(altPath,&existing,nullptr)) AiMods_WriteText(altPath,text);
}

static void AiMods_Migrate18k()
{
  static bool s_Checked = false;
  /* v18l: not before thandor.ini (with the computer opponents' section [ki]) is read */
  if (AI_IMPROVED_DEMO || s_Checked || !s_AiKiSectionLoaded) return;
  s_Checked = true;
  ModSettingsCore::FileSet files;
  std::vector<std::vector<uint16_t>> paths(ModCatalog::MOD_COUNT,std::vector<uint16_t>(THANDOR_PATH_CAPACITY,0));
  std::vector<std::vector<uint16_t>> legacyPaths(ModCatalog::LEGACY_COUNT,std::vector<uint16_t>(THANDOR_PATH_CAPACITY,0));
  std::vector<std::string> before(ModCatalog::MOD_COUNT);
  const uint16_t *anyModPath = nullptr;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    files.present[mod] = AiMods_FileText(mod,&files.text[mod],paths[mod].data());
    before[mod] = files.text[mod];
    if (files.present[mod] && mod != ModCatalog::MOD_KI && anyModPath == nullptr) anyModPath = paths[mod].data();
  }
  for (int legacy = 0; legacy < ModCatalog::LEGACY_COUNT; legacy++) {
    char name[64];
    uint16_t leaf[64];
    snprintf(name,sizeof name,"mods\\%s.ini",ModCatalog::LEGACY_IDS[legacy]);
    size_t length = 0;
    for (; name[length] != 0 && length + 1 < 64; length++) leaf[length] = (uint16_t)(unsigned char)name[length];
    leaf[length] = 0;
    files.legacyPresent[legacy] = AiMods_ReadText(leaf,&files.legacyText[legacy],legacyPaths[legacy].data());
    if (files.legacyPresent[legacy] && anyModPath == nullptr) anyModPath = legacyPaths[legacy].data();
  }
  std::vector<bool> changed;
  if (!ModSettingsCore::Migrate(files,changed)) return;
  int written = 0;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    if (!changed[mod]) continue;
    if (mod == ModCatalog::MOD_KI) {
      /* v18l: into thandor.ini [ki] (the old ki.ini is already ki.ini.alt) */
      AiKiSection_Store(files.text[mod],true);
      written++;
      continue;
    }
    if (paths[mod][0] == 0) {
      /* a new file (gefecht, spielhilfen): next to the other mod files */
      if (anyModPath == nullptr) continue;
      char leaf[64];
      snprintf(leaf,sizeof leaf,"%s.ini",ModCatalog::MODS[mod].id);
      AiMods_SiblingPath(anyModPath,leaf,paths[mod].data());
    }
    else {
      AiMods_KeepAsAlt(paths[mod].data(),before[mod]);
    }
    if (AiMods_WriteText(paths[mod].data(),files.text[mod])) written++;
  }
  int moved = 0;
  for (int legacy = 0; legacy < ModCatalog::LEGACY_COUNT; legacy++) {
    if (!files.legacyPresent[legacy]) continue;
    AiMods_KeepAsAlt(legacyPaths[legacy].data(),files.legacyText[legacy]);
    if (g_FileSystemDelete(0,legacyPaths[legacy].data()) == 0) moved++;
  }
  Thandor_Log("Mods: auf Gruppen (18k) umgestellt - %d Dateien neu geschrieben, %d alte Mod-Dateien als .alt "
              "aufgehoben",written,moved);
}

/* Every mod's values (gameplay/ai/mod_settings_core.h): from its file while it is installed and active, the
   original's otherwise. */
static void AiMods_Apply(AiImprovedSettings *settings,bool *outMainActive)
{
  std::vector<std::string> texts(ModCatalog::MOD_COUNT);
  std::vector<const std::string *> files(ModCatalog::MOD_COUNT,nullptr);
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    if (AiMods_FileText(mod,&texts[mod],nullptr)) files[mod] = &texts[mod];
  }
  *outMainActive = ModSettingsCore::MainModActive(files);
  for (const auto &value : ModSettingsCore::EffectiveValuesAll(files)) {
    char key[48];
    char token[40];
    snprintf(key,sizeof key,"%s",value.first.c_str());
    AiImproved_CopyToken(value.second.data(),value.second.data() + value.second.size(),token,sizeof token);
    AiImproved_ApplySetting(settings,key,token);
  }
}

/* v18i: the main mod is there and on (read with the settings) */
static bool g_AiModsMainActive = false;
/* v18i: ki.ini is there (the computer opponents of this edition are installed) */
static bool g_AiImprovedKiInstalled = false;

static int g_AiImprovedPurchaseLogFaction = 0;

static void AiImproved_ApplyEnvironment(AiImprovedSettings *settings)
{
  const char *value;
  int number;
  bool flag;
  char token[40];

  value = getenv("OPEN_THANDOR_AI_LEVEL");
  if (value != nullptr && AiImproved_ParseInt(value,&number)) settings->level = number;
  value = getenv("OPEN_THANDOR_AI_REPAIRS");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->repairs = flag;
  }
  value = getenv("OPEN_THANDOR_AI_GRACE_MINUTES");
  if (value != nullptr && AiImproved_ParseInt(value,&number)) settings->graceMinutes = number;
  value = getenv("OPEN_THANDOR_AI_LOG");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->log = flag;
  }
  value = getenv("OPEN_THANDOR_AI_ALL");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->spectate = flag;
  }
  value = getenv("OPEN_THANDOR_AI_EVADE");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->evade = flag;
  }
  value = getenv("OPEN_THANDOR_AI_WAVES");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->waves = flag;
  }
  value = getenv("OPEN_THANDOR_RECORD");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->record = flag;
  }
  value = getenv("OPEN_THANDOR_AI_FORMATION");
  if (value != nullptr) {
    AiImproved_CopyToken(value,value + strlen(value),token,sizeof token);
    if (AiImproved_ParseBool(token,&flag)) settings->formation = flag;
  }
  /* for tests: the purchase rounds of this faction (1..7, 8 = all) go into the protocol every time, not only with
     a full storage */
  value = getenv("OPEN_THANDOR_AI_PURCHASE_LOG");
  g_AiImprovedPurchaseLogFaction = (value != nullptr && AiImproved_ParseInt(value,&number)) ? number : 0;
}

/* ---- the knowledge data's values per level (ki-werte.ini) ---- */

/* KI.DAT holds 128 32-bit parameters (AiKnowledgeParameters, 0x200 bytes); the file keeps them under the
   hexadecimal index CaptainEdMercer's ki.dat.ini uses ("p01.xenite_mine_build_priority = 65536"), so a value that
   proves itself in his Simulation Lab can be copied over as it is. The file is read at every session start:
   nothing is changed on level 0 and in a network game, so the original AI keeps the original numbers. */
static constexpr int AI_IMPROVED_KNOWLEDGE_DWORDS = 128;
static uint32_t g_AiImprovedKnowledgeOriginal[AI_IMPROVED_KNOWLEDGE_DWORDS];
static bool g_AiImprovedKnowledgeSaved = false;
static bool g_AiImprovedKnowledgeApplied = false;

/* L"ki-werte.ini" */
static uint16_t s_AiImprovedWeightsIniLeaf[] = {'k','i','-','w','e','r','t','e','.','i','n','i',0};

static const char s_AiImprovedDefaultWeightsIni[] =
    "# Open Thandor: Werte der KI (KI.DAT) ab Stufe 1\r\n"
    "# Diese Datei aendert die festen Zahlen, mit denen die KI ihre Baeuftraege gewichtet.\r\n"
    "# Stufe 0 und Netzwerkspiele benutzen immer die Originalwerte aus KI.DAT.\r\n"
    "# Es gelten nur Zeilen ohne # davor. Was nicht eingetragen ist, bleibt original.\r\n"
    "# Der Name hinter dem Punkt ist nur zum Lesen, gezaehlt wird die Nummer davor (p00 bis p7f).\r\n"
    "# Format und Namen wie in der ki.dat.ini von CaptainEdMercer, Werte lassen sich also\r\n"
    "# aus seinem Simulation Lab uebernehmen.\r\n"
    "\r\n"
    "[parameters]\r\n"
    "# Original 61440: Zaehler fuer den Energiemangel (Kraftwerk)\r\n"
    "# p00.power_plant_energy_shortfall_score_numerator = 61440\r\n"
    "# Original 65536: Xenitmine\r\n"
    "# p01.xenite_mine_build_priority = 65536\r\n"
    "# Original 53248: Tritiumpumpe\r\n"
    "# p02.tritium_pump_build_priority = 53248\r\n"
    "# Original 16384: Xenitsilo\r\n"
    "# p03.xenite_silo_build_priority = 16384\r\n"
    "# Original 14336: Tritiumtank\r\n"
    "# p04.tritium_tank_build_priority = 14336\r\n"
    "# Original 65280 / 52992: Zuschlag fuer Xenit- bzw. Tritiumvorkommen\r\n"
    "# p05.xenite_resource_sites_extra_build_priority = 65280\r\n"
    "# p06.tritium_resource_sites_extra_build_priority = 52992\r\n"
    "# Original 57344: leichte Waffenfabrik, schwere Fabriken\r\n"
    "# p07.light_weapons_factory_build_priority = 57344\r\n"
    "# p08.advanced_factories_build_priority = 57344\r\n"
    "# Original 47344: Einheiten fuer die Verteidigung\r\n"
    "# p09.base_defence_unit_purchase_priority = 47344\r\n"
    "# Original 40960: Erkundung\r\n"
    "# p0a.exploration_unexplored_terrain_purchase_weight = 40960\r\n";

/* Index of a "pXX..." key, -1 when the key is not one. */
static int AiImproved_KnowledgeIndexFromKey(const char *key)
{
  if (key == nullptr || (key[0] != 'p' && key[0] != 'P')) {
    return -1;
  }
  int index = 0;
  int digits = 0;
  for (const char *cursor = key + 1; *cursor != 0 && *cursor != '.'; cursor++, digits++) {
    int digit;
    if (*cursor >= '0' && *cursor <= '9') digit = *cursor - '0';
    else if (*cursor >= 'a' && *cursor <= 'f') digit = *cursor - 'a' + 10;
    else if (*cursor >= 'A' && *cursor <= 'F') digit = *cursor - 'A' + 10;
    else return -1;
    index = index * 16 + digit;
  }
  if (digits < 1 || digits > 2 || index >= AI_IMPROVED_KNOWLEDGE_DWORDS) {
    return -1;
  }
  return index;
}

/* Reads a decimal or 0x-hexadecimal unsigned value. */
static bool AiImproved_ParseUnsigned(const char *value,uint32_t *out)
{
  if (value == nullptr || value[0] == 0) {
    return false;
  }
  uint64_t number = 0;
  const char *cursor = value;
  int base = 10;
  if (cursor[0] == '0' && (cursor[1] == 'x' || cursor[1] == 'X')) {
    base = 16;
    cursor += 2;
    if (*cursor == 0) return false;
  }
  for (; *cursor != 0; cursor++) {
    int digit;
    if (*cursor >= '0' && *cursor <= '9') digit = *cursor - '0';
    else if (base == 16 && *cursor >= 'a' && *cursor <= 'f') digit = *cursor - 'a' + 10;
    else if (base == 16 && *cursor >= 'A' && *cursor <= 'F') digit = *cursor - 'A' + 10;
    else return false;
    number = number * (uint64_t)base + (uint64_t)digit;
    if (number > 0xFFFFFFFFull) return false;
  }
  *out = (uint32_t)number;
  return true;
}

/* Applies the overrides of ki-werte.ini to the knowledge data; returns how many values it changed. */
static uint32_t AiImproved_ReadKnowledgeIni(uint32_t *values)
{
  void *fileHandle;
  uint32_t fileSize;

  if (g_FileSystemOpen(FileSystemOpenFlags::FILESYSTEM_OPEN_NONE,s_AiImprovedWeightsIniLeaf,&fileHandle) != 0) {
    WidePath_CombineDirectoryAndLeaf(g_FileSystemCombinedPathScratchUtf16,s_AiImprovedWeightsIniLeaf,
                                     g_ExecutableDirectoryUtf16);
    if (g_FileSystemOpen(FileSystemOpenFlags::FILESYSTEM_OPEN_NONE,g_FileSystemCombinedPathScratchUtf16,
                         &fileHandle) != 0) {
      /* no file: write the commented template once, every value stays original */
      WidePath_CombineDirectoryAndLeaf(g_FileSystemCombinedPathScratchUtf16,s_AiImprovedWeightsIniLeaf,
                                       g_ExecutableDirectoryUtf16);
      FileSystem_WriteBufferToPath((uint32_t)(sizeof s_AiImprovedDefaultWeightsIni - 1),
                                   const_cast<char *>(s_AiImprovedDefaultWeightsIni),
                                   g_FileSystemCombinedPathScratchUtf16);
      return 0;
    }
  }
  if (!g_FileSystemGetSize(fileHandle,&fileSize) || fileSize > 0x10000) {
    g_FileSystemClose(fileHandle);
    return 0;
  }
  char *text = static_cast<char *>(malloc(fileSize + 1));
  if (text == nullptr) {
    g_FileSystemClose(fileHandle);
    return 0;
  }
  bool readOk = (fileSize == 0) || (g_FileSystemReadExact(fileSize,text,fileHandle) == 0);
  g_FileSystemClose(fileHandle);
  uint32_t changed = 0;
  if (readOk) {
    text[fileSize] = 0;
    const char *cursor = text;
    const char *end = text + fileSize;
    if (fileSize >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) {
      cursor += 3;
    }
    while (cursor < end) {
      const char *lineEnd = cursor;
      while (lineEnd < end && *lineEnd != '\n') lineEnd++;
      const char *contentEnd = cursor;
      while (contentEnd < lineEnd && *contentEnd != '#' && *contentEnd != ';') contentEnd++;
      const char *equals = cursor;
      while (equals < contentEnd && *equals != '=') equals++;
      if (equals < contentEnd) {
        char key[80];
        char value[40];
        AiImproved_CopyToken(cursor,equals,key,sizeof key);
        AiImproved_CopyToken(equals + 1,contentEnd,value,sizeof value);
        int index = AiImproved_KnowledgeIndexFromKey(key);
        uint32_t number;
        if (index >= 0 && AiImproved_ParseUnsigned(value,&number)) {
          if (values[index] != number) {
            AiImproved_Log("KI-Werte: p%02x %u statt %u",(unsigned)index,number,values[index]);
            Thandor_Log("KI-Werte: p%02x = %u (Original %u)",(unsigned)index,number,
                        g_AiImprovedKnowledgeOriginal[index]);
          }
          values[index] = number;
          changed++;
        }
      }
      cursor = lineEnd + 1;
    }
  }
  free(text);
  return changed;
}

/* Puts the original KI.DAT values back and, from level 1 on in a single player session, applies ki-werte.ini.
   False while the knowledge data is not loaded yet (then the first planning pass tries again). */
static bool AiImproved_ApplyKnowledgeValues()
{
  if (g_AiKnowledgeData == nullptr) {
    return false;
  }
  uint32_t *values = reinterpret_cast<uint32_t *>(&g_AiKnowledgeData->parameters);
  if (!g_AiImprovedKnowledgeSaved) {
    memcpy(g_AiImprovedKnowledgeOriginal,values,sizeof g_AiImprovedKnowledgeOriginal);
    g_AiImprovedKnowledgeSaved = true;
  }
  /* always start from the original numbers: the file is loaded once and kept between missions */
  memcpy(values,g_AiImprovedKnowledgeOriginal,sizeof g_AiImprovedKnowledgeOriginal);
  if (!AiImproved_SinglePlayer() || AiImproved_Level() < AI_IMPROVED_LEVEL_ORIGINAL_HARD) {
    return true;
  }
  uint32_t changed = AiImproved_ReadKnowledgeIni(values);
  if (changed != 0) {
    Thandor_Log("KI: %u Werte aus ki-werte.ini uebernommen (Stufe %d)",changed,AiImproved_Level());
  }
  return true;
}

void AiImproved_LoadSettings()
{
  AiImprovedSettings settings = AI_IMPROVED_DEFAULT_SETTINGS;
  AiKiSection_ImportFile();
  AiMods_Migrate18k();
  /* v18i: ki.ini is the computer opponents' part: without it (or without the main mod) the original AI */
  g_AiImprovedKiInstalled = AiImproved_ReadIni(&settings);
  bool mainActive = false;
  AiMods_Apply(&settings,&mainActive);
  g_AiModsMainActive = mainActive;
  AiImproved_ApplyEnvironment(&settings);
  if (settings.level < AI_IMPROVED_LEVEL_ORIGINAL) settings.level = AI_IMPROVED_LEVEL_ORIGINAL;
  if (settings.level > AI_IMPROVED_LEVEL_MAXIMUM) settings.level = AI_IMPROVED_LEVEL_MAXIMUM;
  /* v18m: the Jdnr Demo build knows level 0 "Original" and 2 only */
  if (AI_IMPROVED_DEMO && settings.level != AI_IMPROVED_LEVEL_ORIGINAL) settings.level = 2;
  if (settings.graceMinutes < -1) settings.graceMinutes = -1;
  if (settings.graceMinutes > 600) settings.graceMinutes = 600;
  if (settings.tightPercent < 50) settings.tightPercent = 50;
  if (settings.tightPercent > 100) settings.tightPercent = 100;
  if (settings.pathLog < AI_IMPROVED_PATH_LOG_OFF) settings.pathLog = AI_IMPROVED_PATH_LOG_OFF;
  if (settings.pathLog > AI_IMPROVED_PATH_LOG_ALL) settings.pathLog = AI_IMPROVED_PATH_LOG_ALL;
  /* "Original Thandor" (the user's decision of 16.11.2026): the switch stands for level 0 and everything of ki.ini
     that changes the game - the original AI, no repairs, no evasion or formation, no tight building, no Golrathen
     on offer, the original build menu, merging AI factions and research sharing as in the original, no attack
     waves and no record of the player's actions. Only the protocol switches stay; ki.ini keeps its values for when
     the switch is off again. */
  g_AiImprovedSettingsOriginalMode = OriginalMode_IsOn();
  if (!mainActive || !g_AiImprovedKiInstalled) {
    /* v18i: no main mod or no ki.ini - the original AI (the mods' keys are already off without the main mod) */
    settings.level = AI_IMPROVED_LEVEL_ORIGINAL;
    settings.repairs = false;
    settings.graceMinutes = 0;
    settings.spectate = false;
    settings.factionMerge = true;
    settings.shareResearch = false;
  }
  if (!OtFeature_Active(OT_FEATURE_IMPROVED_AI)) {
    settings.level = AI_IMPROVED_LEVEL_ORIGINAL;
    settings.repairs = false;
    settings.graceMinutes = 0;
    settings.spectate = false;
    settings.evade = false;
    settings.formation = false;
    settings.record = false;
    settings.waves = false;
    settings.tightBuilding = false;
    settings.keepMouse = false;
    settings.scoreWindow = false;
    settings.keepAlliance = false;
    for (bool &part : settings.diplomacy) part = false;
    settings.grafikSmoothing = false;
    settings.grafikOutlines = false;
    settings.grafikTextureFilter = false;
    settings.grafikGround = false;
    settings.grafikWater = false;
    settings.grafikSky = false;
    settings.grafikSlopes = false;
    settings.grafikModelDetail = false;
    settings.grafikUltraSmoothing = false;
    settings.grafikTextureRelief = false;
    settings.grafikContactShadows = false;
    settings.grafikBloom = false;
    settings.grafikAtmosphere = false;
    settings.towersOnlyUnits = false;
    settings.targetChoice = false;
    settings.wallsOpen = false;
    settings.wallsPassage = false;
    settings.wallTempoFix = false;
    settings.tritiumTempoFix = false;
    settings.splitRoutes = false;
    settings.groundLeveling = false;
    settings.lines = false;
    settings.singleFile = false;
    settings.noPush = false;
    settings.reverse = false;
    settings.column = false;
    settings.curves = false;
    settings.aStar = false;
    settings.regions = false;
    settings.roundWalls = false;
    settings.strictSites = false;
    settings.lookahead = false;
    settings.avoidMoving = false;
    settings.enemySide = 0;
    settings.damageFlap = false;
    settings.targetSlot = false;
    settings.campaignColours = false;
    settings.boxUnitsOnly = false;
    settings.timeLapse = false;
    settings.mapRevealed = false;
    settings.peaceTreaty = false;
    settings.friendlyFire = 0;
    settings.pathChoice = 0;
    settings.waitFor = false;
    settings.jamPass = false;
    settings.repairFirst = false;
    settings.gatherOutside = false;
    settings.arrive = false;
    settings.glider = false;
    settings.spacing = false;
    settings.golrathen = false;
    settings.allBuildVariants = false;
    settings.factionMerge = true;
    settings.shareResearch = false;
  }
  g_AiImprovedSettings = settings;
  g_AiImprovedSettingsLoaded = true;
}

static const AiImprovedSettings &AiImproved_Settings()
{
  /* reloaded when "Original Thandor" was switched in the menus since (the faction page asks for Golrathen there) */
  if (!g_AiImprovedSettingsLoaded || g_AiImprovedSettingsOriginalMode != OriginalMode_IsOn()) {
    AiImproved_LoadSettings();
  }
  return g_AiImprovedSettings;
}

/* v18h: the mission page's slider "Einstellung der Computergegner" sets the level (ki.ini "stufe") in a single player
   game without "Original Thandor"; otherwise it is the original's 80..120 % slider. */
bool AiImproved_LevelSliderActive()
{
  AiImproved_Settings();
  return AiImproved_SinglePlayer() && !OriginalMode_IsOn() && g_AiModsMainActive && g_AiImprovedKiInstalled;
}

bool AiMods_MainActive()
{
  AiImproved_Settings();
  return g_AiModsMainActive;
}

/* v18l: a mod acts (its file is there and says aktiv = an, and the main mod is active) */
bool AiMods_IsActive(int mod)
{
  if (mod < 0 || mod >= ModCatalog::MOD_COUNT) return false;
  if (mod != ModCatalog::MOD_JDNR && !AiMods_MainActive()) return false;
  std::string text;
  return AiMods_FileText(mod,&text,nullptr) && ModSettingsCore::Active(mod,&text);
}

/* v18l: the effective value of a switch of any mod (its offValue while the mod or its group is off) */
bool AiMods_EffectiveSwitch(const char *key)
{
  int mod = -1;
  if (ModCatalog::FindSetting(key,&mod) == nullptr) return false;
  std::string text;
  const bool active = AiMods_IsActive(mod) && AiMods_FileText(mod,&text,nullptr);
  for (const auto &value : ModSettingsCore::EffectiveValues(mod,active ? &text : nullptr)) {
    if (value.first == key) return ModSettingsCore::IsOn(value.second);
  }
  return false;
}

bool AiImproved_KiInstalled()
{
  AiImproved_Settings();
  return g_AiImprovedKiInstalled;
}

int AiImproved_PathingChoice()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn()) {
    return 0;
  }
  return AiImproved_Settings().pathChoice;
}

int AiImproved_ConfiguredLevel()
{
  return AiImproved_Settings().level;
}

int AiImproved_Level()
{
  if (!AiImproved_SinglePlayer()) {
    return AI_IMPROVED_LEVEL_ORIGINAL;
  }
  return AiImproved_Settings().level;
}

void AiImproved_SetLevel(int level)
{
  AiImproved_Settings();
  if (level < AI_IMPROVED_LEVEL_ORIGINAL) level = AI_IMPROVED_LEVEL_ORIGINAL;
  if (level > AI_IMPROVED_LEVEL_MAXIMUM) level = AI_IMPROVED_LEVEL_MAXIMUM;
  g_AiImprovedSettings.level = level;
}

bool AiImproved_IsActive()
{
  return AiImproved_Level() >= AI_IMPROVED_LEVEL_FIRST_IMPROVED;
}

bool AiImproved_RepairsActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().repairs;
}

/* The repairs the faction founds its base with (mine and pump on any free cell of a deposit in reach, the pioneer,
   the first headquarters). The levels 1 and up rely on them: with "reparaturen = aus" and level 7 the storage chain
   stopped as soon as the mine had a place, but nobody proposed the mine, and the faction stood still with 1150 Xenit
   to the end of the game (Jan, 31.12.2026, Massiver Angriff). So the improved AI has them whatever the switch says. */
bool AiImproved_BaseRepairsActive()
{
  return AiImproved_RepairsActive() || AiImproved_IsActive();
}

bool AiImproved_EvasionActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().evade;
}

bool AiImproved_AllyYieldActive()
{
  return AiImproved_EvasionActive() && AiImproved_Settings().allyYield && !OriginalMode_IsOn();
}

bool AiImproved_Module(AiImprovedModule module)
{
  if (!AiImproved_IsActive()) {
    return false;
  }
  const AiImprovedSettings &settings = AiImproved_Settings();
  switch (module) {
  case AI_MODULE_AIRCRAFT: return settings.moduleAircraft;
  case AI_MODULE_SPECIAL_LAB: return settings.moduleSpecialLab;
  case AI_MODULE_LASER_COILS: return settings.moduleLaserCoils;
  case AI_MODULE_RADAR: return settings.moduleRadar;
  case AI_MODULE_REPAIR_UNITS: return settings.moduleRepairUnits;
  case AI_MODULE_WALLS: return settings.moduleWalls && settings.moduleMapFile;
  case AI_MODULE_TOWER_RENEWAL: return settings.moduleTowerRenewal;
  case AI_MODULE_ARMOUR: return settings.moduleArmour;
  case AI_MODULE_MAP_FILE: return settings.moduleMapFile;
  case AI_MODULE_RIDGES: return settings.moduleRidges;
  case AI_MODULE_ENERGY: return settings.moduleEnergy;
  case AI_MODULE_GATHERING: return settings.moduleGathering;
  case AI_MODULE_WALL_BORDER: return settings.moduleWallBorder;
  case AI_MODULE_SEEN_ONLY: return settings.moduleSeenOnly;
  case AI_MODULE_FRESH_LIST: return settings.moduleFreshList;
  case AI_MODULE_ALARM_NOW: return settings.moduleAlarmNow;
  case AI_MODULE_TOWER_LIMIT: return settings.moduleTowerLimit;
  case AI_MODULE_PUMP_FIRST: return settings.modulePumpFirst;
  case AI_MODULE_GUARDS: return settings.moduleGuards;
  case AI_MODULE_MAIN_FACTORY: return settings.moduleMainFactory;
  case AI_MODULE_DROP_SHAPE: return settings.moduleDropShape;
  case AI_MODULE_ESCORT: return settings.moduleEscort;
  case AI_MODULE_SECOND_BASE: return settings.moduleSecondBase;
  case AI_MODULE_RALLY_UNITS: return settings.moduleRallyUnits;
  case AI_MODULE_BOMBARD: return settings.moduleBombard;
  case AI_MODULE_LOSS_COUNTER: return settings.moduleLossCounter;
  case AI_MODULE_DROP_SHAPE_EXIT: return settings.moduleDropShapeExit;
  }
  return true;
}

/* v17t: the own pathing (gameplay/army/lines.h); single player only and never with "Original Thandor" */
bool AiImproved_LinesActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().lines && !OriginalMode_IsOn();
}

bool AiImproved_SingleFileActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().singleFile && !OriginalMode_IsOn();
}

bool AiImproved_NoPushActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().noPush && !OriginalMode_IsOn();
}

bool AiImproved_ReverseActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().reverse && !OriginalMode_IsOn();
}

/* Open Thandor Rust (Jdnr "kolonne", 6.12.2026): one march order drives as a column */
bool AiImproved_ColumnActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().column && !OriginalMode_IsOn();
}

/* v17u: the own core of driving (gameplay/army/drive_own.h); single player only and never with "Original Thandor" */
bool AiImproved_CurvesActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().curves && !OriginalMode_IsOn();
}

/* v17v: the own search (world/pathing/own_search.h) and the stricter building places; single player only, never
   with "Original Thandor" */
bool AiImproved_AStarActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().aStar && !OriginalMode_IsOn();
}

bool AiImproved_FlowFieldActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().flowField && !OriginalMode_IsOn();
}

uint32_t AiImproved_AirAlertCooldownTicks()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn()) {
    return 136u; /* original 17 * 8 = 6.8 s */
  }
  const int sec = AiImproved_Settings().airAlertSeconds;
  if (sec < 0) {
    return UINT32_MAX; /* muted for aircraft attacks */
  }
  return (uint32_t)sec * AI_IMPROVED_TICKS_PER_SECOND;
}

bool AiImproved_RegionsActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().regions && !OriginalMode_IsOn();
}

/* part of the A* search: without "astar" the original's flood knows no closed walls */
bool AiImproved_RoundWallsActive()
{
  return AiImproved_AStarActive() && AiImproved_Settings().roundWalls;
}

bool AiImproved_WallClosedFor(int wallFactionIndex,int moverFactionIndex)
{
  if (wallFactionIndex == moverFactionIndex) {
    return false;
  }
  return !(AiImproved_Settings().wallsOpen && AiImproved_FactionsFriendly(wallFactionIndex,moverFactionIndex) &&
           AiImproved_FactionsFriendly(moverFactionIndex,wallFactionIndex));
}

bool AiImproved_StrictSitesActive()
{
  return AiImproved_IsActive() && AiImproved_Settings().strictSites && !OriginalMode_IsOn();
}

/* v17w: look-ahead (gameplay/army/lookahead.h) and mutual avoidance of moving units (gameplay/army/avoid.h);
   single player only, never with "Original Thandor", every level */
bool AiImproved_LookaheadActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().lookahead && !OriginalMode_IsOn();
}

bool AiImproved_AvoidMovingActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().avoidMoving && !OriginalMode_IsOn();
}

/* v18: ki.ini "gegenseite" (gameplay/session/enemy_side.h): 0 off, 1 the strongest opposing faction, 2..7 that
   faction; single player only, never with "Original Thandor" */
int AiImproved_EnemySideSetting()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn()) {
    return 0;
  }
  return AiImproved_Settings().enemySide;
}

/* v18c: ki.ini "zielplatz"; single player only, never with "Original Thandor" */
bool AiImproved_TargetSlotActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().targetSlot && !OriginalMode_IsOn();
}

/* spielhilfen.ini "kampagne_farbwahl" (ui/frontend/campaign_factions.h); single player only, never with "Original
   Thandor" */
bool AiImproved_CampaignColoursActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().campaignColours && !OriginalMode_IsOn();
}

/* ki.ini "auswahl_einheiten"; single player only, never with "Original Thandor" */
bool AiImproved_BoxUnitsOnlyActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().boxUnitsOnly && !OriginalMode_IsOn();
}

/* spielhilfen.ini "karte_aufdecken" is the state at the start of a game, Ctrl+Alt+A changes it in the running game */
static bool g_AiImprovedMapRevealed = false;
static void AiImproved_ShowMessage(const char *text);

bool AiImproved_MapRevealed()
{
  return g_AiImprovedMapRevealed && AiImproved_SinglePlayer() && !OriginalMode_IsOn();
}

bool AiImproved_TimeLapseActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().timeLapse && !OriginalMode_IsOn();
}

void AiImproved_ShowTimeLapse(uint32_t factor)
{
  char text[96];
  if (factor <= 1) {
    AiImproved_ShowMessage("Normales Tempo (G schneller).");
    return;
  }
  snprintf(text,sizeof text,"Tempo x%u (Alt+G oder Umschalt+G langsamer, Strg+G normal).",(unsigned)factor);
  AiImproved_ShowMessage(text);
}

bool AiImproved_ToggleMapRevealed()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn() || !AiMods_IsActive(ModCatalog::ModById("spielhilfen"))) {
    return false;
  }
  g_AiImprovedMapRevealed = !g_AiImprovedMapRevealed;
  AiImproved_ShowMessage(g_AiImprovedMapRevealed ? "Karte aufgedeckt (Strg+Alt+A)." : "Karte wieder mit Nebel (Strg+Alt+A).");
  return true;
}

/* v18g: ki.ini "eigenbeschuss"; single player only, never with "Original Thandor" */
bool AiImproved_FriendlyFireOff()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().friendlyFire != 0 && !OriginalMode_IsOn();
}

/* v18d: ki.ini "friedensvertrag"; single player only, never with "Original Thandor" */
bool AiImproved_PeaceTreatyActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().peaceTreaty && !OriginalMode_IsOn();
}

/* v18b: ki.ini "schadensklappe" (ui/ingame/damage_flap.h); single player only, never with "Original Thandor" */
bool AiImproved_DamageFlapActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().damageFlap && !OriginalMode_IsOn();
}

bool AiImproved_WaitActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().waitFor && !OriginalMode_IsOn();
}

/* test aid: a run without the rules against jams of 29.12.2026, to compare */
static bool AiImproved_JamRulesOff()
{
  static const bool s_off = getenv("OPEN_THANDOR_AI_NO_JAM_RULES") != nullptr;
  return s_off;
}

bool AiImproved_JamPassActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().jamPass && !AiImproved_JamRulesOff() && !OriginalMode_IsOn();
}

bool AiImproved_RepairFirstActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().repairFirst && !AiImproved_JamRulesOff() && !OriginalMode_IsOn();
}

bool AiImproved_ArriveActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().arrive && !OriginalMode_IsOn();
}

bool AiImproved_GliderActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().glider && !OriginalMode_IsOn();
}

bool AiImproved_SpacingActive()
{
  return AiImproved_EvasionActive() && AiImproved_Settings().spacing && !OriginalMode_IsOn();
}

bool AiImproved_FormationActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().formation;
}

bool AiImproved_RecordActive()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().record;
}

/* The mission's own countdown runs (checked once a second, see AiImproved_UpdateMissionCountdown). */
static bool g_AiImprovedMissionCountdown = false;

bool AiImproved_MissionCountdownRunning()
{
  return g_AiImprovedMissionCountdown;
}

/* the grace period of thandor.ini [ki], or the level's; level 9 has none whatever the setting says */
static int AiImproved_ConfiguredGraceMinutes()
{
  const AiImprovedSettings &settings = AiImproved_Settings();
  if (settings.level >= AI_IMPROVED_LEVEL_APOCALYPSE || settings.graceMinutes < 0) {
    return g_AiImprovedLevelParameters[settings.level].graceMinutes;
  }
  return settings.graceMinutes;
}

static int AiImproved_GraceMinutes()
{
  if (!AiImproved_SinglePlayer()) {
    return 0;
  }
  /* a timed mission is the race against the clock itself: no grace period there (the user's wish of 10.11.2026
     for "Zeitbombe" and "Flucht nach vorne") */
  if (g_AiImprovedMissionCountdown) {
    return 0;
  }
  return AiImproved_ConfiguredGraceMinutes();
}

bool AiImproved_AnyActive()
{
  return AiImproved_IsActive() || AiImproved_RepairsActive() || AiImproved_GraceMinutes() > 0 ||
         AiImproved_ExtrasActive();
}

bool AiImproved_LogEnabled()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().log;
}

bool AiImproved_ComputerPlaysLocalFaction()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().spectate;
}

bool AiImproved_SpectatorSeesAll()
{
  /* mod sandkasten "alles_sehen = an" lifts the fog as well (gameplay/sandbox) */
  if (Sandbox_SeesAll()) {
    return true;
  }
  if (!g_AiImprovedSettingsLoaded || !AiImproved_SinglePlayer()) {
    return false;
  }
  const AiImprovedSettings &settings = AiImproved_Settings();
  return settings.spectate && settings.spectateSeesAll;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Persistent state (saved with the game) and the transient memories                                            */

/* The improved AI keeps its saved state in the 16 bytes GameFactionRuntimeRecord.reserved78_87 of faction record
   0 (the neutral faction, never an AI): the original never touches them, and the faction image is written to and
   read from the savegame as a whole (daten.hex). */
static constexpr uint32_t AI_IMPROVED_STATE_MAGIC = 0x314B4941; /* "AIK1" */
struct AiImprovedPersistentState {
  uint32_t magic;
  uint32_t elapsedTicks;     /* AI game clock */
  uint32_t graceEndedMask;   /* bit f: the grace period of faction f has ended early */
  uint32_t graceNoticeMask;  /* bit f: the end of faction f's grace period was logged */
};
static_assert(sizeof(AiImprovedPersistentState) == sizeof(((GameFactionRuntimeRecord *)nullptr)->reserved78_87),
              "the improved AI state fills the reserved bytes of faction record 0");

static AiImprovedPersistentState *AiImproved_RawState()
{
  return reinterpret_cast<AiImprovedPersistentState *>(g_GameFactionRuntimeImage.records[0].reserved78_87);
}

static AiImprovedPersistentState *AiImproved_State()
{
  AiImprovedPersistentState *state = AiImproved_RawState();
  if (state->magic != AI_IMPROVED_STATE_MAGIC) {
    state->magic = AI_IMPROVED_STATE_MAGIC;
    state->elapsedTicks = 0;
    state->graceEndedMask = 0;
    state->graceNoticeMask = 0;
  }
  return state;
}

uint32_t AiImproved_GameTicks()
{
  return AiImproved_State()->elapsedTicks;
}

/* Signed tick difference a - b (the clock may wrap after 6.8 years of game time). */
static int32_t AiImproved_TicksSince(uint32_t now,uint32_t since)
{
  return (int32_t)(now - since);
}

/* v17f: how many given-up repair targets a repair unit remembers */
static constexpr int AI_IMPROVED_REPAIR_IGNORED = 8;

struct AiImprovedUnitMemory {
  uint32_t valid;
  uint32_t rallyDue;   /* v18n sammelpunkt_einheiten: a new unit, not yet sent to the gathering place */
  uint32_t outsideTick; /* sammeln_draussen: when it was last sent to the place beyond the narrow section; 0: not one of those */
  uint32_t underRepair; /* it waited at home for its self repair and drives out again afterwards (rallyDue) */
  uint32_t lastShooterClassPlusOne; /* v18n konter_verluste: the target class (pressure channel) of its last shooter */
  uint32_t escortOrderTick;         /* v18n geleitschutz: its last drive order as escort */
  uint32_t dropShapeTick;           /* v18o tropfenform_ausfahren: when it was last sent out of a drop shape */
  uint32_t lastMovedTick;
  Q12 lastX;
  Q12 lastY;
  uint32_t trackedTargetSlotPlusOne;
  uint32_t trackedSinceTick;               /* last progress against the tracked target */
  Q12 trackedReferenceConditionQ12;        /* the target's condition at that progress */
  /* targets the unit gave up (it alternated between two it could not hurt from where it stood) */
  uint32_t ignoredTargetSlotPlusOne[3];
  uint32_t ignoreUntilTick[3];
  AiImprovedPioneerMemory pioneer;
  /* path log (ki.ini "wege_protokoll"), kept apart from the tracking above so that the log changes nothing:
     where the unit stood when the log last looked, since when, and whether its stop was written */
  Q12 pathLogX;
  Q12 pathLogY;
  uint32_t pathLogSinceTick;
  uint32_t pathLogStuckLogged;
  /* improved AI: the guard post the idle unit was last sent to, when, and whether it stopped short of it for good */
  Q12 guardPostX;
  Q12 guardPostY;
  uint32_t guardOrderTick;
  uint32_t guardSettled;
  uint32_t guardPlacePlusOne;              /* the unit's place around the guard post (0 = none yet) */
  /* v17f, repair units: the own unit or building being repaired, since when without progress, its condition then */
  uint32_t repairTargetSlotPlusOne;
  uint32_t repairSinceTick;
  Q12 repairReferenceConditionQ12;
  uint32_t repairIdleLogged;
  uint32_t repairLoggedSlotPlusOne;        /* the target of the last "repariert" line (the order is renewed often) */
  /* the ones it gave up (a destroyed part keeps them below full): until when, and at which condition */
  uint32_t repairIgnoredSlotPlusOne[AI_IMPROVED_REPAIR_IGNORED];
  uint32_t repairIgnoredUntilTick[AI_IMPROVED_REPAIR_IGNORED];
  Q12 repairIgnoredConditionQ12[AI_IMPROVED_REPAIR_IGNORED];
  /* v17l, target choice: the armed unit that last hit this one, and until when that counts */
  uint32_t attackerSlotPlusOne;
  uint32_t attackerUntilTick;
  /* v17l: the target the automatic choice gave the unit last (AI_COMBAT_TARGET is cleared after 32 ticks while the
     target stays, so the flag alone does not tell an automatic target from an order) */
  uint32_t autoTargetSlotPlusOne;
  /* v17m: a wall's last protocol line about opening for an ally (one line a minute) */
  uint32_t allyOpenLogTick;
};

/* Not saved: after loading a game the tracking simply starts again. */
static AiImprovedUnitMemory g_AiImprovedUnitMemory[ARMY_RUNTIME_SLOT_COUNT];

/* Response point of an alarm anchor (0 = primary: a building was hit, 1 = secondary: a unit was hit): where the
   shooter stood when it hit from afar. */
struct AiImprovedResponsePoint {
  uint32_t valid;
  Q12 x;
  Q12 y;
  uint32_t untilTick;
};

static constexpr uint32_t AI_IMPROVED_FOUGHT_PLACES = 4;
static constexpr uint32_t AI_IMPROVED_EFFECT_MINUTES = 10;
static constexpr uint32_t AI_IMPROVED_ESCORT_MAX = 9;

struct AiImprovedFactionMemory {
  uint32_t ignoredSlotPlusOne[AI_IMPROVED_FACTION_IGNORED_TARGETS];
  uint32_t ignoredUntilTick[AI_IMPROVED_FACTION_IGNORED_TARGETS];
  /* targets nothing of the faction could hurt from weapon range (see AI_IMPROVED_NO_DAMAGE_TARGETS) */
  uint32_t noDamageSlotPlusOne[AI_IMPROVED_NO_DAMAGE_TARGETS];
  uint32_t noDamageReporterPlusOne[AI_IMPROVED_NO_DAMAGE_TARGETS]; /* the unit of the last report */
  uint32_t noDamageReports[AI_IMPROVED_NO_DAMAGE_TARGETS];         /* different units that reported it */
  uint32_t noDamageUntilTick[AI_IMPROVED_NO_DAMAGE_TARGETS];
  uint32_t corePositionCount;
  Q12 coreX[AI_IMPROVED_CORE_POSITIONS];
  Q12 coreY[AI_IMPROVED_CORE_POSITIONS];
  uint32_t lastGroupAttackTick;
  uint32_t attackSequenceEndTick;
  uint32_t nextGroupAttackTick;
  uint32_t specialLabLogged;
  uint32_t repairPurchaseTick;             /* v17f: last purchase of a repair unit (0 = none) */
  uint32_t radarSeenTick;                  /* v17g: first sight of a hostile radar (0 = never) */
  uint32_t arSiloLogged;
  uint32_t radarTowerLogged; /* v17h: radar tower proposals logged (count + 1) */
  /* v17g: the deposit the last pioneer left for, by how many different pioneers, the last of them and when */
  Q12 pioneerSentX;
  Q12 pioneerSentY;
  uint32_t pioneerSentCount;
  int32_t pioneerSentSlot;
  uint32_t pioneerSentTick;
  uint32_t pioneerBuyTick[2];              /* v17g: the last two pioneer purchases ([0] the latest) */
  AiImprovedResponsePoint response[2];
  /* fastest movementSpeed of the hostile units of each target class the faction has had in sight */
  int32_t seenClassSpeed[8];
  /* bridge rule: the deposit the storage chain grows toward, its storage buildings so far, failed deposits */
  uint32_t bridgeValid;
  Q12 bridgeX;
  Q12 bridgeY;
  uint32_t bridgeAssetId;
  uint32_t bridgeSteps;
  Q12 bridgeFailedX[AI_IMPROVED_BRIDGE_FAILED_SITES];
  Q12 bridgeFailedY[AI_IMPROVED_BRIDGE_FAILED_SITES];
  uint32_t bridgeFailedUntilTick[AI_IMPROVED_BRIDGE_FAILED_SITES];
  uint32_t bridgeFailedCount[AI_IMPROVED_BRIDGE_FAILED_SITES];     /* attempts that led nowhere */
  uint32_t bridgeFailedForGood[AI_IMPROVED_BRIDGE_FAILED_SITES];   /* given up for the rest of the game */
  /* since when no site brought the chain closer (0 = progress; the zone needs a moment to grow after a building) */
  uint32_t bridgeNoProgressSince;
  /* v17: the chain's target was chosen, or its last building placed, at this tick */
  uint32_t bridgeStepTick;
  /* "no Xenite mine" was logged and no mine has stood since */
  uint32_t xeniteRecoveryLogged;
  /* order of the economy (AiImproved_BalanceResourceCandidates): the power plant without a pump, the pump's
     priority and the Tritium search were logged */
  uint32_t powerWithoutPumpLogged;
  uint32_t pumpPriorityLogged;
  uint32_t tritiumSearchLogged;
  uint32_t powerBrakeLogged;
  /* v17q: the energy budget (AiImproved_BalanceEnergy): since when a bought power plant waits for its place
     (0: none waits), consumers held back (logged once per shortage), the last laboratory pulled down */
  uint32_t powerPlantWaitTick;
  uint32_t energyHeldLogged;
  uint32_t laboratoryDemolishedTick;
  /* v17s: the kept candidate list (ki.ini "kaufliste"): in use since this tick, its first wish (protocol) */
  uint32_t keptListSinceTick;
  uint32_t keptListFirstWish;
  uint32_t keptListPasses;
  /* v17i: "Energy short for want of Tritium, no power plant" was logged */
  uint32_t tritiumStarvedLogged;
  /* v17k: candidates of switched-off modules were removed (logged once) */
  uint32_t moduleFilterLogged;
  uint32_t expansionHeldLogged;
  /* protocol: production classes of hostile buildings the faction has seen (bit 1..6), logged once each */
  uint32_t seenProductionClasses;
  /* protection of remote sources: the most mines and pumps the faction ever had (a lost source is built again),
     and whether that was logged */
  uint32_t mostMines;
  uint32_t mostPumps;
  uint32_t lostSourceLogged;
  uint32_t sourceLostTick; /* when the faction first had fewer than that, 0 while it has them all */
  /* a remote source where no tower could be placed (no building cell near it): left out of the count of
     unprotected sources for a while, so the base does not get its extra towers instead */
  Q12 sourceGuardFailedX;
  Q12 sourceGuardFailedY;
  uint32_t sourceGuardFailedTick;
  /* protocol: game tick of the last status line, group attacks since then */
  uint32_t lastStatusTick;
  uint32_t attacksSinceStatus;
  /* places the faction's groups could not reach, until when they are avoided */
  Q12 unreachableX[AI_IMPROVED_UNREACHABLE_AREAS];
  Q12 unreachableY[AI_IMPROVED_UNREACHABLE_AREAS];
  uint32_t unreachableUntilTick[AI_IMPROVED_UNREACHABLE_AREAS];
  /* game tick since which the faction's buildings are under alarm without a break (primaryAnchorCooldown != 0),
     0 = no alarm; whether building during the alarm was logged */
  uint32_t alarmSinceTick;
  uint32_t alarmBuildLogged;
  /* when the faction last bought a pioneer vehicle (cooldown of the boost for a far deposit, so a site nobody
     can reach does not swallow one pioneer after the other), and when that boost was last logged */
  uint32_t pioneerBoostTick;
  uint32_t pioneerBoostLogTick;
  /* protocol: when the extractor for a waiting pioneer was last proposed */
  uint32_t pioneerExtractorLogTick;
  /* defence mode: until when it lasts (0 = off) and the strengths of the sighting that started it */
  uint32_t threatUntilTick;
  uint32_t threatSeenUnits;
  uint32_t threatSeenStrength;
  uint32_t threatOwnStrength;
  /* protocol: the reserve power plant, reserve headquarters and missing heavy factory were logged; and that the
     reserve base waits for the Tritium pump */
  uint32_t reservePowerLogged;
  uint32_t reserveHeadquartersLogged;
  uint32_t reserveWaitsLogged;
  uint32_t heavyFactoryLogged;
  /* protocol: when the idle-factory rule was last logged (0 = never) */
  uint32_t idleFactoryLogTick;
  /* protocol: airport proposed; aircraft / laser coils proposed (own count + 1 when last logged) */
  uint32_t airportLogged;
  uint32_t aircraftLogged;
  uint32_t laserCoilLogged;
  /* the last air strike (AiImproved_LaunchAircraft) */
  uint32_t aircraftLaunchValid;
  uint32_t aircraftLaunchTick;
  /* the last aircraft bought (AI_IMPROVED_AIRCRAFT_PURCHASE_TICKS) */
  uint32_t aircraftPurchaseValid;
  uint32_t aircraftPurchaseTick;
  /* v17, the search for a missing resource: the scout (army slot + 1, 0 = none), when its update last ran, until
     when the search rests after it saw everything, when a scout was last proposed for purchase, and whether the
     pioneer of a faction without a base has looked everywhere */
  uint32_t scoutSlotPlusOne;
  uint32_t scoutSeenTick;
  uint32_t scoutPauseUntilTick;
  uint32_t scoutProposedTick;
  uint32_t scoutMissingAsset;
  uint32_t exploreExhausted;
  /* v17, order of the economy: the light factory first and the money kept for the way to Xenite were logged; since
     when the light factory waits for its place (0 = it does not) */
  uint32_t lightFactoryFirstLogged;
  uint32_t lightFactoryWaitSince;
  uint32_t noMineHoldLogged;
  uint32_t noMineReserveLogged;
  uint32_t nearDepositLogged;
  /* v17: the last air strike's target, how often in a row it was struck, and the target left alone for a while */
  Q12 airLastX;
  Q12 airLastY;
  uint32_t airSameCount;
  Q12 airAvoidX;
  Q12 airAvoidY;
  uint32_t airAvoidUntilTick;
  /* v17: no new aircraft until this tick (set while the hangar is full), and the lock was logged */
  uint32_t aircraftLockUntilTick;
  uint32_t aircraftLockLogged;
  /* v18n turmlimit: since when a tower waits for Energy (0 = none waits), logged; the cap of all towers was logged;
     remote places where the faction was attacked (a mine or pump there gets up to three towers) */
  uint32_t towerEnergyWaitTick;
  uint32_t towerEnergyLogged;
  uint32_t towerCapLogged;
  Q12 foughtX[AI_IMPROVED_FOUGHT_PLACES];
  Q12 foughtY[AI_IMPROVED_FOUGHT_PLACES];
  uint32_t foughtNext;
  /* v18n pumpe_zuerst: the pump improvements are wanted since this tick (0 = not), logged */
  uint32_t pumpFirstTick;
  uint32_t pumpFirstLogged;
  /* v18n wachen_statt_tuerme: a tower found no place here (base side), when; the guard unit (army slot + 1),
     its post, when it was last handled */
  Q12 towerNoPlaceX;
  Q12 towerNoPlaceY;
  uint32_t towerNoPlaceTick;
  uint32_t guardSlotPlusOne;
  Q12 guardX;
  Q12 guardY;
  uint32_t guardSeenTick;
  /* v18n eine_hauptfabrik: the kind of the main factory (1 tank, 2 walker, 3 glider; 0 = not chosen yet), the kind
     it replaced (pulled down once the new one stands), since when the main factory stands, units of its kind since
     then; Xenite of what the faction destroyed and of the units it bought, per minute of the last ten */
  uint32_t mainKind;
  uint32_t mainPreviousKind;
  uint32_t mainSinceTick;
  uint32_t mainUnits;
  uint32_t secondFactoryLogged;
  uint32_t effectMinute;
  uint32_t killedXenite[AI_IMPROVED_EFFECT_MINUTES];
  uint32_t spentXenite[AI_IMPROVED_EFFECT_MINUTES];
  uint32_t lossCounterLoggedChannels; /* v18n konter_verluste: pressure channels already logged */
  uint32_t bombardLogged;             /* v18n beschuss: logged once */
  /* v18n geleitschutz: the escort of the pioneer (army slot + 1 each, when last handled), the site it guards after
     the pioneer is there and until when */
  uint32_t escortSlotPlusOne[AI_IMPROVED_ESCORT_MAX];
  uint32_t escortSeenTick[AI_IMPROVED_ESCORT_MAX];
  uint32_t escortGuardUntilTick;
  uint32_t escortLogged;
  uint32_t escortAloneSentTick; /* the pioneerSentTick logged as driving without an escort */
  /* v18o zweite_basis: 0 nothing to do, 1 the pioneer is wanted there, 2 the headquarters, 3 it stands; the place
     (where the defeated faction's main headquarters stood), whose it was, the state last logged and when */
  uint32_t secondBaseState;
  Q12 secondBaseX;
  Q12 secondBaseY;
  int32_t secondBaseFaction;
  uint32_t secondBaseLoggedState;
  uint32_t secondBaseLogTick;
  uint32_t secondBaseSiteKnown; /* a large base site of that land was on the list in the last planning pass */
  uint32_t dropExitLogTick;  /* v18o tropfenform_ausfahren: last logged */
};

static AiImprovedFactionMemory g_AiImprovedFactionMemory[8];

/* protocol: the knowledge data's purchase weights and the first armoured hit were logged this session */
static bool g_AiImprovedWeightsLogged = false;
static bool g_AiImprovedArmorLogged = false;

/* Foreign buildings of the faction whose planning pass runs (AiImproved_BeginFactionPlanning). */
static Q12 g_AiImprovedForeignX[AI_IMPROVED_FOREIGN_STRUCTURES];
static Q12 g_AiImprovedForeignY[AI_IMPROVED_FOREIGN_STRUCTURES];
static int64_t g_AiImprovedForeignRadiusSquared[AI_IMPROVED_FOREIGN_STRUCTURES];
static uint32_t g_AiImprovedForeignCount = 0;
static bool g_AiImprovedForeignValid = false;
/* Buildings of the planning faction itself: a place counts as foreign only where a foreign building is nearer. */
static Q12 g_AiImprovedOwnStructureX[AI_IMPROVED_FOREIGN_STRUCTURES];
static Q12 g_AiImprovedOwnStructureY[AI_IMPROVED_FOREIGN_STRUCTURES];
static uint32_t g_AiImprovedOwnStructureCount = 0;
/* Buildings of the human factions (refreshed in every planning pass): the grace period's base test compares a
   human object's distance to the AI base with its distance to the human's own base. */
static Q12 g_AiImprovedHumanStructureX[AI_IMPROVED_FOREIGN_STRUCTURES];
static Q12 g_AiImprovedHumanStructureY[AI_IMPROVED_FOREIGN_STRUCTURES];
static int8_t g_AiImprovedHumanStructureFaction[AI_IMPROVED_FOREIGN_STRUCTURES];
static int16_t g_AiImprovedHumanStructureArmySlot[AI_IMPROVED_FOREIGN_STRUCTURES];
static uint32_t g_AiImprovedHumanStructureCount = 0;
static bool g_AiImprovedHumanStructuresValid = false;

/* ------------------------------------------------------------------------------------------------------------ */
/* Log                                                                                                          */

int AiImproved_PathLogLevel()
{
  if (!AiImproved_SinglePlayer()) {
    return AI_IMPROVED_PATH_LOG_OFF;
  }
  return AiImproved_Settings().pathLog;
}

bool AiImproved_PathLogBlocked()
{
  return AiImproved_PathLogLevel() >= AI_IMPROVED_PATH_LOG_BLOCKED;
}

bool AiImproved_PathLogAll()
{
  return AiImproved_PathLogLevel() >= AI_IMPROVED_PATH_LOG_ALL;
}

void AiImproved_LogPath(const char *format, ...)
{
  if (AiImproved_PathLogLevel() == AI_IMPROVED_PATH_LOG_OFF) {
    return;
  }
  char buffer[320];
  va_list arguments;
  va_start(arguments,format);
  vsnprintf(buffer,sizeof buffer,format,arguments);
  va_end(arguments);
  uint32_t seconds = AiImproved_GameTicks() / AI_IMPROVED_TICKS_PER_SECOND;
  Thandor_Log("Weg %u:%02u %s",seconds / 60,seconds % 60,buffer);
}

void AiImproved_Log(const char *format, ...)
{
  if (!AiImproved_LogEnabled()) {
    return;
  }
  char buffer[320];
  va_list arguments;
  va_start(arguments,format);
  vsnprintf(buffer,sizeof buffer,format,arguments);
  va_end(arguments);
  uint32_t seconds = AiImproved_GameTicks() / AI_IMPROVED_TICKS_PER_SECOND;
  Thandor_Log("KI %u:%02u %s",seconds / 60,seconds % 60,buffer);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* A march without progress (see improved.h)                                                                    */

static constexpr uint32_t AI_IMPROVED_MARCH_SLOTS = ARMY_RUNTIME_SLOT_COUNT;
static constexpr int AI_IMPROVED_MARCH_REPEATS = 3;
/* two requests belong together within this time; once the march was ended, the memory holds for a minute, so an
   order that sends the unit to the same cut-off target again ends at its first check */
static constexpr uint32_t AI_IMPROVED_MARCH_REPEAT_TICKS = 5 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_MARCH_HOLD_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* progress: at least this much nearer to the target than the unit ever was on this march (Manhattan). Measured by
   the distance and not by the spot, because several units sent to the same cut-off target push each other about
   at the end of their routes without one of them getting nearer. */
static constexpr int64_t AI_IMPROVED_MARCH_PROGRESS_Q12 = 0x800;    /* half a field */
static constexpr int32_t AI_IMPROVED_MARCH_SAME_TARGET_Q12 = 0x400; /* a quarter of a field */

struct AiImprovedMarchMemory {
  const void *unitKey;
  Q12 targetX;
  Q12 targetY;
  int64_t nearestQ12;
  uint32_t lastTick;
  int repeats;
};
static AiImprovedMarchMemory g_AiImprovedMarchMemory[AI_IMPROVED_MARCH_SLOTS];

static bool AiImproved_WithinQ12(Q12 a,Q12 b,int32_t tolerance)
{
  int32_t delta = (int32_t)a - (int32_t)b;
  return delta < tolerance && delta > -tolerance;
}

bool AiImproved_MarchMakesNoProgress(const void *unitKey,int factionIndex,Q12 targetWorldX,Q12 targetWorldY,
                                     Q12 positionWorldX,Q12 positionWorldY)
{
  if (!AiImproved_RepairsActive() || unitKey == nullptr) {
    return false;
  }
  uint32_t marchIndex = ((uintptr_t)unitKey >> 4) % AI_IMPROVED_MARCH_SLOTS;
  if (g_ArmyRuntimeSlots != nullptr) {
    const ptrdiff_t delta = reinterpret_cast<const ArmyRuntimeSlot *>(unitKey) - g_ArmyRuntimeSlots;
    if (delta >= 0 && delta < ARMY_RUNTIME_SLOT_COUNT) {
      marchIndex = (uint32_t)delta;
    }
  }
  AiImprovedMarchMemory *memory = &g_AiImprovedMarchMemory[marchIndex];
  const uint32_t now = AiImproved_GameTicks();
  int64_t deltaX = (int64_t)targetWorldX - positionWorldX;
  int64_t deltaY = (int64_t)targetWorldY - positionWorldY;
  const int64_t distance = (deltaX < 0 ? -deltaX : deltaX) + (deltaY < 0 ? -deltaY : deltaY);
  const bool sameMarch = memory->unitKey == unitKey && memory->repeats != 0 &&
                         AiImproved_WithinQ12(memory->targetX,targetWorldX,AI_IMPROVED_MARCH_SAME_TARGET_Q12) &&
                         AiImproved_WithinQ12(memory->targetY,targetWorldY,AI_IMPROVED_MARCH_SAME_TARGET_Q12) &&
                         (uint32_t)(now - memory->lastTick) <=
                         (memory->repeats >= AI_IMPROVED_MARCH_REPEATS ? AI_IMPROVED_MARCH_HOLD_TICKS :
                                                                         AI_IMPROVED_MARCH_REPEAT_TICKS);
  if (!sameMarch || distance <= memory->nearestQ12 - AI_IMPROVED_MARCH_PROGRESS_Q12) {
    /* a new march, or the unit came nearer: count from here */
    memory->unitKey = unitKey;
    memory->targetX = targetWorldX;
    memory->targetY = targetWorldY;
    memory->nearestQ12 = distance;
    memory->lastTick = now;
    memory->repeats = 1;
    return false;
  }
  memory->lastTick = now;
  if (memory->repeats < AI_IMPROVED_MARCH_REPEATS) {
    memory->repeats++;
    if (memory->repeats < AI_IMPROVED_MARCH_REPEATS) {
      return false;
    }
    /* the first time: say so in the path protocol */
    if (AiImproved_PathLogBlocked()) {
      AiImproved_LogPath("Partei %d: Einheit bei %d/%d kommt dem Ziel %d/%d nicht naeher (abgeschnitten), "
                         "Marsch beendet",factionIndex,(int32_t)positionWorldX / 0x1000,
                         (int32_t)positionWorldY / 0x1000,(int32_t)targetWorldX / 0x1000,
                         (int32_t)targetWorldY / 0x1000);
    }
  }
  return true;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Helpers                                                                                                      */

bool AiImproved_IsHumanFaction(int factionIndex)
{
  if (factionIndex <= 0 || factionIndex > 7 || g_FrontendPlayerRuntimeBlocks == nullptr) {
    return false;
  }
  if (AiImproved_ComputerPlaysLocalFaction()) {
    return false; /* "zuschauen": every faction is computer controlled */
  }
  uint32_t count = g_FrontendPlayerRuntimeBlockCount;
  if (count > FRONTEND_PLAYER_RUNTIME_RECORD_ALLOC_COUNT) count = FRONTEND_PLAYER_RUNTIME_RECORD_ALLOC_COUNT;
  for (uint32_t i = 0; i < count; i++) {
    if ((int)g_FrontendPlayerRuntimeBlocks[i].factionAssignment.factionAssignmentIndex == factionIndex) {
      return true;
    }
  }
  return false;
}

bool AiImproved_IsAiFaction(int factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[factionIndex] != FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
    return false;
  }
  return !AiImproved_IsHumanFaction(factionIndex);
}

static int AiImproved_SlotIndex(const ArmyRuntimeSlot *armyRuntime)
{
  if (armyRuntime == nullptr || g_ArmyRuntimeSlots == nullptr) {
    return -1;
  }
  ptrdiff_t index = armyRuntime - g_ArmyRuntimeSlots;
  if (index < 0 || index >= ARMY_RUNTIME_SLOT_COUNT) {
    return -1;
  }
  return (int)index;
}

static bool AiImproved_ArmyPosition(const ArmyRuntimeSlot *armyRuntime,Q12 *outX,Q12 *outY)
{
  if (armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  *outX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  *outY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  return true;
}

static int64_t AiImproved_DistanceSquared(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  int64_t dx = (int64_t)ax - (int64_t)bx;
  int64_t dy = (int64_t)ay - (int64_t)by;
  return dx * dx + dy * dy;
}

int64_t AiImproved_DistanceSquaredQ12(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  return AiImproved_DistanceSquared(ax,ay,bx,by);
}

static int64_t AiImproved_ManhattanQ12(Q12 ax,Q12 ay,Q12 bx,Q12 by)
{
  int64_t dx = (int64_t)ax - (int64_t)bx;
  int64_t dy = (int64_t)ay - (int64_t)by;
  if (dx < 0) dx = -dx;
  if (dy < 0) dy = -dy;
  return dx + dy;
}

static ModelDefinition *AiImproved_RootDefinition(const ArmyRuntimeSlot *armyRuntime)
{
  if (armyRuntime == nullptr) {
    return nullptr;
  }
  ModelRuntimeSlot *modelRuntime = (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime;
  if (modelRuntime == nullptr) {
    return nullptr;
  }
  return modelRuntime->definitionOrSavedId.runtimeDefinition;
}

/* The army has a weapon that damages some target class (repair modules count negative). */
static bool AiImproved_ArmyArmed(const ArmyRuntimeSlot *armyRuntime)
{
  for (int targetClass = 0; targetClass < 8; targetClass++) {
    if (armyRuntime->targetClassShotDamage[targetClass] > 0) {
      return true;
    }
  }
  return false;
}

static Q12 AiImproved_ConditionQ12(ArmyRuntimeSlot *armyRuntime)
{
  return ModelRuntime_QueryHierarchyConditionRatioQ12(reinterpret_cast<RuntimeModelFactionPrefix *>(armyRuntime)); /* the army slot header as the hierarchy metric view */
}

static AiImprovedUnitMemory *AiImproved_UnitMemory(ArmyRuntimeSlot *armyRuntime)
{
  int index = AiImproved_SlotIndex(armyRuntime);
  if (index < 0) {
    return nullptr;
  }
  AiImprovedUnitMemory *memory = &g_AiImprovedUnitMemory[index];
  if (!memory->valid) {
    memset(memory,0,sizeof *memory);
    memory->valid = 1;
    memory->lastMovedTick = AiImproved_GameTicks();
    AiImproved_ArmyPosition(armyRuntime,&memory->lastX,&memory->lastY);
  }
  return memory;
}

/* The unit's memory with its movement noted: lastMovedTick is the last time it was seen more than
   AI_IMPROVED_MOVE_EPSILON_Q12 away from the position recorded then. */
static AiImprovedUnitMemory *AiImproved_NoteMovement(ArmyRuntimeSlot *armyRuntime)
{
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  Q12 unitX;
  Q12 unitY;
  if (memory == nullptr || !AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY)) {
    return memory;
  }
  if (AiImproved_DistanceSquared(unitX,unitY,memory->lastX,memory->lastY) >
      AI_IMPROVED_MOVE_EPSILON_Q12 * AI_IMPROVED_MOVE_EPSILON_Q12) {
    memory->lastX = unitX;
    memory->lastY = unitY;
    memory->lastMovedTick = AiImproved_GameTicks();
  }
  return memory;
}

/* Game ticks since the unit last moved (0 without memory). */
static int32_t AiImproved_TicksStandingStill(ArmyRuntimeSlot *armyRuntime)
{
  AiImprovedUnitMemory *memory = AiImproved_NoteMovement(armyRuntime);
  if (memory == nullptr) {
    return 0;
  }
  return AiImproved_TicksSince(AiImproved_GameTicks(),memory->lastMovedTick);
}

int32_t AiImproved_UnitTicksStandingStill(ArmyRuntimeSlot *armyRuntime)
{
  return AiImproved_TicksStandingStill(armyRuntime);
}

void AiImproved_RestartMovementClock(ArmyRuntimeSlot *armyRuntime)
{
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  if (memory == nullptr) {
    return;
  }
  memory->lastMovedTick = AiImproved_GameTicks();
  AiImproved_ArmyPosition(armyRuntime,&memory->lastX,&memory->lastY);
}

/* The army fights a unit or building of another faction (an attack order on a live target). */
static bool AiImproved_ArmyFighting(const ArmyRuntimeSlot *armyRuntime)
{
  const ArmyRuntimeSlot *target = armyRuntime->commandTargetArmyRuntime;
  return Any(armyRuntime->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) && target != nullptr &&
         target->factionIndex != armyRuntime->factionIndex;
}

/* A core building (ARM 300..339: headquarters, factories, power plants, labs, mines, silos) of the faction lies
   within radius of the point; the positions come from the faction's last planning pass. */
static bool AiImproved_NearOwnCore(int factionIndex,Q12 worldX,Q12 worldY,int64_t radiusQ12)
{
  if (factionIndex < 0 || factionIndex > 7) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  int64_t radiusSquared = radiusQ12 * radiusQ12;
  for (uint32_t i = 0; i < memory->corePositionCount; i++) {
    if (AiImproved_DistanceSquared(worldX,worldY,memory->coreX[i],memory->coreY[i]) <= radiusSquared) {
      return true;
    }
  }
  return false;
}

static bool AiImproved_FactionIgnoresTarget(int factionIndex,int targetSlot)
{
  if (factionIndex < 0 || factionIndex > 7 || targetSlot < 0) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  for (int i = 0; i < AI_IMPROVED_FACTION_IGNORED_TARGETS; i++) {
    if (memory->ignoredSlotPlusOne[i] == (uint32_t)targetSlot + 1 &&
        AiImproved_TicksSince(memory->ignoredUntilTick[i],now) > 0) {
      return true;
    }
  }
  return false;
}

static void AiImproved_FactionIgnoreTarget(int factionIndex,int targetSlot,uint32_t untilTick)
{
  if (factionIndex < 0 || factionIndex > 7 || targetSlot < 0) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  int chosen = 0;
  for (int i = 0; i < AI_IMPROVED_FACTION_IGNORED_TARGETS; i++) {
    if (memory->ignoredSlotPlusOne[i] == (uint32_t)targetSlot + 1 ||
        memory->ignoredSlotPlusOne[i] == 0 || AiImproved_TicksSince(memory->ignoredUntilTick[i],now) <= 0) {
      chosen = i;
      break;
    }
    /* all in use: replace the one that runs out first */
    if (AiImproved_TicksSince(memory->ignoredUntilTick[i],memory->ignoredUntilTick[chosen]) < 0) {
      chosen = i;
    }
  }
  memory->ignoredSlotPlusOne[chosen] = (uint32_t)targetSlot + 1;
  memory->ignoredUntilTick[chosen] = untilTick;
}

/* The faction has learned that nothing of it hurts this target from weapon range (enough different units reported
   it, see AI_IMPROVED_NO_DAMAGE_TARGETS). */
static bool AiImproved_FactionCannotHurt(int factionIndex,int targetSlot)
{
  if (factionIndex < 0 || factionIndex > 7 || targetSlot < 0) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  for (int i = 0; i < AI_IMPROVED_NO_DAMAGE_TARGETS; i++) {
    if (memory->noDamageSlotPlusOne[i] == (uint32_t)targetSlot + 1 &&
        memory->noDamageReports[i] >= AI_IMPROVED_NO_DAMAGE_REPORTS &&
        AiImproved_TicksSince(memory->noDamageUntilTick[i],now) > 0) {
      return true;
    }
  }
  return false;
}

/* A unit gave the target up although it stood within weapon range: notes the report and returns true when this
   report makes the faction leave the target alone (for the log). */
static bool AiImproved_NoteTargetWithoutDamage(int factionIndex,int targetSlot,int reporterSlot)
{
  if (factionIndex < 0 || factionIndex > 7 || targetSlot < 0) {
    return false;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  int chosen = -1;
  for (int i = 0; i < AI_IMPROVED_NO_DAMAGE_TARGETS; i++) {
    if (memory->noDamageSlotPlusOne[i] == (uint32_t)targetSlot + 1 &&
        AiImproved_TicksSince(memory->noDamageUntilTick[i],now) > 0) {
      chosen = i;
      break;
    }
  }
  if (chosen < 0) {
    /* a free entry, else the one that runs out first */
    chosen = 0;
    for (int i = 0; i < AI_IMPROVED_NO_DAMAGE_TARGETS; i++) {
      if (memory->noDamageSlotPlusOne[i] == 0 || AiImproved_TicksSince(memory->noDamageUntilTick[i],now) <= 0) {
        chosen = i;
        break;
      }
      if (AiImproved_TicksSince(memory->noDamageUntilTick[i],memory->noDamageUntilTick[chosen]) < 0) {
        chosen = i;
      }
    }
    memory->noDamageSlotPlusOne[chosen] = (uint32_t)targetSlot + 1;
    memory->noDamageReporterPlusOne[chosen] = 0;
    memory->noDamageReports[chosen] = 0;
  }
  bool reached = false;
  if (memory->noDamageReporterPlusOne[chosen] != (uint32_t)reporterSlot + 1) {
    memory->noDamageReporterPlusOne[chosen] = (uint32_t)reporterSlot + 1;
    memory->noDamageReports[chosen]++;
    reached = memory->noDamageReports[chosen] == AI_IMPROVED_NO_DAMAGE_REPORTS;
  }
  uint32_t until = now + AI_IMPROVED_NO_DAMAGE_TICKS;
  memory->noDamageUntilTick[chosen] = until == 0 ? 1 : until;
  return reached;
}

/* A new army in this slot: the faction memories must forget what the slot's previous army was (a target the
   faction gave up must not block the new one). */
static void AiImproved_ForgetFactionTarget(int targetSlot)
{
  if (targetSlot < 0) {
    return;
  }
  for (int faction = 0; faction <= 7; faction++) {
    AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[faction];
    for (int i = 0; i < AI_IMPROVED_FACTION_IGNORED_TARGETS; i++) {
      if (memory->ignoredSlotPlusOne[i] == (uint32_t)targetSlot + 1) {
        memory->ignoredSlotPlusOne[i] = 0;
        memory->ignoredUntilTick[i] = 0;
      }
    }
    for (int i = 0; i < AI_IMPROVED_NO_DAMAGE_TARGETS; i++) {
      if (memory->noDamageSlotPlusOne[i] == (uint32_t)targetSlot + 1) {
        memory->noDamageSlotPlusOne[i] = 0;
        memory->noDamageReporterPlusOne[i] = 0;
        memory->noDamageReports[i] = 0;
        memory->noDamageUntilTick[i] = 0;
      }
    }
  }
}

static bool AiImproved_InUnreachableArea(int factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 0 || factionIndex > 7) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  for (int i = 0; i < AI_IMPROVED_UNREACHABLE_AREAS; i++) {
    if (memory->unreachableUntilTick[i] != 0 && AiImproved_TicksSince(memory->unreachableUntilTick[i],now) > 0 &&
        AiImproved_DistanceSquared(worldX,worldY,memory->unreachableX[i],memory->unreachableY[i]) <=
        AI_IMPROVED_UNREACHABLE_RADIUS_Q12 * AI_IMPROVED_UNREACHABLE_RADIUS_Q12) {
      return true;
    }
  }
  return false;
}

/* A group unit stood still out of reach of its target: the place is avoided for a while (an unreachable base,
   e.g. on a plateau or across water, would otherwise draw one group after the other). */
static void AiImproved_NoteUnreachableArea(int factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 0 || factionIndex > 7 || AiImproved_InUnreachableArea(factionIndex,worldX,worldY)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  int chosen = 0;
  for (int i = 0; i < AI_IMPROVED_UNREACHABLE_AREAS; i++) {
    if (memory->unreachableUntilTick[i] == 0 || AiImproved_TicksSince(memory->unreachableUntilTick[i],now) <= 0) {
      chosen = i;
      break;
    }
    if (AiImproved_TicksSince(memory->unreachableUntilTick[i],memory->unreachableUntilTick[chosen]) < 0) {
      chosen = i;
    }
  }
  memory->unreachableX[chosen] = worldX;
  memory->unreachableY[chosen] = worldY;
  uint32_t until = now + AI_IMPROVED_UNREACHABLE_TICKS;
  memory->unreachableUntilTick[chosen] = until == 0 ? 1 : until;
  AiImproved_Log("Partei %d: Ziele bei %d/%d nicht erreichbar, 10 Minuten keine Angriffe dorthin",factionIndex,
                 worldX / Q12_ONE,worldY / Q12_ONE);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Defence mode (improved AI): react to a scouted mass attack                                                   */

/* Strength of a unit for the comparison: the maximum health of its root definition (a Dingo counts 3000, a
   Goliath about seven times that), 0 for anything that cannot move. */
static uint32_t AiImproved_UnitStrength(ModelRuntimeSlot *modelRuntime)
{
  if (modelRuntime == nullptr) {
    return 0;
  }
  ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
  if (definition == nullptr || definition->accelerationPerTick == 0) {
    return 0; /* buildings */
  }
  return (uint32_t)definition->maximumHealth;
}

/* Compares what the faction has seen of hostile armies (workspace 02: in sight now, never the unseen workspace 03)
   with its own units, and switches the faction to defence for AI_IMPROVED_THREAT_TICKS when the hostiles are
   AI_IMPROVED_THREAT_FACTOR times stronger. Called once per planning pass. */
static void AiImproved_UpdateThreatAssessment(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  uint32_t seenUnits = 0;
  uint32_t seenStrength = 0;
  AiRuntimeWorkspaceEntry *seenEntry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, seenEntry++) {
    uint32_t strength = AiImproved_UnitStrength(seenEntry->modelRuntime);
    if (strength != 0) {
      seenUnits++;
      seenStrength += strength;
    }
  }
  uint32_t ownUnits = 0;
  uint32_t ownStrength = 0;
  AiRuntimeWorkspaceEntry *ownEntry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, ownEntry++) {
    uint32_t strength = AiImproved_UnitStrength(ownEntry->modelRuntime);
    if (strength != 0) {
      ownUnits++;
      ownStrength += strength;
    }
  }
  /* Either measure may raise the alarm: a swarm of cheap light vehicles beats the AI on numbers long before it
     beats it on armour, a few heavy walkers the other way round. */
  bool outnumbered = (seenUnits >= AI_IMPROVED_THREAT_MIN_UNITS) &&
                     (((uint64_t)seenStrength >= (uint64_t)ownStrength * AI_IMPROVED_THREAT_FACTOR) ||
                      ((uint64_t)seenUnits >= (uint64_t)ownUnits * AI_IMPROVED_THREAT_FACTOR));
  if (!outnumbered) {
    if (memory->threatUntilTick != 0 && AiImproved_TicksSince(memory->threatUntilTick,now) <= 0) {
      memory->threatUntilTick = 0;
      AiImproved_Log("Partei %d: Abwehr beendet, keine Uebermacht mehr in Sicht",factionIndex);
    }
    return;
  }
  bool entering = memory->threatUntilTick == 0 || AiImproved_TicksSince(memory->threatUntilTick,now) <= 0;
  uint32_t until = now + AI_IMPROVED_THREAT_TICKS;
  memory->threatUntilTick = until == 0 ? 1 : until;
  memory->threatSeenUnits = seenUnits;
  memory->threatSeenStrength = seenStrength;
  memory->threatOwnStrength = ownStrength;
  if (entering) {
    AiImproved_Log("Partei %d: Abwehr! %u gegnerische Einheiten gesehen (Panzerung %u) gegen eigene %u (%u), mehr "
                   "Tuerme, keine Angriffe",factionIndex,seenUnits,seenStrength,ownUnits,ownStrength);
  }
}

bool AiImproved_DefenceMode(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  return memory->threatUntilTick != 0 &&
         AiImproved_TicksSince(memory->threatUntilTick,AiImproved_GameTicks()) > 0;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Session hooks                                                                                                */

/* Attack orders held back for a later wave (AiImproved_QueueGroupOrder). Not saved: after loading a game the
   held units simply have no order and are freed like any idle group unit. */
struct AiImprovedQueuedOrder {
  ArmyRuntimeSlot *army;
  ModelRuntimeSlot *armyModel;        /* to tell a slot that was freed and taken again */
  GameEntityRuntime *target;          /* the target army as the entity the order takes */
  ModelRuntimeSlot *targetModel;
  uint32_t releaseTick;
  /* v17n, split routes: the unit first drives through these points of another route, then attacks */
  Q12 viaX[2];
  Q12 viaY[2];
  int viaCount;
  bool viaStarted;
  uint32_t viaStartTick;
};
static constexpr int AI_IMPROVED_QUEUED_ORDER_CAPACITY = 512;
/* v17n: the longest drive through the points of a split route before the unit attacks anyway */
static constexpr uint32_t AI_IMPROVED_VIA_BUDGET_TICKS = 150 * AI_IMPROVED_TICKS_PER_SECOND;
/* v17n: near the last point of the split route (Manhattan): the unit attacks from here */
static constexpr int64_t AI_IMPROVED_VIA_REACHED_Q12 = 3 * (int64_t)Q12_ONE;
static AiImprovedQueuedOrder g_AiImprovedQueuedOrders[AI_IMPROVED_QUEUED_ORDER_CAPACITY];
static int g_AiImprovedQueuedOrderCount = 0;

/* Puts the per-session state of the message line, the path log and the mission countdown back to "new game" and
   reads the mission's countdown at once (defined with them below). */
static void AiImproved_ResetSessionDisplayState();
static void AiImproved_ResetLandMemory();

/* v18i: which mods are there and on, at the head of every game's protocol (the user's wish of 30.11.2026) */
/* v18i: the protocol's first line names the mods; v18k also the groups that are off and every value that differs from
   the default (for a bug report from someone else's game) */
static void AiMods_LogActive()
{
  std::string line = "Mods (" AI_IMPROVED_VERSION_TEXT "):";
  std::string changedValues;
  for (int mod = 0; mod < ModCatalog::MOD_COUNT; mod++) {
    const ModCatalog::ModEntry &entry = ModCatalog::MODS[mod];
    std::string text;
    const bool file = AiMods_FileText(mod,&text,nullptr);
    const bool active = file && ModSettingsCore::Active(mod,&text) && (mod == ModCatalog::MOD_JDNR || g_AiModsMainActive);
    line += mod == 0 ? " " : ", ";
    line += entry.id;
    if (mod == ModCatalog::MOD_KI) line += !file ? " fehlt" : active ? " da" : " ruht";
    else line += !file ? " fehlt" : active ? " an" : " aus";
    if (!active) continue;
    std::string choice;
    if (ModSettingsCore::GetValue(text,"wegfindung",&choice)) line += " (" + choice + ")";
    std::string groupsOff;
    auto noteChanged = [&](const ModCatalog::ModSetting &row) {
      std::string value;
      if (ModSettingsCore::GetValue(text,row.key,&value) && value != row.defaultValue) {
        changedValues += changedValues.empty() ? " " : ", ";
        changedValues += std::string(row.key) + "=" + value;
      }
    };
    for (int setting = 0; setting < entry.settingCount; setting++) noteChanged(entry.settings[setting]);
    for (int group = 0; group < entry.groupCount; group++) {
      if (!ModSettingsCore::GroupActive(mod,group,&text)) {
        groupsOff += groupsOff.empty() ? "" : " ";
        groupsOff += entry.groups[group].id;
        continue;
      }
      for (int setting = 0; setting < entry.groups[group].settingCount; setting++) noteChanged(entry.groups[group].settings[setting]);
    }
    if (!groupsOff.empty()) line += " (Gruppen aus: " + groupsOff + ")";
  }
  if (!g_AiModsMainActive) line += " - ohne Hauptmod laeuft alles wie Open Thandor 1.0.8";
  Thandor_Log("%s",line.c_str());
  if (!changedValues.empty()) Thandor_Log("Mods: geaenderte Werte:%s",changedValues.c_str());
}

/* diplomatie.ini "verbuendete_helfen": the units a faction has sent to an ally (AiImproved_HandleAllyHelpUnit) */
static constexpr uint32_t AI_IMPROVED_HELPERS_MAX = 10;
struct AiImprovedHelper {
  uint32_t slotPlusOne; /* 0: free */
  uint32_t seenTick;
  uint32_t orderTick;   /* its last drive order */
  uint32_t orders;      /* drive orders for this place: given up after some */
  uint32_t wantedTick;  /* when the ally last needed it */
  Q12 x;                /* where to */
  Q12 y;
};
static AiImprovedHelper g_AiImprovedHelpers[8][AI_IMPROVED_HELPERS_MAX];

/* levels 8 and up: the units that hold the deposits (AiImproved_HandleGarrisonUnit) */
static constexpr uint32_t AI_IMPROVED_GARRISON_MAX = 96;
static constexpr uint32_t AI_IMPROVED_GARRISON_POSTS = 24;
static constexpr uint32_t AI_IMPROVED_GARRISON_FAILED = 8;
struct AiImprovedGarrisonUnit {
  uint32_t slotPlusOne; /* 0: free */
  uint32_t seenTick;
  uint32_t orderTick;   /* its last drive order */
  uint32_t orders;      /* drive orders since it last stood at the post */
  Q12 x;                /* the deposit */
  Q12 y;
};
struct AiImprovedGarrisonPost {
  Q12 x;
  Q12 y;
  bool own; /* a mine or pump of the faction, else a free deposit */
};
struct AiImprovedGarrison {
  AiImprovedGarrisonUnit units[AI_IMPROVED_GARRISON_MAX];
  AiImprovedGarrisonPost posts[AI_IMPROVED_GARRISON_POSTS];
  uint32_t postCount;
  uint32_t postTick;    /* when the posts were last looked up */
  AiImprovedGarrisonPost failed[AI_IMPROVED_GARRISON_FAILED]; /* out of reach */
  uint32_t failedTick[AI_IMPROVED_GARRISON_FAILED];
  uint32_t failedNext;
};
static AiImprovedGarrison g_AiImprovedGarrisons[8];

static bool g_AiImprovedStartResearchGiven = false; /* AiImproved_GiveStartResearch ran in this session */

struct AiImprovedRetryMemory {
  Q12 x;
  Q12 y;
  uint32_t tick;  /* of the last repeated plan */
  uint32_t count; /* plans at this place, at most 3; 0: none */
};
static AiImprovedRetryMemory s_AiImprovedRetries[ARMY_RUNTIME_SLOT_COUNT];

static int s_FrontendBehaviourOverrides[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
static int s_ResolvedFactionBehaviour[8] = {-1,-1,-1,-1,-1,-1,-1,-1};

void AiImproved_OnSessionStart(bool loadedFromSave)
{
  g_AiImprovedStartResearchGiven = false;
  for (int i = 0; i < 8; i++) s_ResolvedFactionBehaviour[i] = -1;
  memset(s_AiImprovedRetries,0,sizeof s_AiImprovedRetries);
  /* the entity lists of the last planning pass belong to the previous session's pools */
  AiPlanning_ClearFactionWorkspaces();
  AiImproved_LoadSettings();
  g_AiImprovedMapRevealed = AiImproved_Settings().mapRevealed;
  TimeLapse_OnSessionStart();
  /* v17: the sites of the new level (ki-plaetze/<level>.txt) are read with the first planning pass */
  AiMapSites_OnSessionStart();
  AiBaseReach_OnSessionStart();
  Diplomacy_OnSessionStart();
  memset(g_AiImprovedHelpers,0,sizeof g_AiImprovedHelpers);
  memset(g_AiImprovedGarrisons,0,sizeof g_AiImprovedGarrisons);
  /* before the first line about the grace period: a timed mission has none */
  AiImproved_ResetSessionDisplayState();
  /* the knowledge data's values: original on level 0 and in a network game, else ki-werte.ini */
  g_AiImprovedKnowledgeApplied = AiImproved_ApplyKnowledgeValues();
  memset(g_AiImprovedUnitMemory,0,sizeof g_AiImprovedUnitMemory);
  memset(g_AiImprovedFactionMemory,0,sizeof g_AiImprovedFactionMemory);
  AiImproved_ResetLandMemory();
  g_AiImprovedQueuedOrderCount = 0;
  g_AiImprovedWeightsLogged = false;
  g_AiImprovedArmorLogged = false;
  g_AiImprovedForeignCount = 0;
  g_AiImprovedForeignValid = false;
  g_AiImprovedOwnStructureCount = 0;
  g_AiImprovedHumanStructureCount = 0;
  g_AiImprovedHumanStructuresValid = false;
  memset(g_AiImprovedMarchMemory,0,sizeof g_AiImprovedMarchMemory);
  if (!AiImproved_SinglePlayer()) {
    Thandor_Log("KI: Netzwerkspiel, Original-KI ohne Reparaturen und Schonfrist");
    return;
  }
  const AiImprovedSettings &settings = AiImproved_Settings();
  Thandor_Log("KI-Patch %s",AI_IMPROVED_VERSION_STRING);
  AiMods_LogActive();
  Thandor_Log("KI: Stufe %d (%s), Reparaturen %s, Schonfrist %d Minuten, Protokoll %s, Ausweichen %s, Aufstellung %s, "
              "Aufzeichnung %s, Wellen %s, dicht bauen %s, Zusammenschluss %s, Forschung teilen %s%s",
              settings.level,g_AiImprovedLevelParameters[settings.level].name,settings.repairs ? "an" : "aus",
              AiImproved_GraceMinutes(),settings.log ? "an" : "aus",AiImproved_EvasionActive() ? "an" : "aus",
              AiImproved_FormationActive() ? "an" : "aus",AiImproved_RecordActive() ? "an" : "aus",
              settings.waves ? "an" : "aus",settings.tightBuilding ? "an" : "aus",
              settings.factionMerge ? "an" : "aus",settings.shareResearch ? "an" : "aus",
              settings.spectate ? (settings.spectateSeesAll ? ", Zuschauen an (KI spielt alle Parteien, du siehst alles, "
                                                               "was eine Partei sieht)" :
                                                               ", Zuschauen an (KI spielt alle Parteien)") : "");
  if (!OtFeature_Active(OT_FEATURE_IMPROVED_AI)) {
    Thandor_Log("KI: Original Thandor an: Stufe 0 und keine Zusaetze der ki.ini (sie bleibt unveraendert)");
  }
  if (!AiImproved_AnyActive()) {
    /* the original AI: the faction image stays untouched */
    return;
  }
  AiImprovedPersistentState *state = AiImproved_RawState();
  if (!loadedFromSave) {
    state->magic = AI_IMPROVED_STATE_MAGIC;
    state->elapsedTicks = 0;
    state->graceEndedMask = 0;
    state->graceNoticeMask = 0;
  }
  else if (state->magic != AI_IMPROVED_STATE_MAGIC) {
    /* A game saved without the improved AI (the original game, or this one with the original AI): its AI clock
       starts at the game's own step counter, which runs one step per tick at normal speed, so the grace period
       counts from the start of the mission as in a new game. (Before, such a save had no grace period at all,
       and the player's saves from the start of a mission were attacked at once.) A save made with a faster
       game speed gets a little more grace than it should, never less. */
    state->magic = AI_IMPROVED_STATE_MAGIC;
    state->elapsedTicks = g_GameFactionRuntimeImage.tail.simulationTick;
    state->graceEndedMask = 0;
    state->graceNoticeMask = 0;
    Thandor_Log("KI: Spielstand ohne KI-Zustand, Spielzeit nach dem Spielstand %u:%02u, Schonfrist zaehlt ab Missionsbeginn",
                state->elapsedTicks / AI_IMPROVED_TICKS_PER_SECOND / 60,
                state->elapsedTicks / AI_IMPROVED_TICKS_PER_SECOND % 60);
  }
}


static bool AiImproved_LighterThan(const ArmyRuntimeSlot *a,const ArmyRuntimeSlot *b)
{
  const ModelDefinition *da = AiImproved_RootDefinition(a);
  const ModelDefinition *db = AiImproved_RootDefinition(b);
  if (da == nullptr || db == nullptr) {
    return da != nullptr;
  }
  if (da->movementSpeed != db->movementSpeed) {
    return da->movementSpeed > db->movementSpeed;
  }
  return da->maximumHealth < db->maximumHealth;
}

void AiImproved_SortGroupLightFirst(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount)
{
  /* insertion sort, stable: units of the same kind keep the order the original collected them in */
  for (uint32_t i = 1; i < collectedCount; i++) {
    ArmyRuntimeSlot *unit = collectedArmies[i];
    uint32_t j = i;
    while (j > 0 && AiImproved_LighterThan(unit,collectedArmies[j - 1])) {
      collectedArmies[j] = collectedArmies[j - 1];
      j--;
    }
    collectedArmies[j] = unit;
  }
}

uint32_t AiImproved_AttackWaveSize(uint32_t groupSize)
{
  uint32_t size = (groupSize + AI_IMPROVED_ATTACK_WAVE_COUNT - 1) / AI_IMPROVED_ATTACK_WAVE_COUNT;
  return size < AI_IMPROVED_ATTACK_WAVE_SIZE ? AI_IMPROVED_ATTACK_WAVE_SIZE : size;
}

uint32_t AiImproved_AttackWaveDelay(uint32_t orderIndex,uint32_t groupSize)
{
  /* ki.ini "wellen = aus" (or OPEN_THANDOR_AI_WAVES=0) sends the whole group at once as before */
  if (!AiImproved_Settings().waves) {
    return 0;
  }
  const uint32_t agg = AiImproved_AggressionPercent();
  uint32_t waveTicks = (AI_IMPROVED_ATTACK_WAVE_TICKS * 100u + agg / 2u) / agg;
  if (waveTicks < 20u) {
    waveTicks = 20u;
  }
  return orderIndex / AiImproved_AttackWaveSize(groupSize) * waveTicks;
}

bool AiImproved_QueueGroupOrder(ArmyRuntimeSlot *armyRuntime,GameEntityRuntime *targetRuntime,
                                ModelRuntimeSlot *targetModelRuntime,uint32_t delayTicks)
{
  if (armyRuntime == nullptr || targetRuntime == nullptr || targetModelRuntime == nullptr ||
      g_AiImprovedQueuedOrderCount >= AI_IMPROVED_QUEUED_ORDER_CAPACITY) {
    return false;
  }
  AiImprovedQueuedOrder &order = g_AiImprovedQueuedOrders[g_AiImprovedQueuedOrderCount++];
  memset(&order,0,sizeof order);
  order.army = armyRuntime;
  order.armyModel = (armyRuntime->modelRuntimeOrSavedOffset).modelRuntime;
  order.target = targetRuntime;
  order.targetModel = targetModelRuntime;
  order.releaseTick = AiImproved_GameTicks() + delayTicks;
  return true;
}

bool AiImproved_QueueGroupOrderVia(ArmyRuntimeSlot *armyRuntime,GameEntityRuntime *targetRuntime,
                                   ModelRuntimeSlot *targetModelRuntime,uint32_t delayTicks,const AiMapRouteVia *via)
{
  if (via == nullptr || via->count < 1 ||
      !AiImproved_QueueGroupOrder(armyRuntime,targetRuntime,targetModelRuntime,delayTicks)) {
    return false;
  }
  AiImprovedQueuedOrder &order = g_AiImprovedQueuedOrders[g_AiImprovedQueuedOrderCount - 1];
  order.viaCount = via->count > 2 ? 2 : via->count;
  for (int i = 0; i < order.viaCount; i++) {
    order.viaX[i] = via->x[i];
    order.viaY[i] = via->y[i];
  }
  return true;
}

static bool AiImproved_FactionHasQueuedWaves(int factionIndex)
{
  for (int i = 0; i < g_AiImprovedQueuedOrderCount; i++) {
    const ArmyRuntimeSlot *a = g_AiImprovedQueuedOrders[i].army;
    if (a != nullptr && a->modelNodeRuntime != nullptr && (int)a->factionIndex == factionIndex) {
      return true;
    }
  }
  return false;
}

uint32_t AiImproved_AggressionPercent()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn() || !g_AiModsMainActive) {
    return 100u;
  }
  int pct = AiImproved_Settings().aggressionPercent;
  if (pct < 50) pct = 50;
  if (pct > 200) pct = 200;
  return (uint32_t)pct;
}

uint32_t AiImproved_PlayerExtractionPercent()
{
  if (!AiImproved_SinglePlayer() || OriginalMode_IsOn() || !g_AiModsMainActive) {
    return 100u;
  }
  int pct = AiImproved_Settings().playerExtractionPercent;
  if (pct < 50) pct = 50;
  if (pct > 250) pct = 250;
  return (uint32_t)pct;
}

void AiImproved_SetBriefingAggressionPercent(int percent, bool persist)
{
  if (percent < 50) percent = 50;
  if (percent > 200) percent = 200;
  AiImproved_Settings();
  g_AiImprovedSettings.aggressionPercent = percent;
  if (persist) {
    char buf[16];
    snprintf(buf, sizeof buf, "%d", percent);
    AiImproved_IniSetValue("ki_aggressivitaet", buf);
  }
}

void AiImproved_SetBriefingPlayerExtractionPercent(int percent, bool persist)
{
  if (percent < 50) percent = 50;
  if (percent > 250) percent = 250;
  AiImproved_Settings();
  g_AiImprovedSettings.playerExtractionPercent = percent;
  if (persist) {
    char buf[16];
    snprintf(buf, sizeof buf, "%d", percent);
    AiImproved_IniSetValue("spieler_foerderung", buf);
  }
}

uint32_t AiImproved_AttackPauseTicks()
{
  if (!AiImproved_IsActive() || !AiImproved_Settings().attackPause) {
    return 0;
  }
  const uint32_t lvl = AiImproved_Level();
  if (lvl < 1 || lvl > AI_IMPROVED_LEVEL_MAXIMUM) {
    return 0;
  }
  const uint32_t baseTicks = AiImproved_Settings().attackPauseSeconds[lvl] * AI_IMPROVED_TICKS_PER_SECOND;
  const uint32_t agg = AiImproved_AggressionPercent();
  return (baseTicks * 100u + agg / 2u) / agg;
}

static const char *AiImproved_BehaviourLogName(AiBehaviour behaviour)
{
  static const char *const kNames[AI_BEHAVIOUR_COUNT] = {
      "Ausgewogen","Versorgungsjaeger","Festungsbauer","Blitzkrieg","Wirtschaft/Tech",
      "Himmelsherr","Belagerer","Panzer-Spez.","Walker-Spez.","Gleiter-Spez.","Zufall"};
  const int idx = (int)behaviour;
  return (idx >= 0 && idx < AI_BEHAVIOUR_COUNT) ? kNames[idx] : "Ausgewogen";
}

AiBehaviour AiImproved_ConfiguredBehaviourForColor(int colorIndex)
{
  if (colorIndex < 1 || colorIndex > 8) {
    return AI_BEHAVIOUR_BALANCED;
  }
  return AiImproved_Settings().behaviourByColor[colorIndex - 1];
}

void AiImproved_ClearFrontendBehaviours()
{
  for (int i = 0; i < 8; i++) {
    s_FrontendBehaviourOverrides[i] = -1;
  }
}

void AiImproved_SetFrontendBehaviour(int factionSlot, AiBehaviour behaviour)
{
  if (factionSlot < 0) {
    AiImproved_ClearFrontendBehaviours();
    return;
  }
  if (factionSlot < 1 || factionSlot > 7) {
    return;
  }
  int b = (int)behaviour;
  if (b < 0 || b >= AI_BEHAVIOUR_COUNT) {
    b = AI_BEHAVIOUR_BALANCED;
  }
  s_FrontendBehaviourOverrides[factionSlot] = b;
}

AiBehaviour AiImproved_GetFrontendBehaviour(int factionSlot, int colorIndex)
{
  if (factionSlot >= 1 && factionSlot <= 7 && s_FrontendBehaviourOverrides[factionSlot] >= 0) {
    return (AiBehaviour)s_FrontendBehaviourOverrides[factionSlot];
  }
  return AiImproved_ConfiguredBehaviourForColor(colorIndex);
}

AiBehaviour AiImproved_FactionBehaviour(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < 2 || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex)) {
    return AI_BEHAVIOUR_BALANCED;
  }
  if (s_ResolvedFactionBehaviour[factionIndex] >= 0) {
    return (AiBehaviour)s_ResolvedFactionBehaviour[factionIndex];
  }
  const int colorIndex = (int)g_GameFactionRuntimeImage.records[factionIndex].colorIndex;
  AiBehaviour chosen = AiImproved_GetFrontendBehaviour((int)factionIndex, colorIndex);
  const bool wasRandom = (chosen == AI_BEHAVIOUR_RANDOM);
  if (wasRandom) {
    const uint32_t seed = AiImproved_WallSeed();
    const uint32_t pick = (seed * 31u + (uint32_t)factionIndex * 17u + (uint32_t)colorIndex * 7u) %
                          (uint32_t)AI_BEHAVIOUR_RANDOM;
    chosen = (AiBehaviour)pick;
  }
  s_ResolvedFactionBehaviour[factionIndex] = (int)chosen;
  AiImproved_Log("Partei %d (Farbe %d): KI-Verhalten %s%s", (int)factionIndex, colorIndex,
                 AiImproved_BehaviourLogName(chosen), wasRandom ? " (aus Zufall gewaehlt)" : "");
  return chosen;
}

static bool AiImproved_IsSupplyOrHqAsset(uint32_t assetId)
{
  return assetId == ARM_0300_BUILDING_MDL0301 || assetId == ARM_0392_BUILDING_MDL0309 ||
         assetId == ARM_0310_BUILDING_MDL0305 || assetId == ARM_0330_BUILDING_MDL0303 ||
         assetId == ARM_0331_BUILDING_MDL0308 || assetId == ARM_0332_BUILDING_MDL0302 ||
         assetId == ARM_0333_BUILDING_MDL0307;
}

static bool AiImproved_IsSiegeUnitAsset(uint32_t assetId)
{
  return assetId == ARM_0012_UNIT_MDL0101 || assetId == ARM_0060_UNIT_MDL0111 ||
         assetId == ARM_0101_UNIT_MDL0113 || assetId == ARM_0103_UNIT_MDL0113 ||
         assetId == ARM_0220_UNIT_MDL0133 || assetId == ARM_0223_UNIT_MDL0133 ||
         assetId == ARM_0260_UNIT_MDL0152 || assetId == ARM_0280_UNIT_MDL0151 ||
         assetId == ARM_0283_UNIT_MDL0151;
}

static bool AiImproved_IsHeavyCombatUnitAsset(uint32_t assetId)
{
  return (assetId >= ARM_0080_UNIT_MDL0112 && assetId <= ARM_0087_UNIT_MDL0112) ||
         (assetId >= ARM_0100_UNIT_MDL0113 && assetId <= ARM_0103_UNIT_MDL0113) ||
         (assetId >= ARM_0150_UNIT_MDL0122 && assetId <= ARM_0156_UNIT_MDL0122) ||
         (assetId >= ARM_0200_UNIT_MDL0131 && assetId <= ARM_0206_UNIT_MDL0131) ||
         (assetId >= ARM_0220_UNIT_MDL0133 && assetId <= ARM_0223_UNIT_MDL0133) ||
         (assetId >= ARM_0280_UNIT_MDL0151 && assetId <= ARM_0283_UNIT_MDL0151);
}

bool AiImproved_AssetAllowedForLevel(uint32_t assetId)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < 8) {
    return true;
  }
  /* Always allow pioneer, repair units, radar units, non-turret buildings, heavy/AA turrets, radar tower, laser coil. */
  if (assetId == ARM_0050_UNIT_MDL0103 || assetId == ARM_0038_UNIT_MDL0102 || assetId == ARM_0088_UNIT_MDL0112 ||
      assetId == ARM_0139_UNIT_MDL0121 || assetId == ARM_0207_UNIT_MDL0131 || assetId == ARM_0274_UNIT_MDL0152 ||
      assetId == ARM_0104_UNIT_MDL0113 || assetId == ARM_0284_UNIT_MDL0151 ||
      assetId == ARM_0340_BUILDING_MDL0314 || assetId == ARM_0345_BUILDING_MDL0315 ||
      assetId == ARM_0362_BUILDING_MDL0314 || assetId == ARM_0366_BUILDING_MDL0314 ||
      (assetId >= ARM_0350_BUILDING_MDL0322 && assetId <= ARM_0352_BUILDING_MDL0322)) {
    return true;
  }
  const int level = AiImproved_Level();
  /* Turrets: level 8 drops light turrets (370..377); levels 9 & 10 keep only heavy (350..352) + AA (362, 366). */
  if (assetId >= ARM_0370_BUILDING_MDL0312 && assetId <= ARM_0377_BUILDING_MDL0312) {
    return false;
  }
  if (level >= AI_IMPROVED_LEVEL_APOCALYPSE &&
      assetId >= ARM_0360_BUILDING_MDL0314 && assetId <= ARM_0366_BUILDING_MDL0314) {
    return false; /* 362 & 366 already allowed above */
  }
  if (assetId >= ARM_0300_BUILDING_MDL0301) {
    return true;
  }
  /* Level 8: drop lightest starter units (Wiesel, Moskito, Kraehe, Delfin). */
  if ((assetId >= ARM_0001_UNIT_MDL0100 && assetId <= ARM_0003_UNIT_MDL0100) ||
      (assetId >= ARM_0170_UNIT_MDL0130 && assetId <= ARM_0172_UNIT_MDL0130) ||
      assetId == ARM_0240_UNIT_MDL0143 ||
      (assetId >= ARM_0250_UNIT_MDL0150 && assetId <= ARM_0252_UNIT_MDL0150)) {
    return false;
  }
  /* Level 9 & 10: drop Tier-1 chassis (Dingo, Dachs, Emu, Libelle). */
  if (level >= AI_IMPROVED_LEVEL_APOCALYPSE) {
    if ((assetId >= ARM_0010_UNIT_MDL0101 && assetId <= ARM_0019_UNIT_MDL0101) ||
        (assetId >= ARM_0060_UNIT_MDL0111 && assetId <= ARM_0067_UNIT_MDL0111) ||
        (assetId >= ARM_0110_UNIT_MDL0120 && assetId <= ARM_0117_UNIT_MDL0120) ||
        (assetId >= ARM_0180_UNIT_MDL0132 && assetId <= ARM_0188_UNIT_MDL0132)) {
      return false;
    }
  }
  /* Level 10: also drop medium Wolf & Orang, leaving top-tier Panther/Goliath/Gorilla/Hornisse/Adler/Orkan/Taifun. */
  if (level >= AI_IMPROVED_LEVEL_TWILIGHT) {
    if ((assetId >= ARM_0030_UNIT_MDL0102 && assetId <= ARM_0039_UNIT_MDL0102) ||
        (assetId >= ARM_0130_UNIT_MDL0121 && assetId <= ARM_0141_UNIT_MDL0121)) {
      return false; /* repair variants 38 & 139 already allowed above */
    }
  }
  return true;
}

int AiImproved_BehaviourUnitScorePercent(FactionRuntimeIndex factionIndex, uint32_t assetId, int chassisClass)
{
  const AiBehaviour behaviour = AiImproved_FactionBehaviour(factionIndex);
  const bool isTurret = assetId >= ARM_0340_BUILDING_MDL0314 && assetId < ARM_0380_BUILDING_MDL0329;
  const bool isAircraft = (assetId >= ARM_0240_UNIT_MDL0143 && assetId < ARM_0250_UNIT_MDL0150) || chassisClass == 5;
  switch (behaviour) {
  case AI_BEHAVIOUR_SUPPLY_HUNTER:
    if (isAircraft) return 130;
    if (chassisClass == 4) return 140;
    if (chassisClass == 1) return 130;
    if (assetId >= ARM_0080_UNIT_MDL0112 && assetId <= ARM_0087_UNIT_MDL0112) return 120;
    if (AiImproved_IsSiegeUnitAsset(assetId)) return 80;
    return 100;
  case AI_BEHAVIOUR_FORTRESS:
    if (isTurret) return 160;
    if (AiImproved_IsSiegeUnitAsset(assetId) || AiImproved_IsHeavyCombatUnitAsset(assetId)) return 125;
    if (chassisClass == 1) return 75;
    return 100;
  case AI_BEHAVIOUR_BLITZKRIEG:
    if (isTurret) return 70;
    if (chassisClass == 1 || chassisClass == 4) return 145;
    if (assetId >= ARM_0080_UNIT_MDL0112 && assetId <= ARM_0087_UNIT_MDL0112) return 135;
    if (AiImproved_IsSiegeUnitAsset(assetId)) return 70;
    return 100;
  case AI_BEHAVIOUR_ECONOMY_TECH:
    if (AiImproved_IsHeavyCombatUnitAsset(assetId)) return 145;
    if (chassisClass == 1) return 75;
    return 100;
  case AI_BEHAVIOUR_AIR_LORD:
    if (isAircraft) return 200;
    if (assetId == ARM_0362_BUILDING_MDL0314 || assetId == ARM_0366_BUILDING_MDL0314 ||
        assetId == ARM_0030_UNIT_MDL0102 || assetId == ARM_0080_UNIT_MDL0112 ||
        assetId == ARM_0153_UNIT_MDL0122 || assetId == ARM_0206_UNIT_MDL0131) return 120;
    return isTurret ? 100 : 85;
  case AI_BEHAVIOUR_SIEGE:
    if (AiImproved_IsSiegeUnitAsset(assetId)) return 220;
    if (AiImproved_IsHeavyCombatUnitAsset(assetId)) return 120;
    if (chassisClass == 1) return 75;
    return 100;
  case AI_BEHAVIOUR_TANK_SPEC:
    if (chassisClass == 2) return 220;
    if (chassisClass == 1 || chassisClass == 3 || chassisClass == 4) return 55;
    return 100;
  case AI_BEHAVIOUR_WALKER_SPEC:
    if (chassisClass == 3) return 220;
    if (chassisClass == 1 || chassisClass == 2 || chassisClass == 4) return 55;
    return 100;
  case AI_BEHAVIOUR_GLIDER_SPEC:
    if (chassisClass == 4) return 220;
    if (chassisClass == 1 || chassisClass == 2 || chassisClass == 3) return 55;
    return 100;
  default:
    return 100;
  }
}

uint32_t AiImproved_StorageTargetCount(bool tritium)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < 2) {
    return 0;
  }
  const uint32_t extractors = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(
      tritium ? ARM_0332_BUILDING_MDL0302 : ARM_0330_BUILDING_MDL0303);
  uint32_t target = (uint32_t)AiImproved_Level() * extractors;
  if (target > 20u) {
    target = 20u;
  }
  return target;
}

uint32_t AiImproved_AttackPauseTicksForFaction(FactionRuntimeIndex factionIndex)
{
  const uint32_t base = AiImproved_AttackPauseTicks();
  if (base == 0) {
    return 0;
  }
  uint32_t pct = 100u;
  switch (AiImproved_FactionBehaviour(factionIndex)) {
  case AI_BEHAVIOUR_BLITZKRIEG:    pct = 50u; break;
  case AI_BEHAVIOUR_SUPPLY_HUNTER: pct = 75u; break;
  case AI_BEHAVIOUR_AIR_LORD:      pct = 85u; break;
  case AI_BEHAVIOUR_SIEGE:         pct = 120u; break;
  case AI_BEHAVIOUR_ECONOMY_TECH:  pct = 135u; break;
  case AI_BEHAVIOUR_FORTRESS:      pct = 150u; break;
  default:                         pct = 100u; break;
  }
  return (base * pct + 50u) / 100u;
}

bool AiImproved_BehaviourEarlyAirport(FactionRuntimeIndex factionIndex)
{
  return AiImproved_FactionBehaviour(factionIndex) == AI_BEHAVIOUR_AIR_LORD;
}

bool AiImproved_GroupAttackPaused(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  /* Never overlap a new attack while waves of the previous sequence are still departing. */
  if (AiImproved_FactionHasQueuedWaves((int)factionIndex)) {
    return true;
  }
  if (!AiImproved_Settings().attackPause) {
    return false;
  }
  const AiImprovedFactionMemory &memory = g_AiImprovedFactionMemory[factionIndex];
  if (memory.nextGroupAttackTick == 0) {
    return false;
  }
  return AiImproved_TicksSince(memory.nextGroupAttackTick,AiImproved_GameTicks()) > 0;
}

/* The held orders whose wave is due: the same order the group's first wave got (combat.cpp, send_group). */
static void AiImproved_ReleaseQueuedOrders()
{
  uint32_t now = AiImproved_GameTicks();
  int index = 0;
  while (index < g_AiImprovedQueuedOrderCount) {
    AiImprovedQueuedOrder order = g_AiImprovedQueuedOrders[index];
    if ((int32_t)(now - order.releaseTick) < 0) {
      index++;
      continue;
    }
    ArmyRuntimeSlot *army = order.army;
    const int orderFaction = (army != nullptr) ? (int)army->factionIndex : 0;
    ArmyRuntimeSlot *targetArmy = reinterpret_cast<ArmyRuntimeSlot *>(order.target); /* the target entity is its army slot */
    /* the unit still alive, the same one, still in this group with this target */
    const bool unitValid = army->modelNodeRuntime != nullptr &&
                           (army->modelRuntimeOrSavedOffset).modelRuntime == order.armyModel &&
                           Any(army->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) &&
                           army->assignedTargetArmyRuntime == Thandor_PointerToU32(order.target);
    /* the target still alive */
    const bool targetValid = targetArmy->modelNodeRuntime != nullptr &&
                             (targetArmy->modelRuntimeOrSavedOffset).modelRuntime == order.targetModel &&
                             order.targetModel->health != 0;
    if (unitValid && targetValid && order.viaCount > 0) {
      /* v17n, split routes: first through the points of the other route */
      if (!order.viaStarted) {
        army->movementStateFlags = army->movementStateFlags & ~ARMY_MOVEMENT_ROUTED;
        reinterpret_cast<ArmyMovementRuntime *>(army)->retryCountdown = 0; /* the army slot as its movement view, as in units.cpp */
        ArmyRuntime_StartRoutedMoveCommand(order.viaY[0],order.viaX[0],reinterpret_cast<ArmyMovementRuntime *>(army));
        if (order.viaCount > 1) {
          ArmyRuntime_AppendWaypointOrStartMove(order.viaY[1],order.viaX[1],
                                                reinterpret_cast<ArmyMovementRuntime *>(army));
        }
        /* no own target choice on the way (it would turn the unit to the group's target at once) */
        army->commandModeFlags = army->commandModeFlags | ARMY_COMMAND_MODE_INTERRUPTED;
        army->commandGeneration = AI_IMPROVED_VIA_BUDGET_TICKS;
        AiImproved_RestartMovementClock(army);
        g_AiImprovedQueuedOrders[index].viaStarted = true;
        g_AiImprovedQueuedOrders[index].viaStartTick = now;
        index++;
        continue;
      }
      Q12 x;
      Q12 y;
      const int last = order.viaCount - 1;
      const bool reached = AiImproved_ArmyPosition(army,&x,&y) &&
                           AiImproved_ManhattanQ12(x,y,order.viaX[last],order.viaY[last]) <= AI_IMPROVED_VIA_REACHED_Q12;
      const bool stopped = !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
      const bool late = AiImproved_TicksSince(now,order.viaStartTick) >= (int32_t)AI_IMPROVED_VIA_BUDGET_TICKS;
      const AiImprovedUnitMemory *memory = &g_AiImprovedUnitMemory[AiImproved_SlotIndex(army)];
      const bool underFire = memory->valid && memory->attackerSlotPlusOne != 0 &&
                             AiImproved_TicksSince(memory->attackerUntilTick,now) > 0;
      if (!reached && !stopped && !late && !underFire) {
        index++;
        continue;
      }
    }
    g_AiImprovedQueuedOrders[index] = g_AiImprovedQueuedOrders[--g_AiImprovedQueuedOrderCount];
    if (orderFaction >= 1 && orderFaction <= 7 && !AiImproved_FactionHasQueuedWaves(orderFaction)) {
      /* All waves of this faction's sequence have now launched: start the per-level & behaviour post-wave pause now. */
      const uint32_t pauseTicks = AiImproved_AttackPauseTicksForFaction(orderFaction);
      AiImprovedFactionMemory &mem = g_AiImprovedFactionMemory[orderFaction];
      mem.attackSequenceEndTick = now;
      if (pauseTicks != 0) {
        const uint32_t candidateNext = now + pauseTicks;
        if (mem.nextGroupAttackTick == 0 || AiImproved_TicksSince(candidateNext,mem.nextGroupAttackTick) > 0) {
          mem.nextGroupAttackTick = candidateNext;
        }
      }
    }
    if (!unitValid || !targetValid) {
      continue;
    }
    army->movementStateFlags = army->movementStateFlags & ~ARMY_MOVEMENT_ROUTED;
    reinterpret_cast<ArmyMovementRuntime *>(army)->retryCountdown = 0; /* the army slot as its movement view, as in units.cpp */
    ArmyRuntime_ResolveCommandTargetAndRoute(order.target,army);
    army->movementStateFlags = army->movementStateFlags & ~ARMY_MOVEMENT_ROUTED;
    AiImproved_RestartMovementClock(army);
  }
}

/* The grace period's countdown in the message line (AiImproved_GraceMinutesLeft). */
static void AiImproved_ShowGraceCountdown();
/* Path log: units with a move order that have stopped (ki.ini "wege_protokoll"). */
static void AiImproved_LogStuckUnits();
/* Does the mission run a countdown of its own? (once a second) */
static void AiImproved_UpdateMissionCountdown();

static bool AiImproved_OnPlayerSide(int factionIndex);

/* Levels 8 and 9: the AI factions start with research done - level 8 everything up to stage I, level 9 everything
   (then no laboratory is ever needed). At the first step of a session, also of a loaded one; a faction on the
   player's side is left out, it would hand everything on to the player ("forschung_teilen"). */
static void AiImproved_GiveStartResearch()
{
  static const TechnologyRecord emptyRecord = {};
  if (AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL || g_TechnologyAsset == nullptr) {
    return;
  }
  const bool everything = AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE;
  /* no announcements ("zuschauen": the local faction is an AI faction, too) */
  const bool waiting = Any(g_UiCommandRuntimeFlags & UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS);
  g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags | UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  for (int faction = 1; faction <= 7; faction++) {
    if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[faction] != FACTION_RUNTIME_LIFECYCLE_ACTIVE ||
        !AiImproved_IsAiFaction(faction) ||
        (AiImproved_OnPlayerSide(faction) && !AiImproved_ComputerPlaysLocalFaction())) {
      continue;
    }
    uint32_t given = 0;
    uint32_t left = 0;
    for (uint32_t technologyId = 0; technologyId < TECHNOLOGY_RECORD_COUNT; technologyId++) {
      if (memcmp(&g_TechnologyAsset->records[technologyId],&emptyRecord,sizeof emptyRecord) == 0 ||
          !Technology_IsUnlockedForFaction((PckTechnologyIdCatalog)technologyId,(FactionRuntimeIndex)faction)) {
        continue; /* inverted: true while still locked */
      }
      if (!everything) {
        /* stage II of model n is the definition 2000 + n */
        const ModelDefinitionRecordPrefix *stage = ModelDefinitionRegistry_FindByRuntimeClassId(technologyId);
        if (stage != nullptr && (uint32_t)stage->definitionId >= 2000) {
          left++;
          continue;
        }
      }
      Technology_UnlockForFaction(0,0,technologyId,(FactionRuntimeIndex)faction);
      given++;
    }
    AiImproved_Log("Partei %d: startet mit %u Forschungen (%u bleiben zu erforschen)",faction,given,left);
  }
  if (!waiting) {
    g_UiCommandRuntimeFlags = g_UiCommandRuntimeFlags & ~UI_COMMAND_RUNTIME_FLAG_WAITING_FOR_PLAYERS;
  }
}

void AiImproved_OnSimulationStep(uint32_t stepTicks)
{
  if (!AiImproved_AnyActive()) {
    return;
  }
  if (!g_AiImprovedStartResearchGiven) {
    g_AiImprovedStartResearchGiven = true;
    AiImproved_GiveStartResearch();
  }
  AiImproved_State()->elapsedTicks += stepTicks;
  if (g_AiImprovedQueuedOrderCount != 0) {
    AiImproved_ReleaseQueuedOrders();
  }
  AiImproved_UpdateMissionCountdown();
  AiImproved_ShowGraceCountdown();
  AiImproved_LogStuckUnits();
}

static void AiImproved_NoteMainFactoryUnit(ArmyRuntimeSlot *armyRuntime);

void AiImproved_OnArmyCreated(ArmyRuntimeSlot *armyRuntime)
{
  int index = AiImproved_SlotIndex(armyRuntime);
  if (index >= 0) {
    memset(&g_AiImprovedUnitMemory[index],0,sizeof g_AiImprovedUnitMemory[index]);
    AiImproved_ForgetFactionTarget(index);
    /* valid at once: the first use of an entry that is not clears it, so until 29.12.2026 no unit ever knew that it
       was new and none drove to a gathering place */
    g_AiImprovedUnitMemory[index].valid = 1;
    /* units of the map's start are not new */
    g_AiImprovedUnitMemory[index].rallyDue = AiImproved_GameTicks() != 0 ? 1u : 0u;
  }
  AiImproved_NoteMainFactoryUnit(armyRuntime);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Grace period                                                                                                 */

bool AiImproved_GraceActive(int factionIndex)
{
  int minutes = AiImproved_GraceMinutes();
  if (minutes <= 0 || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  AiImprovedPersistentState *state = AiImproved_State();
  uint32_t factionBit = 1u << factionIndex;
  if ((state->graceEndedMask & factionBit) != 0) {
    return false;
  }
  if (state->elapsedTicks >= (uint32_t)minutes * 60u * AI_IMPROVED_TICKS_PER_SECOND) {
    if ((state->graceNoticeMask & factionBit) == 0) {
      state->graceNoticeMask |= factionBit;
      AiImproved_Log("Partei %d: Schonfrist nach %d Minuten abgelaufen",factionIndex,minutes);
    }
    return false;
  }
  return true;
}

static void AiImproved_EndGrace(int factionIndex,const char *reason)
{
  AiImprovedPersistentState *state = AiImproved_State();
  uint32_t factionBit = 1u << factionIndex;
  state->graceEndedMask |= factionBit;
  state->graceNoticeMask |= factionBit;
  AiImproved_Log("Partei %d: Schonfrist beendet (%s)",factionIndex,reason);
}

/* Relation state of one faction toward another (nibble of the packed states). */
static uint32_t AiImproved_RelationState(int fromFactionIndex,int towardFactionIndex)
{
  if (fromFactionIndex < 1 || fromFactionIndex > 7 || towardFactionIndex < 1 || towardFactionIndex > 7) {
    return 0;
  }
  return (g_GameFactionRuntimeImage.records[fromFactionIndex].packedRelationStates >>
          ((uint32_t)(towardFactionIndex * 4) & 31)) & 0xF;
}

/* v18g (ki.ini "eigenbeschuss"): see improved.h */
bool AiImproved_ShotPassesArmy(const ArmyRuntimeSlot *shooterArmy,const ArmyRuntimeSlot *candidateArmy)
{
  if (shooterArmy == nullptr || candidateArmy == nullptr || !AiImproved_FriendlyFireOff()) {
    return false;
  }
  const int shooterFaction = shooterArmy->factionIndex;
  const int candidateFaction = candidateArmy->factionIndex;
  const bool commandTarget = Any(shooterArmy->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) &&
                             shooterArmy->commandTargetArmyRuntime == candidateArmy;
  return FriendlyFireCore::Passes(AiImproved_Settings().friendlyFire,shooterFaction,candidateFaction,commandTarget,
                                  AiImproved_RelationState(shooterFaction,candidateFaction),
                                  (uint32_t)FACTION_RELATION_STATE_FRIENDLY);
}

bool AiImproved_FactionsFriendly(int firstFactionIndex,int secondFactionIndex)
{
  return AiImproved_RelationState(firstFactionIndex,secondFactionIndex) >= FACTION_RELATION_STATE_FRIENDLY;
}

/* v17s (ki.ini "ausweichen_verbuendete"): the analysis of the original pathing (2.11.2026) and the code of 1.0.8
   agree that a collision with a unit of another faction is only an obstacle - no waiting, no side step, no plan
   around it; P2 of the improved pathing knows the own faction alone (yield.cpp). Two factions friendly toward each
   other are partners here, as for the walls (AiImproved_WallOpensFor). */
bool AiImproved_YieldPartners(int firstFactionIndex,int secondFactionIndex)
{
  return firstFactionIndex != secondFactionIndex && AiImproved_AllyYieldActive() &&
         AiImproved_FactionsFriendly(firstFactionIndex,secondFactionIndex) &&
         AiImproved_FactionsFriendly(secondFactionIndex,firstFactionIndex);
}

bool AiImproved_ComputerPlaysFaction(int factionIndex)
{
  return AiImproved_IsAiFaction(factionIndex);
}

/* ---- v17s: the kept candidate list (ki.ini "kaufliste") ----
   After a planning pass with candidates but without a purchase the original keeps the first three candidates
   (AiCandidateWorkspace_SaveToFactionImage) and every later pass loads just these three, until one of them is
   bought or the alarm counter reaches 50 (planning.cpp; analysis of the original AI, 2.11.2026: "Kaufliste
   blockiert"). Nothing that comes up meanwhile is seen: a lost mine, the pioneer for a far deposit, a power plant,
   the unit for a free factory. From level 1 on the list is built anew in every pass; the faction still saves up
   for its first wish, because the purchase stops at the first candidate it cannot pay. */
bool AiImproved_FreshCandidateList(FactionRuntimeIndex factionIndex)
{
  return factionIndex >= 1 && factionIndex <= 7 && AiImproved_Module(AI_MODULE_FRESH_LIST);
}

void AiImproved_NoteCandidateListReuse(FactionRuntimeIndex factionIndex,bool reused)
{
  if (!AiImproved_AnyActive() || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (reused) {
    if (memory->keptListSinceTick == 0) {
      memory->keptListSinceTick = now == 0 ? 1 : now;
      memory->keptListPasses = 0;
      memory->keptListFirstWish = g_AiCandidateWorkspaceEntryCount != 0 ?
          (g_AiWorkspace13Candidates[0].entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) |
          ((g_AiWorkspace13Candidates[0].weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) << 16) : 0;
    }
    memory->keptListPasses++;
    return;
  }
  if (memory->keptListSinceTick == 0) {
    return;
  }
  const int32_t seconds = AiImproved_TicksSince(now,memory->keptListSinceTick) / (int32_t)AI_IMPROVED_TICKS_PER_SECOND;
  if (seconds >= 30) {
    const bool technology = (memory->keptListFirstWish >> 16) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY;
    AiImproved_Log("Partei %d: Kaufliste %d s lang nicht neu geplant (%u Durchgaenge mit den alten drei Wuenschen, "
                   "erster Wunsch %s %u)",(int)factionIndex,seconds,memory->keptListPasses,
                   technology ? "TEC" : "ARM",memory->keptListFirstWish & 0xFFFF);
  }
  memory->keptListSinceTick = 0;
}

void AiImproved_NotePlanMovesUnit(ArmyRuntimeSlot *movedArmy,bool sideStep)
{
  /* [0] standing units moved, [1] of them defenders on their post, [2] driving units given another route point,
     [3] side steps among [0] */
  static uint32_t s_counts[4];
  static uint32_t s_loggedTick;
  if (!AiImproved_AnyActive() || !AiImproved_Settings().log || movedArmy == nullptr ||
      movedArmy->modelNodeRuntime == nullptr) {
    return;
  }
  if (Any(movedArmy->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    s_counts[2]++;
  }
  else {
    s_counts[0]++;
    s_counts[3] += sideStep ? 1u : 0u;
    const AiImprovedUnitMemory *memory = AiImproved_UnitMemory(movedArmy);
    if (memory != nullptr && memory->guardPlacePlusOne != 0) {
      const int64_t dx = (int64_t)(movedArmy->modelNodeRuntime->worldTransform).translation.x - memory->guardPostX;
      const int64_t dy = (int64_t)(movedArmy->modelNodeRuntime->worldTransform).translation.y - memory->guardPostY;
      /* around its post: the places lie in rings of 2.5 units around it */
      if (dx * dx + dy * dy < (int64_t)(8 * Q12_ONE) * (8 * Q12_ONE)) {
        s_counts[1]++;
      }
    }
  }
  const uint32_t now = AiImproved_GameTicks();
  if (now < s_loggedTick) {
    s_loggedTick = 0; /* a new level */
  }
  if (AiImproved_TicksSince(now,s_loggedTick) < (int32_t)(300 * AI_IMPROVED_TICKS_PER_SECOND)) {
    return;
  }
  AiImproved_Log("Fahrplaene anderer Einheiten: %u stehende Einheiten weggeschickt (%u mit Seitenschritt, %u davon "
                 "Verteidiger an ihrem Posten), %u fahrende umgelenkt",s_counts[0],s_counts[3],s_counts[1],s_counts[2]);
  s_counts[0] = s_counts[1] = s_counts[2] = s_counts[3] = 0;
  s_loggedTick = now == 0 ? 1 : now;
}

void AiImproved_NoteAllyYield(int kind)
{
  static uint32_t s_counts[3];
  static uint32_t s_loggedTick;
  if (kind < 0 || kind > 2) {
    return;
  }
  s_counts[kind]++;
  const uint32_t now = AiImproved_GameTicks();
  if (now < s_loggedTick) {
    s_loggedTick = 0; /* a new level */
  }
  if (AiImproved_TicksSince(now,s_loggedTick) < (int32_t)(300 * AI_IMPROVED_TICKS_PER_SECOND)) {
    return;
  }
  AiImproved_Log("Ausweichen unter Verbuendeten: %u-mal hinter einer Einheit des Verbuendeten gewartet, %u-mal "
                 "Gegenverkehr geloest, %u-mal um sie herum geplant",s_counts[0],s_counts[1],s_counts[2]);
  s_counts[0] = s_counts[1] = s_counts[2] = 0;
  s_loggedTick = now == 0 ? 1 : now;
}

/* The faction stands on a human player's side: it is one, or an AI faction friendly or allied with one. */
static bool AiImproved_OnPlayerSide(int factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  if (AiImproved_IsHumanFaction(factionIndex)) {
    return true;
  }
  for (int human = 1; human <= 7; human++) {
    if (!AiImproved_IsHumanFaction(human)) continue;
    if (g_GameFactionRuntimeImage.tail.factionLifecycleStates[human] != FACTION_RUNTIME_LIFECYCLE_ACTIVE) continue;
    if (AiImproved_RelationState(factionIndex,human) >= FACTION_RELATION_STATE_FRIENDLY) {
      return true;
    }
  }
  return false;
}

bool AiImproved_GraceProtectsFaction(int aiFactionIndex,int targetFactionIndex)
{
  if (targetFactionIndex < 1 || targetFactionIndex > 7 || targetFactionIndex == aiFactionIndex) {
    return false;
  }
  /* the player's side: the human players and the AI factions friendly or allied with one */
  if (AiImproved_OnPlayerSide(targetFactionIndex)) {
    return true;
  }
  /* The truce holds on both sides: an AI faction on the player's side leaves an opponent alone that still keeps
     its own grace period. Without this the player's ally tore down the bases of opponents that were not allowed to
     strike back at its buildings. Once the opponent's grace period is over (the player attacked it, or the time
     ran out), the ally is free as well. */
  if (AiImproved_OnPlayerSide(aiFactionIndex) && AiImproved_IsAiFaction(targetFactionIndex) &&
      AiImproved_GraceActive(targetFactionIndex)) {
    return true;
  }
  return false;
}

uint32_t AiImproved_GraceSecondsLeft()
{
  int minutes = AiImproved_GraceMinutes();
  /* no counter in the sandbox while the computer factions do nothing (mod sandkasten "ki_baut_nicht") */
  if (minutes <= 0 || !AiImproved_AnyActive() || !AiImproved_SinglePlayer() || Sandbox_SkipsAiPlanning()) {
    return 0;
  }
  bool anyRunning = false;
  for (int faction = 1; faction <= 7; faction++) {
    if (AiImproved_IsAiFaction(faction) && AiImproved_GraceActive(faction)) {
      anyRunning = true;
      break;
    }
  }
  if (!anyRunning) {
    return 0;
  }
  uint32_t totalTicks = (uint32_t)minutes * 60u * AI_IMPROVED_TICKS_PER_SECOND;
  uint32_t elapsed = AiImproved_State()->elapsedTicks;
  if (elapsed >= totalTicks) {
    return 0;
  }
  return (totalTicks - elapsed + AI_IMPROVED_TICKS_PER_SECOND - 1) / AI_IMPROVED_TICKS_PER_SECOND;
}

uint32_t AiImproved_GraceFactionMask()
{
  if (AiImproved_GraceSecondsLeft() == 0) {
    return 0;
  }
  uint32_t mask = 0;
  for (int faction = 1; faction <= 7; faction++) {
    if (AiImproved_IsAiFaction(faction) && AiImproved_GraceActive(faction)) mask |= 1u << faction;
  }
  return mask;
}

/* v18d (the user's wish of 28.11.2026): the peace treaties of the diplomacy panel - one per computer faction in
   its grace period while the countdown runs. */
uint32_t AiImproved_PeaceTreatyMask()
{
  if (!AiImproved_PeaceTreatyActive()) {
    return 0;
  }
  return AiImproved_GraceFactionMask();
}

static void AiImproved_ShowMessage(const char *text);

bool AiImproved_EndPeaceTreaty(int factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7 || (AiImproved_PeaceTreatyMask() & (1u << factionIndex)) == 0) {
    return false;
  }
  AiImproved_EndGrace(factionIndex,"Friedensvertrag im Diplomatie-Menue beendet");
  char text[128];
  snprintf(text,sizeof text,"Friedensvertrag mit Partei %d beendet: ihre Schonfrist ist vorbei.",factionIndex);
  AiImproved_ShowMessage(text);
  return true;
}

int AiImproved_GraceMinutesLeft()
{
  int minutes = AiImproved_GraceMinutes();
  if (minutes <= 0 || !AiImproved_AnyActive()) {
    return -1;
  }
  bool anyRunning = false;
  for (int faction = 1; faction <= 7; faction++) {
    if (!AiImproved_IsAiFaction(faction)) continue;
    if (AiImproved_GraceActive(faction)) {
      anyRunning = true;
      break;
    }
  }
  if (!anyRunning) {
    return -1;
  }
  AiImprovedPersistentState *state = AiImproved_State();
  uint32_t totalTicks = (uint32_t)minutes * 60u * AI_IMPROVED_TICKS_PER_SECOND;
  if (state->elapsedTicks >= totalTicks) {
    return 0;
  }
  uint32_t leftTicks = totalTicks - state->elapsedTicks;
  /* round up, so "1 Minute" stands until the last second */
  return (int)((leftTicks + 60u * AI_IMPROVED_TICKS_PER_SECOND - 1) / (60u * AI_IMPROVED_TICKS_PER_SECOND));
}

/* Writes one line into the in-game message list (the chat lines of the world view). */
/* The message window clips a line at its right edge (the user's picture of 16.11.2026: "Mission mit Zeitvorgabe:
   die Computergegner haben keine Schonf"). A text that is wider than the window goes on in further lines, broken
   between two words; each line is its own entry of the message history, so the next one stands below it. */
static int32_t AiImproved_MessageLineWidth()
{
  InGameUiImage *image = InGameUi_Image(g_InGameRuntimeRoot);
  if (image == nullptr || g_GraphicsTextureSourceGetLogicalSize == nullptr || g_UiWindowTextureSource == nullptr) {
    return 0;
  }
  const GraphicsTextureLogicalSize corner =
      g_GraphicsTextureSourceGetLogicalSize(UI_TEXT_BOX_SUBRESOURCE_TOP_LEFT,g_UiWindowTextureSource);
  /* the lines start 3 pixels inside the left frame piece and are clipped at the right one (as
     UiConditionalActionControl_DrawClipped draws them); a little room is kept */
  return image->messageHistoryPanel.base.layoutWidth - 2 * (int32_t)corner.logicalWidthPixels - 8;
}

static void AiImproved_ShowMessage(const char *text)
{
  if (g_InGameRuntimeRoot == nullptr || text == nullptr) {
    return;
  }
  uint16_t wide[160];
  size_t length = 0;
  for (; text[length] != 0 && length < (sizeof wide / sizeof wide[0]) - 1; length++) {
    wide[length] = (uint16_t)(uint8_t)text[length];
  }
  wide[length] = 0;
  const int32_t maximumWidth = AiImproved_MessageLineWidth();
  if (maximumWidth < 60) {
    InGameRecentTextHistory_InsertAndRebuild8(wide); /* no window to measure yet */
    return;
  }
  uint16_t line[160];
  auto width = [&](size_t start,size_t end) {
    memcpy(line,wide + start,(end - start) * sizeof line[0]);
    line[end - start] = 0;
    return (int32_t)RichTextCommandStream_MeasureLine(g_UiTextStyleNormal,line).widthPixels;
  };
  auto fits = [&](size_t start,size_t end) {
    return width(start,end) <= maximumWidth;
  };
  /* two lines: broken after the colon when both parts fit, else where both are about as long (no lone last
     word) */
  if (!fits(0,length)) {
    size_t bestSplit = 0;
    for (size_t e = 1; e + 1 < length && bestSplit == 0; e++) {
      if (wide[e] == ' ' && wide[e - 1] == ':' && fits(0,e) && fits(e + 1,length)) bestSplit = e;
    }
    if (bestSplit == 0) {
      int32_t bestLonger = INT32_MAX;
      for (size_t e = 1; e + 1 < length; e++) {
        if (wide[e] != ' ') continue;
        const int32_t first = width(0,e);
        const int32_t second = width(e + 1,length);
        const int32_t longer = first > second ? first : second;
        if (first <= maximumWidth && second <= maximumWidth && longer < bestLonger) {
          bestLonger = longer;
          bestSplit = e;
        }
      }
    }
    if (bestSplit != 0) {
      memcpy(line,wide,bestSplit * sizeof line[0]);
      line[bestSplit] = 0;
      InGameRecentTextHistory_InsertAndRebuild8(line);
      memcpy(line,wide + bestSplit + 1,(length - bestSplit - 1) * sizeof line[0]);
      line[length - bestSplit - 1] = 0;
      InGameRecentTextHistory_InsertAndRebuild8(line);
      return;
    }
  }
  size_t start = 0;
  for (int lines = 0; start < length && lines < 4; lines++) {
    size_t end = length;
    if (!fits(start,end)) {
      /* the last word boundary that fits, else as many characters as fit */
      size_t split = 0;
      for (size_t e = length - 1; e > start; e--) {
        if (wide[e] == ' ' && fits(start,e)) {
          split = e;
          break;
        }
      }
      if (split == 0) {
        split = start + 1;
        while (split < length && fits(start,split + 1)) split++;
      }
      end = split;
    }
    memcpy(line,wide + start,(end - start) * sizeof line[0]);
    line[end - start] = 0;
    InGameRecentTextHistory_InsertAndRebuild8(line);
    start = end;
    while (start < length && wide[start] == ' ') start++;
  }
}

/* v18: a line (or wrapped lines) in the local player's message window, for other modules (enemy_side.cpp). */
void AiImproved_ShowPlayerMessage(const char *text)
{
  AiImproved_ShowMessage(text);
}

void AiImproved_EndGraceForAll()
{
  if (!AiImproved_SinglePlayer()) {
    return;
  }
  int ended = 0;
  for (int faction = 1; faction <= 7; faction++) {
    if (!AiImproved_IsAiFaction(faction) || !AiImproved_GraceActive(faction)) continue;
    AiImproved_EndGrace(faction,"Taste Strg+Alt+S");
    ended++;
  }
  if (ended != 0) {
    AiImproved_ShowMessage("Schonfrist beendet: die Computergegner greifen jetzt an.");
  }
  else {
    AiImproved_ShowMessage("Es laeuft keine Schonfrist.");
  }
}

uint32_t AiImproved_TightBuildingPercent()
{
  int percent = AiImproved_Settings().tightPercent;
  if (percent < 50) percent = 50;
  if (percent > 100) percent = 100;
  return (uint32_t)percent;
}

bool AiImproved_GolrathenAlwaysAvailable()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().golrathen;
}

bool AiImproved_ShowAllBuildVariants()
{
  return AiImproved_SinglePlayer() && AiImproved_Settings().allBuildVariants;
}

bool AiImproved_FactionMergeAllowed(int firstFactionIndex,int secondFactionIndex)
{
  if (!AiImproved_SinglePlayer() || AiImproved_Level() < AI_IMPROVED_LEVEL_ORIGINAL_HARD ||
      AiImproved_Settings().factionMerge) {
    return true;
  }
  /* only between two AI factions; a merge with a human player's faction stays as it is */
  if (!AiImproved_IsAiFaction(firstFactionIndex) || !AiImproved_IsAiFaction(secondFactionIndex)) {
    return true;
  }
  /* the relation drift tries again every few seconds: one line per pair */
  static uint64_t s_mergeLoggedPairs = 0;
  const uint64_t pairBit = (uint64_t)1 << (((firstFactionIndex & 7) * 8 + (secondFactionIndex & 7)) & 63);
  if ((s_mergeLoggedPairs & pairBit) == 0) {
    s_mergeLoggedPairs |= pairBit;
    AiImproved_Log("Partei %d und %d: Zusammenschluss verhindert (ki.ini zusammenschluss = aus)",firstFactionIndex,
                   secondFactionIndex);
  }
  return false;
}

bool AiImproved_RelationMayRise(int firstFactionIndex,int secondFactionIndex)
{
  if (!AiImproved_SinglePlayer() || AiImproved_Level() < AI_IMPROVED_LEVEL_HELL) {
    return true;
  }
  /* Hell: no peace between an AI faction and a human player */
  bool firstHuman = AiImproved_IsHumanFaction(firstFactionIndex);
  bool secondHuman = AiImproved_IsHumanFaction(secondFactionIndex);
  if (firstHuman == secondHuman) {
    return true;
  }
  int aiFaction = firstHuman ? secondFactionIndex : firstFactionIndex;
  int humanFaction = firstHuman ? firstFactionIndex : secondFactionIndex;
  if (!AiImproved_IsAiFaction(aiFaction)) {
    return true;
  }
  /* what the mission set at its start stays (an ally of the player); only a rise out of war is blocked */
  if (AiImproved_RelationState(aiFaction,humanFaction) >= FACTION_RELATION_STATE_FRIENDLY) {
    return true;
  }
  return false;
}

bool AiImproved_ShareResearchImproved()
{
  return AiImproved_SinglePlayer() && AiImproved_Level() >= AI_IMPROVED_LEVEL_ORIGINAL_HARD &&
         AiImproved_Settings().shareResearch;
}

/* The grace period in the message line: every five minutes, every minute in the last three, and once when it is
   over. The last minute shown is kept, so a step does not repeat it. */
static int g_AiImprovedGraceShownMinutes = -2;

/* Path log "blockiert": every five seconds the units with a move order that have not moved for
   AI_IMPROVED_STUCK_TICKS; each stop is written once, for every faction including the player's. Its own position
   memory (pathLogX/Y) keeps it from touching the AI's tracking, so the game runs the same with the log on. */
static uint32_t g_AiImprovedPathLogTick = 0;

/* What stands before a stuck unit: the nearest thing within two and a half fields in its direction (toward its next way
   point), and how many units stand around it. */
static void AiImproved_DescribeBlocker(ArmyRuntimeSlot *army,Q12 unitX,Q12 unitY,char *text,size_t size)
{
  const ArmyMovementRuntime *movement = ModelView_Cast<ArmyMovementRuntime>(army);
  const double wayX = (double)(movement->movementWorldXQ12 - unitX);
  const double wayY = (double)(movement->movementWorldYQ12 - unitY);
  const double way = sqrt(wayX * wayX + wayY * wayY);
  int around = 0;
  int aroundWaiting = 0;
  double best = 1e30;
  const ArmyRuntimeSlot *blocker = nullptr;
  for (WorldOwnerListNode *node = g_InGameRuntimeRoot->worldRuntime.ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *other = model == nullptr ? nullptr : model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    Q12 x;
    Q12 y;
    if (other == nullptr || other == army || !AiImproved_ArmyPosition(other,&x,&y) ||
        model->definitionOrSavedId.runtimeDefinition->targetClassIndex == 5) continue;
    const double dx = (double)(x - unitX);
    const double dy = (double)(y - unitY);
    const double distance = sqrt(dx * dx + dy * dy);
    const double gap = distance - (double)model->definitionOrSavedId.runtimeDefinition->footprintRadius -
        (double)army->modelRuntimeOrSavedOffset.modelRuntime->definitionOrSavedId.runtimeDefinition->footprintRadius;
    if ((uint32_t)other->armyAssetId < (uint32_t)ARM_0300_BUILDING_MDL0301 && distance <= 2.5 * Q12_ONE) {
      around++;
      if (Any(other->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) aroundWaiting++;
    }
    if (gap > 1.0 * Q12_ONE || way < 1.0 || distance < 1.0 || (dx * wayX + dy * wayY) / (distance * way) < 0.5) continue;
    if (gap < best) {
      best = gap;
      blocker = other;
    }
  }
  const char *what = "nichts (Gelaende oder Weg)";
  if (blocker != nullptr) {
    const bool own = blocker->factionIndex == army->factionIndex;
    if ((uint32_t)blocker->armyAssetId >= (uint32_t)ARM_0300_BUILDING_MDL0301) what = own ? "eigenes Gebaeude" : "fremdes Gebaeude";
    else if (Any(blocker->movementStateFlags & ARMY_MOVEMENT_LOCKED)) what = "Einheit im Fabriktor";
    else if (!Any(blocker->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) what = own ? "eigene Einheit ohne Ziel" : "fremde Einheit ohne Ziel";
    else {
      const ArmyMovementRuntime *theirs = ModelView_Cast<ArmyMovementRuntime>(const_cast<ArmyRuntimeSlot *>(blocker));
      Q12 x = 0;
      Q12 y = 0;
      AiImproved_ArmyPosition(const_cast<ArmyRuntimeSlot *>(blocker),&x,&y);
      const double theirX = (double)(theirs->movementWorldXQ12 - x);
      const double theirY = (double)(theirs->movementWorldYQ12 - y);
      const double turn = theirX * wayX + theirY * wayY;
      what = turn < 0 ? (own ? "eigener Gegenverkehr" : "fremder Gegenverkehr") :
                        (own ? "eigene Einheit voraus, will auch weiter" : "fremde Einheit voraus, will auch weiter");
    }
  }
  snprintf(text,size,"davor: %s (ARM %u), ringsum %d Einheiten, %d mit Ziel%s",what,
           blocker != nullptr ? (unsigned)blocker->armyAssetId : 0u,around,aroundWaiting,
           Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED) ? ", steht selbst im Fabriktor" : "");
}

/* what each faction destroyed since the last protocol line: the number of attacks alone says little, a unit that got
   stuck at home counts again with every new attack */
static uint32_t s_AiImprovedKills[8];
static uint32_t s_AiImprovedKillXenite[8];

static void AiImproved_LogStuckUnits()
{
  static constexpr uint32_t PATH_LOG_INTERVAL_TICKS = 5 * AI_IMPROVED_TICKS_PER_SECOND;
  if (!AiImproved_PathLogBlocked() || g_InGameRuntimeRoot == nullptr) {
    return;
  }
  uint32_t now = AiImproved_GameTicks();
  if (g_AiImprovedPathLogTick != 0 && (uint32_t)(now - g_AiImprovedPathLogTick) < PATH_LOG_INTERVAL_TICKS) {
    return;
  }
  g_AiImprovedPathLogTick = now == 0 ? 1 : now;
  /* the share of the driving units that stand in a jam, averaged over five minutes: what a rule against jams changes
     shows here, not in the number of single messages (a unit that gets free may report again elsewhere) */
  static uint32_t s_driving[8];
  static uint32_t s_standing[8];
  static uint32_t s_shareTick = 0;
  if (now < s_shareTick) s_shareTick = 0; /* a new level */
  if (now - s_shareTick >= 5u * 60u * AI_IMPROVED_TICKS_PER_SECOND) {
    for (int faction = 1; faction < 8; faction++) {
      if (s_driving[faction] != 0) {
        AiImproved_LogPath("Stauanteil Partei %d: %u von 100 fahrenden Einheiten standen fest (%u von %u Proben)",faction,
                           s_standing[faction] * 100 / s_driving[faction],s_standing[faction],s_driving[faction]);
      }
      if (s_AiImprovedKills[faction] != 0) {
        AiImproved_LogPath("Abschuesse Partei %d: %u im Wert von %u Xenit",faction,s_AiImprovedKills[faction],
                           s_AiImprovedKillXenite[faction]);
      }
      s_AiImprovedKills[faction] = 0;
      s_AiImprovedKillXenite[faction] = 0;
      s_driving[faction] = 0;
      s_standing[faction] = 0;
    }
    s_shareTick = now;
  }
  for (WorldOwnerListNode *node = g_InGameRuntimeRoot->worldRuntime.ownerListHead; node != nullptr;
       node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
    ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
    if (model == nullptr) continue;
    ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (army == nullptr || army->factionIndex == 0) continue;
    /* ground units only: a turret that turns and an aircraft in its hangar (parked off the map) are not stuck */
    if ((uint32_t)army->armyAssetId >= (uint32_t)ARM_0300_BUILDING_MDL0301 ||
        model->definitionOrSavedId.runtimeDefinition->targetClassIndex == 5) continue;
    int slot = AiImproved_SlotIndex(army);
    if (slot < 0) continue;
    AiImprovedUnitMemory *memory = &g_AiImprovedUnitMemory[slot];
    Q12 unitX;
    Q12 unitY;
    if (!AiImproved_ArmyPosition(army,&unitX,&unitY)) continue;
    if (!Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      memory->pathLogSinceTick = 0;
      memory->pathLogStuckLogged = 0;
      continue;
    }
    s_driving[army->factionIndex & 7]++;
    int64_t moved = AiImproved_ManhattanQ12(unitX,unitY,memory->pathLogX,memory->pathLogY);
    if (memory->pathLogSinceTick == 0 || moved > Q12_ONE) {
      memory->pathLogX = unitX;
      memory->pathLogY = unitY;
      memory->pathLogSinceTick = now == 0 ? 1 : now;
      memory->pathLogStuckLogged = 0;
      continue;
    }
    if ((uint32_t)(now - memory->pathLogSinceTick) >= AI_IMPROVED_STUCK_TICKS) s_standing[army->factionIndex & 7]++;
    if (memory->pathLogStuckLogged != 0 ||
        (uint32_t)(now - memory->pathLogSinceTick) < AI_IMPROVED_STUCK_TICKS) {
      continue;
    }
    memory->pathLogStuckLogged = 1;
    char blocker[200];
    AiImproved_DescribeBlocker(army,unitX,unitY,blocker,sizeof blocker);
    AiImproved_LogPath("Partei %d: Einheit %d (ARM %u) steht bei %d/%d fest, Ziel %d/%d, %s",
                       (int)army->factionIndex,slot,(unsigned)army->armyAssetId,unitX / Q12_ONE,unitY / Q12_ONE,
                       army->movementTarget0Q12 / Q12_ONE,army->movementTarget1Q12 / Q12_ONE,blocker);
  }
}

/* The mission's own countdown (level script condition COUNTDOWN_ELAPSED with time left). The 64 condition records
   are the same ones the side panel's display walks. Read at the session start (before the first line about the
   grace period is written) and then once a second. */
static uint32_t g_AiImprovedCountdownCheckTick = 0;
/* the message line says it once, a few simulation steps into the game (at the session start the line is not set
   up yet) */
static uint32_t g_AiImprovedCountdownMessageSteps = 0;

static bool AiImproved_ScanMissionCountdown()
{
  InGameLevelConditionStorage *storage = g_InGameLevelRuntimeGlobalBlock.conditionStorage;
  if (storage == nullptr) {
    return false;
  }
  InGameConditionSchedule *schedule = &storage->schedule;
  for (uint32_t i = 0; i < INGAME_SCHEDULED_CONDITION_COUNT; i++) {
    if ((schedule->conditions[i].statusAndKind.kind & INGAME_SCHEDULED_CONDITION_KIND_MASK) ==
        INGAME_SCHEDULED_CONDITION_COUNTDOWN_ELAPSED &&
        schedule->conditions[i].payload.operands[1] != 0) {
      return true;
    }
  }
  return false;
}

/* A timed mission was found: write it into the log and, when ki.ini or the level would have given a grace period,
   queue the line for the player. */
static void AiImproved_NoteMissionCountdown()
{
  if (!AiImproved_SinglePlayer()) {
    return;
  }
  Thandor_Log("KI: Mission mit Zeitvorgabe, keine Schonfrist");
  const int configured = AiImproved_ConfiguredGraceMinutes();
  g_AiImprovedCountdownMessageSteps = configured > 0 ? 60 : 0;
}

static void AiImproved_UpdateMissionCountdown()
{
  if (g_AiImprovedCountdownMessageSteps != 0 && --g_AiImprovedCountdownMessageSteps == 0) {
    AiImproved_ShowMessage("Mission mit Zeitvorgabe: die Computergegner haben keine Schonfrist.");
  }
  uint32_t now = AiImproved_GameTicks();
  if (g_AiImprovedCountdownCheckTick != 0 &&
      (uint32_t)(now - g_AiImprovedCountdownCheckTick) < AI_IMPROVED_TICKS_PER_SECOND) {
    return;
  }
  g_AiImprovedCountdownCheckTick = now == 0 ? 1 : now;
  bool running = AiImproved_ScanMissionCountdown();
  if (running != g_AiImprovedMissionCountdown) {
    g_AiImprovedMissionCountdown = running;
    if (running) {
      AiImproved_NoteMissionCountdown();
    }
  }
}

static void AiImproved_ResetSessionDisplayState()
{
  g_AiImprovedGraceShownMinutes = -2;
  g_AiImprovedPathLogTick = 0;
  g_AiImprovedCountdownCheckTick = 0;
  g_AiImprovedCountdownMessageSteps = 0;
  g_AiImprovedMissionCountdown = AiImproved_ScanMissionCountdown();
  if (g_AiImprovedMissionCountdown) {
    AiImproved_NoteMissionCountdown();
  }
}

static void AiImproved_ShowGraceCountdown()
{
  /* no countdown in the sandbox while the computer factions do nothing (mod sandkasten "ki_baut_nicht") */
  if (!AiImproved_SinglePlayer() || Sandbox_SkipsAiPlanning()) {
    return;
  }
  int left = AiImproved_GraceMinutesLeft();
  if (left < 0) {
    /* over: say so once, after a countdown was shown */
    if (g_AiImprovedGraceShownMinutes > 0) {
      g_AiImprovedGraceShownMinutes = -2;
      AiImproved_ShowMessage("Die Schonfrist ist abgelaufen: die Computergegner greifen jetzt an.");
    }
    return;
  }
  if (left == g_AiImprovedGraceShownMinutes || left == 0) {
    return;
  }
  /* the side panel's display carries the remaining time, so the message line only names the last three minutes
     and every tenth above that */
  const bool worthShowing = (left <= 3) || (left % 10 == 0);
  if (!worthShowing) {
    return;
  }
  g_AiImprovedGraceShownMinutes = left;
  char text[80];
  snprintf(text,sizeof text,left == 1 ? "Schonfrist: noch %d Minute." : "Schonfrist: noch %d Minuten.",left);
  AiImproved_ShowMessage(text);
}

/* Improved AI: a shooter that hits an AI object from afar becomes the response point of the alarm anchor the hit
   moved (primary for a building, secondary for a unit). Aircraft are left to the anti-aircraft weapons, towers
   firing at AI units to the units themselves. */
static void AiImproved_NoteDistantShooter(int targetFaction,ArmyRuntimeSlot *targetArmy,ModelDefinition *targetDefinition,
                                          ArmyRuntimeSlot *shooterArmy)
{
  Q12 targetX;
  Q12 targetY;
  Q12 shooterX;
  Q12 shooterY;
  if (!AiImproved_ArmyPosition(targetArmy,&targetX,&targetY) ||
      !AiImproved_ArmyPosition(shooterArmy,&shooterX,&shooterY)) {
    return;
  }
  ModelDefinition *shooterDefinition = AiImproved_RootDefinition(shooterArmy);
  if (shooterDefinition == nullptr || shooterDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_21_AIRCRAFT) {
    return;
  }
  /* a tower firing at the AI's attacking units is the attack's business, not a reason to pull defenders there */
  if (shooterDefinition->accelerationPerTick == 0 && targetDefinition->accelerationPerTick != 0) {
    return;
  }
  if (AiImproved_DistanceSquared(targetX,targetY,shooterX,shooterY) <
      AI_IMPROVED_DISTANT_SHOOTER_Q12 * AI_IMPROVED_DISTANT_SHOOTER_Q12) {
    return;
  }
  uint32_t now = AiImproved_GameTicks();
  AiImprovedResponsePoint *response =
       &g_AiImprovedFactionMemory[targetFaction].response[targetDefinition->accelerationPerTick == 0 ? 0 : 1];
  bool active = response->valid != 0 && AiImproved_TicksSince(response->untilTick,now) > 0;
  bool moved = !active || AiImproved_DistanceSquared(response->x,response->y,shooterX,shooterY) >
                          (int64_t)(8 * (int64_t)Q12_ONE) * (8 * (int64_t)Q12_ONE);
  response->valid = 1;
  response->x = shooterX;
  response->y = shooterY;
  response->untilTick = now + AI_IMPROVED_RESPONSE_TICKS;
  if (moved) {
    AiImproved_Log("Partei %d: Beschuss aus der Ferne (ARM %u bei %d/%d), Verteidiger fahren hin",targetFaction,
                   (unsigned)shooterArmy->armyAssetId,shooterX / Q12_ONE,shooterY / Q12_ONE);
  }
}

void AiImproved_OnHostileHit(ModelRuntimeSlot *targetModelRuntime,ArmyRuntimeSlot *shooterArmy)
{
  if (shooterArmy == nullptr || targetModelRuntime == nullptr || !AiImproved_AnyActive()) {
    return;
  }
  ArmyRuntimeSlot *targetArmy = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (targetArmy == nullptr) {
    return;
  }
  int targetFaction = targetArmy->factionIndex;
  if (!AiImproved_IsAiFaction(targetFaction)) {
    return;
  }
  ModelDefinition *targetDefinition = AiImproved_RootDefinition(targetArmy);
  if (targetDefinition == nullptr) {
    return;
  }
  if (AiImproved_IsActive()) {
    AiImproved_NoteDistantShooter(targetFaction,targetArmy,targetDefinition,shooterArmy);
    /* v18n konter_verluste: who hit it last, should it be lost */
    ModelDefinition *shooterDefinition = AiImproved_RootDefinition(shooterArmy);
    const int index = AiImproved_SlotIndex(targetArmy);
    if (shooterDefinition != nullptr && index >= 0 && shooterDefinition->targetClassIndex >= 0 &&
        shooterDefinition->targetClassIndex < 8) {
      g_AiImprovedUnitMemory[index].lastShooterClassPlusOne = (uint32_t)shooterDefinition->targetClassIndex + 1;
    }
  }
  /* grace period: a human hit on a building ends it (a unit outside its base is no reason) */
  if (AiImproved_GraceMinutes() <= 0 || !AiImproved_IsHumanFaction(shooterArmy->factionIndex) ||
      targetDefinition->accelerationPerTick != 0) {
    return;
  }
  /* The user's wish of 05.11.2026: a shot one of the player's units fires on its own does not end the grace
     period, only an attack he ordered. A unit that picked its target itself carries the combat-target flag; an
     ordered attack (or fire at a point) does not. */
  if (Any(shooterArmy->commandModeFlags & ARMY_COMMAND_MODE_AI_COMBAT_TARGET)) {
    return;
  }
  if (AiImproved_GraceActive(targetFaction)) {
    AiImproved_EndGrace(targetFaction,"Gebaeude beschossen");
  }
}

bool AiImproved_ResponsePoint(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  /* the anchor the defenders are sent to: the primary one while its alarm runs, else the secondary one */
  int kind = g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0 ? 0 : 1;
  const AiImprovedResponsePoint *response = &g_AiImprovedFactionMemory[factionIndex].response[kind];
  if (response->valid == 0 || AiImproved_TicksSince(response->untilTick,AiImproved_GameTicks()) <= 0) {
    return false;
  }
  *outWorldX = response->x;
  *outWorldY = response->y;
  return true;
}

uint32_t AiImproved_AnchorResponseBiasQ12(uint32_t originalBiasQ12)
{
  uint32_t units = g_AiImprovedLevelParameters[AiImproved_Level()].responseUnits;
  if (units == 0) {
    return originalBiasQ12;
  }
  return units * (uint32_t)Q12_ONE;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Planning hooks                                                                                               */

/* v17p: base sites of the current planning pass: taken, and turned down outside the own land (for the protocol);
   the planning faction and the headquarters of all factions (the seeds of the land, AiImproved_RefreshTerritory) */
static uint32_t g_AiImprovedRidgeSitesTaken = 0;
static uint32_t g_AiImprovedRidgeSitesBlocked = 0;
static int g_AiImprovedPlanningFaction = 0;
static constexpr int AI_IMPROVED_HEADQUARTERS_MAX = 48;
static Q12 g_AiImprovedHeadquartersX[AI_IMPROVED_HEADQUARTERS_MAX];
static Q12 g_AiImprovedHeadquartersY[AI_IMPROVED_HEADQUARTERS_MAX];
static int8_t g_AiImprovedHeadquartersFaction[AI_IMPROVED_HEADQUARTERS_MAX];
static bool g_AiImprovedHeadquartersPioneer[AI_IMPROVED_HEADQUARTERS_MAX]; /* a pioneer base, no headquarters */
static int g_AiImprovedHeadquartersSlot[AI_IMPROVED_HEADQUARTERS_MAX];     /* army slot (the oldest is the main one) */
static bool g_AiImprovedHeadquartersLimited[AI_IMPROVED_HEADQUARTERS_MAX]; /* claims land only around itself */
/* v17r: the walls (ARM 380-382) and towers of all factions; a faction's land ends at its own outermost walls
   (ki.ini "mauergrenze", AiImproved_CutLandAtOwnWalls) */
static constexpr int AI_IMPROVED_WALLS_MAX = 1024;
static Q12 g_AiImprovedWallX[AI_IMPROVED_WALLS_MAX];
static Q12 g_AiImprovedWallY[AI_IMPROVED_WALLS_MAX];
static int8_t g_AiImprovedWallFaction[AI_IMPROVED_WALLS_MAX];
static bool g_AiImprovedWallTower[AI_IMPROVED_WALLS_MAX];
static uint32_t g_AiImprovedWallCount = 0;
/* v17q: a faction that has never had a headquarters claims land from where its units stood when the AI first
   looked (the player of Todesstoss starts with units only); its seed has this slot, below every headquarters */
static constexpr int AI_IMPROVED_START_AREA_SLOT = INT32_MAX - 1;
static Q12 g_AiImprovedStartAreaX[8];
static Q12 g_AiImprovedStartAreaY[8];
static bool g_AiImprovedStartAreaKnown[8];
static bool g_AiImprovedHadHeadquarters[8];
/* v18e: where each faction's main headquarters stood when the AI last saw it. A faction that has lost all its
   headquarters but is still in the game keeps its land from there (the user's game of 27.11.2026, Massiver Angriff:
   faction 4 lost its headquarters in minute 55 and kept 20 buildings and 26 units, faction 3 took its whole land at
   once, put a second headquarters at 27/-19 and built power plants, lasers and walls at 21..28/-25..-31 behind the
   hill chain). The seed has this slot, so it counts only while the faction has no headquarters. */
static constexpr int AI_IMPROVED_LOST_HQ_SLOT = INT32_MAX - 2;
static bool AiImproved_TerritoryModuleActive();
static Q12 g_AiImprovedMainSeedX[8];
static Q12 g_AiImprovedMainSeedY[8];
static bool g_AiImprovedMainSeedKnown[8];
/* v17q: base sites turned down for the gathering place in this planning pass (protocol), of them large sites
   (workspace 10); per faction the large ones of its last pass (AiImproved_KeepGatheringPlace) */
static uint32_t g_AiImprovedGatheringSitesBlocked = 0;
static uint32_t g_AiImprovedGatheringLargeBlocked = 0;
static uint32_t g_AiImprovedGatheringLargeBlockedBy[8];
struct AiImprovedGatheringPlace {
  bool tried;
  bool found;
  bool givenUp;        /* a factory, laboratory or the airport found no other place (since givenUpTick) */
  uint8_t choices;     /* places chosen for this HQ (at most AI_IMPROVED_GATHERING_CHOICES) */
  uint32_t givenUpTick;
  uint32_t triedTick;
  uint32_t waitAsset;  /* the oldest bought factory, laboratory or airport that waits for its place, since waitTick */
  uint32_t waitTick;
  Q12 x;
  Q12 y;
  Q12 headquartersX;
  Q12 headquartersY;
};
static AiImprovedGatheringPlace g_AiImprovedGathering[8];
static void AiImproved_ForgetOutsidePlace(int factionIndex);
/* after giving way the faction chooses again 10 minutes later, when no factory, laboratory or airport waits, with the
   large sites then left (most factories stand by then); at most three places per HQ */
static constexpr uint8_t AI_IMPROVED_GATHERING_CHOICES = 3;
static constexpr uint32_t AI_IMPROVED_GATHERING_RETRY_SECONDS = 600;

static void AiImproved_ResetLandMemory()
{
  for (int f = 0; f < 8; f++) {
    g_AiImprovedStartAreaKnown[f] = false;
    g_AiImprovedHadHeadquarters[f] = false;
    g_AiImprovedMainSeedKnown[f] = false;
    g_AiImprovedGathering[f] = AiImprovedGatheringPlace();
    AiImproved_ForgetOutsidePlace(f);
    g_AiImprovedGatheringLargeBlockedBy[f] = 0;
  }
}
static uint32_t g_AiImprovedHeadquartersCount = 0;

void AiImproved_BeginFactionPlanning(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  g_AiImprovedRidgeSitesTaken = 0;
  g_AiImprovedRidgeSitesBlocked = 0;
  g_AiImprovedGatheringSitesBlocked = 0;
  g_AiImprovedGatheringLargeBlocked = 0;
  g_AiImprovedPlanningFaction = (int)factionIndex;
  g_AiImprovedForeignCount = 0;
  g_AiImprovedForeignValid = false;
  g_AiImprovedOwnStructureCount = 0;
  /* the knowledge data is loaded with the workspaces, which may come after the session start */
  if (!g_AiImprovedKnowledgeApplied) {
    g_AiImprovedKnowledgeApplied = AiImproved_ApplyKnowledgeValues();
  }
  if (!AiImproved_AnyActive() || !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  uint32_t humanCount = 0;
  /* v17: the map's routes, wall rows and tower sites for this faction */
  AiMapSites_BeginFaction(factionIndex,worldRuntime);
  /* the factions this AI faction's grace period spares: the human players and, since version 16, the AI factions
     allied with one of them. Their buildings go into the list AiImproved_HumanObjectInAiBase compares against, so
     "nearer to its own base than to mine" also works for the ally (without them every building of the ally within
     12 units of an AI core counted as an intruder). */
  uint32_t protectedMask = 0;
  for (int other = 1; other <= 7; other++) {
    if (AiImproved_GraceProtectsFaction(factionIndex,other)) {
      protectedMask |= 1u << other;
    }
  }
  g_AiImprovedHeadquartersCount = 0;
  g_AiImprovedWallCount = 0;
  int64_t unitSumX[8] = {0,0,0,0,0,0,0,0};
  int64_t unitSumY[8] = {0,0,0,0,0,0,0,0};
  uint32_t unitCount[8] = {0,0,0,0,0,0,0,0};
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *modelRuntime = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *ownerArmy = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (ownerArmy == nullptr || ownerArmy->factionIndex == 0) {
      continue;
    }
    ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
    /* v17q: the units of each faction, for the start area of a faction without a headquarters */
    if (definition->accelerationPerTick != 0) {
      if (!Any(modelRuntime->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
        const ModelRuntimeNode *unitNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
        unitSumX[ownerArmy->factionIndex & 7] += unitNode->worldTransform.translation.x;
        unitSumY[ownerArmy->factionIndex & 7] += unitNode->worldTransform.translation.y;
        unitCount[ownerArmy->factionIndex & 7]++;
      }
      continue;
    }
    /* v17r: walls and towers, for the border of the own land (ki.ini "mauergrenze") */
    {
      const uint32_t asset = (uint32_t)ownerArmy->armyAssetId;
      const bool wall = asset >= 380 && asset <= 382;
      const bool tower = asset == 340 || asset == 345 || (asset >= 350 && asset <= 352) || (asset >= 360 && asset <= 366) ||
                         (asset >= 370 && asset <= 377);
      if ((wall || tower) && g_AiImprovedWallCount < (uint32_t)AI_IMPROVED_WALLS_MAX &&
          !Any(modelRuntime->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
        const ModelRuntimeNode *wallNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
        g_AiImprovedWallX[g_AiImprovedWallCount] = wallNode->worldTransform.translation.x;
        g_AiImprovedWallY[g_AiImprovedWallCount] = wallNode->worldTransform.translation.y;
        g_AiImprovedWallFaction[g_AiImprovedWallCount] = (int8_t)ownerArmy->factionIndex;
        g_AiImprovedWallTower[g_AiImprovedWallCount] = tower;
        g_AiImprovedWallCount++;
      }
    }
    if (definition->accelerationPerTick != 0 || definition->supportRadius <= 0 ||
        definition->runtimeClassId == MODEL_RUNTIME_CLASS_00 || definition->runtimeClassId == MODEL_RUNTIME_CLASS_12 ||
        definition->runtimeClassId == MODEL_RUNTIME_CLASS_23) {
      continue;
    }
    if (Any(modelRuntime->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
      continue;
    }
    ModelRuntimeNode *modelNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
    Q12 x = (modelNode->worldTransform).translation.x;
    Q12 y = (modelNode->worldTransform).translation.y;
    /* v17p: every headquarters and pioneer base seeds its land (ki.ini "huegelketten") */
    if ((ownerArmy->armyAssetId == ARM_0300_BUILDING_MDL0301 || ownerArmy->armyAssetId == ARM_0390_BUILDING_MDL0321 ||
         ownerArmy->armyAssetId == ARM_0391_BUILDING_MDL0325) &&
        g_AiImprovedHeadquartersCount < (uint32_t)AI_IMPROVED_HEADQUARTERS_MAX) {
      g_AiImprovedHeadquartersX[g_AiImprovedHeadquartersCount] = x;
      g_AiImprovedHeadquartersY[g_AiImprovedHeadquartersCount] = y;
      g_AiImprovedHeadquartersFaction[g_AiImprovedHeadquartersCount] = (int8_t)ownerArmy->factionIndex;
      g_AiImprovedHeadquartersPioneer[g_AiImprovedHeadquartersCount] = ownerArmy->armyAssetId != ARM_0300_BUILDING_MDL0301;
      g_AiImprovedHeadquartersSlot[g_AiImprovedHeadquartersCount] = AiImproved_SlotIndex(ownerArmy);
      g_AiImprovedHeadquartersCount++;
    }
    if (ownerArmy->factionIndex == factionIndex) {
      if (g_AiImprovedOwnStructureCount < (uint32_t)AI_IMPROVED_FOREIGN_STRUCTURES) {
        g_AiImprovedOwnStructureX[g_AiImprovedOwnStructureCount] = x;
        g_AiImprovedOwnStructureY[g_AiImprovedOwnStructureCount] = y;
        g_AiImprovedOwnStructureCount++;
      }
      continue;
    }
    if ((protectedMask & (1u << (ownerArmy->factionIndex & 7))) != 0 &&
        humanCount < (uint32_t)AI_IMPROVED_FOREIGN_STRUCTURES) {
      g_AiImprovedHumanStructureX[humanCount] = x;
      g_AiImprovedHumanStructureY[humanCount] = y;
      g_AiImprovedHumanStructureFaction[humanCount] = (int8_t)ownerArmy->factionIndex;
      g_AiImprovedHumanStructureArmySlot[humanCount] = (int16_t)AiImproved_SlotIndex(ownerArmy);
      humanCount++;
    }
    if (g_AiImprovedForeignCount < (uint32_t)AI_IMPROVED_FOREIGN_STRUCTURES) {
      int64_t radius = (int64_t)definition->supportRadius + AI_IMPROVED_FOREIGN_MARGIN_Q12;
      g_AiImprovedForeignX[g_AiImprovedForeignCount] = x;
      g_AiImprovedForeignY[g_AiImprovedForeignCount] = y;
      g_AiImprovedForeignRadiusSquared[g_AiImprovedForeignCount] = radius * radius;
      g_AiImprovedForeignCount++;
    }
  }
  g_AiImprovedHumanStructureCount = humanCount;
  g_AiImprovedHumanStructuresValid = true;
  g_AiImprovedForeignValid = AiImproved_RepairsActive();
  /* v17q: start areas of the factions that have never had a headquarters */
  bool seeded[8] = {false,false,false,false,false,false,false,false};
  int mainHeadquarters[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    const int f = g_AiImprovedHeadquartersFaction[i] & 7;
    seeded[f] = true;
    if (!g_AiImprovedHeadquartersPioneer[i]) {
      g_AiImprovedHadHeadquarters[f] = true;
      if (mainHeadquarters[f] < 0 || g_AiImprovedHeadquartersSlot[i] < g_AiImprovedHeadquartersSlot[mainHeadquarters[f]]) {
        mainHeadquarters[f] = (int)i;
      }
    }
  }
  /* v18e: the main headquarters' place, and a lost one's place for a faction still in the game */
  for (int f = 1; f <= 7; f++) {
    if (mainHeadquarters[f] >= 0) {
      g_AiImprovedMainSeedX[f] = g_AiImprovedHeadquartersX[mainHeadquarters[f]];
      g_AiImprovedMainSeedY[f] = g_AiImprovedHeadquartersY[mainHeadquarters[f]];
      g_AiImprovedMainSeedKnown[f] = true;
      continue;
    }
    if (!g_AiImprovedMainSeedKnown[f] || !AiImproved_TerritoryModuleActive() ||
        g_GameFactionRuntimeImage.tail.factionLifecycleStates[f] != FACTION_RUNTIME_LIFECYCLE_ACTIVE ||
        g_AiImprovedHeadquartersCount >= (uint32_t)AI_IMPROVED_HEADQUARTERS_MAX) {
      continue;
    }
    g_AiImprovedHeadquartersX[g_AiImprovedHeadquartersCount] = g_AiImprovedMainSeedX[f];
    g_AiImprovedHeadquartersY[g_AiImprovedHeadquartersCount] = g_AiImprovedMainSeedY[f];
    g_AiImprovedHeadquartersFaction[g_AiImprovedHeadquartersCount] = (int8_t)f;
    g_AiImprovedHeadquartersPioneer[g_AiImprovedHeadquartersCount] = false;
    g_AiImprovedHeadquartersSlot[g_AiImprovedHeadquartersCount] = AI_IMPROVED_LOST_HQ_SLOT;
    g_AiImprovedHeadquartersCount++;
  }
  for (int f = 1; f <= 7; f++) {
    if (seeded[f] || g_AiImprovedHadHeadquarters[f]) continue;
    if (!g_AiImprovedStartAreaKnown[f] && unitCount[f] != 0) {
      g_AiImprovedStartAreaKnown[f] = true;
      g_AiImprovedStartAreaX[f] = (Q12)(unitSumX[f] / (int64_t)unitCount[f]);
      g_AiImprovedStartAreaY[f] = (Q12)(unitSumY[f] / (int64_t)unitCount[f]);
    }
    if (g_AiImprovedStartAreaKnown[f] && g_AiImprovedHeadquartersCount < (uint32_t)AI_IMPROVED_HEADQUARTERS_MAX) {
      g_AiImprovedHeadquartersX[g_AiImprovedHeadquartersCount] = g_AiImprovedStartAreaX[f];
      g_AiImprovedHeadquartersY[g_AiImprovedHeadquartersCount] = g_AiImprovedStartAreaY[f];
      g_AiImprovedHeadquartersFaction[g_AiImprovedHeadquartersCount] = (int8_t)f;
      g_AiImprovedHeadquartersPioneer[g_AiImprovedHeadquartersCount] = false;
      g_AiImprovedHeadquartersSlot[g_AiImprovedHeadquartersCount] = AI_IMPROVED_START_AREA_SLOT;
      g_AiImprovedHeadquartersCount++;
    }
  }
}

bool AiImproved_InForeignTerritory(Q12 worldX,Q12 worldY)
{
  if (!g_AiImprovedForeignValid) {
    return false;
  }
  /* where the bases touch (several factions start side by side), the nearer base owns the place: a deposit next to
     the own headquarters stays the faction's even inside the reach of a neighbour's building */
  int64_t nearestOwn = INT64_MAX;
  for (uint32_t i = 0; i < g_AiImprovedOwnStructureCount; i++) {
    int64_t distance = AiImproved_DistanceSquared(worldX,worldY,g_AiImprovedOwnStructureX[i],g_AiImprovedOwnStructureY[i]);
    if (distance < nearestOwn) nearestOwn = distance;
  }
  for (uint32_t i = 0; i < g_AiImprovedForeignCount; i++) {
    int64_t distance = AiImproved_DistanceSquared(worldX,worldY,g_AiImprovedForeignX[i],g_AiImprovedForeignY[i]);
    if (distance < g_AiImprovedForeignRadiusSquared[i] && distance < nearestOwn) {
      return true;
    }
  }
  return false;
}

/* ---- v17p: hill chains (ki.ini module "huegelketten", the user's wish of 23.11.2026) ----
   "Die Huegelkette ist die natuerliche Grenze": every headquarters and pioneer base on the map gets the land it
   reaches first over the ground - a flood that neither climbs a steep slope (a height step of more than 0.45 units
   between neighbouring fields) nor crosses water. So the border between two bases runs along the hill chain or the
   water between them, and where open ground joins them, half way. The original takes every field inside the
   support extent of any own structure as a base site, and the base creeps step by step into a neighbour's land (the
   user's game of 22.11.2026 on Massiver Angriff: faction 3 put 7 buildings into the land of faction 4). With the
   module a base site must also lie in the faction's own land. Tested against the bases the user built by hand in
   the sandbox on ten maps: 489 of his 500 buildings lie in their own land (his outposts with a pioneer base
   included), 5 more on a steep field. Mines and pumps have their own search and are not affected; a faction without
   a headquarters or pioneer base keeps the original rule. Like the foreign territory test of the repairs, the land
   comes from all headquarters on the map, also those the faction has not seen yet: it is the lie of the land.
   v17q (the user, 23.11.2026, Todesstoss: "braun der Gegner, weiss der Spieler, und vom Uebergang zur Aussenmauer an
   sich freies Land"):
   - a faction that has never had a headquarters (the player of Todesstoss starts with units only) claims land from
     where its units stood when the AI first looked;
   - factories, laboratories, airports and headquarters go into the core land only: no farther than 40 % of the way
     (over the ground) from the faction's main headquarters to the nearest other faction. The rest of the land stays
     free between the bases. In the user's bases 90 % of his buildings stand within 39 % of that way and his walls
     at 29 % (median); what lies beyond 40 % are mostly silos, tanks and power plants (38 of 44), which may still go
     there. */
static constexpr Q12 AI_IMPROVED_TERRITORY_STEP_Q12 = 1843; /* 0.45 units */
/* the ground stamp of new buildings changes heights: the land is worked out anew after this long */
static constexpr uint32_t AI_IMPROVED_TERRITORY_REFRESH_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* a pioneer base (and every headquarters but the main one) claims land only this many field steps around it (about
   11 units): the outpost at a far deposit, not half of a neighbour's base (test run on Sumpfland of 23.11.2026:
   without the limit the pioneer bases of factions 2 and 4 took faction 3's land from 3064 down to 660 fields). The
   user's outposts need about 20 steps. */
static constexpr uint16_t AI_IMPROVED_TERRITORY_PIONEER_STEPS = 20;
/* the land value of a field: the faction (1..7) plus these bits. FROM_PIONEER: the field's nearest own seed is a
   pioneer base or a second headquarters - a second headquarters of the AI does not go onto such land
   (AiImproved_InOwnHeadquartersLand): in the Sumpfland run of 23.11.2026 faction 4 put its reserve headquarters into
   the land of its pioneer base and so took two thirds of faction 3's land. CORE: within 40 % of the way from the
   main headquarters to the nearest other faction (AiImproved_InCoreLand). */
static constexpr uint8_t AI_IMPROVED_TERRITORY_FROM_PIONEER = 0x80;
static constexpr uint8_t AI_IMPROVED_TERRITORY_CORE = 0x40;
static constexpr uint16_t AI_IMPROVED_TERRITORY_FAR = 0xffff;

static std::vector<uint8_t> g_AiImprovedTerritory;
static std::vector<uint32_t> g_AiImprovedTerritoryQueue;
static std::vector<uint16_t> g_AiImprovedTerritoryMain;   /* per faction pass: steps from its main seeds */
static std::vector<uint16_t> g_AiImprovedTerritoryLimited; /* per faction pass: steps from its limited seeds */
static std::vector<uint16_t> g_AiImprovedTerritorySecond; /* steps of the nearest other faction than the owner */
static std::vector<uint16_t> g_AiImprovedTerritoryBestMain; /* steps from the owner's main seeds */
static std::vector<TerritoryCore::Field> g_AiImprovedTerritoryFieldClaims; /* v18e: the passes per field */
static std::vector<uint8_t> g_AiImprovedTerritoryCoreFlag; /* v18e: core land of the owner */
static const FieldGridAsset *g_AiImprovedTerritoryGrid = nullptr;
static uint32_t g_AiImprovedTerritoryWidth = 0;
static uint32_t g_AiImprovedTerritoryHeight = 0;
static uint32_t g_AiImprovedTerritoryTick = 0;
static uint64_t g_AiImprovedTerritorySignature = 0;
static bool g_AiImprovedTerritoryValid = false;
static uint32_t g_AiImprovedTerritoryFields[8];
static uint32_t g_AiImprovedTerritoryCoreFields[8];

static bool AiImproved_TerritoryModuleActive()
{
  return AiImproved_Module(AI_MODULE_RIDGES) && g_InGameRuntimeRoot != nullptr &&
         g_InGameRuntimeRoot->worldRuntime.fieldGrid != nullptr;
}

/* nearest field as FieldGrid_GetNearestTerrainPoint finds it; false outside the grid */
static bool AiImproved_TerritoryField(int64_t worldX,int64_t worldY,uint32_t width,uint32_t height,uint32_t *outIndex)
{
  const int64_t halfRow = FIXED_MUL_SHR(worldY,FIELD_GRID_WORLD_Y_TO_ROW_Q20,Q20_SHIFT + 1);
  const int64_t column = ((int64_t)FIXED_MUL_SHR(worldX,FIELD_GRID_WORLD_X_TO_COLUMN_Q20,Q20_SHIFT) - halfRow +
                          FIELD_GRID_CELL_Q12 / 2) >> Q12_SHIFT;
  const int64_t row = (halfRow * 2 + FIELD_GRID_CELL_Q12 / 2) >> Q12_SHIFT;
  if (column < 0 || row < 0 || column >= (int64_t)width || row >= (int64_t)height) {
    return false;
  }
  *outIndex = (uint32_t)row * width + (uint32_t)column;
  return true;
}

/* the six neighbours of a field: left/right, and two each in the rows above and below */
static const int s_AiImprovedTerritoryNeighbours[6][2] = {{1,0},{-1,0},{0,1},{-1,1},{0,-1},{1,-1}};

/* Steps over the ground from the faction's seeds of one kind (main: unlimited; else: limited to
   AI_IMPROVED_TERRITORY_PIONEER_STEPS) into distances; FAR where none reaches. */
static void AiImproved_TerritoryFlood(const FieldGridAsset *grid,int faction,bool limited,std::vector<uint16_t> &distances,
                                      const std::vector<uint8_t> *barrier = nullptr)
{
  const uint32_t width = grid->gridWidth;
  const uint32_t height = grid->gridHeight;
  distances.assign((size_t)width * height,AI_IMPROVED_TERRITORY_FAR);
  g_AiImprovedTerritoryQueue.clear();
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    uint32_t index;
    if (g_AiImprovedHeadquartersFaction[i] != faction || g_AiImprovedHeadquartersLimited[i] != limited ||
        !AiImproved_TerritoryField(g_AiImprovedHeadquartersX[i],g_AiImprovedHeadquartersY[i],width,height,&index) ||
        distances[index] == 0) {
      continue;
    }
    distances[index] = 0;
    g_AiImprovedTerritoryQueue.push_back(index);
  }
  for (size_t head = 0; head < g_AiImprovedTerritoryQueue.size(); head++) {
    const uint32_t index = g_AiImprovedTerritoryQueue[head];
    const uint16_t steps = distances[index];
    if (limited && steps >= AI_IMPROVED_TERRITORY_PIONEER_STEPS) {
      continue;
    }
    const int column = (int)(index % width);
    const int row = (int)(index / width);
    const Q12 here = grid->cells[index].terrainHeight;
    for (int n = 0; n < 6; n++) {
      const int c = column + s_AiImprovedTerritoryNeighbours[n][0];
      const int r = row + s_AiImprovedTerritoryNeighbours[n][1];
      if (c < 0 || r < 0 || c >= (int)width || r >= (int)height) continue;
      const uint32_t next = (uint32_t)r * width + (uint32_t)c;
      if (distances[next] != AI_IMPROVED_TERRITORY_FAR) continue;
      if (barrier != nullptr && (*barrier)[next] != 0) continue;
      const FieldGridCell *cell = &grid->cells[next];
      int32_t step = cell->terrainHeight - here;
      if (step < 0) step = -step;
      if (cell->waterSurfaceDelta > 0 || step > AI_IMPROVED_TERRITORY_STEP_Q12) continue;
      distances[next] = (uint16_t)(steps < 0xfffd ? steps + 1 : steps);
      g_AiImprovedTerritoryQueue.push_back(next);
    }
  }
}

/* ---- v17r: the outermost own walls are the border (ki.ini "mauergrenze", the user's word of 22. and 24.11.2026) ----
   The user's Sumpfland base of faction 1 ends at its walls (the wall at 72/-31 with towers at both ends closes it to
   the west); the ground alone gave it land far beyond, to 50/-30. Worked out on his ten sandbox maps: each faction's
   land is cut at its own walls, everything behind them is free land. Sumpfland faction 1: 3042 -> 1257 fields, none
   of his buildings cut off; on the other nine maps 0 to 3 % less land, none of his buildings cut off.
   - a wall row: wall pieces that come within 1.35 units of each other; towers right at its ends belong to it;
   - the row is a line one field wide (he puts tanks and power plants right behind his walls);
   - each row is lengthened at both ends by up to 2.5 units, until it meets a slope or water (at 72/-31: 1.9 units
     to the north, 1.8 to the south); longer (8 units) cut faction 2's base on s08 in two;
   - what the faction's seeds reach only across its own walls is no longer its land. */
static constexpr Q12 AI_IMPROVED_WALL_ROW_Q12 = 5530;      /* 1.35 units */
static constexpr Q12 AI_IMPROVED_WALL_EXTEND_Q12 = 10240;  /* 2.5 units */
static constexpr Q12 AI_IMPROVED_WALL_SAMPLE_Q12 = 614;    /* 0.15 units */
static std::vector<uint8_t> g_AiImprovedTerritoryBarrier;
static uint32_t g_AiImprovedWallCutFields[8];

static void AiImproved_MarkBarrier(Q12 x,Q12 y,uint32_t width,uint32_t height)
{
  uint32_t index;
  if (AiImproved_TerritoryField(x,y,width,height,&index)) {
    g_AiImprovedTerritoryBarrier[index] = 1;
  }
}

static void AiImproved_MarkBarrierLine(Q12 ax,Q12 ay,Q12 bx,Q12 by,uint32_t width,uint32_t height)
{
  const double dx = (double)(bx - ax), dy = (double)(by - ay);
  const double length = sqrt(dx * dx + dy * dy);
  const int samples = (int)(length / AI_IMPROVED_WALL_SAMPLE_Q12) + 1;
  for (int k = 0; k <= samples; k++) {
    const double t = (double)k / samples;
    AiImproved_MarkBarrier((Q12)(ax + dx * t),(Q12)(ay + dy * t),width,height);
  }
}

/* a slope or water stops the lengthening of a row: water, a step of more than 0.45 units from the previous field or
   to any neighbour */
static bool AiImproved_WallEndMeetsSlope(const FieldGridAsset *grid,uint32_t index,uint32_t previous)
{
  const uint32_t width = grid->gridWidth, height = grid->gridHeight;
  const FieldGridCell *cell = &grid->cells[index];
  if (cell->waterSurfaceDelta > 0) return true;
  int32_t step = cell->terrainHeight - grid->cells[previous].terrainHeight;
  if (step < 0) step = -step;
  if (step > AI_IMPROVED_TERRITORY_STEP_Q12) return true;
  const int column = (int)(index % width), row = (int)(index / width);
  for (int n = 0; n < 6; n++) {
    const int c = column + s_AiImprovedTerritoryNeighbours[n][0];
    const int r = row + s_AiImprovedTerritoryNeighbours[n][1];
    if (c < 0 || r < 0 || c >= (int)width || r >= (int)height) return true;
    int32_t s = grid->cells[(uint32_t)r * width + (uint32_t)c].terrainHeight - cell->terrainHeight;
    if (s < 0) s = -s;
    if (s > AI_IMPROVED_TERRITORY_STEP_Q12) return true;
  }
  return false;
}

static bool AiImproved_WallBorderActive()
{
  return AiImproved_Module(AI_MODULE_WALL_BORDER);
}

static void AiImproved_CutLandAtOwnWalls(const FieldGridAsset *grid)
{
  const uint32_t width = grid->gridWidth, height = grid->gridHeight;
  const size_t count = (size_t)width * height;
  for (int f = 0; f < 8; f++) g_AiImprovedWallCutFields[f] = 0;
  if (!AiImproved_WallBorderActive()) return;
  for (int f = 1; f <= 7; f++) {
    uint32_t members[AI_IMPROVED_WALLS_MAX];
    uint32_t pieces = 0;
    for (uint32_t i = 0; i < g_AiImprovedWallCount; i++) {
      if (g_AiImprovedWallFaction[i] == f && !g_AiImprovedWallTower[i]) members[pieces++] = i;
    }
    if (pieces == 0) continue;
    g_AiImprovedTerritoryBarrier.assign(count,0);
    /* rows: union-find over the wall pieces */
    static uint32_t parent[AI_IMPROVED_WALLS_MAX];
    for (uint32_t a = 0; a < pieces; a++) parent[a] = a;
    auto find = [](uint32_t a) {
      while (parent[a] != a) { parent[a] = parent[parent[a]]; a = parent[a]; }
      return a;
    };
    auto near = [](uint32_t i,uint32_t j) {
      const int64_t dx = (int64_t)g_AiImprovedWallX[i] - g_AiImprovedWallX[j];
      const int64_t dy = (int64_t)g_AiImprovedWallY[i] - g_AiImprovedWallY[j];
      return dx * dx + dy * dy < (int64_t)AI_IMPROVED_WALL_ROW_Q12 * AI_IMPROVED_WALL_ROW_Q12;
    };
    for (uint32_t a = 0; a < pieces; a++) {
      AiImproved_MarkBarrier(g_AiImprovedWallX[members[a]],g_AiImprovedWallY[members[a]],width,height);
      for (uint32_t b = a + 1; b < pieces; b++) {
        if (!near(members[a],members[b])) continue;
        AiImproved_MarkBarrierLine(g_AiImprovedWallX[members[a]],g_AiImprovedWallY[members[a]],g_AiImprovedWallX[members[b]],
                                   g_AiImprovedWallY[members[b]],width,height);
        const uint32_t ra = find(a), rb = find(b);
        if (ra != rb) parent[ra] = rb;
      }
    }
    for (uint32_t a = 0; a < pieces; a++) {
      if (find(a) != a) continue;
      /* the ends of this row: its pieces and the towers right beside them */
      uint32_t ends[64];
      uint32_t endCount = 0;
      for (uint32_t b = 0; b < pieces && endCount < 64; b++) {
        if (find(b) == a) ends[endCount++] = members[b];
      }
      const uint32_t rowPieces = endCount;
      for (uint32_t t = 0; t < g_AiImprovedWallCount && endCount < 64; t++) {
        if (g_AiImprovedWallFaction[t] != f || !g_AiImprovedWallTower[t]) continue;
        bool beside = false;
        for (uint32_t e = 0; e < rowPieces; e++) {
          if (near(t,ends[e])) {
            beside = true;
            AiImproved_MarkBarrierLine(g_AiImprovedWallX[ends[e]],g_AiImprovedWallY[ends[e]],g_AiImprovedWallX[t],
                                       g_AiImprovedWallY[t],width,height);
          }
        }
        if (beside) ends[endCount++] = t;
      }
      if (endCount < 2) continue;
      /* lengthen the row at both ends (the farthest pair) until it meets a slope or water, at most 2.5 units */
      uint32_t ea = ends[0], eb = ends[1];
      int64_t best = -1;
      for (uint32_t i = 0; i < endCount; i++) {
        for (uint32_t j = i + 1; j < endCount; j++) {
          const int64_t dx = (int64_t)g_AiImprovedWallX[ends[i]] - g_AiImprovedWallX[ends[j]];
          const int64_t dy = (int64_t)g_AiImprovedWallY[ends[i]] - g_AiImprovedWallY[ends[j]];
          if (dx * dx + dy * dy > best) { best = dx * dx + dy * dy; ea = ends[i]; eb = ends[j]; }
        }
      }
      const double length = sqrt((double)best);
      if (length < Q12_ONE / 2) continue;
      const double ux = (double)(g_AiImprovedWallX[eb] - g_AiImprovedWallX[ea]) / length;
      const double uy = (double)(g_AiImprovedWallY[eb] - g_AiImprovedWallY[ea]) / length;
      for (int side = 0; side < 2; side++) {
        const uint32_t from = side == 0 ? eb : ea;
        const double dx = side == 0 ? ux : -ux, dy = side == 0 ? uy : -uy;
        uint32_t previous;
        if (!AiImproved_TerritoryField(g_AiImprovedWallX[from],g_AiImprovedWallY[from],width,height,&previous)) continue;
        for (double t = 0.2 * Q12_ONE; t <= AI_IMPROVED_WALL_EXTEND_Q12; t += 0.2 * Q12_ONE) {
          uint32_t index;
          if (!AiImproved_TerritoryField((Q12)(g_AiImprovedWallX[from] + dx * t),(Q12)(g_AiImprovedWallY[from] + dy * t),
                                         width,height,&index)) {
            break;
          }
          if (index == previous) continue;
          if (AiImproved_WallEndMeetsSlope(grid,index,previous)) break;
          g_AiImprovedTerritoryBarrier[index] = 1;
          previous = index;
        }
      }
    }
    /* the faction's own seeds stay open, and what they reach without crossing its walls stays its land */
    for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
      uint32_t index;
      if (g_AiImprovedHeadquartersFaction[i] != f ||
          !AiImproved_TerritoryField(g_AiImprovedHeadquartersX[i],g_AiImprovedHeadquartersY[i],width,height,&index)) {
        continue;
      }
      g_AiImprovedTerritoryBarrier[index] = 0;
      const int column = (int)(index % width), row = (int)(index / width);
      for (int n = 0; n < 6; n++) {
        const int c = column + s_AiImprovedTerritoryNeighbours[n][0];
        const int r = row + s_AiImprovedTerritoryNeighbours[n][1];
        if (c >= 0 && r >= 0 && c < (int)width && r < (int)height) {
          g_AiImprovedTerritoryBarrier[(uint32_t)r * width + (uint32_t)c] = 0;
        }
      }
    }
    AiImproved_TerritoryFlood(grid,f,false,g_AiImprovedTerritoryMain,&g_AiImprovedTerritoryBarrier);
    AiImproved_TerritoryFlood(grid,f,true,g_AiImprovedTerritoryLimited,&g_AiImprovedTerritoryBarrier);
    for (size_t i = 0; i < count; i++) {
      if ((g_AiImprovedTerritory[i] & 7) == f && g_AiImprovedTerritoryMain[i] == AI_IMPROVED_TERRITORY_FAR &&
          g_AiImprovedTerritoryLimited[i] == AI_IMPROVED_TERRITORY_FAR) {
        g_AiImprovedTerritory[i] = 0;
        g_AiImprovedWallCutFields[f]++;
      }
    }
  }
}

static void AiImproved_RefreshTerritory()
{
  const FieldGridAsset *grid = g_InGameRuntimeRoot->worldRuntime.fieldGrid;
  const uint32_t now = AiImproved_GameTicks();
  const uint32_t width = grid->gridWidth;
  const uint32_t height = grid->gridHeight;
  uint64_t signature = g_AiImprovedHeadquartersCount;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    signature = signature * 1000003u + (uint64_t)(uint32_t)g_AiImprovedHeadquartersX[i] * 31u +
                (uint64_t)(uint32_t)g_AiImprovedHeadquartersY[i] * 17u + (uint64_t)g_AiImprovedHeadquartersFaction[i] +
                (uint64_t)(uint32_t)g_AiImprovedHeadquartersSlot[i] * 7u;
  }
  if (g_AiImprovedTerritoryValid && g_AiImprovedTerritoryGrid == grid && g_AiImprovedTerritoryWidth == width &&
      g_AiImprovedTerritoryHeight == height && g_AiImprovedTerritorySignature == signature &&
      AiImproved_TicksSince(now,g_AiImprovedTerritoryTick) >= 0 &&
      AiImproved_TicksSince(now,g_AiImprovedTerritoryTick) < (int32_t)AI_IMPROVED_TERRITORY_REFRESH_TICKS) {
    return;
  }
  const bool seedsChanged = !g_AiImprovedTerritoryValid || g_AiImprovedTerritorySignature != signature;
  const size_t count = (size_t)width * height;
  /* the main headquarters of each faction is its oldest one (lowest army slot, the start headquarters of the
     mission; a start area of units counts below every headquarters); a second headquarters claims land only around
     itself like a pioneer base - in the Sumpfland run of 23.11.2026 faction 2 put its reserve headquarters at the
     edge of its land (far from the first, as it should) and the new headquarters took half of faction 3's land */
  int mainSlot[8];
  for (int f = 0; f < 8; f++) mainSlot[f] = INT32_MAX;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    const int f = g_AiImprovedHeadquartersFaction[i] & 7;
    if (!g_AiImprovedHeadquartersPioneer[i] && g_AiImprovedHeadquartersSlot[i] >= 0 &&
        g_AiImprovedHeadquartersSlot[i] < mainSlot[f]) {
      mainSlot[f] = g_AiImprovedHeadquartersSlot[i];
    }
  }
  bool present[8] = {false,false,false,false,false,false,false,false};
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    const int f = g_AiImprovedHeadquartersFaction[i] & 7;
    g_AiImprovedHeadquartersLimited[i] = g_AiImprovedHeadquartersPioneer[i] ||
                                         (mainSlot[f] != INT32_MAX && g_AiImprovedHeadquartersSlot[i] != mainSlot[f]);
    present[f] = f != 0;
  }
  /* each faction's steps (main and limited seeds); v18e (TerritoryCore): the main seeds' land comes first, a pioneer
     base or further headquarters only claims fields no main seed reaches */
  g_AiImprovedTerritory.assign(count,0);
  g_AiImprovedTerritoryFieldClaims.assign(count,TerritoryCore::Field());
  g_AiImprovedTerritoryBestMain.assign(count,AI_IMPROVED_TERRITORY_FAR);
  g_AiImprovedTerritorySecond.assign(count,AI_IMPROVED_TERRITORY_FAR);
  g_AiImprovedTerritoryCoreFlag.assign(count,0);
  g_AiImprovedTerritoryQueue.reserve(count);
  for (int f = 1; f <= 7; f++) {
    if (!present[f]) continue;
    AiImproved_TerritoryFlood(grid,f,false,g_AiImprovedTerritoryMain);
    AiImproved_TerritoryFlood(grid,f,true,g_AiImprovedTerritoryLimited);
    for (size_t i = 0; i < count; i++) {
      TerritoryCore::Add(g_AiImprovedTerritoryFieldClaims[i],f,g_AiImprovedTerritoryMain[i],
                         g_AiImprovedTerritoryLimited[i]);
    }
  }
  for (size_t i = 0; i < count; i++) {
    const TerritoryCore::Claim claim = TerritoryCore::Decide(g_AiImprovedTerritoryFieldClaims[i]);
    if (claim.owner == 0) continue;
    g_AiImprovedTerritory[i] = (uint8_t)(claim.owner | (claim.fromPioneer ? AI_IMPROVED_TERRITORY_FROM_PIONEER : 0));
    g_AiImprovedTerritoryBestMain[i] = claim.ownMain;
    g_AiImprovedTerritorySecond[i] = claim.otherNearest;
    g_AiImprovedTerritoryCoreFlag[i] = claim.core ? 1 : 0;
  }
  /* v17r: each faction's land ends at its own outermost walls */
  AiImproved_CutLandAtOwnWalls(grid);
  for (int f = 0; f < 8; f++) {
    g_AiImprovedTerritoryFields[f] = 0;
    g_AiImprovedTerritoryCoreFields[f] = 0;
  }
  for (size_t i = 0; i < count; i++) {
    /* core: 40 % of the way from the main headquarters to the nearest other faction, 3 * own <= 2 * other */
    if ((g_AiImprovedTerritory[i] & 7) != 0 && g_AiImprovedTerritoryCoreFlag[i] != 0) {
      g_AiImprovedTerritory[i] |= AI_IMPROVED_TERRITORY_CORE;
      g_AiImprovedTerritoryCoreFields[g_AiImprovedTerritory[i] & 7]++;
    }
    g_AiImprovedTerritoryFields[g_AiImprovedTerritory[i] & 7]++;
  }
  g_AiImprovedTerritoryGrid = grid;
  g_AiImprovedTerritoryWidth = width;
  g_AiImprovedTerritoryHeight = height;
  g_AiImprovedTerritoryTick = now;
  g_AiImprovedTerritorySignature = signature;
  g_AiImprovedTerritoryValid = true;
  /* v17r: the protocol notes when a faction's walls cut its land anew (at least 50 fields more or less) */
  static uint32_t s_loggedCut[8];
  if (seedsChanged) {
    for (int f = 0; f < 8; f++) s_loggedCut[f] = 0;
  }
  for (int f = 1; f <= 7; f++) {
    const uint32_t cut = g_AiImprovedWallCutFields[f];
    if (cut + 50 <= s_loggedCut[f] || cut >= s_loggedCut[f] + 50) {
      uint32_t pieces = 0;
      for (uint32_t i = 0; i < g_AiImprovedWallCount; i++) {
        pieces += g_AiImprovedWallFaction[i] == f && !g_AiImprovedWallTower[i] ? 1u : 0u;
      }
      AiImproved_Log("Partei %d: Land endet an den eigenen Mauern (%u Mauerstuecke): %u Felder dahinter frei, eigenes "
                     "Land %u (Kernland %u)",f,pieces,cut,g_AiImprovedTerritoryFields[f],g_AiImprovedTerritoryCoreFields[f]);
      s_loggedCut[f] = cut;
    }
  }
  if (seedsChanged) {
    char seeds[700];
    size_t used = 0;
    seeds[0] = 0;
    for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount && used + 40 < sizeof seeds; i++) {
      int written = snprintf(seeds + used,sizeof seeds - used,"%sP%d %d/%d%s",i == 0 ? "" : ", ",
                             (int)g_AiImprovedHeadquartersFaction[i],(int)(g_AiImprovedHeadquartersX[i] / Q12_ONE),
                             (int)(g_AiImprovedHeadquartersY[i] / Q12_ONE),
                             g_AiImprovedHeadquartersPioneer[i] ? " (Pionierbasis)" :
                             g_AiImprovedHeadquartersSlot[i] == AI_IMPROVED_START_AREA_SLOT ? " (Startplatz)" :
                             g_AiImprovedHeadquartersSlot[i] == AI_IMPROVED_LOST_HQ_SLOT ? " (HQ verloren)" :
                             g_AiImprovedHeadquartersLimited[i] ? " (weiteres HQ)" : "");
      if (written < 0) break;
      used += (size_t)written;
    }
    AiImproved_Log("Gebiete nach Gelaende (Huegelketten, Steilhaenge, Wasser), Felder je Partei (Kernland): "
                   "1: %u (%u), 2: %u (%u), 3: %u (%u), 4: %u (%u), 5: %u (%u), 6: %u (%u), 7: %u (%u), ohne: %u; "
                   "HQs und Pionierbasen: %s",
                   g_AiImprovedTerritoryFields[1],g_AiImprovedTerritoryCoreFields[1],g_AiImprovedTerritoryFields[2],
                   g_AiImprovedTerritoryCoreFields[2],g_AiImprovedTerritoryFields[3],g_AiImprovedTerritoryCoreFields[3],
                   g_AiImprovedTerritoryFields[4],g_AiImprovedTerritoryCoreFields[4],g_AiImprovedTerritoryFields[5],
                   g_AiImprovedTerritoryCoreFields[5],g_AiImprovedTerritoryFields[6],g_AiImprovedTerritoryCoreFields[6],
                   g_AiImprovedTerritoryFields[7],g_AiImprovedTerritoryCoreFields[7],g_AiImprovedTerritoryFields[0],
                   seeds);
  }
}

bool AiImproved_TerritoryRuleActive()
{
  return AiImproved_TerritoryModuleActive();
}

/* The land value of the field at the point for this faction, or -1: the rule does not apply (module off, no land
   of the faction - the original rule then). */
static int AiImproved_LandValue(int factionIndex,Q12 worldX,Q12 worldY)
{
  if (!AiImproved_TerritoryModuleActive() || factionIndex < 1 || factionIndex > 7) {
    return -1;
  }
  AiImproved_RefreshTerritory();
  if (g_AiImprovedTerritoryFields[factionIndex] == 0) {
    return -1; /* no headquarters, pioneer base or start area: the original rule */
  }
  uint32_t index;
  if (!AiImproved_TerritoryField(worldX,worldY,g_AiImprovedTerritoryWidth,g_AiImprovedTerritoryHeight,&index)) {
    return 0;
  }
  return g_AiImprovedTerritory[index];
}

bool AiImproved_InOwnLand(int factionIndex,Q12 worldX,Q12 worldY)
{
  const int land = AiImproved_LandValue(factionIndex,worldX,worldY);
  return land < 0 || (land & 7) == factionIndex;
}

/* v18e: the point lies in the land of another faction (not in the own land, not in nobody's land); false with the
   module off or without land of the faction. For the wall rows and towers of the map file. */
bool AiImproved_InForeignLand(int factionIndex,Q12 worldX,Q12 worldY)
{
  const int land = AiImproved_LandValue(factionIndex,worldX,worldY);
  return land >= 0 && (land & 7) != 0 && (land & 7) != factionIndex;
}

bool AiImproved_InOwnHeadquartersLand(int factionIndex,Q12 worldX,Q12 worldY)
{
  const int land = AiImproved_LandValue(factionIndex,worldX,worldY);
  return land < 0 || ((land & 7) == factionIndex && (land & AI_IMPROVED_TERRITORY_FROM_PIONEER) == 0);
}

bool AiImproved_InCoreLand(int factionIndex,Q12 worldX,Q12 worldY)
{
  const int land = AiImproved_LandValue(factionIndex,worldX,worldY);
  return land < 0 || ((land & 7) == factionIndex && (land & AI_IMPROVED_TERRITORY_CORE) != 0);
}

/* v17q: buildings that keep to the core land: headquarters, factories, airport, laboratories */
bool AiImproved_NeedsCoreLand(PckArmyAssetIdCatalog armyAssetId)
{
  const uint32_t id = (uint32_t)armyAssetId;
  return (id >= (uint32_t)ARM_0300_BUILDING_MDL0301 && id <= (uint32_t)ARM_0306_BUILDING_MDL0310) ||
         (id >= (uint32_t)ARM_0320_BUILDING_MDL0311 && id <= (uint32_t)ARM_0323_BUILDING_MDL0328);
}

/* ---- v17q: the gathering place (ki.ini module "sammelplatz", the user's wish of 23.11.2026) ----
   "auf den Karten kann man sehen, dass ein groesserer runder Platz frei ist, wo am besten keine Gebaeude hinkommen
   sollen" - the free place in front of the factories where the units gather and drive out. In the user's bases the
   largest free circle has 2 to 6 units (median 3) to the next building and lies 2 to 9 units from the headquarters.
   Once the faction's heavy factory stands (at the latest after 30 minutes), a circle of 3 units, at least 70 % of it
   even, free of buildings, water and deposits, in the own core land, 4 to 10 units from the headquarters, toward
   the nearest other base and on a route of the map file out of the base, is kept free: no building of the faction
   gets its middle into it. It is chosen again when the main headquarters moves. */
static constexpr int64_t AI_IMPROVED_GATHERING_RADIUS_Q12 = 3 * (int64_t)Q12_ONE;

static bool AiImproved_GatheringModuleActive()
{
  return AiImproved_Module(AI_MODULE_GATHERING) && g_InGameRuntimeRoot != nullptr &&
         g_InGameRuntimeRoot->worldRuntime.fieldGrid != nullptr;
}

/* a field of a gathering place: 0 even, 1 steep (a step of more than 0.45 units to a neighbour), 2 not at all
   (water, a deposit, the edge of the map) */
static int AiImproved_GatheringField(const FieldGridAsset *grid,uint32_t index)
{
  const uint32_t width = grid->gridWidth;
  const FieldGridCell *cell = &grid->cells[index];
  if (cell->waterSurfaceDelta > 0 || Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) {
    return 2;
  }
  const int column = (int)(index % width);
  const int row = (int)(index / width);
  for (int n = 0; n < 6; n++) {
    const int c = column + s_AiImprovedTerritoryNeighbours[n][0];
    const int r = row + s_AiImprovedTerritoryNeighbours[n][1];
    if (c < 0 || r < 0 || c >= (int)width || r >= (int)grid->gridHeight) return 2;
    int32_t step = grid->cells[(uint32_t)r * width + (uint32_t)c].terrainHeight - cell->terrainHeight;
    if (step < 0) step = -step;
    if (step > AI_IMPROVED_TERRITORY_STEP_Q12) return 1;
  }
  return 0;
}

static bool AiImproved_BuildingEnabled(PckArmyAssetIdCatalog armyAssetId);
static bool AiImproved_IsEnergyConsumerBuilding(uint32_t id);

/* the place is chosen once the faction's heavy factory stands (or none is allowed), at the latest after 30 minutes:
   chosen with the headquarters alone, it took the flat ground the factories need (test of 23.11.2026, Massiver
   Angriff: faction 2's place at 67/-28, where the user put his factories, and no heavy factory for an hour) */
static bool AiImproved_GatheringPlaceDue()
{
  bool heavyPossible = false;
  for (uint32_t id = ARM_0302_BUILDING_MDL0300; id <= ARM_0305_BUILDING_MDL0317; id++) {
    if (AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)id) != 0) {
      return true;
    }
    heavyPossible = heavyPossible || AiImproved_BuildingEnabled((PckArmyAssetIdCatalog)id);
  }
  return !heavyPossible || AiImproved_GameTicks() >= 30u * 60u * AI_IMPROVED_TICKS_PER_SECOND;
}

static void AiImproved_ChooseGatheringPlace(int factionIndex)
{
  AiImprovedGatheringPlace &place = g_AiImprovedGathering[factionIndex & 7];
  if (!place.tried && !AiImproved_GatheringPlaceDue()) {
    return;
  }
  /* the faction's main headquarters (its oldest) and the nearest other faction's main seed */
  int best = -1;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    if (g_AiImprovedHeadquartersFaction[i] == factionIndex && !g_AiImprovedHeadquartersPioneer[i] &&
        g_AiImprovedHeadquartersSlot[i] != AI_IMPROVED_START_AREA_SLOT &&
        g_AiImprovedHeadquartersSlot[i] != AI_IMPROVED_LOST_HQ_SLOT &&
        (best < 0 || g_AiImprovedHeadquartersSlot[i] < g_AiImprovedHeadquartersSlot[best])) {
      best = (int)i;
    }
  }
  if (best < 0) {
    return; /* no headquarters yet */
  }
  const Q12 hqX = g_AiImprovedHeadquartersX[best];
  const Q12 hqY = g_AiImprovedHeadquartersY[best];
  const uint32_t now = AiImproved_GameTicks();
  const bool sameHeadquarters = place.tried && place.headquartersX == hqX && place.headquartersY == hqY;
  if (sameHeadquarters && place.givenUp) {
    if (place.choices >= AI_IMPROVED_GATHERING_CHOICES ||
        AiImproved_TicksSince(now,place.givenUpTick) < (int32_t)(AI_IMPROVED_GATHERING_RETRY_SECONDS * AI_IMPROVED_TICKS_PER_SECOND)) {
      return;
    }
    for (uint32_t i = 0; i < g_AiWorkspace04Count; i++) {
      if (AiImproved_IsEnergyConsumerBuilding((uint32_t)g_AiWorkspace04RequestedAssets[i].armyAssetId)) {
        return; /* a factory, laboratory or the airport still waits */
      }
    }
  }
  else if (sameHeadquarters &&
           (place.found || AiImproved_TicksSince(now,place.triedTick) < (int32_t)(120 * AI_IMPROVED_TICKS_PER_SECOND))) {
    return;
  }
  const bool again = sameHeadquarters && !place.found && !place.givenUp;
  const uint8_t choices = sameHeadquarters ? place.choices : 0;
  place = AiImprovedGatheringPlace();
  place.choices = choices;
  place.tried = true;
  place.triedTick = now == 0 ? 1 : now;
  place.headquartersX = hqX;
  place.headquartersY = hqY;
  const FieldGridAsset *grid = g_InGameRuntimeRoot->worldRuntime.fieldGrid;
  /* toward the nearest other faction, else toward the middle of the map */
  double towardX = 0.0;
  double towardY = 0.0;
  double nearest = 1e300;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    if (g_AiImprovedHeadquartersFaction[i] == factionIndex || g_AiImprovedHeadquartersPioneer[i]) continue;
    const double dx = (double)(g_AiImprovedHeadquartersX[i] - hqX);
    const double dy = (double)(g_AiImprovedHeadquartersY[i] - hqY);
    if (dx * dx + dy * dy < nearest) {
      nearest = dx * dx + dy * dy;
      towardX = dx;
      towardY = dy;
    }
  }
  if (nearest == 1e300) {
    const FieldGridCell *middle = &grid->cells[(size_t)(grid->gridHeight / 2) * grid->gridWidth + grid->gridWidth / 2];
    towardX = (double)(middle->worldX - hqX);
    towardY = (double)(middle->worldY - hqY);
  }
  const double towardLength = sqrt(towardX * towardX + towardY * towardY);
  const int64_t radius = AI_IMPROVED_GATHERING_RADIUS_Q12;
  const int64_t keepOff = radius + Q12_ONE; /* the buildings' own size */
  double bestScore = -1e300;
  uint32_t bestLargeSites = 0;
  const uint32_t count = grid->gridWidth * grid->gridHeight;
  for (uint32_t c = 0; c < count; c++) {
    const FieldGridCell *cell = &grid->cells[c];
    const int64_t dx = (int64_t)cell->worldX - hqX;
    const int64_t dy = (int64_t)cell->worldY - hqY;
    const int64_t d2 = dx * dx + dy * dy;
    if (d2 < 16 * (int64_t)Q12_ONE * Q12_ONE || d2 > 100 * (int64_t)Q12_ONE * Q12_ONE) continue;
    if (AiImproved_TerritoryModuleActive() && !AiImproved_InCoreLand(factionIndex,cell->worldX,cell->worldY)) continue;
    /* no building within the circle (own and foreign ones of this pass) */
    bool blocked = false;
    for (uint32_t k = 0; k < g_AiImprovedOwnStructureCount && !blocked; k++) {
      const int64_t ox = (int64_t)g_AiImprovedOwnStructureX[k] - cell->worldX;
      const int64_t oy = (int64_t)g_AiImprovedOwnStructureY[k] - cell->worldY;
      blocked = ox * ox + oy * oy < keepOff * keepOff;
    }
    for (uint32_t k = 0; k < g_AiImprovedForeignCount && !blocked; k++) {
      const int64_t ox = (int64_t)g_AiImprovedForeignX[k] - cell->worldX;
      const int64_t oy = (int64_t)g_AiImprovedForeignY[k] - cell->worldY;
      blocked = ox * ox + oy * oy < keepOff * keepOff;
    }
    if (blocked) continue;
    /* no water and no deposit within the circle, the middle and at least 70 % of it even (the user's map of
       Massiver Angriff is rough: around the headquarters half of the fields have a steep step to a neighbour, and
       a circle that is even all over was found for one faction of five) */
    const int centerColumn = (int)(c % grid->gridWidth);
    const int centerRow = (int)(c / grid->gridWidth);
    if (AiImproved_GatheringField(grid,c) != 0) continue;
    uint32_t fields = 0;
    uint32_t even = 0;
    for (int r = centerRow - 8; r <= centerRow + 8 && !blocked; r++) {
      for (int col = centerColumn - 8; col <= centerColumn + 8 && !blocked; col++) {
        if (r < 0 || col < 0 || r >= (int)grid->gridHeight || col >= (int)grid->gridWidth) {
          blocked = true;
          break;
        }
        const uint32_t index = (uint32_t)r * grid->gridWidth + (uint32_t)col;
        const int64_t ex = (int64_t)grid->cells[index].worldX - cell->worldX;
        const int64_t ey = (int64_t)grid->cells[index].worldY - cell->worldY;
        if (ex * ex + ey * ey > radius * radius) continue;
        const int kind = AiImproved_GatheringField(grid,index);
        blocked = kind == 2;
        fields++;
        even += kind == 0 ? 1u : 0u;
      }
    }
    if (blocked || even * 10 < fields * 7) continue;
    const double distance = sqrt((double)d2) / (double)Q12_ONE;
    const double toward = towardLength > 0.0 ? ((double)dx * towardX + (double)dy * towardY) /
                                               (sqrt((double)d2) * towardLength) : 0.0;
    /* on a route of the map file out of the base: the units gather where they drive out, and the circle mostly
       covers the strip along the route that is kept free anyway (first test: the place took the flat ground of
       faction 2's factories on Massiver Angriff) */
    const int64_t route = AiMapSites_RouteDistanceAt(cell->worldX,cell->worldY,(FactionRuntimeIndex)factionIndex);
    const double offRoute = route == INT64_MAX ? 0.0 : (double)route / (double)Q12_ONE;
    /* not on the sites of the large buildings (workspace 10 of this pass): the second test still put faction 2's
       place on the flat ground of its factories (67/-28), and the walker factory, the airport and the second HQ
       found no place (57 buildings at minute 65 against 67 without the place). The user's own free circle there
       lies elsewhere. */
    uint32_t largeSites = 0;
    for (uint32_t k = 0; k < g_AiWorkspace10Count; k++) {
      const FieldGridCell *large = g_AiWorkspace10Cells[k];
      if (large == nullptr) continue;
      const int64_t lx = (int64_t)large->worldX - cell->worldX;
      const int64_t ly = (int64_t)large->worldY - cell->worldY;
      largeSites += lx * lx + ly * ly < keepOff * keepOff ? 1u : 0u;
    }
    const double score = 10.0 * toward - fabs(distance - 7.0) - 6.0 * offRoute - 5.0 * (double)largeSites;
    if (score > bestScore) {
      bestScore = score;
      bestLargeSites = largeSites;
      place.found = true;
      place.x = cell->worldX;
      place.y = cell->worldY;
    }
  }
  if (place.found) {
    place.choices++;
    AiImproved_Log("Partei %d: Sammelplatz bei %d/%d (Radius 3, %d Felder vom HQ, %u Plaetze fuer grosse Gebaeude "
                   "darin) bleibt frei",factionIndex,(int)(place.x / Q12_ONE),(int)(place.y / Q12_ONE),
                   (int)(sqrt((double)(place.x - hqX) * (double)(place.x - hqX) +
                              (double)(place.y - hqY) * (double)(place.y - hqY)) / (double)Q12_ONE),bestLargeSites);
  }
  else if (!again) {
    AiImproved_Log("Partei %d: kein freier ebener Platz fuer einen Sammelplatz (4 bis 10 Felder vom HQ)",factionIndex);
  }
}

bool AiImproved_InGatheringPlace(int factionIndex,Q12 worldX,Q12 worldY,int64_t marginQ12)
{
  if (!AiImproved_GatheringModuleActive() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const AiImprovedGatheringPlace &place = g_AiImprovedGathering[factionIndex];
  if (!place.found) {
    return false;
  }
  const int64_t dx = (int64_t)worldX - place.x;
  const int64_t dy = (int64_t)worldY - place.y;
  const int64_t reach = AI_IMPROVED_GATHERING_RADIUS_Q12 + marginQ12;
  return dx * dx + dy * dy < reach * reach;
}

/* The gathering place gives way: when a bought factory, laboratory or the airport has waited 4 minutes for its
   place and the gathering place takes large sites, the faction drops its gathering place for this HQ. The
   factories come first; in a narrow base there is no room for both (the user's bases: every one has all
   factories). Without large sites in the circle the wait has another cause (test of 23.11.2026, Mittelpunkt: an
   airport waited beside a place without large sites), and the place stays. */
void AiImproved_KeepGatheringPlace(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || !AiImproved_GatheringModuleActive() || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  AiImprovedGatheringPlace &place = g_AiImprovedGathering[factionIndex];
  if (!place.found) {
    place.waitAsset = 0;
    return;
  }
  const uint32_t now = AiImproved_GameTicks();
  uint32_t first = 0;
  bool stillWaiting = false;
  for (uint32_t i = 0; i < g_AiWorkspace04Count; i++) {
    const uint32_t id = (uint32_t)g_AiWorkspace04RequestedAssets[i].armyAssetId;
    /* Levels 5 and up: a power plant waits as well, and first of all: without it no factory is bought, so none ever
       waited and the place stayed (Lucas 03, faction 5: 59 of 99 sites in the circle, one power plant all game) */
    const bool powerPlant = id == (uint32_t)ARM_0310_BUILDING_MDL0305 &&
                            AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING;
    if (!powerPlant && !AiImproved_IsEnergyConsumerBuilding(id)) continue;
    if (first == 0 || powerPlant) first = id;
    stillWaiting = stillWaiting || id == place.waitAsset;
  }
  if (!stillWaiting) {
    place.waitAsset = first;
    place.waitTick = now == 0 ? 1 : now;
    return;
  }
  const int32_t patience = place.waitAsset == (uint32_t)ARM_0310_BUILDING_MDL0305 ? 90 : 240;
  if (AiImproved_TicksSince(now,place.waitTick) < patience * (int32_t)AI_IMPROVED_TICKS_PER_SECOND ||
      g_AiImprovedGatheringLargeBlockedBy[factionIndex] == 0) {
    return;
  }
  AiImproved_Log("Partei %d: Sammelplatz bei %d/%d aufgegeben: ARM %u findet seit %d Sekunden keinen Platz, der "
                 "Sammelplatz nimmt %u Plaetze fuer grosse Gebaeude",(int)factionIndex,(int)(place.x / Q12_ONE),
                 (int)(place.y / Q12_ONE),place.waitAsset,(int)patience,g_AiImprovedGatheringLargeBlockedBy[factionIndex]);
  place.found = false;
  place.givenUp = true;
  place.givenUpTick = now == 0 ? 1 : now;
  place.waitAsset = 0;
}

static bool AiImproved_BaseSiteInsideBaseFor(Q12 worldX,Q12 worldY,bool large)
{
  if (AiPrimaryWorkspace_IsPointOutsideAllEntryExtents(worldY,worldX)) {
    return false;
  }
  /* v17q: the gathering place stays free: no building's middle within 3 units of it, as in the user's bases (the
     largest free circle there has 2 to 6 units, median 3, from its middle to the nearest building's middle). It is
     chosen after the lists (AiImproved_AfterWorkspacesRebuilt). */
  if (AiImproved_InGatheringPlace(g_AiImprovedPlanningFaction,worldX,worldY,0)) {
    g_AiImprovedGatheringSitesBlocked++;
    g_AiImprovedGatheringLargeBlocked += large ? 1u : 0u;
    return false;
  }
  if (!AiImproved_TerritoryModuleActive()) {
    return true;
  }
  if (AiImproved_InOwnLand(g_AiImprovedPlanningFaction,worldX,worldY)) {
    g_AiImprovedRidgeSitesTaken++;
    return true;
  }
  /* v18o zweite_basis: the land of the second base is the faction's, unless another faction claims it */
  if (large && AiImproved_SecondBaseLargeSite(worldX,worldY) == 1) {
    g_AiImprovedRidgeSitesTaken++;
    return true;
  }
  g_AiImprovedRidgeSitesBlocked++;
  return false;
}

bool AiImproved_BaseSiteInsideBase(Q12 worldX,Q12 worldY)
{
  return AiImproved_BaseSiteInsideBaseFor(worldX,worldY,false);
}

bool AiImproved_LargeBaseSiteInsideBase(Q12 worldX,Q12 worldY)
{
  return AiImproved_BaseSiteInsideBaseFor(worldX,worldY,true);
}

/* Grace period: whether a human object at worldX/worldY stands in the base of AI faction factionIndex: within
   AI_IMPROVED_GRACE_BASE_RADIUS of one of its core buildings and nearer to that core than to every building of its
   own faction (where the bases touch, the human's own base is not the AI's). A building does not count itself
   (objectSlot). Without the building list (before the first planning pass after loading) nothing counts. */
static bool AiImproved_HumanObjectInAiBase(int factionIndex,int humanFaction,Q12 worldX,Q12 worldY,int objectSlot)
{
  if (factionIndex < 1 || factionIndex > 7 || !g_AiImprovedHumanStructuresValid) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  int64_t radiusSquared = AI_IMPROVED_GRACE_BASE_RADIUS_Q12 * AI_IMPROVED_GRACE_BASE_RADIUS_Q12;
  int64_t nearestCore = INT64_MAX;
  for (uint32_t i = 0; i < memory->corePositionCount; i++) {
    int64_t distance = AiImproved_DistanceSquared(worldX,worldY,memory->coreX[i],memory->coreY[i]);
    if (distance < nearestCore) nearestCore = distance;
  }
  if (nearestCore > radiusSquared) {
    return false;
  }
  for (uint32_t i = 0; i < g_AiImprovedHumanStructureCount; i++) {
    if (g_AiImprovedHumanStructureFaction[i] != humanFaction ||
        (objectSlot >= 0 && g_AiImprovedHumanStructureArmySlot[i] == objectSlot)) {
      continue;
    }
    if (AiImproved_DistanceSquared(worldX,worldY,g_AiImprovedHumanStructureX[i],g_AiImprovedHumanStructureY[i]) <=
        nearestCore) {
      return false;
    }
  }
  return true;
}

/* Largest visibility radius of a model hierarchy, as ModelRuntimeHierarchy_AccumulateDerivedSelectionMetrics
   computes it (switched-off models count with their switched-off radius). */
static uint32_t AiImproved_HierarchyVisibilityRadius(ModelRuntimeSlot *modelRuntime,int depth)
{
  if (modelRuntime == nullptr || depth > 8) {
    return 0;
  }
  ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
  uint32_t radius = Any(modelRuntime->classState.stateFlags & ARMY_MODEL_STATE_SWITCHED_OFF) ?
                    definition->switchedOffVisibilityRadius : definition->visibilityRadius;
  uint32_t attachmentCount = (uint32_t)modelRuntime->attachmentCount;
  if (attachmentCount > 6) attachmentCount = 6;
  for (uint32_t i = 0; i < attachmentCount; i++) {
    uint32_t childRadius = AiImproved_HierarchyVisibilityRadius(modelRuntime->attachments[i].childModelRuntimeOrSavedOffset,
                                                                depth + 1);
    if (radius < childRadius) radius = childRadius;
  }
  return radius;
}

/* Hell (level 7): the faction's units and buildings see 20 % further. Set again every planning pass from the
   definitions (the game recomputes the radius on every change of the model hierarchy, and a savegame keeps the
   raised value). */
static void AiImproved_ApplyHellVisibility(ModelRuntimeSlot *modelRuntime)
{
  if (modelRuntime == nullptr) {
    return;
  }
  ArmyRuntimeSlot *army = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (army == nullptr || army->modelRuntimeOrSavedOffset.modelRuntime == nullptr) {
    return;
  }
  uint32_t radius = AiImproved_HierarchyVisibilityRadius(army->modelRuntimeOrSavedOffset.modelRuntime,0);
  uint32_t raised = radius + radius / 5;
  if (radius != 0 && army->visibilityRadius != raised) {
    army->visibilityRadius = raised;
  }
}

/* ---- level 10: the sight (Jan's wish of 29.12.2026) ----
   The game's sight values in the player's terms (four to a world unit): vehicles 16 to 26, radar 39, improved radar 44,
   laser coil range 44. On level 10 every unit and tower of a hostile AI faction sees as far as an improved radar, its
   radars three times as far; the player's radars see 40 at most, so that the laser coils no longer fire at their full
   range while the AI's artillery (up to 48) does, and his vehicles see a quarter less. Applied where the sight is
   used: the armies' own values and the savegame stay as they are. */
static constexpr uint32_t AI_IMPROVED_TWILIGHT_SIGHT_Q12 = 44 * (uint32_t)Q12_ONE / 4;
static constexpr uint32_t AI_IMPROVED_TWILIGHT_PLAYER_RADAR_Q12 = 40 * (uint32_t)Q12_ONE / 4;
/* a unit this close to one that already looked far this step sees with its own eyes (the far look costs time) */
static constexpr int64_t AI_IMPROVED_TWILIGHT_SIGHT_SHARED_Q12 = 3 * (int64_t)Q12_ONE / 2;
static constexpr uint32_t AI_IMPROVED_TWILIGHT_LOOKOUTS = 512;

static bool AiImproved_IsRadarAsset(uint32_t armyAssetId);
static bool AiImproved_IsDefenceBuilding(PckArmyAssetIdCatalog armyAssetId);
static bool AiImproved_IsPlayerFaction(int factionIndex);

uint32_t AiImproved_SightRadius(const ArmyRuntimeSlot *army,Q12 worldX,Q12 worldY)
{
  const uint32_t own = army->visibilityRadius;
  const int factionIndex = army->factionIndex;
  if (own == 0 || factionIndex < 1 || factionIndex > 7 || AiImproved_Level() < AI_IMPROVED_LEVEL_TWILIGHT) {
    return own;
  }
  const uint32_t assetId = (uint32_t)army->armyAssetId;
  const bool radar = AiImproved_IsRadarAsset(assetId);
  if (AiImproved_IsPlayerFaction(factionIndex) && !AiImproved_ComputerPlaysLocalFaction()) {
    if (radar) return own < AI_IMPROVED_TWILIGHT_PLAYER_RADAR_Q12 ? own : AI_IMPROVED_TWILIGHT_PLAYER_RADAR_Q12;
    return assetId < (uint32_t)ARM_0300_BUILDING_MDL0301 ? own - own / 4 : own;
  }
  if (!AiImproved_IsAiFaction(factionIndex) ||
      (AiImproved_OnPlayerSide(factionIndex) && !AiImproved_ComputerPlaysLocalFaction())) {
    return own;
  }
  if (radar) {
    return 3 * own;
  }
  /* units and towers; the other buildings, walls among them, keep their sight */
  if (own >= AI_IMPROVED_TWILIGHT_SIGHT_Q12 ||
      (assetId >= (uint32_t)ARM_0300_BUILDING_MDL0301 && !AiImproved_IsDefenceBuilding((PckArmyAssetIdCatalog)assetId))) {
    return own;
  }
  struct Lookout {
    const ArmyRuntimeSlot *army;
    Q12 x;
    Q12 y;
  };
  static Lookout s_lookouts[8][AI_IMPROVED_TWILIGHT_LOOKOUTS];
  static uint32_t s_count[8];
  static uint32_t s_tick[8];
  static std::mutex s_lookoutLocks[8];
  const uint32_t tick = (uint32_t)g_GameFactionRuntimeImage.tail.simulationTick;
  /* AiImproved_SightRadius runs concurrently inside ParallelFor on tickPhase 7: lock per faction! */
  std::lock_guard<std::mutex> lock(s_lookoutLocks[factionIndex]);
  if (s_tick[factionIndex] != tick) {
    s_tick[factionIndex] = tick;
    s_count[factionIndex] = 0;
  }
  for (uint32_t i = 0; i < s_count[factionIndex]; i++) {
    const Lookout &lookout = s_lookouts[factionIndex][i];
    if (lookout.army == army) { /* the next pass of the same step */
      s_count[factionIndex] = 0;
      break;
    }
    if (AiImproved_ManhattanQ12(worldX,worldY,lookout.x,lookout.y) < AI_IMPROVED_TWILIGHT_SIGHT_SHARED_Q12) {
      return own;
    }
  }
  if (s_count[factionIndex] < AI_IMPROVED_TWILIGHT_LOOKOUTS) {
    s_lookouts[factionIndex][s_count[factionIndex]++] = Lookout{army,worldX,worldY};
  }
  return AI_IMPROVED_TWILIGHT_SIGHT_Q12;
}

/* Protocol: every 5 minutes of game time one status line per AI faction (units and units ordered, buildings, Xenite
   mines, Tritium pumps, defence buildings, stock, energy used / produced, group attacks since the last line,
   relations to the other factions: the hex digit is the relation state, 0 hostile .. 8 allied), so a game can be
   followed in thandor.log. Runs in the faction's planning pass (the workspaces are its own). */
static constexpr uint32_t AI_IMPROVED_STATUS_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

static void AiImproved_LogStatus(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_LogEnabled() || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  if (memory->lastStatusTick != 0 && AiImproved_TicksSince(now,memory->lastStatusTick) < (int32_t)AI_IMPROVED_STATUS_TICKS) {
    return;
  }
  if (memory->lastStatusTick == 0 && now < AI_IMPROVED_STATUS_TICKS) {
    return;
  }
  memory->lastStatusTick = now;
  uint32_t units = 0;
  uint32_t jammed = 0; /* on the way somewhere but not moved for AI_IMPROVED_STUCK_TICKS, and not fighting */
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *unitModel = g_AiWorkspace01Units[i].modelRuntime;
    if (unitModel == nullptr) continue;
    units++;
    ArmyRuntimeSlot *unitArmy = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (unitArmy == nullptr || !Any(unitArmy->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) continue;
    if (AiImproved_ArmyFighting(unitArmy)) continue;
    if (AiImproved_TicksStandingStill(unitArmy) >= (int32_t)AI_IMPROVED_STUCK_TICKS) jammed++;
  }
  uint32_t ordered = g_AiWorkspace01Count - units; /* queued or in production */
  uint32_t buildings = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    if (g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero != nullptr) buildings++;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  char relations[8];
  for (int other = 1; other <= 7; other++) {
    uint32_t state = (record->packedRelationStates >> (other * 4 & 31)) & 0xF;
    bool active = g_GameFactionRuntimeImage.tail.factionLifecycleStates[other] == FACTION_RUNTIME_LIFECYCLE_ACTIVE;
    relations[other - 1] = other == factionIndex ? '-' : (!active ? '.' : "0123456789ABCDEF"[state]);
  }
  relations[7] = 0;
  /* v17d: units in the base on ground without a way out, factory doors onto such ground */
  uint32_t shutInUnits = 0;
  uint32_t shutInDoors = 0;
  AiBaseReach_CountEnclosed(factionIndex,&shutInUnits,&shutInDoors);
  const int heavyFactories = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0302_BUILDING_MDL0300) +
                             AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0303_BUILDING_MDL0316) +
                             AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0304_BUILDING_MDL0324);
  AiImproved_Log("Partei %d: Stand %u Einheiten (+%u bestellt), %u Gebaeude (HQ %d, Kraftwerke %d, schwere Fabriken %d, "
                 "Flughaefen %d), Xenitminen %d, Pumpen %d, Tuerme %u, "
                 "Xenit %u, Tritium %d, Energie %u/%u%s, Angriffe %u, festgefahren %u, eingeschlossen %u (Tore %u), "
                 "Beziehungen %s",factionIndex,units,ordered,buildings,
                 AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0300_BUILDING_MDL0301),
                 AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305),heavyFactories,
                 AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0306_BUILDING_MDL0310),
                 AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303),
                 AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302),
                 AiImproved_CountPlacedDefenceBuildings(),record->xeniteCurrentQ4 / 16,
                 (int32_t)record->tritiumCurrentQ4 / 16, /* signed: a multi-tick burn can take it just below zero */
                 record->suppliedEnergyDemandQ4 / 16,record->energyGenerationCapacityQ4 / 16,
                 record->unpoweredEnergyDemandQ4 != 0 ? " (zu wenig)" : "",memory->attacksSinceStatus,jammed,
                 shutInUnits,shutInDoors,relations);
  memory->attacksSinceStatus = 0;
  AiBaseReach_DumpPicture(factionIndex);
  /* test aid (OPEN_THANDOR_AI_REACH_DUMP): the cells each faction byte sees now / has explored */
  if (getenv("OPEN_THANDOR_AI_REACH_DUMP") != nullptr && factionIndex == 1 && g_InGameRuntimeRoot != nullptr &&
      g_InGameRuntimeRoot->worldRuntime.fieldGrid != nullptr) {
    FieldGridAsset *grid = g_InGameRuntimeRoot->worldRuntime.fieldGrid;
    uint32_t seen[9] = {};
    uint32_t explored[9] = {};
    for (uint32_t c = 0; c < grid->gridWidth * grid->gridHeight; c++) {
      FieldGridCell *cell = &grid->cells[c];
      for (int f = 0; f < 8; f++) {
        const uint8_t b = FieldGridCell_OccupancyByte(cell,f);
        if (b & FIELD_CELL_OCCUPANCY_CURRENT_PRESENCE_BITS) seen[f]++;
        if (b & FIELD_CELL_OCCUPANCY_PERSISTENT_BIT) explored[f]++;
      }
      const uint8_t all = FieldGridCell_AllFactionsOccupancyByte(cell);
      if (all & FIELD_CELL_OCCUPANCY_CURRENT_PRESENCE_BITS) seen[8]++;
      if (all & FIELD_CELL_OCCUPANCY_PERSISTENT_BIT) explored[8]++;
    }
    AiImproved_Log("Sicht (sieht/erkundet): 0 %u/%u, 1 %u/%u, 2 %u/%u, 3 %u/%u, 4 %u/%u, 5 %u/%u, 6 %u/%u, 7 %u/%u, alle "
                   "%u/%u, aktiv %d",seen[0],explored[0],seen[1],explored[1],seen[2],explored[2],seen[3],explored[3],
                   seen[4],explored[4],seen[5],explored[5],seen[6],explored[6],seen[7],explored[7],seen[8],explored[8],
                   (int)g_InGameRuntimeRoot->worldRuntime.activeFactionRuntimeIndex);
  }
  /* with too little Energy: which buildings stand switched off, and what each one would need */
  if (record->unpoweredEnergyDemandQ4 != 0) {
    char off[160];
    size_t length = 0;
    off[0] = 0;
    AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
    for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
      ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
      if (structure == nullptr || !Any(structure->classState.stateFlags & ARMY_MODEL_STATE_SWITCHED_OFF) ||
          structure->classState.energyLoadQ4 == 0) {
        continue;
      }
      int written = snprintf(off + length,sizeof off - length,"%sARM %u (%u)",length == 0 ? "" : ", ",
                             (unsigned)entry->armyAssetId,(unsigned)structure->classState.energyLoadQ4 / 16);
      if (written < 0 || (size_t)written >= sizeof off - length) {
        break;
      }
      length += (size_t)written;
    }
    if (length != 0) {
      AiImproved_Log("Partei %d: ohne Strom (Bedarf): %s",factionIndex,off);
    }
  }
}

/* Purchase round protocol (improved.h). */
static uint32_t g_AiImprovedPurchaseLogTick[8];
static bool g_AiImprovedPurchaseLogActive = false;
static char g_AiImprovedPurchaseLogText[200];
static size_t g_AiImprovedPurchaseLogLength = 0;
static uint32_t g_AiImprovedPurchaseLogCount = 0;

bool AiImproved_PurchaseLogBegin(FactionRuntimeIndex factionIndex)
{
  g_AiImprovedPurchaseLogActive = false;
  if (!AiImproved_LogEnabled() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const bool forced = g_AiImprovedPurchaseLogFaction == 8 || g_AiImprovedPurchaseLogFaction == factionIndex;
  if (!forced && (record->xeniteStorageLimitQ4 == 0 ||
                  (uint64_t)record->xeniteCurrentQ4 * 10 < (uint64_t)record->xeniteStorageLimitQ4 * 9)) {
    return false;
  }
  uint32_t now = AiImproved_GameTicks();
  if (!forced && g_AiImprovedPurchaseLogTick[factionIndex] != 0 &&
      AiImproved_TicksSince(now,g_AiImprovedPurchaseLogTick[factionIndex]) < (int32_t)AI_IMPROVED_STATUS_TICKS) {
    return false;
  }
  g_AiImprovedPurchaseLogTick[factionIndex] = now == 0 ? 1 : now;
  g_AiImprovedPurchaseLogActive = true;
  g_AiImprovedPurchaseLogLength = 0;
  g_AiImprovedPurchaseLogCount = 0;
  g_AiImprovedPurchaseLogText[0] = 0;
  return true;
}

void AiImproved_PurchaseLogNote(uint32_t weightedScoreAndKind,uint32_t entityIdAndMultiplicity,uint32_t costQ4,
                                int outcome)
{
  if (!g_AiImprovedPurchaseLogActive) {
    return;
  }
  g_AiImprovedPurchaseLogCount++;
  if (g_AiImprovedPurchaseLogCount > 6 || g_AiImprovedPurchaseLogLength >= sizeof g_AiImprovedPurchaseLogText - 1) {
    return;
  }
  bool technology = (weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == AI_CANDIDATE_KIND_TECHNOLOGY;
  static const char *const outcomes[5] = {"gekauft", "kein freier Hersteller", "zu teuer, spart",
                                          "teurer als das Lager, uebersprungen", "zu teuer, uebersprungen"};
  int written = snprintf(g_AiImprovedPurchaseLogText + g_AiImprovedPurchaseLogLength,
                         sizeof g_AiImprovedPurchaseLogText - g_AiImprovedPurchaseLogLength,"%s%s %u (%u Xenit) %s",
                         g_AiImprovedPurchaseLogLength != 0 ? "; " : "",technology ? "TEC" : "ARM",
                         entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK,costQ4 / 16,
                         outcomes[outcome < 0 || outcome > 4 ? 2 : outcome]);
  if (written > 0) {
    g_AiImprovedPurchaseLogLength += (size_t)written;
    if (g_AiImprovedPurchaseLogLength >= sizeof g_AiImprovedPurchaseLogText) {
      g_AiImprovedPurchaseLogLength = sizeof g_AiImprovedPurchaseLogText - 1;
    }
  }
}

void AiImproved_PurchaseLogEnd(FactionRuntimeIndex factionIndex)
{
  if (!g_AiImprovedPurchaseLogActive) {
    return;
  }
  g_AiImprovedPurchaseLogActive = false;
  /* the faction's producers: factories (class 13), class-11 structures and aircraft pads (class 22) */
  uint32_t producers = 0;
  uint32_t idleProducers = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *slot = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (slot == nullptr) {
      continue;
    }
    ModelRuntimeClassId classId = slot->definitionOrSavedId.runtimeDefinition->runtimeClassId;
    if (classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_22) {
      continue;
    }
    producers++;
    bool blocked = Any(slot->classState.stateFlags & ARMY_MODEL_STATE_BUILD_BLOCKING_MASK);
    bool busy = classId == MODEL_RUNTIME_CLASS_22 ? slot->classState.classStateAC != 0 : slot->classState.behaviorState != 0;
    if (!blocked && !busy) {
      idleProducers++;
    }
  }
  {
    const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
    char head[48];
    if ((uint64_t)record->xeniteCurrentQ4 * 10 >= (uint64_t)record->xeniteStorageLimitQ4 * 9) {
      snprintf(head,sizeof head,"Xenitlager voll, Einkauf");
    }
    else {
      snprintf(head,sizeof head,"Einkauf (Xenit %u)",record->xeniteCurrentQ4 / 16);
    }
    AiImproved_Log("Partei %d: %s: %u Kandidaten, %u Hersteller (%u frei), %u Auftraege offen: %s",
                   factionIndex,head,g_AiImprovedPurchaseLogCount,producers,idleProducers,g_AiWorkspace04Count,
                   g_AiImprovedPurchaseLogCount != 0 ? g_AiImprovedPurchaseLogText : "keine");
  }
  /* second line: each producer's class, state (factories: 0 idle, 1 building, 2 door opens, 3 waiting for the new
     unit to leave, 4 closing) and the asset it builds, then the open building orders (workspace 04) */
  char text[260];
  size_t length = 0;
  text[0] = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count && length < sizeof text - 40; i++) {
    ModelRuntimeSlot *slot = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (slot == nullptr) {
      continue;
    }
    ModelRuntimeClassId classId = slot->definitionOrSavedId.runtimeDefinition->runtimeClassId;
    if (classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_22) {
      continue;
    }
    const int *payload = reinterpret_cast<const int *>(slot);
    uint32_t state = classId == MODEL_RUNTIME_CLASS_22 ? slot->classState.classStateAC : slot->classState.behaviorState;
    int written = snprintf(text + length,sizeof text - length,"%sARM %u Kl.%d Zustand %u baut %d",length != 0 ? ", " : "",
                           (unsigned)g_AiWorkspace00Structures[i].armyAssetId,(int)classId,state,payload[24]);
    if (written > 0) length += (size_t)written;
  }
  if (length < sizeof text - 20) {
    int written = snprintf(text + length,sizeof text - length,"; offen:");
    if (written > 0) length += (size_t)written;
  }
  for (uint32_t i = 0; i < g_AiWorkspace04Count && length < sizeof text - 10; i++) {
    int written = snprintf(text + length,sizeof text - length," %u",(unsigned)g_AiWorkspace04RequestedAssets[i].armyAssetId);
    if (written > 0) length += (size_t)written;
  }
  if (length >= sizeof text) length = sizeof text - 1;
  AiImproved_Log("Partei %d: Hersteller %s",factionIndex,text);
}

/* Protocol of the production buildings the faction has found (defined with the economy rules below). */
static void AiImproved_LogSeenProductionBuildings(FactionRuntimeIndex factionIndex);

static void AiImproved_AddNearDepositSites(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime);

/* v17g: units and buildings that carry a radar (the AR-R silo's rocket seeks them out): radar Goliath, Taifun radar
   ship, radar tower. */
static bool AiImproved_IsRadarAsset(uint32_t armyAssetId)
{
  return armyAssetId == ARM_0104_UNIT_MDL0113 || armyAssetId == ARM_0284_UNIT_MDL0151 ||
         armyAssetId == ARM_0340_BUILDING_MDL0314;
}

/* Test aid (OPEN_THANDOR_AI_OBSERVE=1): writes what a faction has, also for the original AI (level 0, which writes
   nothing else to the protocol) - every new mine, pump, pioneer base, silo and tank with its place, and once a minute
   the counts and the pioneers' positions. Only reads the workspaces of the planning pass; changes nothing. */
static constexpr int AI_IMPROVED_OBSERVED_STRUCTURES = 64;
static int32_t g_AiImprovedObservedSlot[8][AI_IMPROVED_OBSERVED_STRUCTURES];
static uint32_t g_AiImprovedObservedCount[8];
static uint32_t g_AiImprovedObservedMinute[8];
static uint32_t g_AiImprovedObservedSession = 0;

static void AiImproved_Observe(FactionRuntimeIndex factionIndex)
{
  static const bool enabled = getenv("OPEN_THANDOR_AI_OBSERVE") != nullptr;
  if (!enabled || factionIndex < 1 || factionIndex > 7 || !AiImproved_LogEnabled()) return;
  /* the game's own clock (the AI clock stands still on level 0); it counts once per five ticks of 1/20 s (measured
     against the AI clock: factor 5.00) */
  const uint32_t now = (uint32_t)g_GameFactionRuntimeImage.tail.simulationTick * 5u;
  if (now < g_AiImprovedObservedSession) {
    memset(g_AiImprovedObservedCount,0,sizeof g_AiImprovedObservedCount);
    memset(g_AiImprovedObservedMinute,0,sizeof g_AiImprovedObservedMinute);
  }
  g_AiImprovedObservedSession = now;
  uint32_t mines = 0, pumps = 0, plants = 0, storage = 0, pioneerBases = 0;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *structure = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (structure == nullptr) continue;
    const uint32_t asset = (uint32_t)g_AiWorkspace00Structures[i].armyAssetId;
    if (asset == ARM_0330_BUILDING_MDL0303) mines++;
    else if (asset == ARM_0332_BUILDING_MDL0302) pumps++;
    else if (asset == ARM_0310_BUILDING_MDL0305) plants++;
    else if (asset == ARM_0331_BUILDING_MDL0308 || asset == ARM_0333_BUILDING_MDL0307) storage++;
    else if (asset == ARM_0390_BUILDING_MDL0321 || asset == ARM_0391_BUILDING_MDL0325) pioneerBases++;
    else continue;
    ArmyRuntimeSlot *army = structure->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    const int slot = AiImproved_SlotIndex(army);
    if (slot < 0) continue;
    bool known = false;
    for (uint32_t k = 0; k < g_AiImprovedObservedCount[factionIndex]; k++) {
      if (g_AiImprovedObservedSlot[factionIndex][k] == slot) { known = true; break; }
    }
    if (known) continue;
    if (g_AiImprovedObservedCount[factionIndex] < (uint32_t)AI_IMPROVED_OBSERVED_STRUCTURES) {
      g_AiImprovedObservedSlot[factionIndex][g_AiImprovedObservedCount[factionIndex]++] = slot;
    }
    Q12 x = 0, y = 0;
    AiImproved_ArmyPosition(army,&x,&y);
    AiImproved_Log("Beobachtung %u:%02u Partei %d: neu ARM %u bei %d/%d",now / 20 / 60,now / 20 % 60,factionIndex,asset,
                   x / Q12_ONE,y / Q12_ONE);
  }
  const uint32_t minute = now / (60 * AI_IMPROVED_TICKS_PER_SECOND);
  if (minute == 0 || g_AiImprovedObservedMinute[factionIndex] == minute) return;
  g_AiImprovedObservedMinute[factionIndex] = minute;
  char pioneers[160];
  size_t length = 0;
  pioneers[0] = 0;
  uint32_t units = 0, pioneerCount = 0;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *unit = g_AiWorkspace01Units[i].modelRuntime;
    if (unit == nullptr) continue;
    units++;
    if (g_AiWorkspace01Units[i].armyAssetId != ARM_0050_UNIT_MDL0103) continue;
    pioneerCount++;
    Q12 x = 0, y = 0;
    AiImproved_ArmyPosition(unit->ownerArmyRuntimeOrSavedOffset.armyRuntime,&x,&y);
    if (length < sizeof pioneers - 16) {
      const int written = snprintf(pioneers + length,sizeof pioneers - length," %d/%d",x / Q12_ONE,y / Q12_ONE);
      if (written > 0) length += (size_t)written;
    }
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  AiImproved_Log("Beobachtung %u:00 Partei %d: Minen %u, Pumpen %u, Kraftwerke %u, Lager %u, Pionierbasen %u, "
                 "Gebaeude %u, Einheiten %u, Pioniere %u%s, Xenit %u, Tritium %d",minute,factionIndex,mines,pumps,
                 plants,storage,pioneerBases,g_AiWorkspace00Count,units,pioneerCount,pioneers,
                 record->xeniteCurrentQ4 / 16,(int32_t)record->tritiumCurrentQ4 / 16);
}

void AiImproved_AfterWorkspacesRebuilt(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  AiImproved_Observe(factionIndex);
  if (!AiImproved_AnyActive() || !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  /* v17p: every 5 minutes how many base sites lay outside the own land */
  if (AiImproved_TerritoryModuleActive()) {
    static uint32_t s_ridgeLogMinute[8];
    const uint32_t minute = AiImproved_GameTicks() / (AI_IMPROVED_TICKS_PER_SECOND * 60);
    if (minute % 5 == 1 && s_ridgeLogMinute[factionIndex] != minute + 1) {
      s_ridgeLogMinute[factionIndex] = minute + 1;
      AiImproved_Log("Partei %d: Bauplaetze in der Basis %u, ausserhalb des eigenen Gebiets (hinter Huegelkette, "
                     "Steilhang, Wasser) gesperrt %u, auf dem Sammelplatz gesperrt %u",factionIndex,
                     g_AiImprovedRidgeSitesTaken,g_AiImprovedRidgeSitesBlocked,g_AiImprovedGatheringSitesBlocked);
    }
  }
  g_AiImprovedGatheringLargeBlockedBy[factionIndex & 7] = g_AiImprovedGatheringLargeBlocked;
  /* v17q: the gathering place, chosen with the large sites of this pass at hand (they stay off it) */
  if (AiImproved_IsActive() && AiImproved_GatheringModuleActive() && factionIndex >= 1 && factionIndex <= 7) {
    AiImproved_ChooseGatheringPlace((int)factionIndex);
  }
  /* v17: a deposit beside a slope or a building counts as a site too */
  AiImproved_AddNearDepositSites(factionIndex,worldRuntime);
  /* core building positions for the per-step tests outside the planning pass */
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  /* v17g: the faction has seen a hostile radar (only what it sees: workspace 02); test aid
     OPEN_THANDOR_AI_RADAR_SEEN=1: as if from the start (to test the AR-R silo without a radar on the map) */
  static const bool radarSeenTest = getenv("OPEN_THANDOR_AI_RADAR_SEEN") != nullptr;
  if (memory->radarSeenTick == 0 && radarSeenTest) {
    memory->radarSeenTick = 1;
  }
  if (memory->radarSeenTick == 0) {
    AiRuntimeWorkspaceEntry *hostile = g_AiWorkspace02VisibleHostiles;
    for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, hostile++) {
      if (hostile->modelRuntime == nullptr || !AiImproved_IsRadarAsset((uint32_t)hostile->armyAssetId)) continue;
      const uint32_t now = AiImproved_GameTicks();
      memory->radarSeenTick = now == 0 ? 1 : now;
      Q12 radarX = 0;
      Q12 radarY = 0;
      AiImproved_ArmyPosition(hostile->modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime,&radarX,&radarY);
      AiImproved_Log("Partei %d: gegnerisches Radar gesehen (ARM %u bei %d/%d)",factionIndex,
                     (unsigned)hostile->armyAssetId,radarX / Q12_ONE,radarY / Q12_ONE);
      break;
    }
  }
  /* how long the buildings are under alarm without a break (AiImproved_BuildDuringAlarm) */
  if (g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown == 0) {
    memory->alarmSinceTick = 0;
    memory->alarmBuildLogged = 0;
  }
  else if (memory->alarmSinceTick == 0) {
    uint32_t now = AiImproved_GameTicks();
    memory->alarmSinceTick = now == 0 ? 1 : now;
    /* v17s (ki.ini "alarm_sofort"): the unit phase looks at a busy unit only when the counter of its last order
       has run out (8 visits, up to 25.6 s; analysis of the original AI, 2.11.2026). When an alarm starts, the
       counters of the ground units under way are cut to one visit, so those near enough turn to the defence at
       once (the choice itself is the usual one, AiUnitBehavior_SelectBestAnchorAction). */
    if (AiImproved_Module(AI_MODULE_ALARM_NOW)) {
      uint32_t hurried = 0;
      AiRuntimeWorkspaceEntry *unitEntry = g_AiWorkspace01Units;
      for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, unitEntry++) {
        ModelRuntimeSlot *unitModel = unitEntry->modelRuntime;
        if (unitModel == nullptr || unitModel->definitionOrSavedId.runtimeDefinition == nullptr) continue;
        const ModelRuntimeClassId unitClass = unitModel->definitionOrSavedId.runtimeDefinition->runtimeClassId;
        if (unitClass != MODEL_RUNTIME_CLASS_01_GROUND && unitClass != MODEL_RUNTIME_CLASS_02_TRACKED &&
            unitClass != MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER && unitClass != MODEL_RUNTIME_CLASS_19_WATER_SURFACE &&
            unitClass != MODEL_RUNTIME_CLASS_17_DEPLOYING_GLIDER) {
          continue;
        }
        ArmyRuntimeSlot *unitArmy = unitModel->ownerArmyRuntimeOrSavedOffset.armyRuntime;
        if (unitArmy == nullptr || Any(unitArmy->movementStateFlags & ARMY_MOVEMENT_LOCKED) ||
            !Any(unitArmy->movementStateFlags & (ARMY_MOVEMENT_ACTIVE | ARMY_MOVEMENT_ROUTE_POINT_REACHED)) ||
            unitArmy->aiUnitState <= 1 || unitArmy->aiUnitState > (uint32_t)AI_UNIT_COMMANDED_STATE) {
          continue;
        }
        unitArmy->aiUnitState = 1;
        hurried++;
      }
      if (hurried != 0) {
        AiImproved_Log("Partei %d: Alarm, %u fahrende Einheiten werden sofort neu eingeteilt",factionIndex,hurried);
      }
    }
  }
  memory->corePositionCount = 0;
  AiStructureWorkspaceEntry *structureEntry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, structureEntry++) {
    ModelRuntimeSlot *structure = structureEntry->runtimeSlotAddressOrZero;
    if (structure == nullptr || structureEntry->armyAssetId < ARM_0300_BUILDING_MDL0301 ||
        structureEntry->armyAssetId >= ARM_0340_BUILDING_MDL0314) {
      continue;
    }
    if (memory->corePositionCount >= (uint32_t)AI_IMPROVED_CORE_POSITIONS) {
      break;
    }
    ModelRuntimeNode *structureNode = structure->rootModelNodeOrSavedOffset.modelNode;
    memory->coreX[memory->corePositionCount] = (structureNode->worldTransform).translation.x;
    memory->coreY[memory->corePositionCount] = (structureNode->worldTransform).translation.y;
    memory->corePositionCount++;
  }
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_HELL) {
    for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
      AiImproved_ApplyHellVisibility(g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero);
    }
    for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
      AiImproved_ApplyHellVisibility(g_AiWorkspace01Units[i].modelRuntime);
    }
  }
  /* defence mode: is a scouted hostile army about to overrun the base? */
  AiImproved_UpdateThreatAssessment(factionIndex);
  /* the fastest hostile units of each class in sight (for the hit factor of the purchase scores) */
  {
    AiRuntimeWorkspaceEntry *seenEntry = g_AiWorkspace02VisibleHostiles;
    for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, seenEntry++) {
      ModelRuntimeSlot *hostile = seenEntry->modelRuntime;
      if (hostile == nullptr) continue;
      ModelDefinition *definition = hostile->definitionOrSavedId.runtimeDefinition;
      if (definition->accelerationPerTick == 0 || definition->targetClassIndex < 1 || definition->targetClassIndex > 6) {
        continue;
      }
      if (memory->seenClassSpeed[definition->targetClassIndex] < definition->movementSpeed) {
        memory->seenClassSpeed[definition->targetClassIndex] = definition->movementSpeed;
      }
    }
  }
  /* protocol: the production buildings of the enemy the faction has found (the pressure itself is added in
     AiFactionPlanning_DecayAndAccumulatePressure, where the original counts the units in sight) */
  AiImproved_LogSeenProductionBuildings(factionIndex);
  /* v17d: shut-in units or a shut-in factory door: pull down what blocks them */
  if (AiImproved_IsActive()) {
    AiBaseReach_FreeShutIn(factionIndex);
  }
  AiImproved_LogStatus(factionIndex);
  /* grace period: an armed human unit the faction sees in its base ends it */
  if (!AiImproved_GraceActive(factionIndex)) {
    return;
  }
  AiRuntimeWorkspaceEntry *hostileEntry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, hostileEntry++) {
    ModelRuntimeSlot *hostile = hostileEntry->modelRuntime;
    if (hostile == nullptr) continue;
    ArmyRuntimeSlot *hostileArmy = hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (hostileArmy == nullptr || !AiImproved_IsHumanFaction(hostileArmy->factionIndex)) continue;
    bool building = hostile->definitionOrSavedId.runtimeDefinition->accelerationPerTick == 0;
    /* an armed unit driving in, or a building the player puts up in the AI's base (taking its deposit) */
    if (!building && !AiImproved_ArmyArmed(hostileArmy)) continue;
    Q12 hostileX;
    Q12 hostileY;
    if (!AiImproved_ArmyPosition(hostileArmy,&hostileX,&hostileY)) continue;
    if (AiImproved_HumanObjectInAiBase(factionIndex,hostileArmy->factionIndex,hostileX,hostileY,
                                       building ? AiImproved_SlotIndex(hostileArmy) : -1)) {
      AiImproved_Log("Partei %d: %s der Partei %d bei %d/%d in der Basis",factionIndex,
                     building ? "Gebaeude" : "bewaffnete Einheit",hostileArmy->factionIndex,hostileX / Q12_ONE,
                     hostileY / Q12_ONE);
      AiImproved_EndGrace(factionIndex,building ? "Gebaeude des Spielers in der Basis" : "bewaffnete Einheit in der Basis");
      return;
    }
  }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Repairs: unit behaviour                                                                                      */

/* Longest reload of the weapons of a model hierarchy, in game ticks. */
static uint32_t AiImproved_HierarchyMaxReloadTicks(ModelRuntimeSlot *modelRuntime,int depth)
{
  if (modelRuntime == nullptr || depth > 8) {
    return 0;
  }
  int reload = modelRuntime->definitionOrSavedId.runtimeDefinition->reloadTicks;
  uint32_t longest = reload > 0 ? (uint32_t)reload : 0;
  uint32_t attachmentCount = (uint32_t)modelRuntime->attachmentCount;
  if (attachmentCount > 6) attachmentCount = 6;
  for (uint32_t i = 0; i < attachmentCount; i++) {
    uint32_t childReload = AiImproved_HierarchyMaxReloadTicks(modelRuntime->attachments[i].childModelRuntimeOrSavedOffset,
                                                              depth + 1);
    if (longest < childReload) longest = childReload;
  }
  return longest;
}

bool AiImproved_TrackUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_RepairsActive()) {
    return false;
  }
  AiImprovedUnitMemory *memory = AiImproved_NoteMovement(armyRuntime);
  Q12 unitX;
  Q12 unitY;
  if (memory == nullptr || !AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY)) {
    return false;
  }
  uint32_t now = AiImproved_GameTicks();
  ArmyRuntimeSlot *target = armyRuntime->commandTargetArmyRuntime;
  if (!Any(armyRuntime->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) || target == nullptr ||
      target->factionIndex == armyRuntime->factionIndex) {
    /* no attack order (a repair order on an own unit is not tracked) */
    memory->trackedTargetSlotPlusOne = 0;
    return false;
  }
  int targetSlot = AiImproved_SlotIndex(target);
  Q12 targetX;
  Q12 targetY;
  if (targetSlot < 0 || !AiImproved_ArmyPosition(target,&targetX,&targetY)) {
    return false;
  }
  Q12 condition = AiImproved_ConditionQ12(target);
  if (memory->trackedTargetSlotPlusOne != (uint32_t)targetSlot + 1) {
    memory->trackedTargetSlotPlusOne = (uint32_t)targetSlot + 1;
    memory->trackedSinceTick = now;
    memory->trackedReferenceConditionQ12 = condition;
    return false;
  }
  /* Progress is measured from the condition at the last progress: small hits add up until they reach 1 %. A
     target repaired above that condition is measured from its new condition (net damage counts, not hits). */
  if (condition > memory->trackedReferenceConditionQ12) {
    memory->trackedReferenceConditionQ12 = condition;
  }
  else if (condition <= memory->trackedReferenceConditionQ12 - AI_IMPROVED_PROGRESS_CONDITION_Q12) {
    memory->trackedReferenceConditionQ12 = condition;
    memory->trackedSinceTick = now;
    return false;
  }
  int64_t reachQ12 = (int64_t)armyRuntime->weaponRangeQ12 + 2 * (int64_t)Q12_ONE;
  bool inReach = AiImproved_DistanceSquared(unitX,unitY,targetX,targetY) <= reachQ12 * reachQ12;
  int32_t sinceProgress = AiImproved_TicksSince(now,memory->trackedSinceTick);
  bool stalled;
  if (inReach) {
    /* slow weapons (rocket ramp, artillery: up to 20 s reload plus the flight) get one and a half reloads */
    uint32_t stallTicks = AI_IMPROVED_STALL_IN_REACH_TICKS;
    uint32_t reloadTicks = AiImproved_HierarchyMaxReloadTicks((armyRuntime->modelRuntimeOrSavedOffset).modelRuntime,0);
    if (stallTicks < reloadTicks * 3 / 2 + 5 * AI_IMPROVED_TICKS_PER_SECOND) {
      stallTicks = reloadTicks * 3 / 2 + 5 * AI_IMPROVED_TICKS_PER_SECOND;
    }
    stalled = sinceProgress >= (int32_t)stallTicks;
  }
  else {
    stalled = sinceProgress >= (int32_t)AI_IMPROVED_STALL_OUT_OF_REACH_TICKS &&
              AiImproved_TicksSince(now,memory->lastMovedTick) >= (int32_t)AI_IMPROVED_STALL_OUT_OF_REACH_TICKS;
  }
  if (!stalled) {
    return false;
  }
  /* give the target up */
  {
    int chosen = 0;
    for (int i = 0; i < 3; i++) {
      if (memory->ignoredTargetSlotPlusOne[i] == 0 || AiImproved_TicksSince(memory->ignoreUntilTick[i],now) <= 0) {
        chosen = i;
        break;
      }
      if (AiImproved_TicksSince(memory->ignoreUntilTick[i],memory->ignoreUntilTick[chosen]) < 0) {
        chosen = i;
      }
    }
    memory->ignoredTargetSlotPlusOne[chosen] = (uint32_t)targetSlot + 1;
    memory->ignoreUntilTick[chosen] = now + AI_IMPROVED_IGNORE_UNIT_TICKS;
  }
  memory->trackedTargetSlotPlusOne = 0;
  /* In range and still no damage: the shot does not get there (a building behind a terrain edge or on a plateau,
     across lava). Once a second unit reports the same target, the whole faction leaves it alone instead of each
     unit trying it again every few minutes. */
  bool factionGivesUp = false;
  if (inReach) {
    factionGivesUp = AiImproved_NoteTargetWithoutDamage(factionIndex,targetSlot,AiImproved_SlotIndex(armyRuntime));
  }
  bool groupTarget = Thandor_U32ToPointer<ArmyRuntimeSlot>(armyRuntime->assignedTargetArmyRuntime) == target; /* 32-bit format field: ArmyRuntimeSlot.assignedTargetArmyRuntime */
  /* A unit that stands still on a route that does lead to the target (its end lies near the target, and the unit
     is still on its way) is held up by other units, not by the map: it leaves the attack, but the target stays a
     target and its surroundings stay open for attacks. Without this test one tank wedged in the crowd of its own
     base called the enemy's base unreachable for ten minutes - with armies of thirty and more that happened to
     nearly every attack (level-7 run of 10.11.2026: 52 units, one attack in fifty minutes). */
  bool heldUp = false;
  if (!inReach) {
    ArmyMovementRuntime *movement = ModelView_Cast<ArmyMovementRuntime>(armyRuntime);
    if (movement != nullptr && Any(movement->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      /* the route of an attack ends at the target itself, or beside its footprint when the target is a building;
         a route that was cut short ends somewhere else (the weapon's range plays no part in that) */
      const int64_t endReachQ12 = 4 * (int64_t)Q12_ONE;
      heldUp = AiImproved_DistanceSquared((movement->fallbackPosition).worldXQ12,(movement->fallbackPosition).worldYQ12,
                                          targetX,targetY) <= endReachQ12 * endReachQ12;
    }
  }
  if (groupTarget) {
    if (!heldUp) {
      AiImproved_FactionIgnoreTarget(factionIndex,targetSlot,now + AI_IMPROVED_IGNORE_FACTION_TICKS);
      if (!inReach) {
        AiImproved_NoteUnreachableArea(factionIndex,targetX,targetY);
      }
    }
    armyRuntime->assignedTargetArmyRuntime = 0;
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
  }
  if (!inReach && AiImproved_LogEnabled()) {
    /* protocol: the unit's move at the moment it gives up */
    ArmyMovementRuntime *movement = ModelView_Cast<ArmyMovementRuntime>(armyRuntime);
    if (movement != nullptr) {
      AiImproved_Log("Partei %d: Einheit %d: Weg endet bei %d/%d, naechster Punkt %d/%d, Bewegung %03X, Kommando %X",
                     factionIndex,AiImproved_SlotIndex(armyRuntime),(movement->fallbackPosition).worldXQ12 / Q12_ONE,
                     (movement->fallbackPosition).worldYQ12 / Q12_ONE,movement->movementWorldXQ12 / Q12_ONE,
                     movement->movementWorldYQ12 / Q12_ONE,(unsigned)movement->movementStateFlags,
                     (unsigned)armyRuntime->commandModeFlags);
    }
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  AiImproved_Log("Partei %d: Einheit %d (ARM %u) bei %d/%d gibt Ziel %d (ARM %u) bei %d/%d auf: %s%s",factionIndex,
                 AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId,unitX / Q12_ONE,unitY / Q12_ONE,
                 targetSlot,(unsigned)target->armyAssetId,targetX / Q12_ONE,targetY / Q12_ONE,
                 inReach ? "in Reichweite kein Schaden" :
                 heldUp ? "steht im Stau, der Weg zum Ziel ist frei" : "steht fest, kein Schaden",
                 groupTarget ? " (Gruppenziel)" : "");
  if (factionGivesUp) {
    AiImproved_Log("Partei %d: Ziel %d (ARM %u) bei %d/%d laesst sich nicht treffen, die ganze Partei laesst es "
                   "%u Minuten in Ruhe",factionIndex,targetSlot,(unsigned)target->armyAssetId,targetX / Q12_ONE,
                   targetY / Q12_ONE,AI_IMPROVED_NO_DAMAGE_TICKS / (60 * AI_IMPROVED_TICKS_PER_SECOND));
  }

  return true;
}

void AiImproved_ReleaseStaleGroupAssignment(ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_RepairsActive() || !Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED)) {
    return;
  }
  bool release;
  if (armyRuntime->assignedTargetArmyRuntime == 0) {
    /* the group's target is gone: free once the unit has finished the fight it is in */
    release = !AiImproved_ArmyFighting(armyRuntime);
  }
  else {
    /* the target lives, but the unit has no attack order and stands still (target out of sight, way blocked) */
    release = !Any(armyRuntime->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) &&
              AiImproved_TicksStandingStill(armyRuntime) >= (int32_t)AI_IMPROVED_GROUP_IDLE_RELEASE_TICKS;
  }
  if (release) {
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
    AiImproved_Log("Partei %d: Einheit %d (ARM %u) wieder frei fuer Angriffe",armyRuntime->factionIndex,
                   AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId);
  }
}

bool AiImproved_AdjustsTargetsOf(const ArmyRuntimeSlot *sourceArmyRuntime)
{
  int factionIndex = sourceArmyRuntime->factionIndex;
  if (!AiImproved_IsAiFaction(factionIndex)) {
    return false;
  }
  return AiImproved_RepairsActive() || AiImproved_GraceActive(factionIndex) || AiImproved_IsActive();
}

/* v17f: the repair unit gave this own unit or building up for now (defined with the repair units below). */
static bool AiImproved_RepairIgnores(const AiImprovedUnitMemory *memory,int slot,uint32_t now);

uint32_t AiImproved_AdjustTargetScore(ArmyRuntimeSlot *sourceArmyRuntime,ArmyRuntimeSlot *candidateArmyRuntime,
                                      uint32_t candidateScore)
{
  if ((int32_t)candidateScore <= 0) {
    return candidateScore; /* rejected (0) or below every taken candidate: left as it is */
  }
  int factionIndex = sourceArmyRuntime->factionIndex;
  ModelDefinition *candidateDefinition = AiImproved_RootDefinition(candidateArmyRuntime);
  if (candidateDefinition == nullptr || candidateArmyRuntime->factionIndex == factionIndex) {
    /* own units (repair targets) stay as they are - v17f: except one the repair unit gave up (a destroyed part
       keeps it below full, and the target search would put the beam back on it at once) */
    if (candidateDefinition != nullptr && AiImproved_RepairRulesActive() &&
        AiImproved_IsRepairAsset((uint32_t)sourceArmyRuntime->armyAssetId)) {
      /* v17f: a repair unit of the AI works only on the target AiImproved_HandleRepairUnit chose. The target search
         of every step took whatever stood within six fields - tank traps, a laboratory at 98 % under fire - and
         three repair Panthers stood at the one laboratory for the rest of the game (level-7 test of 16.11.2026). */
      const AiImprovedUnitMemory *memory = AiImproved_UnitMemory(sourceArmyRuntime);
      const int candidateSlot = AiImproved_SlotIndex(candidateArmyRuntime);
      if (memory == nullptr || candidateSlot < 0 || memory->repairTargetSlotPlusOne != (uint32_t)candidateSlot + 1 ||
          AiImproved_RepairIgnores(memory,candidateSlot,AiImproved_GameTicks())) {
        return 0;
      }
    }
    return candidateScore;
  }
  bool repairs = AiImproved_RepairsActive();
  if (repairs) {
    /* a target none of the unit's weapons can damage (MG and Flak against buildings): the original chose it all the
       same, and the unit stood shooting without effect */
    uint32_t candidateClass = (uint32_t)candidateDefinition->targetClassIndex;
    if (candidateClass < 8 && sourceArmyRuntime->targetClassShotDamage[candidateClass] <= 0) {
      return 0;
    }
    /* a target the unit gave up, or one the whole faction has learned it cannot hurt */
    AiImprovedUnitMemory *memory = AiImproved_UnitMemory(sourceArmyRuntime);
    int candidateSlot = AiImproved_SlotIndex(candidateArmyRuntime);
    if (AiImproved_FactionCannotHurt(factionIndex,candidateSlot)) {
      return 0;
    }
    if (memory != nullptr && candidateSlot >= 0) {
      uint32_t now = AiImproved_GameTicks();
      for (int i = 0; i < 3; i++) {
        if (memory->ignoredTargetSlotPlusOne[i] == (uint32_t)candidateSlot + 1 &&
            AiImproved_TicksSince(memory->ignoreUntilTick[i],now) > 0) {
          return 0;
        }
      }
    }
  }
  if (AiImproved_GraceActive(factionIndex) &&
      AiImproved_GraceProtectsFaction(factionIndex,candidateArmyRuntime->factionIndex)) {
    /* grace period: armed units of the player's side may be fought anywhere, everything else of it only inside
       the AI's own base (the user's wish of 05.11.2026: an allied AI faction is spared like the player) */
    bool armedMobile = candidateDefinition->accelerationPerTick != 0 && AiImproved_ArmyArmed(candidateArmyRuntime);
    if (!armedMobile) {
      Q12 candidateX;
      Q12 candidateY;
      if (!AiImproved_ArmyPosition(candidateArmyRuntime,&candidateX,&candidateY) ||
          !AiImproved_HumanObjectInAiBase(factionIndex,candidateArmyRuntime->factionIndex,candidateX,candidateY,
                                          AiImproved_SlotIndex(candidateArmyRuntime))) {
        return 0;
      }
    }
  }
  if (repairs && candidateDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_23) {
    /* walls and tank traps: last choice, and not at all on the way to a group target, unless that target is a
       wall itself or the unit is stuck (then the wall is in its way) */
    ArmyRuntimeSlot *groupTarget = Thandor_U32ToPointer<ArmyRuntimeSlot>(sourceArmyRuntime->assignedTargetArmyRuntime); /* 32-bit format field: ArmyRuntimeSlot.assignedTargetArmyRuntime */
    if (groupTarget != nullptr) {
      ModelDefinition *groupTargetDefinition = AiImproved_RootDefinition(groupTarget);
      bool groupTargetIsWall = groupTargetDefinition != nullptr &&
                               groupTargetDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_23;
      bool stuck = AiImproved_TicksStandingStill(sourceArmyRuntime) >= (int32_t)AI_IMPROVED_STUCK_TICKS;
      if (groupTargetIsWall || stuck) {
        return candidateScore;
      }
      return 0;
    }
    return 1;
  }
  if (AiImproved_IsActive() && candidateDefinition->accelerationPerTick != 0 &&
      !AiImproved_ArmyArmed(candidateArmyRuntime) && candidateScore <= (uint32_t)INT32_MAX / 4) {
    /* Improved AI: an unarmed intruder (radar, scout, repair unit) near the own base spots for the enemy's guns;
       the original quarters the score of targets that cannot shoot back, this gives it its full weight again */
    Q12 candidateX;
    Q12 candidateY;
    if (AiImproved_ArmyPosition(candidateArmyRuntime,&candidateX,&candidateY) &&
        AiImproved_NearOwnCore(factionIndex,candidateX,candidateY,AI_IMPROVED_GRACE_BASE_RADIUS_Q12)) {
      return candidateScore * 4;
    }
  }
  /* v17g: a hostile radar comes first for every unit that sees it in reach */
  if (AiImproved_IsActive() && AiImproved_IsRadarAsset((uint32_t)candidateArmyRuntime->armyAssetId) &&
      candidateScore <= (uint32_t)INT32_MAX / 4) {
    return candidateScore * 4;
  }
  return candidateScore;
}

bool AiImproved_GroupTargetAllowed(FactionRuntimeIndex factionIndex,ModelRuntimeSlot *targetModelRuntime)
{
  if (targetModelRuntime == nullptr) {
    return false;
  }
  /* as in AiUnitGroup_SelectBestTargetModel (1.0.8): only a live model of the current pool - the never-cleared
     workspaces can hold stale slots of an earlier level, freed slots without a definition and destroyed models
     without a root node */
  const uintptr_t poolDistance = reinterpret_cast<uintptr_t>(targetModelRuntime) -
                                 reinterpret_cast<uintptr_t>(g_ModelRuntimeSlots);
  if (g_ModelRuntimeSlots == nullptr || poolDistance % sizeof(ModelRuntimeSlot) != 0 ||
      poolDistance / sizeof(ModelRuntimeSlot) >= (uintptr_t)MODEL_RUNTIME_SLOT_COUNT ||
      targetModelRuntime->definitionOrSavedId.runtimeDefinition == nullptr ||
      targetModelRuntime->rootModelNodeOrSavedOffset.modelNode == nullptr) {
    return false;
  }
  ArmyRuntimeSlot *targetArmy = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (targetArmy == nullptr) {
    return false;
  }
  /* from level 1 on, where aircraft are about: a ground attack group does not chase an aircraft (seen in the test:
     groups of 14 and 16 units sent after a Habicht or Adler); its airport is a target, and the units' own fire
     still takes aircraft in reach */
  if (AiImproved_ExtrasActive() &&
      targetModelRuntime->definitionOrSavedId.runtimeDefinition->runtimeClassId == MODEL_RUNTIME_CLASS_21_AIRCRAFT) {
    return false;
  }
  if (AiImproved_GraceActive(factionIndex) && AiImproved_GraceProtectsFaction(factionIndex,targetArmy->factionIndex)) {
    /* what the player puts up inside the AI's base (a mine on its deposit, a tower at its gate) is not protected:
       the same exception the single units already have in AiImproved_AdjustTargetScore */
    Q12 targetX;
    Q12 targetY;
    if (!AiImproved_ArmyPosition(targetArmy,&targetX,&targetY) ||
        !AiImproved_HumanObjectInAiBase(factionIndex,targetArmy->factionIndex,targetX,targetY,
                                        AiImproved_SlotIndex(targetArmy))) {
      return false;
    }
  }
  if (AiImproved_RepairsActive() && (AiImproved_FactionIgnoresTarget(factionIndex,AiImproved_SlotIndex(targetArmy)) ||
                                     AiImproved_FactionCannotHurt(factionIndex,AiImproved_SlotIndex(targetArmy)))) {
    return false;
  }
  if (AiImproved_RepairsActive()) {
    Q12 targetX;
    Q12 targetY;
    if (AiImproved_ArmyPosition(targetArmy,&targetX,&targetY) && AiImproved_InUnreachableArea(factionIndex,targetX,targetY)) {
      return false;
    }
  }
  return true;
}

/* ---- building during a long alarm (repairs) ---- */

static constexpr uint32_t AI_IMPROVED_ALARM_BUILD_TICKS = 90 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr int AI_IMPROVED_ALARM_BUILD_KEEP_OUT_Q12 = 12 * Q12_ONE;

bool AiImproved_BuildDuringAlarm(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_RepairsActive() || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex)) {
    return false;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->alarmSinceTick == 0 ||
      AiImproved_TicksSince(AiImproved_GameTicks(),memory->alarmSinceTick) < (int32_t)AI_IMPROVED_ALARM_BUILD_TICKS) {
    return false;
  }
  if (memory->alarmBuildLogged == 0) {
    memory->alarmBuildLogged = 1;
    AiImproved_Log("Partei %d: seit %d s unter Beschuss, baut trotzdem weiter (nicht nahe der Einschlaege)",factionIndex,
                   AiImproved_TicksSince(AiImproved_GameTicks(),memory->alarmSinceTick) / (int32_t)AI_IMPROVED_TICKS_PER_SECOND);
  }
  return true;
}

bool AiImproved_AlarmKeepsCellFree(FactionRuntimeIndex factionIndex,Q12 cellWorldX,Q12 cellWorldY)
{
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  if (record->primaryAnchorCooldown == 0) {
    return false;
  }
  /* the anchor holds the hit point with its fields swapped (GameFactionRuntime_MoveImpactAlertAnchor): primaryAnchorYQ12
     is the world X, primaryAnchorXQ12 the world Y */
  int64_t distance = (int64_t)record->primaryAnchorYQ12 - cellWorldX;
  if (distance < 0) distance = -distance;
  int64_t distanceY = (int64_t)record->primaryAnchorXQ12 - cellWorldY;
  if (distanceY < 0) distanceY = -distanceY;
  return distance + distanceY < AI_IMPROVED_ALARM_BUILD_KEEP_OUT_Q12;
}

/* ---- path check before a group attack (repairs) ---- */

static bool AiImproved_ModelPosition(ModelRuntimeSlot *modelRuntime,Q12 *outWorldX,Q12 *outWorldY);

/* Scratch cell of a world point, clamped to 1..size-2 (as EntityPathing_ResolveDestinationAndRebuildRoutes). */
static void AiImproved_WorldToScratchCell(Q12 worldX,Q12 worldY,int *outRow,int *outColumn)
{
  int64_t wideProductX = (int64_t)worldX * FIELD_GRID_WORLD_X_TO_COLUMN_Q20;
  int64_t wideProductY = (int64_t)worldY * FIELD_GRID_WORLD_Y_TO_ROW_Q20;
  uint32_t scaledRowTerm = (int)((uint64_t)wideProductY >> 32) << 11 | (uint32_t)wideProductY >> 21;
  int column = (int)((((int)((uint64_t)wideProductX >> 32) << 12 | (uint32_t)wideProductX >> 20) - scaledRowTerm) +
                     GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  int row = (int)(scaledRowTerm * 2 + GRID_SCRATCH_INDEX_BIAS_Q12) >> GRID_SCRATCH_CELL_SHIFT;
  if (column < 1) column = 1;
  if (row < 1) row = 1;
  uint32_t columnLimit = column + 2U;
  if ((int)g_GridScratchWidth < (int)(column + 2U)) columnLimit = g_GridScratchWidth;
  uint32_t rowLimit = row + 2U;
  if ((int)g_GridScratchHeight < (int)(row + 2U)) rowLimit = g_GridScratchHeight;
  *outColumn = (int)columnLimit - 2;
  *outRow = (int)rowLimit - 2;
}

/* World position of the centre of scratch cell (row, column) (as GridScratch_CellCenterWorldPosition). */
static void AiImproved_ScratchCellCenter(int row,int column,Q12 *outWorldX,Q12 *outWorldY)
{
  int rowCenterQ12 = row * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12;
  int64_t wideProductX = (int64_t)(rowCenterQ12 + (column * GRID_SCRATCH_CELL_Q12 - GRID_SCRATCH_CELL_CENTER_Q12) * 2) *
                         FIELD_GRID_WORLD_COLUMN_STEP_X;
  int64_t wideProductY = (int64_t)rowCenterQ12 * FIELD_GRID_WORLD_ROW_STEP_Y;
  *outWorldX = (int)((uint64_t)wideProductX >> 32) << 19 | (uint32_t)wideProductX >> 13;
  *outWorldY = (int)((uint64_t)wideProductY >> 32) << 20 | (uint32_t)wideProductY >> 12;
}

/* Dry run of the route planning of EntityPathing_ResolveDestinationAndRebuildRoutes for one mover towards a world
   point, without giving an order: the same masks, the same straight-line test and cost propagation. Returns true
   when the mover can get within reachQ12 of the point: the line is clear, the propagation reaches it, or the
   nearest cell of its own region (where the real route would end) lies within reachQ12. Only the scratch grid's
   path costs and visited marks change (every route planning resets them first); the mover's grid influence and the
   pathing masks are restored. */
static bool AiImproved_MoverCanReach(ArmyRuntimeSlot *mover,Q12 targetX,Q12 targetY,int64_t reachQ12,Q12 *outEndX,
                                     Q12 *outEndY)
{
  /* the entity view of the route planning is the unit's model runtime (ArmyMovementRuntime.entityRuntime, +0 of the
     army slot): its +0 is the model definition and its +8 the link the grid influence handlers keep their point
     in. The army slot itself is no such view (its +0 is the model, its +8 a value from the army asset record). */
  ModelRuntimeSlot *moverModel = mover != nullptr ? (mover->modelRuntimeOrSavedOffset).modelRuntime.get() : nullptr;
  GameEntityRuntime *entity = moverModel != nullptr ? ModelView_Cast<GameEntityRuntime>(moverModel) : nullptr;
  if (entity == nullptr || g_GridScratchPrimary == nullptr || g_GridScratchWidth < 8 || g_GridScratchHeight < 8 ||
      g_GridPathCostQueueBegin == nullptr) {
    return true;
  }
  ModelRuntimeNode *node = (entity->common).ownership.modelNode;
  ModelDefinition *definition = (entity->common).ownership.modelDefinition();
  if (node == nullptr || definition == nullptr || definition->footprintRadiusClass < 0 ||
      (int)definition->terrainTraversalClass < 0) {
    return true;
  }
  Q12 startX = (node->worldTransform).translation.x;
  Q12 startY = (node->worldTransform).translation.y;
  *outEndX = targetX;
  *outEndY = targetY;
  int startRow;
  int startColumn;
  int targetRow;
  int targetColumn;
  AiImproved_WorldToScratchCell(startX,startY,&startRow,&startColumn);
  AiImproved_WorldToScratchCell(targetX,targetY,&targetRow,&targetColumn);

  const uint32_t savedEntityMask = g_GridPathEntityClassMask;
  const uint32_t savedBlockingMask = g_GridPathBlockingMask;
  const uint32_t savedHighCostMask = g_GridPathHighCostMask;
  /* Unlike the route planning, the entity the mover overlaps keeps its grid influence: the planning runs at order
     time, when that reference is fresh, while during the AI planning it can name a model being removed. A start it
     blocks is left like any blocked start (GridPathCost_RelocateFromBlockedCell). */
  ModelRuntimeClassId classId = definition->runtimeClassId;
  if ((uint32_t)classId >= 24 || g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId] == nullptr ||
      g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId] == nullptr) {
    return true;
  }
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceRemove[classId](entity);
  g_GridPathEntityClassMask = 1u << ((uint8_t)mover->factionIndex & 31);
  uint8_t gridClassShift = (uint8_t)definition->footprintRadiusClass;
  g_GridPathHighCostMask = GRID_SCRATCH_HIGH_BAND0 << (gridClassShift & 31);
  g_GridPathBlockingMask = GRID_SCRATCH_LOW_BAND0 << (gridClassShift & 31) |
                           GRID_SCRATCH_TERRAIN_CLASS_BIT24 << ((uint8_t)definition->terrainTraversalClass & 31);

  bool reachable = true;
  PathingWithoutOwnUnits withoutOwnUnits;
  FieldGridCellCoordinate nearestRow;
  FieldGridCellCoordinate nearestColumn;
  if (GridPathCost_RelocateFromBlockedCell(startRow,startColumn,&nearestRow,&nearestColumn)) {
    /* a blocked start: the route starts from the nearest open cell (none: the mover cannot move, no verdict) */
    if (nearestRow == startRow && nearestColumn == startColumn) {
      goto restore;
    }
    startRow = nearestRow;
    startColumn = nearestColumn;
  }
  {
    if (OwnSearch_RegionsActive()) {
      int rTargetRow = (int)targetRow;
      int rTargetCol = (int)targetColumn;
      if (OwnSearch_RetargetIfSeparated((uint32_t)g_GridPathBlockingMask,startRow,startColumn,&rTargetRow,&rTargetCol)) {
        Q12 endX;
        Q12 endY;
        AiImproved_ScratchCellCenter(rTargetRow,rTargetCol,&endX,&endY);
        *outEndX = endX;
        *outEndY = endY;
        reachable = AiImproved_DistanceSquared(endX,endY,targetX,targetY) <= reachQ12 * reachQ12;
        goto restore;
      }
    }
    const uint32_t scratchWidth = g_GridScratchWidth;
    GridScratchCell *startCell = g_GridScratchPrimary + (int32_t)(startRow * scratchWidth) + startColumn;
    GridScratchCell *targetCell = g_GridScratchPrimary + (int32_t)(targetRow * scratchWidth) + targetColumn;
    if (GridPathLine_TestHexSegmentBlocked(g_GridPathHighCostMask,startRow,startColumn,startCell,targetCell)) {
      const bool useAStar = OwnSearch_AStarActive();
      if (useAStar) {
        OwnSearch_ResetForAStar();
        OwnSearch_Propagate(startCell,targetRow,targetColumn);
      }
      else {
        GridScratch_ResetTraversalFlagsAndCosts();
        GridPathCost_PropagateWeightedHexNeighbors(GridPathCost_PropagationPasses(),startCell,targetRow,targetColumn);
      }
      GridScratchCell *rowAbove = startCell - scratchWidth;
      auto isCutOff = [&]() {
        return (GRID_PATH_COST_MAX_REACHED < rowAbove[scratchWidth].pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove->pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove[1].pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove[scratchWidth - 1].pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove[scratchWidth + 1].pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove[scratchWidth * 2 - 1].pathCost) &&
               (GRID_PATH_COST_MAX_REACHED < rowAbove[scratchWidth * 2].pathCost);
      };
      if (isCutOff()) {
        /* from level 5 on: the own parked units do not count, as in the real route (PathingWithoutOwnUnits) */
        if (withoutOwnUnits.Lift(entity,(int)mover->factionIndex,
                                 g_InGameRuntimeRoot != nullptr ? &g_InGameRuntimeRoot->worldRuntime : nullptr)) {
          if (useAStar) {
            OwnSearch_ResetForAStar();
            OwnSearch_Propagate(startCell,targetRow,targetColumn);
          }
          else {
            GridScratch_ResetTraversalFlagsAndCosts();
            GridPathCost_PropagateWeightedHexNeighbors(GridPathCost_PropagationPasses(),startCell,targetRow,targetColumn);
          }
        }
        /* Re-check after lifting own units: only mark unreachable if STILL cut off by static obstacles! */
        if (isCutOff()) {
          FieldGridCellCoordinate reachableRow;
          FieldGridCellCoordinate reachableColumn;
          GridPathRegion_MarkUnreachableFromCell(targetRow,targetColumn,startRow,startColumn,&reachableRow,
                                                 &reachableColumn);
          Q12 endX;
          Q12 endY;
          AiImproved_ScratchCellCenter(reachableRow,reachableColumn,&endX,&endY);
          *outEndX = endX;
          *outEndY = endY;
          reachable = AiImproved_DistanceSquared(endX,endY,targetX,targetY) <= reachQ12 * reachQ12;
        }
      }
      if (!useAStar) {
        GridScratch_ResetTraversalFlagsAndCosts();
      }
    }
  }
restore:
  withoutOwnUnits.Restore();
  g_ArmyRuntimeOrderHandlerMatrix11Columns24Classes.gridInfluenceAdd[classId](entity);
  g_GridPathEntityClassMask = savedEntityMask;
  g_GridPathBlockingMask = savedBlockingMask;
  g_GridPathHighCostMask = savedHighCostMask;
  return reachable;
}

static constexpr int AI_IMPROVED_REACH_TEST_MOVERS = 4;

bool AiImproved_GroupCanReachTarget(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,
                                    uint32_t collectedCount,ModelRuntimeSlot *targetModelRuntime)
{
  if (!AiImproved_RepairsActive() || targetModelRuntime == nullptr || collectedCount == 0) {
    return true;
  }
  Q12 targetX;
  Q12 targetY;
  if (!AiImproved_ModelPosition(targetModelRuntime,&targetX,&targetY)) {
    return true;
  }
  /* The movers: the ground or water units of the group nearest to the target (aircraft fly over everything), up to
     AI_IMPROVED_REACH_TEST_MOVERS of them, nearest first. The way exists as soon as one of them has it. Only the
     nearest one was asked at first - and when that unit stood shut in between buildings of its own base, the
     faction took every target on the map for unreachable (level-7 run of 10.11.2026: three areas closed for ten
     minutes at once, each with the remark that the units would only get as far as their own parking place). */
  ArmyRuntimeSlot *tried[AI_IMPROVED_REACH_TEST_MOVERS] = {};
  Q12 endX = targetX;
  Q12 endY = targetY;
  for (int attempt = 0; attempt < AI_IMPROVED_REACH_TEST_MOVERS; attempt++) {
    ArmyRuntimeSlot *mover = nullptr;
    int64_t bestDistance = INT64_MAX;
    for (uint32_t i = 0; i < collectedCount; i++) {
      ArmyRuntimeSlot *army = collectedArmies[i];
      Q12 x;
      Q12 y;
      ModelDefinition *definition = army != nullptr ? AiImproved_RootDefinition(army) : nullptr;
      if (definition == nullptr || definition->accelerationPerTick == 0 || definition->targetClassIndex == 5 ||
          !AiImproved_ArmyPosition(army,&x,&y)) {
        continue;
      }
      bool already = false;
      for (int k = 0; k < attempt; k++) {
        already = already || tried[k] == army;
      }
      if (already) {
        continue;
      }
      int64_t distance = AiImproved_DistanceSquared(x,y,targetX,targetY);
      if (distance < bestDistance) {
        bestDistance = distance;
        mover = army;
      }
    }
    if (mover == nullptr) {
      if (attempt == 0) {
        return true; /* nothing that drives or swims */
      }
      break;
    }
    tried[attempt] = mover;
    /* within weapon range of the target's centre plus room for a building's footprint */
    int64_t reachQ12 = (int64_t)mover->weaponRangeQ12 + 4 * (int64_t)Q12_ONE;
    Q12 moverEndX;
    Q12 moverEndY;
    if (AiImproved_MoverCanReach(mover,targetX,targetY,reachQ12,&moverEndX,&moverEndY)) {
      return true;
    }
    if (attempt == 0) {
      endX = moverEndX;
      endY = moverEndY;
    }
  }
  ArmyRuntimeSlot *targetArmy = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  AiImproved_Log("Partei %d: Weg zum Ziel %d (ARM %u) bei %d/%d fehlt, die Einheiten kaemen nur bis %d/%d",factionIndex,
                 targetArmy != nullptr ? AiImproved_SlotIndex(targetArmy) : -1,
                 targetArmy != nullptr ? (unsigned)targetArmy->armyAssetId : 0u,targetX / Q12_ONE,targetY / Q12_ONE,
                 endX / Q12_ONE,endY / Q12_ONE);
  AiImproved_NoteUnreachableArea(factionIndex,targetX,targetY);
  return false;
}

uint32_t AiImproved_CountGroupUnitsDamaging(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount,
                                           ModelRuntimeSlot *targetModelRuntime)
{
  if (targetModelRuntime == nullptr) {
    return 0;
  }
  ModelDefinition *targetDefinition = AiImproved_RootDefinition(targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime);
  if (targetDefinition == nullptr) {
    return 0;
  }
  uint32_t targetClass = (uint32_t)targetDefinition->targetClassIndex;
  if (targetClass >= 8) {
    return 0;
  }
  uint32_t damaging = 0;
  for (uint32_t i = 0; i < collectedCount; i++) {
    if (collectedArmies[i] != nullptr && collectedArmies[i]->targetClassShotDamage[targetClass] > 0) {
      damaging++;
    }
  }
  return damaging;
}

/* Guard post of idle defenders: at most this far from the headquarters toward the threat (and at most 2/5 of the
   way), on the base site nearest to that point; the units stand on rings of GUARD_RING around it, every unit at
   a place of its own, which it keeps from pass to pass. */
static constexpr int64_t AI_IMPROVED_GUARD_DISTANCE_Q12 = 8 * (int64_t)Q12_ONE;
static constexpr int AI_IMPROVED_GUARD_RING_Q12 = 5 * Q12_ONE / 2;
static constexpr int64_t AI_IMPROVED_GUARD_TOLERANCE_Q12 = 3 * (int64_t)Q12_ONE;
/* Four rings of 8, 12, 16 and 20 places (2.5, 5, 7.5 and 10 units out, the places two to three units apart, every
   second ring turned by half a place). The place used to follow from the unit's slot number alone (24 places):
   with thirty units several got the same one and stood jammed around it - 15 of 39 units "festgefahren" in the
   level-7 run of 10.11.2026. */
static constexpr int AI_IMPROVED_GUARD_RINGS = 4;
static constexpr int AI_IMPROVED_GUARD_PLACES = 8 + 12 + 16 + 20;

static void AiImproved_GuardPlacePosition(int place,const FieldGridCell *guardCell,Q12 *outX,Q12 *outY)
{
  int ring = 0;
  int ringPlaces = 8;
  while (ring + 1 < AI_IMPROVED_GUARD_RINGS && place >= ringPlaces) {
    place -= ringPlaces;
    ringPlaces += 4;
    ring++;
  }
  FixedSinCos ringOffset = FixedMath_SinCosScaled((uint32_t)place * (FIXED_ANGLE16_FULL_TURN / (uint32_t)ringPlaces) +
                                                  (uint32_t)(ring & 1) * (FIXED_ANGLE16_FULL_TURN / (uint32_t)(ringPlaces * 2)),
                                                  AI_IMPROVED_GUARD_RING_Q12 * (ring + 1));
  *outX = guardCell->worldX + ringOffset.cosValue;
  *outY = guardCell->worldY + ringOffset.sinValue;
}

/* A defender this rule moves: an armed ground unit (ships and aircraft keep their place). */
static bool AiImproved_IsGuardUnit(ArmyRuntimeSlot *army)
{
  ModelDefinition *definition = AiImproved_RootDefinition(army);
  if (definition == nullptr) {
    return false;
  }
  ModelRuntimeClassId unitClass = definition->runtimeClassId;
  if (unitClass != MODEL_RUNTIME_CLASS_01_GROUND && unitClass != MODEL_RUNTIME_CLASS_02_TRACKED &&
      unitClass != MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER && unitClass != MODEL_RUNTIME_CLASS_17_DEPLOYING_GLIDER) {
    return false;
  }
  return AiImproved_ArmyArmed(army);
}
bool AiImproved_UnitOnlyAtHome(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *army)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_ECONOMY || !AiImproved_IsAiFaction(factionIndex) ||
      g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0 || /* an alarm: they are needed here */
      army == nullptr || army->modelNodeRuntime == nullptr || army->assignedTargetArmyRuntime != 0 ||
      Any(army->movementStateFlags & ARMY_MOVEMENT_LOCKED) || !AiImproved_IsGuardUnit(army) ||
      !AiImproved_UnitReadyForAttack(army)) {
    return false;
  }
  AiImproved_ReleaseStaleGroupAssignment(army);
  if (Any(army->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED)) {
    return false;
  }
  const AiImprovedUnitMemory *memory = AiImproved_UnitMemory(army);
  /* or on its way to the gathering place outside */
  return memory != nullptr && (memory->guardPlacePlusOne != 0 || memory->outsideTick != 0);
}
/* A unit sent to its post gets no new order for a minute (it is on its way); one that then stands still for 10 s
   short of it (a building or a slope takes the place) keeps where it stands until the post moves. */
static constexpr uint32_t AI_IMPROVED_GUARD_TRAVEL_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_GUARD_SETTLE_TICKS = 10 * AI_IMPROVED_TICKS_PER_SECOND;

static bool AiImproved_KeepsOutside(int factionIndex,ArmyRuntimeSlot *army);

void AiImproved_PositionIdleDefenders(ArmyRuntimeSlot **collectedArmies,uint32_t collectedCount)
{
  if (!AiImproved_IsActive() || collectedCount == 0 || collectedArmies[0] == nullptr || g_AiWorkspace09Count == 0) {
    return;
  }
  int factionIndex = collectedArmies[0]->factionIndex;
  if (!AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  Q12 baseX;
  Q12 baseY;
  Q12 threatX;
  Q12 threatY;
  if (!AiImproved_FactionBaseCentre(&baseX,&baseY) || !AiImproved_NearestThreat(baseX,baseY,&threatX,&threatY)) {
    return;
  }
  int64_t deltaX = (int64_t)threatX - baseX;
  int64_t deltaY = (int64_t)threatY - baseY;
  int64_t distance = FixedMath_Length2((int)deltaX,(int)deltaY);
  if (distance < 4 * (int64_t)Q12_ONE) {
    return; /* the threat is in the base: the alarm handles it */
  }
  int64_t guardDistance = distance * 2 / 5;
  if (guardDistance > AI_IMPROVED_GUARD_DISTANCE_Q12) guardDistance = AI_IMPROVED_GUARD_DISTANCE_Q12;
  Q12 pointX = (Q12)(baseX + deltaX * guardDistance / distance);
  Q12 pointY = (Q12)(baseY + deltaY * guardDistance / distance);
  /* on solid ground of the base: the nearest base site */
  FieldGridCell *guardCell = nullptr;
  int64_t bestDistance = INT64_MAX;
  FieldGridCell **gridCellCursor = g_AiWorkspace09Cells;
  for (uint32_t i = 0; i < g_AiWorkspace09Count; i++, gridCellCursor++) {
    int64_t cellDistance = AiImproved_ManhattanQ12((*gridCellCursor)->worldX,(*gridCellCursor)->worldY,pointX,pointY);
    if (cellDistance < bestDistance) {
      bestDistance = cellDistance;
      guardCell = *gridCellCursor;
    }
  }
  if (guardCell == nullptr) {
    return;
  }
  /* Every unit a place of its own. First the units that hold one from an earlier pass keep it (as long as the post
     has not moved and no other unit of this pass claimed it), then the others take the next free one, counted on
     from their slot number so that the choice is the same from pass to pass. */
  bool placeTaken[AI_IMPROVED_GUARD_PLACES] = {};
  for (uint32_t i = 0; i < collectedCount; i++) {
    ArmyRuntimeSlot *army = collectedArmies[i];
    AiImprovedUnitMemory *unitMemory = AiImproved_IsGuardUnit(army) ? AiImproved_UnitMemory(army) : nullptr;
    if (unitMemory == nullptr || unitMemory->guardPlacePlusOne == 0) continue;
    const int place = (int)unitMemory->guardPlacePlusOne - 1;
    Q12 placeX;
    Q12 placeY;
    if (place < AI_IMPROVED_GUARD_PLACES) {
      AiImproved_GuardPlacePosition(place,guardCell,&placeX,&placeY);
    }
    if (place >= AI_IMPROVED_GUARD_PLACES || placeTaken[place] ||
        AiImproved_ManhattanQ12(unitMemory->guardPostX,unitMemory->guardPostY,placeX,placeY) >= (int64_t)Q12_ONE) {
      unitMemory->guardPlacePlusOne = 0; /* the post moved, or the place went to another unit */
      continue;
    }
    placeTaken[place] = true;
  }
  uint32_t moved = 0;
  for (uint32_t i = 0; i < collectedCount; i++) {
    ArmyRuntimeSlot *army = collectedArmies[i];
    if (!AiImproved_IsGuardUnit(army)) continue;
    Q12 unitX;
    Q12 unitY;
    if (!AiImproved_ArmyPosition(army,&unitX,&unitY)) continue;
    AiImprovedUnitMemory *unitMemory = AiImproved_UnitMemory(army);
    if (unitMemory == nullptr || AiImproved_KeepsOutside(factionIndex,army)) continue;
    if (unitMemory->guardPlacePlusOne == 0) {
      int slot = AiImproved_SlotIndex(army);
      int place = (slot < 0 ? 0 : slot) % AI_IMPROVED_GUARD_PLACES;
      int tried = 0;
      while (tried < AI_IMPROVED_GUARD_PLACES && placeTaken[place]) {
        place = (place + 1) % AI_IMPROVED_GUARD_PLACES;
        tried++;
      }
      if (tried == AI_IMPROVED_GUARD_PLACES) continue; /* more defenders than places: the rest stays where it is */
      placeTaken[place] = true;
      unitMemory->guardPlacePlusOne = (uint32_t)place + 1;
      /* a new place: remembered with its position, and no order for it given yet */
      AiImproved_GuardPlacePosition(place,guardCell,&unitMemory->guardPostX,&unitMemory->guardPostY);
      unitMemory->guardOrderTick = 0;
      unitMemory->guardSettled = 0;
    }
    Q12 postX;
    Q12 postY;
    AiImproved_GuardPlacePosition((int)unitMemory->guardPlacePlusOne - 1,guardCell,&postX,&postY);
    int64_t postDistance = AiImproved_ManhattanQ12(unitX,unitY,postX,postY);
    if (postDistance <= AI_IMPROVED_GUARD_TOLERANCE_Q12) continue;
    uint32_t now = AiImproved_GameTicks();
    if (unitMemory->guardOrderTick != 0 &&
        AiImproved_ManhattanQ12(unitMemory->guardPostX,unitMemory->guardPostY,postX,postY) < (int64_t)Q12_ONE) {
      /* settled counts only near the post (a unit that went on an attack since is sent back) */
      if ((unitMemory->guardSettled != 0 && postDistance <= 8 * (int64_t)Q12_ONE) ||
          AiImproved_TicksSince(now,unitMemory->guardOrderTick) < (int32_t)AI_IMPROVED_GUARD_TRAVEL_TICKS) {
        continue;
      }
      if (AiImproved_TicksStandingStill(army) >= (int32_t)AI_IMPROVED_GUARD_SETTLE_TICKS) {
        unitMemory->guardSettled = 1;
        continue;
      }
    }
    army->aiUnitState = AI_UNIT_COMMANDED_STATE;
    ArmyRuntime_StartRoutedMoveCommand(postY,postX,reinterpret_cast<ArmyMovementRuntime *>(army)); /* the army slot as its movement view, as in units.cpp */
    AiImproved_RestartMovementClock(army);
    unitMemory->guardPostX = postX;
    unitMemory->guardPostY = postY;
    unitMemory->guardOrderTick = now == 0 ? 1 : now;
    unitMemory->guardSettled = 0;
    moved++;
  }
  if (moved != 0) {
    AiImproved_Log("Partei %d: %u Verteidiger beziehen Stellung bei %d/%d (Richtung %d/%d)",factionIndex,moved,
                   guardCell->worldX / Q12_ONE,guardCell->worldY / Q12_ONE,threatX / Q12_ONE,threatY / Q12_ONE);
  }
}

void AiImproved_OnGroupAttack(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,uint32_t unitCount,
                              ModelRuntimeSlot *targetModelRuntime,uint32_t maxWaveDelayTicks)
{
  if (!AiImproved_AnyActive()) {
    return;
  }
  uint32_t now = AiImproved_GameTicks();
  if (factionIndex >= 0 && factionIndex <= 7) {
    AiImprovedFactionMemory &mem = g_AiImprovedFactionMemory[factionIndex];
    mem.lastGroupAttackTick = now;
    mem.attackSequenceEndTick = now + maxWaveDelayTicks;
    const uint32_t pauseTicks = AiImproved_AttackPauseTicksForFaction(factionIndex);
    mem.nextGroupAttackTick = pauseTicks != 0 ? (now + maxWaveDelayTicks + pauseTicks) : 0;
    mem.attacksSinceStatus++;
  }
  /* a new order: the units waited in the base until now, which is no sign of being stuck */
  for (uint32_t i = 0; i < unitCount; i++) {
    AiImproved_RestartMovementClock(collectedArmies[i]);
  }
  if (!AiImproved_LogEnabled() || targetModelRuntime == nullptr) {
    return;
  }
  ArmyRuntimeSlot *targetArmy = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (targetArmy == nullptr) {
    return;
  }
  AiImproved_Log("Partei %d: Angriff mit %u Einheiten auf Partei %d, Ziel %d (ARM %u, Klasse %d), %u Wellen, "
                 "zuerst ARM %u",factionIndex,unitCount,targetArmy->factionIndex,AiImproved_SlotIndex(targetArmy),
                 (unsigned)targetArmy->armyAssetId,targetModelRuntime->definitionOrSavedId.runtimeDefinition->runtimeClassId,
                 AiImproved_IsActive() && AiImproved_Settings().waves ?
                      (unitCount + AiImproved_AttackWaveSize(unitCount) - 1) / AiImproved_AttackWaveSize(unitCount) : 1u,
                 unitCount != 0 && collectedArmies[0] != nullptr ? (unsigned)collectedArmies[0]->armyAssetId : 0u);
  /* the first unit's move after the order: where it stands, where the route leads (fallback = end of the route,
     primary = next route point) and its movement flags */
  if (unitCount != 0 && collectedArmies[0] != nullptr) {
    ArmyMovementRuntime *movement = ModelView_Cast<ArmyMovementRuntime>(collectedArmies[0]);
    Q12 x;
    Q12 y;
    Q12 tx;
    Q12 ty;
    if (movement != nullptr && AiImproved_ArmyPosition(collectedArmies[0],&x,&y) &&
        AiImproved_ArmyPosition(targetArmy,&tx,&ty)) {
      AiImproved_Log("Partei %d: Einheit %d bei %d/%d, Ziel bei %d/%d, Weg endet bei %d/%d, naechster Punkt %d/%d, "
                     "Bewegung %03X, Wartezeit %d",factionIndex,AiImproved_SlotIndex(collectedArmies[0]),x / Q12_ONE,
                     y / Q12_ONE,tx / Q12_ONE,ty / Q12_ONE,(movement->fallbackPosition).worldXQ12 / Q12_ONE,
                     (movement->fallbackPosition).worldYQ12 / Q12_ONE,movement->movementWorldXQ12 / Q12_ONE,
                     movement->movementWorldYQ12 / Q12_ONE,(unsigned)movement->movementStateFlags,
                     (int)movement->retryCountdown);
    }
  }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Repairs: pioneer memory                                                                                      */

AiImprovedPioneerMemory *AiImproved_PioneerMemory(ArmyRuntimeSlot *armyRuntime)
{
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  return memory != nullptr ? &memory->pioneer : nullptr;
}

void AiImproved_PioneerRememberFailedSite(AiImprovedPioneerMemory *memory,Q12 worldX,Q12 worldY)
{
  uint32_t now = AiImproved_GameTicks();
  int chosen = 0;
  for (int i = 0; i < AI_IMPROVED_PIONEER_FAILED_SITES; i++) {
    if (AiImproved_TicksSince(memory->failedUntilTick[i],now) <= 0) {
      chosen = i;
      break;
    }
    if (AiImproved_TicksSince(memory->failedUntilTick[i],memory->failedUntilTick[chosen]) < 0) {
      chosen = i;
    }
  }
  memory->failedX[chosen] = worldX;
  memory->failedY[chosen] = worldY;
  memory->failedUntilTick[chosen] = now + AI_IMPROVED_PIONEER_FAILED_SITE_TICKS;
}

bool AiImproved_PioneerSiteFailed(const AiImprovedPioneerMemory *memory,Q12 worldX,Q12 worldY)
{
  uint32_t now = AiImproved_GameTicks();
  for (int i = 0; i < AI_IMPROVED_PIONEER_FAILED_SITES; i++) {
    if (AiImproved_TicksSince(memory->failedUntilTick[i],now) > 0 &&
        AiImproved_ManhattanQ12(worldX,worldY,memory->failedX[i],memory->failedY[i]) < 3 * (int64_t)Q12_ONE) {
      return true;
    }
  }
  return false;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Improved AI (level 2 and up)                                                                                 */

/* Levels 8 and 9 let every faction keep more units and buildings than the original's lists hold. All factions share
   the game's 1024 army slots: once three quarters are taken, the limits of Hell hold again, so a full map never runs
   out of slots (the player's units come out of the same pool). Counted once per game second. */
static bool AiImproved_ArmySlotsTight()
{
  static uint32_t s_countedTick = UINT32_MAX;
  static bool s_tight = false;
  const uint32_t second = AiImproved_GameTicks() / AI_IMPROVED_TICKS_PER_SECOND;
  if (s_countedTick != second && g_ArmyRuntimeSlots != nullptr) {
    s_countedTick = second;
    int used = 0;
    for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
      if (g_ArmyRuntimeSlots[slot].modelNodeRuntime != nullptr) used++;
    }
    s_tight = used >= ARMY_RUNTIME_SLOT_COUNT * 3 / 4;
  }
  return s_tight;
}

/* Levels 8 to 10: units of all AI factions together from which on each one stops at Hell's limit. A single opponent
   never gets there; five of them with 250 units each would make every step too slow. */
static constexpr int AI_IMPROVED_ALL_UNITS_LIMIT = 320;

static bool AiImproved_AllArmiesLarge()
{
  static uint32_t s_countedTick = UINT32_MAX;
  static bool s_large = false;
  const uint32_t second = AiImproved_GameTicks() / AI_IMPROVED_TICKS_PER_SECOND;
  if (s_countedTick != second && g_ArmyRuntimeSlots != nullptr) {
    s_countedTick = second;
    int units = 0;
    for (int slot = 0; slot < ARMY_RUNTIME_SLOT_COUNT; slot++) {
      const ArmyRuntimeSlot *army = &g_ArmyRuntimeSlots[slot];
      if (army->modelNodeRuntime != nullptr &&
          (uint32_t)army->armyAssetId < ARM_0300_BUILDING_MDL0301 &&
          AiImproved_IsAiFaction((int)army->factionIndex)) units++;
    }
    s_large = units >= AI_IMPROVED_ALL_UNITS_LIMIT;
  }
  return s_large;
}

bool AiImproved_RouteRetryMustWait(int factionIndex,int slotIndex,Q12 worldX,Q12 worldY)
{
  static constexpr uint32_t RETRIES_PER_STEP = 12;
  static uint32_t s_tick = UINT32_MAX;
  static uint32_t s_retries = 0;
  static int s_rrCursor = 0;
  if (AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL || !AiImproved_IsAiFaction(factionIndex)) return false;
  const uint32_t tick = AiImproved_GameTicks();
  static const bool s_off = getenv("OPEN_THANDOR_AI_NO_RETRY_PAUSE") != nullptr; /* test aid */
  if (!s_off && slotIndex >= 0 && slotIndex < ARMY_RUNTIME_SLOT_COUNT) {
    /* in a jam the units push each other a little; the game then planned anew in every step - most of the plans
       of a step went to them (Nimm 2 03, level 10: a quarter of the whole time) */
    const AiImprovedRetryMemory &memory = s_AiImprovedRetries[slotIndex];
    const int64_t near = Q12_ONE / 2;
    if (memory.count != 0 && tick - memory.tick < ARMY_MOVEMENT_RETRY_TICKS * memory.count &&
        AiImproved_DistanceSquaredQ12(memory.x,memory.y,worldX,worldY) <= near * near) return true;
  }
  if (s_tick != tick) {
    s_tick = tick;
    s_retries = 0;
    s_rrCursor = (s_rrCursor + 64) % ARMY_RUNTIME_SLOT_COUNT;
  }
  /* Fair round-robin slice so high-slot units in a 40..256 army are never starved by slots 0..3. */
  if (s_retries >= RETRIES_PER_STEP / 2 && slotIndex >= 0 && slotIndex < ARMY_RUNTIME_SLOT_COUNT) {
    const int distFromCursor = (slotIndex - s_rrCursor + ARMY_RUNTIME_SLOT_COUNT) % ARMY_RUNTIME_SLOT_COUNT;
    if (distFromCursor >= ARMY_RUNTIME_SLOT_COUNT / 2) {
      return true;
    }
  }
  return ++s_retries > RETRIES_PER_STEP;
}

int AiImproved_RouteRetryPause(int factionIndex,int slotIndex,Q12 worldX,Q12 worldY)
{
  static const bool s_off = getenv("OPEN_THANDOR_AI_NO_RETRY_PAUSE") != nullptr; /* test aid */
  if (s_off || AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL || !AiImproved_IsAiFaction(factionIndex) || slotIndex < 0 ||
      slotIndex >= ARMY_RUNTIME_SLOT_COUNT) return ARMY_MOVEMENT_RETRY_TICKS;
  AiImprovedRetryMemory &memory = s_AiImprovedRetries[slotIndex];
  const int64_t near = Q12_ONE / 2;
  if (AiImproved_DistanceSquaredQ12(memory.x,memory.y,worldX,worldY) > near * near) {
    memory.x = worldX;
    memory.y = worldY;
    memory.count = 0;
  }
  if (memory.count < 3) memory.count++;
  memory.tick = AiImproved_GameTicks();
  return ARMY_MOVEMENT_RETRY_TICKS * (int)memory.count;
}

uint32_t AiImproved_StructureListCapacity()
{
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT) return AI_WORKSPACE00_CAPACITY_TOP;
  return AiImproved_Level() > AI_IMPROVED_LEVEL_HELL ? AI_WORKSPACE00_CAPACITY_HIGH : AI_WORKSPACE00_CAPACITY;
}

uint32_t AiImproved_UnitListCapacity()
{
  uint32_t cap = AI_WORKSPACE01_CAPACITY;
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT) cap = AI_WORKSPACE01_CAPACITY_TOP;
  else if (AiImproved_Level() >= AI_IMPROVED_LEVEL_HELL) cap = AI_WORKSPACE01_CAPACITY_HIGH;
  const int custom = AiImproved_Settings().maxUnitsSetting;
  if (custom > (int)cap) {
    cap = std::min<uint32_t>((uint32_t)custom,AI_WORKSPACE01_CAPACITY_TOP);
  }
  return cap;
}

/* levels 8 and 9: no further tower while the slots run short or the list of own buildings is nearly full */
static bool AiImproved_TowerRoomGone()
{
  return AiImproved_Level() > AI_IMPROVED_LEVEL_HELL &&
         (AiImproved_ArmySlotsTight() || g_AiWorkspace00Count + 24 >= AiImproved_StructureListCapacity());
}

/* Levels 8 to 10: a third of the planned faction's units stand in a jam. Its base is full then; more units would only
   close the last lanes (Das Wrack, level 8, faction 2: 63 of 98 units stood between its factories). */
static bool AiImproved_BaseJammed()
{
  uint32_t jammed = 0;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *model = g_AiWorkspace01Units[i].modelRuntime;
    ArmyRuntimeSlot *army = model != nullptr ? model->ownerArmyRuntimeOrSavedOffset.armyRuntime : nullptr;
    if (army == nullptr || !Any(army->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || AiImproved_ArmyFighting(army)) continue;
    if (AiImproved_TicksStandingStill(army) >= (int32_t)AI_IMPROVED_STUCK_TICKS) jammed++;
  }
  return jammed * 3 > g_AiWorkspace01Count;
}

uint32_t AiImproved_ArmyUnitLimit()
{
  const int custom = AiImproved_Settings().maxUnitsSetting;
  uint32_t limit = custom > 0 ? (uint32_t)custom : g_AiImprovedLevelParameters[AiImproved_Level()].armyUnitLimit;
  const uint32_t hellLimit = g_AiImprovedLevelParameters[AI_IMPROVED_LEVEL_HELL].armyUnitLimit;
  if (limit > hellLimit && g_AiWorkspace01Count >= hellLimit && AiImproved_BaseJammed()) {
    return hellLimit;
  }
  if (limit > hellLimit && (AiImproved_ArmySlotsTight() || AiImproved_AllArmiesLarge())) {
    return hellLimit;
  }
  return limit;
}

bool AiImproved_CheatsDisabled()
{
  return AiImproved_SinglePlayer() && !OriginalMode_IsOn() && AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT;
}

/* Per-behaviour adjustment of the level's army limit (levels 2..9 only; level 10 Ragnarök stays untouched at full cap). */
uint32_t AiImproved_ArmyUnitLimitForFaction(FactionRuntimeIndex factionIndex)
{
  const uint32_t base = AiImproved_ArmyUnitLimit();
  if (!AiImproved_IsActive() || AiImproved_Level() < 2 || AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT) {
    return base;
  }
  uint32_t pct = 100u;
  switch (AiImproved_FactionBehaviour(factionIndex)) {
  case AI_BEHAVIOUR_FORTRESS:      pct = 65u;  break;
  case AI_BEHAVIOUR_AIR_LORD:      pct = 80u;  break;
  case AI_BEHAVIOUR_SIEGE:         pct = 85u;  break;
  case AI_BEHAVIOUR_TANK_SPEC:     pct = 95u;  break;
  case AI_BEHAVIOUR_SUPPLY_HUNTER: pct = 110u; break;
  case AI_BEHAVIOUR_ECONOMY_TECH:
  case AI_BEHAVIOUR_GLIDER_SPEC:   pct = 115u; break;
  case AI_BEHAVIOUR_BLITZKRIEG:    pct = 125u; break;
  default:                         pct = 100u; break;
  }
  if (pct == 100u) {
    return base;
  }
  uint32_t scaled = (base * pct + 50u) / 100u;
  if (scaled < 6u) scaled = 6u;
  const uint32_t listCap = AiImproved_UnitListCapacity();
  if (scaled > listCap) scaled = listCap;
  return scaled;
}

bool AiImproved_IdleFactoriesActive()
{
  return AiImproved_Level() >= AI_IMPROVED_IDLE_FACTORY_LEVEL;
}

uint32_t AiImproved_BaseArmyUnits()
{
  if (!AiImproved_IsActive()) {
    return 0;
  }
  return g_AiImprovedLevelParameters[AiImproved_Level()].groupAttackUnits + 2;
}

bool AiImproved_PurchasePassesOver(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind)
{
  (void)factionIndex;
  /* the reserve headquarters: a second one while the first stands (workspace 00 of the planning faction) */
  return AiImproved_IsActive() && kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
         entityId == ARM_0300_BUILDING_MDL0301 && g_AiWorkspaceOwnedAsset300Runtime != nullptr;
}

void AiImproved_NoteIdleFactoryCandidate(FactionRuntimeIndex factionIndex,uint32_t armyAssetId,bool baseArmy)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (memory->idleFactoryLogTick != 0 &&
      AiImproved_TicksSince(now,memory->idleFactoryLogTick) < (int32_t)(60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    return;
  }
  memory->idleFactoryLogTick = now == 0 ? 1 : now;
  if (baseArmy) {
    AiImproved_Log("Partei %d: Grundarmee (%u von %u Einheiten), freie Fabrik bekommt ARM %u",factionIndex,
                   g_AiWorkspace01Count,AiImproved_BaseArmyUnits(),armyAssetId);
  }
  else {
    AiImproved_Log("Partei %d: Xenitlager voll, freie Fabrik bekommt ARM %u",factionIndex,armyAssetId);
  }
}

uint32_t AiImproved_GroupAttackStrength(FactionRuntimeIndex factionIndex,uint32_t ownUnitCount)
{
  const uint32_t levelUnits = g_AiImprovedLevelParameters[AiImproved_Level()].groupAttackUnits;
  uint32_t units = levelUnits;
  /* A big army attacks in a big group: up to a third of it, at most twice the level's group. The user's battle
     showed 33 attacks, every one of them four to six units, while the faction had twenty-five. */
  uint32_t wanted = ownUnitCount / 3;
  if (wanted > 2 * levelUnits) wanted = 2 * levelUnits;
  if (wanted > units) units = wanted;
  /* but after AI_IMPROVED_GROUP_WAIT_TICKS without an attack the level's group is enough again, so a faction
     whose units are tied up does not stop attacking altogether */
  if ((factionIndex >= 1) && (factionIndex <= 7)) {
    const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
    if (memory->lastGroupAttackTick != 0 &&
        AiImproved_TicksSince(AiImproved_GameTicks(),memory->lastGroupAttackTick) >=
        (int32_t)AI_IMPROVED_GROUP_WAIT_TICKS) {
      units = levelUnits;
    }
  }
  /* Briefing aggression slider (50..200 %) and per-faction behaviour doctrine. */
  {
    const uint32_t agg = AiImproved_AggressionPercent();
    if (agg != 100u) {
      units = (units * 100u + agg / 2u) / agg;
      if (units < 2u) units = 2u;
    }
    uint32_t behPct = 100u;
    switch (AiImproved_FactionBehaviour(factionIndex)) {
    case AI_BEHAVIOUR_BLITZKRIEG:    behPct = 75u; break;
    case AI_BEHAVIOUR_SUPPLY_HUNTER: behPct = 80u; break;
    case AI_BEHAVIOUR_FORTRESS:
    case AI_BEHAVIOUR_ECONOMY_TECH:  behPct = 125u; break;
    default:                         behPct = 100u; break;
    }
    if (behPct != 100u) {
      units = (units * behPct + 50u) / 100u;
      if (units < 2u) units = 2u;
    }
  }
  /* A small army (early game, heavy losses) attacks with three quarters of what it has, at least two units,
     instead of waiting for a group it cannot reach. */
  uint32_t reachable = ownUnitCount * 3 / 4;
  if (reachable < 2) reachable = 2;
  if (units > reachable) units = reachable;
  /* diplomatie.ini "verbuendete_helfen": the player named a joint target and waits for his allies: a third of the
     units, at least three, are enough, also slightly damaged ones (three quarters of full strength) */
  if (Diplomacy_JointTarget(factionIndex) != 0) {
    const uint32_t third = std::max<uint32_t>(ownUnitCount / 3,3);
    return std::min(units,third) * 192;
  }
  return units * 256;
}

/* ThJaNDoR (Jan's wish of 31.12.2026): AI extraction scaling by level - 7: x3, 8: x4, 9: x5, 10: x6 (+endless);
   player stays normal on 9 & 10 (1..8 keep "ausgleich"). */
static const uint32_t s_AiImprovedLevelExtraction[AI_IMPROVED_LEVEL_MAXIMUM + 1] = {
    100, 110, 125, 150, 175, 200, 250, 300, 400, 500, 600};

bool AiImproved_ExtractionScaled()
{
  return AiImproved_SinglePlayer() && !OriginalMode_IsOn() && AiImproved_Level() >= 1;
}

uint32_t AiImproved_ScaleAiExtraction(uint32_t gameSpeedQ8)
{
  const int setting = AiImproved_Settings().extractionSetting;
  const uint32_t percent = setting < 0 ? s_AiImprovedLevelExtraction[AiImproved_Level()] : (uint32_t)setting;
  return gameSpeedQ8 * percent / 100;
}

/* v18n "ausgleich": the share of a human faction's mine (base 128, upgrades 144, 160) or pump (128, 160, 192) with
   each upgrade worth +35 % (level 1, 2), +50 % (3, 4), +75 % (5, 6) or +100 % (7) of the base */
uint32_t AiImproved_HumanExtractionShare(int factionIndex,uint32_t share,bool tritium)
{
  uint32_t result = share;
  if (share > 128 && AiImproved_ExtractionScaled() && AiImproved_Settings().humanUpgradeBonus &&
      AiImproved_IsHumanFaction(factionIndex) && AiImproved_Level() < AI_IMPROVED_LEVEL_APOCALYPSE) {
    const uint32_t upgrades = tritium ? (share >= 192 ? 2u : 1u) : (share >= 160 ? 2u : 1u);
    static const uint32_t s_BonusPercent[AI_IMPROVED_LEVEL_MAXIMUM + 1] = {0,35,35,50,50,75,75,100,150,0,0};
    result = 128 + 128 * upgrades * s_BonusPercent[AiImproved_Level()] / 100;
  }
  /* Briefing player extraction slider (50..250 %): scales human Xenite & Tritium output in single-player. */
  if (AiImproved_SinglePlayer() && !OriginalMode_IsOn() && AiImproved_IsHumanFaction(factionIndex)) {
    const uint32_t playerPct = AiImproved_PlayerExtractionPercent();
    if (playerPct != 100u) {
      result = (result * playerPct + 50u) / 100u;
      if (result < 1u) result = 1u;
    }
  }
  return result;
}

/* Largest number of class-2 (shot) points in one node of the serialized model tree below node. */
static int AiImproved_CountShotPointsPerNode(const MdlSerializedNodeHeader *node,int depth)
{
  int best = 0;
  if (node == nullptr || depth > 8) {
    return 0;
  }
  ModelResource *modelResource = node->spriteAssetReference.modelResource;
  if (modelResource != nullptr) {
    int count = 0;
    ModelPackedPointRecord *record = modelResource->packedPointRecords();
    for (uint32_t i = 0; i < (uint32_t)modelResource->packedLookupTableEntryCount; i++) {
      if ((record[i].packedLookupKey & 0xf) == (uint32_t)MODEL_POINT_CLASS_SHOT) {
        count++;
      }
    }
    best = count;
  }
  uint32_t childCount = (uint32_t)node->childCount;
  if (childCount > 6) childCount = 6;
  for (uint32_t i = 0; i < childCount; i++) {
    if (node->childSerializedOffsets[i] == 0) continue;
    int childBest = AiImproved_CountShotPointsPerNode(
         Thandor_U32ToPointer<MdlSerializedNodeHeader>(node->childSerializedOffsets[i]),depth + 1); /* 32-bit format field */
    if (childBest > best) best = childBest;
  }
  return best;
}

int AiImproved_WeaponShotsPerReload(const ModelDefinition *weaponDefinition)
{
  if (weaponDefinition == nullptr || weaponDefinition->rootNodeOffsetOrPointer == 0) {
    return 1;
  }
  int shots = AiImproved_CountShotPointsPerNode(
       Thandor_U32ToPointer<MdlSerializedNodeHeader>(weaponDefinition->rootNodeOffsetOrPointer),0); /* 32-bit format field */
  if (shots < 1) shots = 1;
  if (shots > 12) shots = 12;
  return shots;
}

bool AiImproved_UnitRetreating(const ArmyRuntimeSlot *armyRuntime)
{
  return ((uint32_t)armyRuntime->aiUnitFlags & AI_IMPROVED_UNIT_FLAG_RETREATING) != 0;
}

static void AiImproved_SetRetreating(ArmyRuntimeSlot *armyRuntime,bool retreating)
{
  uint32_t flags = (uint32_t)armyRuntime->aiUnitFlags;
  flags = retreating ? (flags | AI_IMPROVED_UNIT_FLAG_RETREATING) : (flags & ~AI_IMPROVED_UNIT_FLAG_RETREATING);
  armyRuntime->aiUnitFlags = (ArmyAiUnitFlags)flags;
}

/* Home point of the faction: its first own structure (workspace 00). */
static bool AiImproved_FindHomePoint(Q12 *outWorldX,Q12 *outWorldY)
{
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) continue;
    ArmyRuntimeSlot *structureArmy = structure->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (structureArmy == nullptr || structureArmy->modelNodeRuntime == nullptr) continue;
    *outWorldX = (structureArmy->modelNodeRuntime->worldTransform).translation.x;
    *outWorldY = (structureArmy->modelNodeRuntime->worldTransform).translation.y;
    return true;
  }
  return false;
}

/* The spot a retreating unit drives to. The original home point is the faction's first building, so every damaged
   unit used to drive onto one and the same point inside the base: they piled up around that building, blocked
   the factory doors and each other, and a unit that arrived last stood in the gate. With ki.ini
   "aufstellung = an" each unit gets a free spot of its own around the home point instead (by its slot, so it
   keeps the same one), from the rings of ArmyFormation_GroupSpot. Only spots well inside the home radius
   count, so the unit is "at home" when it arrives; otherwise it keeps the plain home point. */
static constexpr int AI_IMPROVED_HOME_SPOT_COUNT = 19;  /* the point and two rings: 1 + 6 + 12 */
static constexpr int64_t AI_IMPROVED_HOME_SPOT_MARGIN_Q12 = 3 * (int64_t)Q12_ONE;

static void AiImproved_HomeSpot(ArmyRuntimeSlot *armyRuntime,Q12 homeX,Q12 homeY,Q12 *outWorldX,Q12 *outWorldY)
{
  *outWorldX = homeX;
  *outWorldY = homeY;
  if (!ArmyFormation_Active()) return;
  ModelDefinition *definition = AiImproved_RootDefinition(armyRuntime);
  int slot = AiImproved_SlotIndex(armyRuntime);
  if (definition == nullptr || slot < 0) return;
  Q12 spotX;
  Q12 spotY;
  if (!ArmyFormation_GroupSpot(slot % AI_IMPROVED_HOME_SPOT_COUNT,definition,homeX,homeY,&spotX,&spotY)) return;
  if (AiImproved_ManhattanQ12(spotX,spotY,homeX,homeY) > AI_IMPROVED_HOME_RADIUS_Q12 - AI_IMPROVED_HOME_SPOT_MARGIN_Q12) {
    return;
  }
  *outWorldX = spotX;
  *outWorldY = spotY;
}

bool AiImproved_HandleDamagedUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  (void)factionIndex;
  if (armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  Q12 condition = AiImproved_ConditionQ12(armyRuntime);
  bool retreating = AiImproved_UnitRetreating(armyRuntime);

  if ((int)condition >= AI_IMPROVED_REJOIN_CONDITION_Q12) {
    /* repaired (or never badly hit): normal duty */
    if (retreating) AiImproved_SetRetreating(armyRuntime,false);
    const int slot = AiImproved_SlotIndex(armyRuntime);
    if (slot >= 0 && g_AiImprovedUnitMemory[slot].underRepair != 0) {
      g_AiImprovedUnitMemory[slot].underRepair = 0;
      g_AiImprovedUnitMemory[slot].rallyDue = 1;
    }
    return false;
  }
  Q12 homeX;
  Q12 homeY;
  if (!AiImproved_FindHomePoint(&homeX,&homeY)) {
    /* no base to return to: fight on */
    if (retreating) AiImproved_SetRetreating(armyRuntime,false);
    return false;
  }
  Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  if (AiImproved_ManhattanQ12(unitX,unitY,homeX,homeY) <= AI_IMPROVED_HOME_RADIUS_Q12) {
    /* at home: no new orders until repaired, but it defends the base (the retreat flag is cleared, so its own
       target search runs again) */
    if (retreating) {
      AiImproved_SetRetreating(armyRuntime,false);
      const int slot = AiImproved_SlotIndex(armyRuntime);
      if (slot >= 0) g_AiImprovedUnitMemory[slot].underRepair = 1;
    }
    return true;
  }
  if (retreating) {
    /* on the way home; order again if the move ended or was replaced */
    if (!Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
      Q12 spotX;
      Q12 spotY;
      AiImproved_HomeSpot(armyRuntime,homeX,homeY,&spotX,&spotY);
      ArmyRuntime_StartRoutedMoveCommand(spotY,spotX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
    }
    return true;
  }
  if ((int)condition < AI_IMPROVED_RETREAT_CONDITION_Q12) {
    /* drop the attack order and drive home */
    ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
    armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
    Q12 spotX;
    Q12 spotY;
    AiImproved_HomeSpot(armyRuntime,homeX,homeY,&spotX,&spotY);
    ArmyRuntime_StartRoutedMoveCommand(spotY,spotX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
    AiImproved_SetRetreating(armyRuntime,true);
    AiImproved_Log("Partei %d: Einheit %d (ARM %u) zieht sich zur Reparatur zurueck",armyRuntime->factionIndex,
                   AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId);
    return true;
  }
  /* 40..75 %: keeps its current job, but joins no new attack group (AiImproved_UnitReadyForAttack) */
  return false;
}

bool AiImproved_UnitReadyForAttack(ArmyRuntimeSlot *armyRuntime)
{
  if (AiImproved_UnitRetreating(armyRuntime)) {
    return false;
  }
  if ((int)AiImproved_ConditionQ12(armyRuntime) >= AI_IMPROVED_REJOIN_CONDITION_Q12) {
    return true;
  }
  /* Between the retreat and the rejoin condition (40 to 75 %) a unit keeps its job: it does not drive home, so
     it never repairs either. Demanding 75 % of it as well left those units standing at their guard posts for the
     rest of the game, and the attack groups stayed at four to six units while the faction had twenty-five.
     A damaged unit that is not at home therefore joins an attack; one standing at home waits for its repair. */
  Q12 homeX;
  Q12 homeY;
  Q12 unitX;
  Q12 unitY;
  if (!AiImproved_FindHomePoint(&homeX,&homeY) || !AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY)) {
    return true;
  }
  return AiImproved_ManhattanQ12(unitX,unitY,homeX,homeY) > AI_IMPROVED_HOME_RADIUS_Q12;
}

static bool AiImproved_ModelPosition(ModelRuntimeSlot *modelRuntime,Q12 *outWorldX,Q12 *outWorldY)
{
  if (modelRuntime == nullptr) return false;
  return AiImproved_ArmyPosition(modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime,outWorldX,outWorldY);
}

/* Armed hostiles (workspace 02) near a point. Static ones (towers: accelerationPerTick 0) count double. */
static int AiImproved_CountDefenders(Q12 worldX,Q12 worldY)
{
  int defenders = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, entry++) {
    ModelRuntimeSlot *hostile = entry->modelRuntime;
    Q12 hx;
    Q12 hy;
    if (!AiImproved_ModelPosition(hostile,&hx,&hy)) continue;
    if (AiImproved_ManhattanQ12(worldX,worldY,hx,hy) > AI_IMPROVED_DEFENCE_RADIUS_Q12) continue;
    ArmyRuntimeSlot *hostileArmy = hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (hostileArmy == nullptr || !AiImproved_ArmyArmed(hostileArmy)) continue;
    defenders += (hostile->definitionOrSavedId.runtimeDefinition->accelerationPerTick == 0) ? 2 : 1;
  }
  return defenders;
}

/* A hostile building standing this close (Manhattan) to one of the planning faction's own buildings is a squatter:
   a mine on the deposit the faction wanted, a tower at its gate. The group attack prefers it by this factor. */
static constexpr int64_t AI_IMPROVED_SQUATTER_RADIUS_Q12 = 16 * (int64_t)Q12_ONE;
static constexpr int64_t AI_IMPROVED_SQUATTER_BONUS = 4;
/* v17g: a hostile radar (radar Goliath, radar ship, radar tower) as the group's target */
static constexpr int64_t AI_IMPROVED_RADAR_TARGET_BONUS = 4;

static int64_t AiImproved_ScoreGroupTarget(ModelRuntimeSlot *target,Q12 targetX,Q12 targetY,Q12 centreX,
                                           Q12 centreY,const uint32_t *classBaseScores,ArmyRuntimeSlot **collectedArmies,
                                           uint32_t collectedCount)
{
  int64_t score = (int64_t)classBaseScores[target->definitionOrSavedId.runtimeDefinition->runtimeClassId] << 10;
  if (score == 0) return 0;
  /* only the share of the group that can damage the target counts */
  uint32_t damaging = AiImproved_CountGroupUnitsDamaging(collectedArmies,collectedCount,target);
  if (damaging == 0) return 0;
  score = score * (int64_t)damaging / (int64_t)collectedCount;
  int64_t distanceUnits = AiImproved_ManhattanQ12(targetX,targetY,centreX,centreY) / Q12_ONE;
  int64_t distanceScale = target->definitionOrSavedId.runtimeDefinition->accelerationPerTick != 0 ?
                          AI_IMPROVED_MOBILE_DISTANCE_SCALE : AI_IMPROVED_DISTANCE_SCALE;
  score = score * distanceScale / (distanceScale + distanceUnits);
  int defenders = AiImproved_CountDefenders(targetX,targetY);
  score = score * 4 / (4 + defenders);
  /* a hostile building in the faction's own area comes first: it takes ground and resources the faction counts on,
     and the original AI left such a building standing for the rest of the game */
  if (target->definitionOrSavedId.runtimeDefinition->accelerationPerTick == 0 &&
      AiImproved_NearestOwnStructureManhattanQ12(targetX,targetY) < AI_IMPROVED_SQUATTER_RADIUS_Q12) {
    score = score * AI_IMPROVED_SQUATTER_BONUS;
  }
  /* v17g (the user's wish of 16.11.2026: radar first): a radar sees far into the faction's moves */
  {
    const ArmyRuntimeSlot *targetArmy = target->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (targetArmy != nullptr) {
      if (AiImproved_IsRadarAsset((uint32_t)targetArmy->armyAssetId)) {
        score = score * AI_IMPROVED_RADAR_TARGET_BONUS;
      }
      if (collectedCount != 0 && collectedArmies[0] != nullptr &&
          AiImproved_FactionBehaviour(collectedArmies[0]->factionIndex) == AI_BEHAVIOUR_SUPPLY_HUNTER &&
          AiImproved_IsSupplyOrHqAsset((uint32_t)targetArmy->armyAssetId)) {
        score = score * 3;
      }
    }
  }
  return score < 1 ? 1 : score;
}

ModelRuntimeSlot *AiImproved_SelectGroupTarget(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **collectedArmies,
                                               uint32_t collectedCount,const uint32_t *classBaseScores)
{
  if (collectedCount == 0) return nullptr;
  /* centre of the group */
  int64_t sumX = 0;
  int64_t sumY = 0;
  uint32_t counted = 0;
  for (uint32_t i = 0; i < collectedCount; i++) {
    ArmyRuntimeSlot *army = collectedArmies[i];
    if (army == nullptr || army->modelNodeRuntime == nullptr) continue;
    sumX += (army->modelNodeRuntime->worldTransform).translation.x;
    sumY += (army->modelNodeRuntime->worldTransform).translation.y;
    counted++;
  }
  if (counted == 0) return nullptr;
  Q12 centreX = (Q12)(sumX / (int64_t)counted);
  Q12 centreY = (Q12)(sumY / (int64_t)counted);

  int64_t bestScore = 0;
  ModelRuntimeSlot *bestTarget = nullptr;
  /* diplomatie.ini "verbuendete_helfen": the player's allies attack the faction the player named, as long as it has
     anything to attack; otherwise they choose as usual */
  const FactionRuntimeIndex jointTarget = Diplomacy_JointTarget(factionIndex);
  if (jointTarget != 0) {
    const auto consider = [&](ModelRuntimeSlot *model,Q12 x,Q12 y) {
      if (!AiImproved_GroupTargetAllowed(factionIndex,model) ||
          model->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex != jointTarget) {
        return;
      }
      const int64_t score = AiImproved_ScoreGroupTarget(model,x,y,centreX,centreY,classBaseScores,collectedArmies,
                                                        collectedCount);
      if (score > bestScore) {
        bestScore = score;
        bestTarget = model;
      }
    };
    for (uint32_t i = 0; i < g_AiWorkspace07Count; i++) {
      const AiTargetWorkspaceEntry &entry = g_AiWorkspace07Targets[i];
      if (entry.modelRuntime != nullptr) consider(entry.modelRuntime,entry.worldXQ12,entry.worldYQ12);
    }
    /* the player shows where the target stands: here also what the faction has not seen itself */
    for (uint32_t i = 0; bestTarget == nullptr && i < g_AiWorkspace03Count; i++) {
      Q12 x;
      Q12 y;
      ModelRuntimeSlot *model = g_AiWorkspace03UnseenHostiles[i].modelRuntime;
      if (AiImproved_ModelPosition(model,&x,&y)) consider(model,x,y);
    }
    if (bestTarget != nullptr) {
      AiImproved_Log("Partei %d: Gruppe von %u Einheiten greift das gemeinsame Ziel Partei %d an",(int)factionIndex,
                     collectedCount,(int)jointTarget);
      return bestTarget;
    }
  }
  if (g_AiWorkspace07Count != 0) {
    AiTargetWorkspaceEntry *entry = g_AiWorkspace07Targets;
    for (uint32_t i = 0; i < g_AiWorkspace07Count; i++, entry++) {
      if (entry->modelRuntime == nullptr || !AiImproved_GroupTargetAllowed(factionIndex,entry->modelRuntime)) continue;
      int64_t score = AiImproved_ScoreGroupTarget(entry->modelRuntime,entry->worldXQ12,entry->worldYQ12,centreX,
                                                  centreY,classBaseScores,collectedArmies,collectedCount);
      /* ties go to the earlier (nearer in list order) candidate: deterministic and stable */
      if (score > bestScore) {
        bestScore = score;
        bestTarget = entry->modelRuntime;
      }
    }
  }
  else if (AiImproved_Module(AI_MODULE_SEEN_ONLY)) {
    /* v17s (ki.ini "nur_gesehenes"): nothing seen yet, so no target - the group takes position at home
       (AiImproved_PositionIdleDefenders) until the faction's units have found the enemy. The original and the
       improved AI up to 17r sent the group against a hostile object the faction never saw. */
    static uint32_t s_loggedTick[8];
    const uint32_t now = AiImproved_GameTicks();
    if (factionIndex >= 1 && factionIndex <= 7 &&
        (s_loggedTick[factionIndex] == 0 || now < s_loggedTick[factionIndex] ||
         AiImproved_TicksSince(now,s_loggedTick[factionIndex]) >= (int32_t)(300 * AI_IMPROVED_TICKS_PER_SECOND))) {
      s_loggedTick[factionIndex] = now == 0 ? 1 : now;
      AiImproved_Log("Partei %d: Gruppe von %u Einheiten ohne Ziel, noch kein Gegner gesehen (%u ungesehene "
                     "gegnerische Objekte bleiben unbenutzt)",(int)factionIndex,collectedCount,g_AiWorkspace03Count);
    }
  }
  else {
    /* unseen hostiles, read as the 8-byte records they are (the original walks them with a 16-byte stride) */
    AiRuntimeWorkspaceEntry *entry = g_AiWorkspace03UnseenHostiles;
    for (uint32_t i = 0; i < g_AiWorkspace03Count; i++, entry++) {
      Q12 tx;
      Q12 ty;
      if (!AiImproved_ModelPosition(entry->modelRuntime,&tx,&ty)) continue;
      if (!AiImproved_GroupTargetAllowed(factionIndex,entry->modelRuntime)) continue;
      int64_t score = AiImproved_ScoreGroupTarget(entry->modelRuntime,tx,ty,centreX,centreY,classBaseScores,
                                                  collectedArmies,collectedCount);
      if (score > bestScore) {
        bestScore = score;
        bestTarget = entry->modelRuntime;
      }
    }
    /* protocol (v17s): how often the group's target is one the faction never saw */
    if (bestTarget != nullptr && factionIndex >= 1 && factionIndex <= 7) {
      static uint32_t s_unseenLoggedTick[8];
      const uint32_t now = AiImproved_GameTicks();
      if (s_unseenLoggedTick[factionIndex] == 0 || now < s_unseenLoggedTick[factionIndex] ||
          AiImproved_TicksSince(now,s_unseenLoggedTick[factionIndex]) >= (int32_t)(60 * AI_IMPROVED_TICKS_PER_SECOND)) {
        Q12 tx = 0;
        Q12 ty = 0;
        (void)AiImproved_ModelPosition(bestTarget,&tx,&ty);
        const ArmyRuntimeSlot *targetArmy = bestTarget->ownerArmyRuntimeOrSavedOffset.armyRuntime;
        s_unseenLoggedTick[factionIndex] = now == 0 ? 1 : now;
        AiImproved_Log("Partei %d: Gruppenziel ARM %u bei %d/%d aus den ungesehenen Gegnern (nichts gesehen)",
                       (int)factionIndex,targetArmy != nullptr ? (unsigned)targetArmy->armyAssetId : 0u,
                       (int)(tx / Q12_ONE),(int)(ty / Q12_ONE));
      }
    }
  }
  return bestTarget;
}

/* ---- defence buildings (improved AI) ---- */

static bool AiImproved_IsDefenceBuilding(PckArmyAssetIdCatalog armyAssetId)
{
  return armyAssetId >= ARM_0340_BUILDING_MDL0314 && armyAssetId < ARM_0380_BUILDING_MDL0329;
}

/* v18n turmlimit: the towers that count for the limit; the radar tower and the laser coils count extra */
static bool AiImproved_CountsAsTower(PckArmyAssetIdCatalog armyAssetId)
{
  if (!AiImproved_IsDefenceBuilding(armyAssetId)) {
    return false;
  }
  if (AiImproved_IsActive() && AiImproved_Module(AI_MODULE_TOWER_LIMIT) &&
      (armyAssetId == ARM_0340_BUILDING_MDL0314 || armyAssetId == ARM_0345_BUILDING_MDL0315)) {
    return false;
  }
  return true;
}

/* v18n turmlimit: how many towers a remote source wants: 1, or 3 where the faction was attacked nearby */
static uint32_t AiImproved_RemoteSourceTowersWanted(FactionRuntimeIndex factionIndex,Q12 sourceX,Q12 sourceY)
{
  /* levels 8, 9, 10: 3, 4 and 6 towers at every remote source */
  if (AiImproved_Level() > AI_IMPROVED_LEVEL_HELL) {
    static const uint32_t s_Towers[AI_IMPROVED_LEVEL_MAXIMUM - AI_IMPROVED_LEVEL_HELL] = {3,4,6};
    return s_Towers[AiImproved_Level() - AI_IMPROVED_LEVEL_INFERNO];
  }
  if (!AiImproved_Module(AI_MODULE_TOWER_LIMIT)) {
    return 1;
  }
  const AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  for (uint32_t i = 0; i < AI_IMPROVED_FOUGHT_PLACES; i++) {
    if ((factionMemory->foughtX[i] != 0 || factionMemory->foughtY[i] != 0) &&
        AiImproved_ManhattanQ12(sourceX,sourceY,factionMemory->foughtX[i],factionMemory->foughtY[i]) <
        2 * AI_IMPROVED_SOURCE_GUARD_Q12) {
      return 3;
    }
  }
  return 1;
}

static uint32_t AiImproved_CountTowersNear(Q12 worldX,Q12 worldY,int64_t radiusQ12);

/* ---- protection of remote sources (level 2 and up) ---- */

/* Multiplies the score of this asset's or technology's candidates (defined with the economy rules below). */
static uint32_t AiImproved_ScaleCandidates(uint32_t entityId,bool technology,uint32_t factor);

/* The mines and pumps of the planning faction that stand far from its base without a defence building of their
   own. Returns how many there are and, with outWorldX, the nearest one to the base. */
static uint32_t AiImproved_CollectUnprotectedRemoteSources(FactionRuntimeIndex factionIndex,Q12 *outWorldX,
                                                           Q12 *outWorldY)
{
  Q12 baseX;
  Q12 baseY;
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return 0;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  /* v18n turmlimit: an alarm far from the base marks the place as fought over (a source there wants 3 towers) */
  {
    const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
    /* the anchor fields are swapped in the record (see AiUnitCommand_AssignFactionAnchorPoint) */
    const Q12 anchorX = record->primaryAnchorYQ12;
    const Q12 anchorY = record->primaryAnchorXQ12;
    if (AiImproved_Module(AI_MODULE_TOWER_LIMIT) && record->primaryAnchorCooldown != 0 &&
        AiImproved_ManhattanQ12(baseX,baseY,anchorX,anchorY) >= AI_IMPROVED_REMOTE_SOURCE_Q12) {
      bool known = false;
      for (uint32_t i = 0; i < AI_IMPROVED_FOUGHT_PLACES && !known; i++) {
        known = (factionMemory->foughtX[i] != 0 || factionMemory->foughtY[i] != 0) &&
                AiImproved_ManhattanQ12(anchorX,anchorY,factionMemory->foughtX[i],factionMemory->foughtY[i]) <
                AI_IMPROVED_SOURCE_GUARD_Q12;
      }
      if (!known) {
        const uint32_t slot = factionMemory->foughtNext % AI_IMPROVED_FOUGHT_PLACES;
        factionMemory->foughtX[slot] = anchorX;
        factionMemory->foughtY[slot] = anchorY;
        factionMemory->foughtNext = slot + 1;
        AiImproved_Log("Partei %d: Kampf bei %d/%d ausserhalb der Basis, Quellen dort bekommen bis zu 3 Tuerme",
                       factionIndex,anchorX / Q12_ONE,anchorY / Q12_ONE);
      }
    }
  }
  /* a source where the tower found no place is skipped for five minutes */
  bool skipFailed = false;
  if (factionMemory->sourceGuardFailedTick != 0) {
    if (AiImproved_TicksSince(AiImproved_GameTicks(),factionMemory->sourceGuardFailedTick) <
        (int32_t)(5 * 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
      skipFailed = true;
    }
    else {
      factionMemory->sourceGuardFailedTick = 0;
    }
  }
  uint32_t count = 0;
  int64_t bestDistance = INT64_MAX;
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) continue;
    if (entry->armyAssetId != ARM_0330_BUILDING_MDL0303 && entry->armyAssetId != ARM_0332_BUILDING_MDL0302) {
      continue;
    }
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    Q12 sourceX = (node->worldTransform).translation.x;
    Q12 sourceY = (node->worldTransform).translation.y;
    int64_t distance = AiImproved_ManhattanQ12(baseX,baseY,sourceX,sourceY);
    if (distance < AI_IMPROVED_REMOTE_SOURCE_Q12) continue;
    /* v18n turmlimit: 1 tower each, 3 where the faction was attacked */
    if (AiImproved_CountTowersNear(sourceX,sourceY,AI_IMPROVED_SOURCE_GUARD_Q12) >=
        AiImproved_RemoteSourceTowersWanted(factionIndex,sourceX,sourceY)) continue;
    if (skipFailed && AiImproved_ManhattanQ12(sourceX,sourceY,factionMemory->sourceGuardFailedX,
                                              factionMemory->sourceGuardFailedY) < Q12_ONE) {
      continue;
    }
    count++;
    if (distance < bestDistance) {
      bestDistance = distance;
      if (outWorldX != nullptr) *outWorldX = sourceX;
      if (outWorldY != nullptr) *outWorldY = sourceY;
    }
  }
  return count;
}

bool AiImproved_UnprotectedRemoteSource(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY)
{
  if (!AiImproved_IsActive()) {
    return false;
  }
  return AiImproved_CollectUnprotectedRemoteSources(factionIndex,outWorldX,outWorldY) != 0;
}

void AiImproved_NoteSourceGuardFailed(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  factionMemory->sourceGuardFailedX = worldX;
  factionMemory->sourceGuardFailedY = worldY;
  factionMemory->sourceGuardFailedTick = now == 0 ? 1 : now;
  AiImproved_Log("Partei %d: kein Bauplatz fuer einen Turm an der fernen Quelle %d/%d, 5 Minuten zurueckgestellt",
                 factionIndex,worldX / Q12_ONE,worldY / Q12_ONE);
}

bool AiImproved_RemoteSourceUnderAttack(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return false;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  if (record->primaryAnchorCooldown == 0) {
    return false;
  }
  /* the anchor fields are swapped in the record (see AiUnitCommand_AssignFactionAnchorPoint) */
  Q12 anchorX = record->primaryAnchorYQ12;
  Q12 anchorY = record->primaryAnchorXQ12;
  Q12 baseX;
  Q12 baseY;
  if (!AiImproved_FactionBaseCentre(&baseX,&baseY) ||
      AiImproved_ManhattanQ12(baseX,baseY,anchorX,anchorY) < AI_IMPROVED_REMOTE_SOURCE_Q12) {
    return false; /* the alarm is in the base: the usual radius reaches it */
  }
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) continue;
    if (entry->armyAssetId != ARM_0330_BUILDING_MDL0303 && entry->armyAssetId != ARM_0332_BUILDING_MDL0302 &&
        entry->armyAssetId != ARM_0331_BUILDING_MDL0308 && entry->armyAssetId != ARM_0333_BUILDING_MDL0307) {
      continue; /* mine, pump and the storage of a chain */
    }
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    if (AiImproved_ManhattanQ12(anchorX,anchorY,(node->worldTransform).translation.x,
                                (node->worldTransform).translation.y) < AI_IMPROVED_SOURCE_GUARD_Q12) {
      return true;
    }
  }
  return false;
}

void AiImproved_BoostLostSourceRebuild(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t mines = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303);
  const uint32_t pumps = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302);
  if (factionMemory->mostMines < mines) factionMemory->mostMines = mines;
  if (factionMemory->mostPumps < pumps) factionMemory->mostPumps = pumps;
  /* The rebuild comes first for ten minutes after the loss. After that the faction takes the smaller number as
     its own: a deposit that ran dry or lies in enemy hands for good must not double the mine's weight for the
     rest of the game. */
  const uint32_t now = AiImproved_GameTicks();
  if (mines < factionMemory->mostMines || pumps < factionMemory->mostPumps) {
    if (factionMemory->sourceLostTick == 0) {
      factionMemory->sourceLostTick = now == 0 ? 1 : now;
    }
    else if (AiImproved_TicksSince(now,factionMemory->sourceLostTick) >=
             (int32_t)(10 * 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
      factionMemory->mostMines = mines;
      factionMemory->mostPumps = pumps;
      factionMemory->sourceLostTick = 0;
      factionMemory->lostSourceLogged = 0;
      return;
    }
  }
  else {
    factionMemory->sourceLostTick = 0;
  }
  uint32_t rebuilt = 0;
  if (mines < factionMemory->mostMines && !AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0330_BUILDING_MDL0303)) {
    rebuilt += AiImproved_ScaleCandidates(ARM_0330_BUILDING_MDL0303,false,2);
  }
  if (pumps < factionMemory->mostPumps && !AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0332_BUILDING_MDL0302)) {
    rebuilt += AiImproved_ScaleCandidates(ARM_0332_BUILDING_MDL0302,false,2);
  }
  if (rebuilt != 0 && factionMemory->lostSourceLogged == 0) {
    factionMemory->lostSourceLogged = 1;
    AiImproved_Log("Partei %d: Quelle verloren (Minen %u von %u, Pumpen %u von %u), Wiederaufbau zuerst",
                   factionIndex,mines,factionMemory->mostMines,pumps,factionMemory->mostPumps);
  }
  else if (mines >= factionMemory->mostMines && pumps >= factionMemory->mostPumps) {
    factionMemory->lostSourceLogged = 0;
  }
}

/* v18n turmlimit: the towers of the remote sources, those standing and those still missing */
static void AiImproved_RemoteSourceTowers(FactionRuntimeIndex factionIndex,uint32_t *outStanding,
                                          uint32_t *outMissing)
{
  *outStanding = 0;
  *outMissing = 0;
  Q12 baseX;
  Q12 baseY;
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return;
  }
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    const Q12 x = (node->worldTransform).translation.x;
    const Q12 y = (node->worldTransform).translation.y;
    if (AiImproved_ManhattanQ12(baseX,baseY,x,y) < AI_IMPROVED_REMOTE_SOURCE_Q12) continue;
    if (AiImproved_CountsAsTower(entry->armyAssetId)) {
      (*outStanding)++;
    }
    else if (entry->armyAssetId == ARM_0330_BUILDING_MDL0303 || entry->armyAssetId == ARM_0332_BUILDING_MDL0302) {
      const uint32_t wanted = AiImproved_RemoteSourceTowersWanted(factionIndex,x,y);
      const uint32_t near = AiImproved_CountTowersNear(x,y,AI_IMPROVED_SOURCE_GUARD_Q12);
      if (near < wanted) *outMissing += wanted - near;
    }
  }
}

/* v18n turmlimit: all towers together never above three times the level's number, also in an alarm */
uint32_t AiImproved_TowerCap()
{
  return 3 * g_AiImprovedLevelParameters[AiImproved_Level()].proactiveTowers;
}

bool AiImproved_TowerCapReached(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_TowerRoomGone()) {
    return true;
  }
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_TOWER_LIMIT) || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const uint32_t towers = AiImproved_CountPlacedDefenceBuildings() + AiImproved_CountPendingDefenceBuildings();
  uint32_t cap = AiImproved_TowerCap();
  if (AiImproved_Level() >= 2 && AiImproved_Level() < AI_IMPROVED_LEVEL_TWILIGHT) {
    switch (AiImproved_FactionBehaviour(factionIndex)) {
    case AI_BEHAVIOUR_FORTRESS:      cap = cap * 3u / 2u; break;
    case AI_BEHAVIOUR_SIEGE:         cap = cap * 115u / 100u; break;
    case AI_BEHAVIOUR_ECONOMY_TECH:  cap = cap * 110u / 100u; break;
    case AI_BEHAVIOUR_BLITZKRIEG:    cap = std::max<uint32_t>(6u, cap * 60u / 100u); break;
    case AI_BEHAVIOUR_SUPPLY_HUNTER: cap = std::max<uint32_t>(8u, cap * 80u / 100u); break;
    case AI_BEHAVIOUR_AIR_LORD:
    case AI_BEHAVIOUR_GLIDER_SPEC:   cap = std::max<uint32_t>(9u, cap * 85u / 100u); break;
    default: break;
    }
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (towers < cap) {
    factionMemory->towerCapLogged = 0;
    return false;
  }
  if (factionMemory->towerCapLogged == 0) {
    factionMemory->towerCapLogged = 1;
    AiImproved_Log("Partei %d: Turmlimit erreicht (%u Tuerme, hoechstens %u), kein weiterer Turm",factionIndex,
                   towers,cap);
  }
  return true;
}

/* v18n turmlimit: before each tower the Energy it needs (the value the game shows for it) must be there */
bool AiImproved_TowerEnergyFits(FactionRuntimeIndex factionIndex,const ArmyAssetRecordPrefix *asset)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_TOWER_LIMIT) || asset == nullptr ||
      factionIndex < 1 || factionIndex > 7 || !AiImproved_CountsAsTower((PckArmyAssetIdCatalog)asset->registryId)) {
    return true;
  }
  const uint32_t energy = ArmyAssetHierarchy_SumFactionUnlockedDisplayedEnergyQ4
                            (factionIndex,(ModelDefinitionHierarchyNodeAddress32)asset) >> 4;
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (!AiFactionRuntime_TestPlanningCapacityExceeded(energy,factionIndex)) {
    if (factionMemory->towerEnergyWaitTick != 0) {
      AiImproved_Log("Partei %d: Energie fuer Tuerme reicht wieder",factionIndex);
    }
    factionMemory->towerEnergyWaitTick = 0;
    factionMemory->towerEnergyLogged = 0;
    return true;
  }
  const uint32_t now = AiImproved_GameTicks();
  if (factionMemory->towerEnergyWaitTick == 0) {
    factionMemory->towerEnergyWaitTick = now == 0 ? 1 : now;
  }
  if (factionMemory->towerEnergyLogged == 0) {
    factionMemory->towerEnergyLogged = 1;
    const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
    AiImproved_Log("Partei %d: Turm (ARM %u, %u MW) wartet auf Energie (Bedarf %u, Kraftwerke %u, Tritium-Foerderung "
                   "%d)",factionIndex,(unsigned)asset->registryId,energy,
                   (record->suppliedEnergyDemandQ4 + record->unpoweredEnergyDemandQ4) / 16,
                   record->energyGenerationCapacityQ4 / 16,record->tritiumExtractionRateQ4PerTick);
  }
  return false;
}

/* a tower waited for Energy in the last two minutes */
static bool AiImproved_TowerWaitsForEnergy(FactionRuntimeIndex factionIndex)
{
  const AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  return factionMemory->towerEnergyWaitTick != 0 &&
         AiImproved_TicksSince(AiImproved_GameTicks(),factionMemory->towerEnergyWaitTick) <
         (int32_t)(10 * 60 * AI_IMPROVED_TICKS_PER_SECOND);
}

bool AiImproved_DropShapeActive()
{
  return AiImproved_IsActive() && AiImproved_Module(AI_MODULE_DROP_SHAPE);
}

bool AiImproved_PumpUpgradeWanted(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_PUMP_FIRST) || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  return g_AiImprovedFactionMemory[factionIndex].pumpFirstTick != 0;
}

uint32_t AiImproved_ProactiveTowerLimit(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_TowerRoomGone()) {
    return 0;
  }
  uint32_t limit = g_AiImprovedLevelParameters[AiImproved_Level()].proactiveTowers;
  const AiBehaviour behaviour = AiImproved_FactionBehaviour(factionIndex);
  if (AiImproved_Level() >= 2 && AiImproved_Level() < AI_IMPROVED_LEVEL_TWILIGHT && limit < AI_IMPROVED_TOWERS_UNLIMITED) {
    switch (behaviour) {
    case AI_BEHAVIOUR_FORTRESS:      limit = limit * 8u / 5u + 2u; break;
    case AI_BEHAVIOUR_SIEGE:         limit = limit * 115u / 100u + 1u; break;
    case AI_BEHAVIOUR_ECONOMY_TECH:  limit = limit * 110u / 100u; break;
    case AI_BEHAVIOUR_BLITZKRIEG:    limit = std::max<uint32_t>(2u, limit * 55u / 100u); break;
    case AI_BEHAVIOUR_SUPPLY_HUNTER: limit = std::max<uint32_t>(3u, limit * 75u / 100u); break;
    case AI_BEHAVIOUR_AIR_LORD:
    case AI_BEHAVIOUR_GLIDER_SPEC:   limit = std::max<uint32_t>(3u, limit * 85u / 100u); break;
    default: break;
    }
  }
  if (AiImproved_DefenceMode(factionIndex)) {
    limit += AI_IMPROVED_THREAT_EXTRA_TOWERS;
  }
  /* v18n turmlimit: the level's number for the base, the remote sources together up to the same number (1 tower
     each, 3 where the faction was attacked), all together bounded by the behaviour-adjusted tower cap */
  if (AiImproved_IsActive() && AiImproved_Module(AI_MODULE_TOWER_LIMIT)) {
    const uint32_t levelTowers = g_AiImprovedLevelParameters[AiImproved_Level()].proactiveTowers;
    uint32_t standing = 0;
    uint32_t missing = 0;
    AiImproved_RemoteSourceTowers(factionIndex,&standing,&missing);
    uint32_t remote = standing + missing;
    if (remote > levelTowers) remote = levelTowers;
    limit += remote;
    uint32_t cap = AiImproved_TowerCap();
    if (AiImproved_Level() >= 2 && AiImproved_Level() < AI_IMPROVED_LEVEL_TWILIGHT) {
      switch (behaviour) {
      case AI_BEHAVIOUR_FORTRESS:      cap = cap * 3u / 2u; break;
      case AI_BEHAVIOUR_SIEGE:         cap = cap * 115u / 100u; break;
      case AI_BEHAVIOUR_ECONOMY_TECH:  cap = cap * 110u / 100u; break;
      case AI_BEHAVIOUR_BLITZKRIEG:    cap = std::max<uint32_t>(6u, cap * 60u / 100u); break;
      case AI_BEHAVIOUR_SUPPLY_HUNTER: cap = std::max<uint32_t>(8u, cap * 80u / 100u); break;
      case AI_BEHAVIOUR_AIR_LORD:
      case AI_BEHAVIOUR_GLIDER_SPEC:   cap = std::max<uint32_t>(9u, cap * 85u / 100u); break;
      default: break;
      }
    }
    if (limit > cap) limit = cap;
    return limit;
  }
  /* one more tower for each remote mine or pump without a defence building of its own */
  uint32_t uncovered = AiImproved_IsActive() ?
                       AiImproved_CollectUnprotectedRemoteSources(factionIndex,nullptr,nullptr) : 0;
  if (uncovered > AI_IMPROVED_SOURCE_TOWER_EXTRA) uncovered = AI_IMPROVED_SOURCE_TOWER_EXTRA;
  return limit + uncovered;
}

uint32_t AiImproved_DefenceWeightFactor(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_DefenceMode(factionIndex)) {
    return AI_IMPROVED_THREAT_TOWER_WEIGHT;
  }
  if (AiImproved_FactionBehaviour(factionIndex) == AI_BEHAVIOUR_FORTRESS) {
    return 2;
  }
  return 1;
}

static uint32_t AiImproved_CountTowersNear(Q12 worldX,Q12 worldY,int64_t radiusQ12)
{
  uint32_t count = 0;
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr || !AiImproved_CountsAsTower(entry->armyAssetId)) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    if (AiImproved_ManhattanQ12(worldX,worldY,(node->worldTransform).translation.x,
                                (node->worldTransform).translation.y) < radiusQ12) {
      count++;
    }
  }
  return count;
}

uint32_t AiImproved_CountPlacedDefenceBuildings()
{
  uint32_t count = 0;
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    if (entry->runtimeSlotAddressOrZero != nullptr && AiImproved_CountsAsTower(entry->armyAssetId)) {
      count++;
    }
  }
  return count;
}

uint32_t AiImproved_CountPendingDefenceBuildings()
{
  uint32_t count = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace04RequestedAssets;
  for (uint32_t i = 0; i < g_AiWorkspace04Count; i++, entry++) {
    if (AiImproved_CountsAsTower(entry->armyAssetId)) {
      count++;
    }
  }
  return count;
}

bool AiImproved_DefenceBuildingNear(Q12 worldX,Q12 worldY,int64_t radiusQ12)
{
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr || !AiImproved_IsDefenceBuilding(entry->armyAssetId)) continue;
    ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    if (AiImproved_ManhattanQ12(worldX,worldY,(node->worldTransform).translation.x,(node->worldTransform).translation.y) <
        radiusQ12) {
      return true;
    }
  }
  return false;
}

/* Where the enemy is expected, as far as the faction has seen (workspace 02: hostiles in sight and the buildings it
   has seen; never workspace 03, which also holds what the faction never saw): the seen hostile building nearest to
   the point, else the nearest hostile in sight, else the centre of the map. */
bool AiImproved_NearestThreat(Q12 worldX,Q12 worldY,Q12 *outThreatX,Q12 *outThreatY)
{
  int64_t bestStructure = INT64_MAX;
  int64_t bestAny = INT64_MAX;
  Q12 structureX = 0;
  Q12 structureY = 0;
  Q12 anyX = 0;
  Q12 anyY = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, entry++) {
    ModelRuntimeSlot *hostile = entry->modelRuntime;
    if (hostile == nullptr) continue;
    ModelRuntimeNode *node = hostile->rootModelNodeOrSavedOffset.modelNode;
    Q12 hx = (node->worldTransform).translation.x;
    Q12 hy = (node->worldTransform).translation.y;
    int64_t distance = AiImproved_ManhattanQ12(worldX,worldY,hx,hy);
    if (distance < bestAny) {
      bestAny = distance;
      anyX = hx;
      anyY = hy;
    }
    if (hostile->definitionOrSavedId.runtimeDefinition->accelerationPerTick == 0 && distance < bestStructure) {
      bestStructure = distance;
      structureX = hx;
      structureY = hy;
    }
  }
  if (bestStructure != INT64_MAX) {
    *outThreatX = structureX;
    *outThreatY = structureY;
    return true;
  }
  if (bestAny != INT64_MAX) {
    *outThreatX = anyX;
    *outThreatY = anyY;
    return true;
  }
  if (g_InGameRuntimeRoot == nullptr || g_InGameRuntimeRoot->worldRuntime.fieldGrid == nullptr) {
    return false;
  }
  FieldGridAsset *grid = g_InGameRuntimeRoot->worldRuntime.fieldGrid;
  if (grid->gridWidth == 0 || grid->gridHeight == 0) {
    return false;
  }
  FieldGridCell *centre = &grid->cells[(grid->gridHeight / 2) * grid->gridWidth + grid->gridWidth / 2];
  *outThreatX = centre->worldX;
  *outThreatY = centre->worldY;
  return true;
}

/* Centre of the planning faction's base: its headquarters, else its first own structure. */
bool AiImproved_FactionBaseCentre(Q12 *outWorldX,Q12 *outWorldY)
{
  if (g_AiWorkspaceOwnedAsset300Runtime != nullptr) {
    ModelRuntimeNode *node = g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode;
    *outWorldX = (node->worldTransform).translation.x;
    *outWorldY = (node->worldTransform).translation.y;
    return true;
  }
  return AiImproved_FindHomePoint(outWorldX,outWorldY);
}

uint32_t AiImproved_ShotHitFactorQ8(FactionRuntimeIndex factionIndex,const ShotDefinition *shotDefinition,int targetClass)
{
  if (shotDefinition == nullptr || targetClass < 1 || targetClass > 6 || factionIndex < 0 || factionIndex > 7) {
    return 256;
  }
  /* straight lines, beams of fixed range and guided missiles hit what they aim at */
  if (shotDefinition->trajectoryMode == SHOT_TRAJECTORY_DIRECT_LINE ||
      shotDefinition->trajectoryMode == SHOT_TRAJECTORY_FIXED_RANGE || shotDefinition->guidanceTurnLimitAngle16 != 0) {
    return 256;
  }
  int64_t targetSpeed = g_AiImprovedFactionMemory[factionIndex].seenClassSpeed[targetClass];
  int64_t shotSpeed = shotDefinition->launchSpeedQ12;
  if (targetSpeed <= 0 || shotSpeed <= 0) {
    return 256;
  }
  return (uint32_t)(256 * shotSpeed / (shotSpeed + 3 * targetSpeed));
}

/* ---- bridge rule (improved AI) ---- */

/* A deposit at most this far (Manhattan) from the nearest base site is bridged; at most this many storage
   buildings are built toward one deposit; a deposit the chain did not reach is left alone for 10 minutes.
   The reach stays short on purpose: a deposit beyond a mountain slope is not meant to be built over, it is reached
   with the pioneer vehicle, whose base opens a building area of its own there. */
static constexpr int64_t AI_IMPROVED_BRIDGE_MAX_GAP_Q12 = 8 * (int64_t)Q12_ONE;
/* v17f: five (was three). A storage building opens the ground only about two fields further, so a deposit eight
   fields out took four: faction 3 of Massiver Angriff stopped at 18/-6 with its second Tritium deposit at 23/-6
   ("erreicht sie nicht, aufgegeben (3 Gebaeude)", run u_quellen of 16.11.2026). */
static constexpr uint32_t AI_IMPROVED_BRIDGE_MAX_STEPS = 5;
static constexpr uint32_t AI_IMPROVED_BRIDGE_FAILED_TICKS = 10 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* A chain is only given up after this long without a site that brings it closer: the storage building just placed
   has to finish before its support area opens the ground beyond it. */
static constexpr uint32_t AI_IMPROVED_BRIDGE_PATIENCE_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;

static bool AiImproved_BridgeFailed(const AiImprovedFactionMemory *memory,Q12 worldX,Q12 worldY)
{
  uint32_t now = AiImproved_GameTicks();
  for (int i = 0; i < AI_IMPROVED_BRIDGE_FAILED_SITES; i++) {
    if (memory->bridgeFailedUntilTick[i] == 0 ||
        AiImproved_ManhattanQ12(worldX,worldY,memory->bridgeFailedX[i],memory->bridgeFailedY[i]) >=
        3 * (int64_t)Q12_ONE) {
      continue;
    }
    if (memory->bridgeFailedForGood[i] != 0 || AiImproved_TicksSince(memory->bridgeFailedUntilTick[i],now) > 0) {
      return true;
    }
  }
  return false;
}

static void AiImproved_BridgeGiveUp(int factionIndex,AiImprovedFactionMemory *memory)
{
  uint32_t now = AiImproved_GameTicks();
  /* the entry of this deposit, else a free one, else the one that runs out first (never one given up for good) */
  int chosen = -1;
  for (int i = 0; i < AI_IMPROVED_BRIDGE_FAILED_SITES; i++) {
    if (memory->bridgeFailedUntilTick[i] != 0 &&
        AiImproved_ManhattanQ12(memory->bridgeX,memory->bridgeY,memory->bridgeFailedX[i],memory->bridgeFailedY[i]) <
        3 * (int64_t)Q12_ONE) {
      chosen = i;
      break;
    }
  }
  if (chosen < 0) {
    for (int i = 0; i < AI_IMPROVED_BRIDGE_FAILED_SITES; i++) {
      if (memory->bridgeFailedUntilTick[i] == 0) {
        chosen = i;
        break;
      }
      if (memory->bridgeFailedForGood[i] != 0) {
        continue;
      }
      if (chosen < 0 || memory->bridgeFailedForGood[chosen] != 0 ||
          AiImproved_TicksSince(memory->bridgeFailedUntilTick[i],memory->bridgeFailedUntilTick[chosen]) < 0) {
        chosen = i;
      }
    }
    if (chosen < 0) {
      chosen = 0; /* every entry is a deposit given up for good: this one replaces the first */
    }
    memory->bridgeFailedCount[chosen] = 0;
    memory->bridgeFailedForGood[chosen] = 0;
  }
  memory->bridgeFailedX[chosen] = memory->bridgeX;
  memory->bridgeFailedY[chosen] = memory->bridgeY;
  memory->bridgeFailedCount[chosen]++;
  uint32_t until = now + AI_IMPROVED_BRIDGE_FAILED_TICKS;
  memory->bridgeFailedUntilTick[chosen] = until == 0 ? 1 : until;
  if (memory->bridgeFailedCount[chosen] >= AI_IMPROVED_BRIDGE_FAILED_FOR_GOOD) {
    memory->bridgeFailedForGood[chosen] = 1;
  }
  AiImproved_Log("Partei %d: Bruecke zur Quelle bei %d/%d erreicht sie nicht, aufgegeben (%u Gebaeude, %u. Versuch)%s",
                 factionIndex,memory->bridgeX / Q12_ONE,memory->bridgeY / Q12_ONE,memory->bridgeSteps,
                 memory->bridgeFailedCount[chosen],
                 memory->bridgeFailedForGood[chosen] != 0 ? " - diese Quelle bleibt liegen" : "");
  memory->bridgeValid = 0;
  memory->bridgeSteps = 0;
  memory->bridgeNoProgressSince = 0;
}

/* Chooses the deposit of workspace 08 to bridge: not placeable now, no hostile in sight within the original's
   minimum distance, at most AI_IMPROVED_BRIDGE_MAX_GAP_Q12 from the nearest base site (workspace 09); Xenite
   counts its gap once, Tritium twice. False (and no target) when none qualifies. */
static bool AiImproved_SelectBridgeTarget(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (g_AiWorkspace08Count == 0 || g_AiKnowledgeData == nullptr) {
    memory->bridgeValid = 0;
    return false;
  }
  int64_t bestScore = INT64_MAX;
  AiTerrainFeatureWorkspaceEntry *bestEntry = nullptr;
  AiTerrainFeatureWorkspaceEntry *currentEntry = nullptr;
  AiTerrainFeatureWorkspaceEntry *siteEntry = g_AiWorkspace08TerrainFeatureSites;
  /* v17: an extractor that fits somewhere on a deposit in reach is built first (the chain has done its work) */
  const bool fitsNow[2] = {
    AiConstructionPlanner_ExtractorFitsInZone(ARM_0330_BUILDING_MDL0303,factionIndex,worldRuntime),
    AiConstructionPlanner_ExtractorFitsInZone(ARM_0332_BUILDING_MDL0302,factionIndex,worldRuntime)};
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, siteEntry++) {
    FieldGridCell *siteCell = siteEntry->cell;
    if (siteCell == nullptr) continue;
    if (fitsNow[siteEntry->armyAssetId == ARM_0330_BUILDING_MDL0303 ? 0 : 1]) continue;
    /* v17g (the user's wish of 16.11.2026): a second deposit of a kind the faction has is reached with the pioneer
       vehicle (AiImproved_BoostPioneerForFarDeposit), not with a chain of tanks - those stood between the walls */
    if (AiImproved_IsActive() && AiPrimaryWorkspace_CountAssignedEntriesById(siteEntry->armyAssetId) != 0) continue;
    if (!AiPlacement_TestMode4AtWorkspaceRecord(siteEntry->armyAssetId,siteCell,factionIndex,worldRuntime)) {
      continue; /* placeable now: the mine candidate builds it */
    }
    if (AiConstructionPlanner_DepositTaken(siteCell,worldRuntime)) continue; /* v17h: the deposit has its extractor */
    if (AiImproved_BridgeFailed(memory,siteCell->worldX,siteCell->worldY)) continue;
    if (AiHostileWorkspace_GetNearestVisibleHostileDistance(siteCell->worldY,siteCell->worldX) <
        (int)(g_AiKnowledgeData->parameters).specialSiteMinimumWorkspaceDistanceQ12) continue;
    int64_t gap = INT64_MAX;
    FieldGridCell **baseCell = g_AiWorkspace09Cells;
    for (uint32_t k = 0; k < g_AiWorkspace09Count; k++, baseCell++) {
      int64_t distance = AiImproved_ManhattanQ12((*baseCell)->worldX,(*baseCell)->worldY,siteCell->worldX,siteCell->worldY);
      if (distance < gap) gap = distance;
    }
    {
      /* v17: the faction's nearest building counts as well (the base sites are a thin selection) */
      const int64_t structureGap = AiImproved_NearestOwnStructureManhattanQ12(siteCell->worldX,siteCell->worldY);
      if (structureGap < gap) gap = structureGap;
    }
    if (gap > AI_IMPROVED_BRIDGE_MAX_GAP_Q12) continue;
    /* the deposit of the chain under way keeps its place while it qualifies (a change would restart the count) */
    if (memory->bridgeValid != 0 &&
        AiImproved_ManhattanQ12(memory->bridgeX,memory->bridgeY,siteCell->worldX,siteCell->worldY) < (int64_t)Q12_ONE) {
      currentEntry = siteEntry;
    }
    /* Xenite before Tritium, but only while the faction has a Tritium pump: without one it has no energy, and
       its factories build next to nothing (the user saw the AI bridge to Xenite again and again and leave its
       Tritium deposit lying). Counting it the same was not enough - the nearest deposit is almost always Xenite,
       so without a pump a Tritium deposit now counts as a quarter of its distance (log of 10.11.2026: the ally
       bridged to Xenite twice and never to Tritium). */
    bool tritium = siteEntry->armyAssetId != ARM_0330_BUILDING_MDL0303;
    int64_t score = gap;
    if (tritium) {
      score = AiImproved_NeedsTritiumSource(factionIndex) ? gap / 4 : gap * 2;
    }
    else if (!AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303)) {
      /* v17: without a mine there is no money for anything else, so its deposit comes before the Tritium (Massiver
         Angriff, faction 5: the tank toward the Tritium and the pump took the money the mine needed) */
      score = gap / 8;
    }
    if (score < bestScore) {
      bestScore = score;
      bestEntry = siteEntry;
    }
  }
  if (currentEntry != nullptr) {
    bestEntry = currentEntry;
  }
  if (bestEntry == nullptr) {
    memory->bridgeValid = 0;
    return false;
  }
  FieldGridCell *targetCell = bestEntry->cell;
  bool sameTarget = memory->bridgeValid != 0 &&
                    AiImproved_ManhattanQ12(memory->bridgeX,memory->bridgeY,targetCell->worldX,targetCell->worldY) <
                    (int64_t)Q12_ONE;
  if (!sameTarget) {
    memory->bridgeSteps = 0;
    memory->bridgeNoProgressSince = 0;
    const uint32_t chosen = AiImproved_GameTicks();
    memory->bridgeStepTick = chosen == 0 ? 1 : chosen;
    AiImproved_Log("Partei %d: baut Bruecke zur Quelle (ARM %u) bei %d/%d",factionIndex,
                   (unsigned)bestEntry->armyAssetId,targetCell->worldX / Q12_ONE,targetCell->worldY / Q12_ONE);
  }
  memory->bridgeValid = 1;
  memory->bridgeX = targetCell->worldX;
  memory->bridgeY = targetCell->worldY;
  memory->bridgeAssetId = (uint32_t)bestEntry->armyAssetId;
  return true;
}

/* The bridge rule runs with the repairs (nearby deposits the AI never used were one of the faults the user saw in
   the campaign) and with the improved AI. */
static bool AiImproved_BridgeRuleActive(FactionRuntimeIndex factionIndex)
{
  return (AiImproved_RepairsActive() || AiImproved_IsActive()) && AiImproved_IsAiFaction(factionIndex);
}

static constexpr int AI_IMPROVED_TWILIGHT_CHAIN_MAX = 8;

void AiImproved_AddBridgeCandidate(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  /* level 10: with endless Xenite the chain never ended (16 tanks and one unit after three minutes) */
  if (AiImproved_EndlessResources(factionIndex) &&
      AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0333_BUILDING_MDL0307) >= AI_IMPROVED_TWILIGHT_CHAIN_MAX) {
    return;
  }
  if (!AiImproved_BridgeRuleActive(factionIndex)) {
    return;
  }
  if (!AiImproved_SelectBridgeTarget(factionIndex,worldRuntime)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->bridgeSteps >= AI_IMPROVED_BRIDGE_MAX_STEPS) {
    AiImproved_BridgeGiveUp(factionIndex,memory);
    return;
  }
  /* v17: a chain that has been possible for three minutes without a building is given up, so the pioneer can go.
     Massiver Angriff, faction 4 (run of 15.11.2026): the chain to its second Xenite deposit 31/-35 stood from 5:45
     to 17:29 without one storage building - the money went to research - and held the pioneer back all that time;
     16b sent the pioneer at 4:09 and had the second mine at 15 minutes, v17 at 30. Only for a kind the faction
     already has: the way to its first mine or pump goes before everything else anyway. */
  if (memory->bridgeStepTick != 0 &&
      AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)memory->bridgeAssetId) != 0 &&
      AiImproved_TicksSince(AiImproved_GameTicks(),memory->bridgeStepTick) >=
        (int32_t)(3 * 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    AiImproved_BridgeGiveUp(factionIndex,memory);
    return;
  }
  if (AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0333_BUILDING_MDL0307)) {
    return; /* one storage building waits for its place already */
  }
  /* Only while a base site brings the chain nearer. Without one the building went where the original puts it, 200
     Xenit for nothing, and with the chain's new weight the faction would buy one after the other. The zone needs a
     moment to grow after a building, so the chain waits AI_IMPROVED_BRIDGE_PATIENCE_TICKS before it gives up. */
  if (!AiConstructionPlanner_BridgeStepPossible(factionIndex,worldRuntime,memory->bridgeX,memory->bridgeY)) {
    AiImproved_BridgeNoProgress(factionIndex);
    return;
  }
  memory->bridgeNoProgressSince = 0;
  uint32_t weight = (memory->bridgeAssetId == ARM_0330_BUILDING_MDL0303 ?
                     (g_AiKnowledgeData->parameters).specialSite14aBaseWeight :
                     (g_AiKnowledgeData->parameters).specialSite14cBaseWeight) / 2;
  /* The chain to a Tritium deposit stands for the pump the faction is waiting for: while a mine stands and no pump,
     its storage building goes before everything else. At half the pump's weight it ranked below research, the
     army and every factory, and in the level-7 run of 10.11.2026 a faction spent 14000 Xenit on research in ten
     minutes while the 200-Xenit building that would have brought it Energy was never bought. */
  if (memory->bridgeAssetId != ARM_0330_BUILDING_MDL0303 && AiImproved_NeedsTritiumSource(factionIndex)) {
    weight = (g_AiKnowledgeData->parameters).specialSite14aBaseWeight + 2;
  }
  /* v17f (the user's game of 16.11.2026: every base of Massiver Angriff has two Xenite and two Tritium deposits,
     factions 1, 3 and 5 left the second ones lying): the chain to a second deposit of a kind ran at half weight.
     The 200-Xenit tank then never came - the headquarters researched, or the faction saved for its heavy factory
     (1500), and every pass took the factory first - so after three minutes without a building the chain gave up,
     after the second time for good (runs r_quellen/s_quellen: factions 1, 2, 3 and 4, "0 Gebaeude, 2. Versuch").
     Outside defence the chain to a second deposit now goes first, like the one to the first pump; a chain has at
     most AI_IMPROVED_BRIDGE_MAX_STEPS buildings. */
  else if (AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)memory->bridgeAssetId) != 0 &&
           !AiImproved_DefenceMode(factionIndex)) {
    weight = (g_AiKnowledgeData->parameters).specialSite14aBaseWeight + 1;
  }
  AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0333_BUILDING_MDL0307,weight,1);
}

bool AiImproved_BridgeTarget(FactionRuntimeIndex factionIndex,Q12 *outWorldX,Q12 *outWorldY)
{
  if (!AiImproved_BridgeRuleActive(factionIndex)) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->bridgeValid == 0 || memory->bridgeSteps >= AI_IMPROVED_BRIDGE_MAX_STEPS) {
    return false;
  }
  *outWorldX = memory->bridgeX;
  *outWorldY = memory->bridgeY;
  return true;
}

int64_t AiImproved_NearestOwnStructureManhattanQ12(Q12 worldX,Q12 worldY)
{
  int64_t nearest = INT64_MAX;
  for (uint32_t i = 0; i < g_AiImprovedOwnStructureCount; i++) {
    int64_t distance = AiImproved_ManhattanQ12(worldX,worldY,g_AiImprovedOwnStructureX[i],g_AiImprovedOwnStructureY[i]);
    if (distance < nearest) nearest = distance;
  }
  return nearest;
}

/* Raises every candidate of this asset to at least newScore; false when it is not on the list (defined below).
   The score is that of the candidate list: AiCandidateWorkspace_AddOrAccumulateWeightedEntry stores a weight w as
   5 w plus a random part below w. */
static bool AiImproved_RaiseCandidateTo(uint32_t armyAssetId,int32_t newScore);

/* v17g: the same for a technology candidate (research), defined right here. */
static bool AiImproved_RaiseTechnologyCandidateTo(uint32_t technologyId,int32_t newScore)
{
  bool found = false;
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) continue;
    if ((entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != technologyId) continue;
    found = true;
    const int32_t score = (int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
    if (score >= newScore || newScore > INT32_MAX / AI_CANDIDATE_SCORE_ONE) continue;
    entry->weightedScoreAndKind = (uint32_t)(newScore * AI_CANDIDATE_SCORE_ONE) | (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY;
  }
  return found;
}

/* v17f: the list score a candidate of this weight gets on average (see above). */
static int32_t AiImproved_ScoreOfWeight(uint32_t weight)
{
  return (int32_t)(weight * 5 + weight / 2);
}

void AiImproved_AddPioneerExtractorCandidate(uint32_t baseWeight,PckArmyAssetIdCatalog armyAssetId,
                                             FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_BaseRepairsActive() || !AiImproved_IsAiFaction(factionIndex) ||
      AiPrimaryWorkspace_HasUnassignedEntryById(armyAssetId)) {
    return;
  }
  bool alreadyListed = false;
  const AiCandidateWorkspaceEntry *listed = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, listed++) {
    if ((listed->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
        (listed->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) == (uint32_t)armyAssetId) {
      alreadyListed = true;
      break;
    }
  }
  /* the original proposed it already (with the repairs alone that is all) */
  if (alreadyListed && !AiImproved_IsActive()) {
    return;
  }
  const bool nextToPioneer = AiConstructionPlanner_ExtractorFitsNextToPioneer(armyAssetId,factionIndex,worldRuntime);
  /* v17: or anywhere on a deposit in reach of the faction's buildings */
  if (!nextToPioneer && !AiConstructionPlanner_ExtractorFitsInZone(armyAssetId,factionIndex,worldRuntime)) {
    return;
  }
  const uint32_t standing = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(armyAssetId);
  uint32_t weight = baseWeight * 3 / (standing + 3);
  /* v17f: the second mine on a free place goes first, like the chain to a second deposit (AiImproved_AddBridgeCandidate):
     at three quarters of the mine weight it was proposed every minute and never bought - the money went to research,
     walls and the heavy factory (run w_quellen of 16.11.2026: faction 3 from minute 7 to the end with one mine).
     v17g (the user's wish of 16.11.2026): the second pump the same way at once, also with a full Tritium store - the
     store grows with more tanks (AiStructureCandidate_AddResourceStorage). */
  if (AiImproved_IsActive() && (standing == 1 || (standing > 1 && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY)) &&
      g_AiKnowledgeData != nullptr && !AiImproved_DefenceMode(factionIndex)) {
    weight = (g_AiKnowledgeData->parameters).specialSite14aBaseWeight + 1;
  }
  /* v17f: the reserve mine (AiImproved_AddReserveMineCandidate, a quarter of the weight, for a deposit that comes
     free later) stood on the list first, so a free place on the second deposit never got more than that: faction 3
     of Massiver Angriff had "Platz fuer Mine im Bereich: ja" from minute 8 on and one mine to the end of the game
     (run u_quellen of 16.11.2026). A place that is free now raises the entry to the weight of a real proposal. */
  if (alreadyListed) {
    /* (in list scores: the first try compared the weight with the score, five times as large, and raised nothing) */
    if (!AiImproved_RaiseCandidateTo((uint32_t)armyAssetId,AiImproved_ScoreOfWeight(weight))) {
      return;
    }
  }
  else {
    AiCandidateWorkspace_AddOrAccumulateWeightedEntry(armyAssetId,weight,1);
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (memory->pioneerExtractorLogTick == 0 ||
      AiImproved_TicksSince(now,memory->pioneerExtractorLogTick) >= (int32_t)(60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    memory->pioneerExtractorLogTick = now == 0 ? 1 : now;
    AiImproved_Log(nextToPioneer ? "Partei %d: Pionier steht an der Quelle, ARM %u vorgeschlagen (Platz neben dem Pionier)" :
                                   "Partei %d: Quelle in Reichweite der Basis, ARM %u vorgeschlagen",
                   factionIndex,(unsigned)armyAssetId);
  }
}

void AiImproved_BridgeNoProgress(FactionRuntimeIndex factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->bridgeValid == 0) {
    return;
  }
  uint32_t now = AiImproved_GameTicks();
  if (memory->bridgeNoProgressSince == 0) {
    memory->bridgeNoProgressSince = now == 0 ? 1 : now;
    return;
  }
  if (AiImproved_TicksSince(now,memory->bridgeNoProgressSince) >= (int32_t)AI_IMPROVED_BRIDGE_PATIENCE_TICKS) {
    AiImproved_BridgeGiveUp(factionIndex,memory);
  }
}

void AiImproved_OnBridgeStoragePlaced(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  memory->bridgeSteps++;
  memory->bridgeNoProgressSince = 0;
  const uint32_t placed = AiImproved_GameTicks();
  memory->bridgeStepTick = placed == 0 ? 1 : placed;
  AiImproved_Log("Partei %d: Brueckengebaeude %u bei %d/%d Richtung Quelle %d/%d",factionIndex,memory->bridgeSteps,
                 worldX / Q12_ONE,worldY / Q12_ONE,memory->bridgeX / Q12_ONE,memory->bridgeY / Q12_ONE);
}

/* A deposit only the pioneer vehicle can open: the construction planner cannot build there now and it lies beyond
   the reach of the storage chain, so no building of the faction will ever get near it. */
static constexpr uint32_t AI_IMPROVED_PIONEER_BOOST_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_PIONEER_BOOST_FACTOR = 3;

/* v17g: a pioneer vehicle on the map, waiting for a factory or in production (defined with the purchase rules). */
static bool AiImproved_PioneerUnderWay();

static constexpr uint32_t AI_IMPROVED_PIONEER_SENT_TICKS = 20 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

void AiImproved_NotePioneerSent(FactionRuntimeIndex factionIndex,int pioneerSlot,Q12 siteX,Q12 siteY)
{
  if (factionIndex < 1 || factionIndex > 7) return;
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const bool sameSite = memory->pioneerSentCount != 0 &&
                        AiImproved_ManhattanQ12(siteX,siteY,memory->pioneerSentX,memory->pioneerSentY) < 2 * (int64_t)Q12_ONE &&
                        AiImproved_TicksSince(now,memory->pioneerSentTick) < (int32_t)AI_IMPROVED_PIONEER_SENT_TICKS;
  if (!sameSite) {
    memory->pioneerSentCount = 1;
    memory->pioneerSentX = siteX;
    memory->pioneerSentY = siteY;
  }
  else if (memory->pioneerSentSlot != pioneerSlot) {
    memory->pioneerSentCount++;
  }
  memory->pioneerSentSlot = pioneerSlot;
  memory->pioneerSentTick = now == 0 ? 1 : now;
}

/* Massiver Angriff, run h_quellen of 16.11.2026: faction 4 sent six pioneers one after the other to the same Tritium
   deposit beside another faction's base; each was shot on the way, and each new one (1000 Xenit) drove there again -
   the memory of a failed site went down with the pioneer. */
bool AiImproved_PioneerSiteBlocked(FactionRuntimeIndex factionIndex,Q12 siteX,Q12 siteY)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) return false;
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  return memory->pioneerSentCount >= 2 &&
         AiImproved_ManhattanQ12(siteX,siteY,memory->pioneerSentX,memory->pioneerSentY) < 2 * (int64_t)Q12_ONE &&
         AiImproved_TicksSince(AiImproved_GameTicks(),memory->pioneerSentTick) < (int32_t)AI_IMPROVED_PIONEER_SENT_TICKS;
}

void AiImproved_BoostPioneerForFarDeposit(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7 || g_AiWorkspace08Count == 0 ||
      g_AiWorkspace09Count == 0) {
    return;
  }
  /* without a mine at all AiImproved_BoostXeniteRecovery already puts the pioneer first */
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) == 0) {
    return;
  }
  /* one pioneer at a time: one on the map, one queued or one in production is enough (v17g: production counts) */
  if (AiImproved_PioneerUnderWay()) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t now = AiImproved_GameTicks();
  if (memory->pioneerBoostTick != 0 &&
      AiImproved_TicksSince(now,memory->pioneerBoostTick) <
        (int32_t)(AiImproved_Level() >= AI_IMPROVED_LEVEL_EARLY_DEPOSITS ? 60 * AI_IMPROVED_TICKS_PER_SECOND :
                                                                 AI_IMPROVED_PIONEER_BOOST_TICKS)) {
    return;
  }
  /* v17g: a second deposit not in the opening - the first test sent the pioneer at 2:27 and researched it for 500
     Xenit, and the pump and mine the faction's own pioneer was waiting for came three minutes later (run
     g_quellen). Mine, pump and light factory stand, and six minutes have passed. */
  const bool economyStands = AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303) &&
                             AiPrimaryWorkspace_HasEntryById(ARM_0332_BUILDING_MDL0302) &&
                             AiPrimaryWorkspace_HasEntryById(ARM_0301_BUILDING_MDL0318) &&
                             now >= (AiImproved_Level() >= AI_IMPROVED_LEVEL_EARLY_DEPOSITS ? 3u : 6u) * 60 * AI_IMPROVED_TICKS_PER_SECOND;
  bool farDeposit = false;
  bool secondDeposit = false;
  Q12 depositX = 0;
  Q12 depositY = 0;
  AiTerrainFeatureWorkspaceEntry *siteEntry = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count && !farDeposit; i++, siteEntry++) {
    FieldGridCell *siteCell = siteEntry->cell;
    if (siteCell == nullptr) continue;
    if (!AiPlacement_TestMode4AtWorkspaceRecord(siteEntry->armyAssetId,siteCell,factionIndex,worldRuntime)) {
      continue; /* placeable now: the mine candidate builds it */
    }
    int64_t gap = INT64_MAX;
    FieldGridCell **baseCell = g_AiWorkspace09Cells;
    for (uint32_t k = 0; k < g_AiWorkspace09Count; k++, baseCell++) {
      int64_t distance = AiImproved_ManhattanQ12((*baseCell)->worldX,(*baseCell)->worldY,siteCell->worldX,
                                                 siteCell->worldY);
      if (distance < gap) gap = distance;
    }
    /* v17g: a second deposit of a kind (the faction has one mine or one pump) is always the pioneer's - no chain of
       tanks goes there any more (AiImproved_SelectBridgeTarget); a third one is left alone */
    const int standing = AiPrimaryWorkspace_CountAssignedEntriesById(siteEntry->armyAssetId);
    /* from level 5 on every free deposit is wanted */
    if (standing >= 2 && AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_ECONOMY) continue;
    if (standing >= 1) {
      if (!economyStands) continue;
      if (AiHostileWorkspace_GetNearestVisibleHostileDistance(siteCell->worldY,siteCell->worldX) <
          (int)(g_AiKnowledgeData->parameters).specialSiteMinimumWorkspaceDistanceQ12) continue;
      secondDeposit = true;
    }
    else if (gap <= AI_IMPROVED_BRIDGE_MAX_GAP_Q12 && !AiImproved_BridgeFailed(memory,siteCell->worldX,siteCell->worldY)) {
      continue; /* the storage chain reaches it - unless it tried and did not */
    }
    farDeposit = true;
    depositX = siteCell->worldX;
    depositY = siteCell->worldY;
  }
  if (!farDeposit) {
    return;
  }
  /* v17g: for a second deposit the pioneer goes before the army and the research, at the weight of the second mine
     (AiImproved_AddPioneerExtractorCandidate); the original proposes it at 3/8 of the mine weight, and for Tritium
     scaled down by a full store, or not at all */
  if (secondDeposit && !AiImproved_DefenceMode(factionIndex) && g_AiKnowledgeData != nullptr) {
    const uint32_t weight = (g_AiKnowledgeData->parameters).specialSite14aBaseWeight + 1;
    /* bit 11 of the technology mask: the pioneer vehicle researched (AiCandidatePlanning_AddSpecialSiteCandidate) */
    const bool researched = (g_GameFactionRuntimeImage.records[factionIndex].technologyMasks256Bits[0] & 1u << 11) != 0;
    bool listed = false;
    AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
      const uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
      const uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
      if ((kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ? (id == TEC_011_PIONEER_VEHICLE) : (id == ARM_0050_UNIT_MDL0103)) {
        listed = true;
      }
    }
    if (listed) {
      AiImproved_RaiseCandidateTo(ARM_0050_UNIT_MDL0103,AiImproved_ScoreOfWeight(weight));
      AiImproved_RaiseTechnologyCandidateTo(TEC_011_PIONEER_VEHICLE,AiImproved_ScoreOfWeight(weight));
    }
    else if (researched) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0050_UNIT_MDL0103,weight,0);
    }
    else {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(TEC_011_PIONEER_VEHICLE,weight,AI_CANDIDATE_KIND_TECHNOLOGY);
    }
    if (memory->pioneerBoostLogTick == 0 ||
        AiImproved_TicksSince(now,memory->pioneerBoostLogTick) >= (int32_t)AI_IMPROVED_PIONEER_BOOST_TICKS) {
      memory->pioneerBoostLogTick = now == 0 ? 1 : now;
      AiImproved_Log("Partei %d: zweite Quelle bei %d/%d, Pionier wird geschickt (%s)",factionIndex,
                     depositX / Q12_ONE,depositY / Q12_ONE,researched ? "Pionierfahrzeug gekauft" : "erst erforschen");
    }
    return;
  }
  uint32_t boosted = 0;
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
    uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
    bool pioneer = (kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ? (id == TEC_011_PIONEER_VEHICLE) :
                   (id == ARM_0050_UNIT_MDL0103);
    if (!pioneer) continue;
    int32_t score = (int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
    if (score <= 0 || score > INT32_MAX / (int32_t)(AI_IMPROVED_PIONEER_BOOST_FACTOR * AI_CANDIDATE_SCORE_ONE)) continue;
    entry->weightedScoreAndKind =
         (uint32_t)(score * (int32_t)AI_IMPROVED_PIONEER_BOOST_FACTOR * AI_CANDIDATE_SCORE_ONE) | kind;
    boosted++;
  }
  /* The boost holds in every round until the pioneer is bought (AiImproved_OnPurchase starts the cooldown). It
     used to count from the first round it was applied in: when that round could not pay for the vehicle or had
     no free factory, nothing came of it for five minutes - in the level-7 run of 10.11.2026 two factions asked
     for their pioneer five times in twenty minutes and never got one. */
  if (boosted != 0 &&
      (memory->pioneerBoostLogTick == 0 ||
       AiImproved_TicksSince(now,memory->pioneerBoostLogTick) >= (int32_t)AI_IMPROVED_PIONEER_BOOST_TICKS)) {
    memory->pioneerBoostLogTick = now == 0 ? 1 : now;
    AiImproved_Log("Partei %d: Quelle bei %d/%d nur mit dem Pionier erreichbar, Pionier vorgezogen",factionIndex,
                   depositX / Q12_ONE,depositY / Q12_ONE);
  }
}

void AiImproved_BoostXeniteRecovery(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) != 0) {
    factionMemory->xeniteRecoveryLogged = 0;
    return;
  }
  /* no Xenite mine stands: the way to one goes before army and research */
  uint32_t boosted = 0;
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
    uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
    bool recovery = (kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ? (id == TEC_011_PIONEER_VEHICLE) :
                    (id == ARM_0330_BUILDING_MDL0303 || id == ARM_0333_BUILDING_MDL0307 || id == ARM_0050_UNIT_MDL0103);
    if (!recovery) continue;
    int32_t score = (int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
    if (score <= 0 || score > INT32_MAX / (4 * AI_CANDIDATE_SCORE_ONE)) continue;
    entry->weightedScoreAndKind = (uint32_t)(score * 4 * AI_CANDIDATE_SCORE_ONE) | kind;
    boosted++;
  }
  if (boosted != 0 && factionMemory->xeniteRecoveryLogged == 0) {
    factionMemory->xeniteRecoveryLogged = 1;
    AiImproved_Log("Partei %d: keine Xenitmine, Mine/Bruecke/Pionier zuerst",factionIndex);
  }
}

/* ---- the answer to what the faction found in the player's base (level 2 and up) ---- */

int AiImproved_SeenBuildingPressureClass(uint32_t armyAssetId,uint32_t *outPressure)
{
  /* 256 is one unit in sight for one planning round; a factory keeps producing, so it counts as four of them
     (the decay by a quarter per round turns a lasting sighting into four times the value added). */
  static constexpr uint32_t FACTORY_PRESSURE = 4 * 256;
  static constexpr uint32_t LIGHT_PRESSURE = 2 * 256;
  switch (armyAssetId) {
  case ARM_0301_BUILDING_MDL0318: *outPressure = LIGHT_PRESSURE;   return 1; /* leichte Waffenfabrik: Raeder */
  case ARM_0302_BUILDING_MDL0300: *outPressure = FACTORY_PRESSURE; return 2; /* Panzerfabrik: Ketten */
  case ARM_0303_BUILDING_MDL0316: *outPressure = FACTORY_PRESSURE; return 3; /* Walkerfabrik: Laeufer */
  case ARM_0304_BUILDING_MDL0324: *outPressure = FACTORY_PRESSURE; return 4; /* Gleiterfabrik: Gleiter */
  case ARM_0305_BUILDING_MDL0317: *outPressure = LIGHT_PRESSURE;   return 6; /* Hafen: Schiffe */
  case ARM_0306_BUILDING_MDL0310: *outPressure = FACTORY_PRESSURE; return 5; /* Flughafen: Flugzeuge */
  default: break;
  }
  *outPressure = 0;
  return 0;
}

/* Protocol: the production buildings the faction has seen, logged once each. */
static void AiImproved_LogSeenProductionBuildings(FactionRuntimeIndex factionIndex)
{
  /* v18n: tracked also without the protocol (eine_hauptfabrik chooses by it) */
  if (!AiImproved_IsActive()) {
    return;
  }
  static const char *const classNames[7] = {"", "Radfahrzeuge", "Kettenfahrzeuge", "Laeufer", "Gleiter",
                                            "Flugzeuge", "Schiffe"};
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, entry++) {
    ModelRuntimeSlot *hostile = entry->modelRuntime;
    if (hostile == nullptr || hostile->definitionOrSavedId.runtimeDefinition->accelerationPerTick != 0) continue;
    ArmyRuntimeSlot *hostileArmy = hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (hostileArmy == nullptr) continue;
    uint32_t pressure = 0;
    int producedClass = AiImproved_SeenBuildingPressureClass((uint32_t)hostileArmy->armyAssetId,&pressure);
    if (producedClass < 1 || producedClass > 6) continue;
    uint32_t bit = 1u << producedClass;
    if ((factionMemory->seenProductionClasses & bit) != 0) continue;
    factionMemory->seenProductionClasses |= bit;
    AiImproved_Log("Partei %d: Gebaeude ARM %u beim Gegner gesehen, rechnet jetzt mit %s",factionIndex,
                   (unsigned)hostileArmy->armyAssetId,classNames[producedClass]);
  }
}

/* ---- order of the economy (level 2 and up) ---- */

/* level 10: Xenite and Tritium never run out */
bool AiImproved_EndlessResources(int factionIndex)
{
  return AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT && AiImproved_EndlessEnergy(factionIndex);
}

/* Level 10: money alone does not make it faster, the headquarters and factories build one thing after the other. They
   take a quarter of the time there, half on level 8, a third on 9 (hostile AI factions only). */
uint32_t AiImproved_ScaleBuildTicks(int factionIndex,uint32_t buildTicks)
{
  /* 8: half, 9: a third. The headquarters builds one building after the other, and with ninefold extraction the factions
     of level 8 stood with a full store and a waiting list (Lucas 03, 29.12.2026). */
  if (AiImproved_Level() < AI_IMPROVED_LEVEL_INFERNO || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex) ||
      (AiImproved_OnPlayerSide(factionIndex) && !AiImproved_ComputerPlaysLocalFaction())) {
    return buildTicks;
  }
  return buildTicks / (uint32_t)(AiImproved_Level() - AI_IMPROVED_LEVEL_HELL + 1) + 1;
}

/* the store can hold this price (level 10: always) */
static bool AiImproved_StoreCanHold(int factionIndex,uint32_t costQ4)
{
  return AiImproved_EndlessResources(factionIndex) ||
         g_GameFactionRuntimeImage.records[factionIndex].xeniteStorageLimitQ4 >= costQ4;
}

/* from level 9: an AI faction always has enough Energy, with or without power plants */
bool AiImproved_FactoriesGetEnergyFirst(int factionIndex)
{
  return AiImproved_IsActive() && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY &&
         AiImproved_IsAiFaction(factionIndex) &&
         g_GameFactionRuntimeImage.records[factionIndex].tritiumCurrentQ4 < 16 &&
         g_GameFactionRuntimeImage.records[factionIndex].tritiumExtractionRateQ4PerTick == 0;
}

bool AiImproved_EndlessEnergy(int factionIndex)
{
  /* not for the player's allies: the level is against the player */
  return AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE && factionIndex >= 1 && factionIndex <= 7 &&
         AiImproved_IsAiFaction(factionIndex) &&
         (!AiImproved_OnPlayerSide(factionIndex) || AiImproved_ComputerPlaysLocalFaction());
}

bool AiImproved_EnergyShort(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_EndlessEnergy(factionIndex)) {
    return false;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  if (record->unpoweredEnergyDemandQ4 != 0) {
    return true; /* a demand no power plant covers */
  }
  /* the whole generation is taken up: the next building would stand unpowered */
  return record->suppliedEnergyDemandQ4 != 0 &&
         record->suppliedEnergyDemandQ4 >= record->energyGenerationCapacityQ4;
}

/* The mission lets this building be built (defined with the reserve base below). */
static bool AiImproved_BuildingEnabled(PckArmyAssetIdCatalog armyAssetId);
static uint32_t AiImproved_CountRequestedAssets(PckArmyAssetIdCatalog armyAssetId);

/* v17: the faction has Tritium that power plants may burn. Less than one unit is nothing (the burn of a step leaves
   a remainder below 1 that counted as "Tritium in the store" for the rest of the game). Without a pump the stock is
   all there is, so it only counts while more is in sight - a deposit the faction knows, a pump on its way - or
   while it is large. The ally of Deja Vu (the user's game of 11.11.2026) started with 1750 Tritium and no deposit
   in sight, built two power plants in the first four minutes and a third when the stock was gone: 1723 at 5:01,
   704 at 10:02, 0 at 14:02. */
static constexpr int32_t AI_IMPROVED_TRITIUM_FLOOR_Q4 = 16;
static constexpr int32_t AI_IMPROVED_TRITIUM_AMPLE_Q4 = 4000 * 16;
static constexpr int32_t AI_IMPROVED_TRITIUM_STOCK_Q4 = 800 * 16;
/* v17i: below this stock (Q4) the power plants stand still for want of Tritium */
static constexpr int32_t AI_IMPROVED_TRITIUM_STARVED_Q4 = 50 * 16;

/* Levels 5 and up, 29.12.2026: an AI faction without a pump gets Tritium from a friendly AI faction that pumps and has
   more than it needs, 300 a minute at most. In Luke 1 to 3 the allies without a deposit of their own stood with a full
   Xenite store and a handful of units for the whole mission. The player's faction neither pays nor receives. */
static uint32_t s_AllyTritiumTick[8]; /* the last help the faction got, 0: none */

static bool AiImproved_AllyHelpsWithTritium(FactionRuntimeIndex factionIndex)
{
  const uint32_t now = AiImproved_GameTicks();
  const uint32_t last = s_AllyTritiumTick[factionIndex & 7];
  return last != 0 && now >= last && now - last < 180u * 20u;
}

static constexpr uint32_t AI_IMPROVED_ALLY_GIFT_Q4 = 300 * 16;

/* the friendly AI faction with the most Tritium that pumps and has a gift to spare, 0: none */
static int AiImproved_TritiumDonor(FactionRuntimeIndex factionIndex)
{
  static constexpr uint32_t DONOR_KEEPS_Q4 = 600 * 16;
  int donor = 0;
  for (int other = 1; other < 8; other++) {
    const GameFactionRuntimeRecord &from = g_GameFactionRuntimeImage.records[other];
    if (other == factionIndex || !AiImproved_IsAiFaction(other) ||
        g_GameFactionRuntimeImage.tail.factionLifecycleStates[other] != FACTION_RUNTIME_LIFECYCLE_ACTIVE ||
        GameFactionRuntime_GetPackedStateNibble(factionIndex,other) < FACTION_RELATION_STATE_FRIENDLY ||
        from.tritiumExtractionRateQ4PerTick == 0 ||
        from.tritiumCurrentQ4 < DONOR_KEEPS_Q4 + AI_IMPROVED_ALLY_GIFT_Q4) {
      continue;
    }
    if (donor == 0 || from.tritiumCurrentQ4 > g_GameFactionRuntimeImage.records[donor].tritiumCurrentQ4) donor = other;
  }
  return donor;
}

static void AiImproved_AskAlliesForTritium(FactionRuntimeIndex factionIndex)
{
  static constexpr uint32_t GIFT_Q4 = AI_IMPROVED_ALLY_GIFT_Q4;
  GameFactionRuntimeRecord &to = g_GameFactionRuntimeImage.records[factionIndex];
  if (AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_ECONOMY || !AiImproved_IsAiFaction(factionIndex) ||
      to.tritiumExtractionRateQ4PerTick != 0 || to.tritiumCurrentQ4 >= GIFT_Q4 ||
      to.tritiumCurrentQ4 + GIFT_Q4 > to.tritiumStorageLimitQ4) {
    return;
  }
  uint32_t &last = s_AllyTritiumTick[factionIndex & 7];
  const uint32_t now = AiImproved_GameTicks();
  if (last != 0 && now >= last && now - last < 60u * 20u) {
    return;
  }
  const int donor = AiImproved_TritiumDonor(factionIndex);
  if (donor == 0) {
    return;
  }
  g_GameFactionRuntimeImage.records[donor].tritiumCurrentQ4 -= GIFT_Q4;
  to.tritiumCurrentQ4 += GIFT_Q4;
  if (!AiImproved_AllyHelpsWithTritium(factionIndex)) {
    AiImproved_Log("Partei %d: hat keine Tritiumpumpe, Partei %d hilft mit Tritium aus",factionIndex,donor);
  }
  last = now == 0 ? 1 : now;
}

static bool AiImproved_TritiumToBurn(FactionRuntimeIndex factionIndex)
{
  const int32_t stock = (int32_t)g_GameFactionRuntimeImage.records[factionIndex].tritiumCurrentQ4;
  if (AiImproved_AllyHelpsWithTritium(factionIndex)) {
    return true;
  }
  if (stock < AI_IMPROVED_TRITIUM_FLOOR_Q4) {
    return false;
  }
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) != 0) {
    return true;
  }
  /* levels 5 and up: a friend would refill it, or the stock of the start lasts for a good while. Until 29.12.2026 the
     faction kept 1750 Tritium for the whole mission, the store of Xenite full, and built no heavy factory (Lucas 02,
     faction 1) */
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY &&
      (stock >= AI_IMPROVED_TRITIUM_STOCK_Q4 || AiImproved_TritiumDonor(factionIndex) != 0)) {
    return true;
  }
  return stock >= AI_IMPROVED_TRITIUM_AMPLE_Q4 || AiImproved_KnowsTritiumSite() ||
         AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0332_BUILDING_MDL0302) ||
         AiImproved_CountRequestedAssets(ARM_0332_BUILDING_MDL0302) != 0;
}

/* The faction can have Energy beyond the 40 its headquarters supplies: a pump stands, it has Tritium to burn
   (AiImproved_TritiumToBurn), or the mission has no pump to build. Without that every power plant stands still and
   every building beyond the first few stays switched off. */
static bool AiImproved_EnergyPossible(FactionRuntimeIndex factionIndex)
{
  return AiImproved_EndlessEnergy(factionIndex) ||
         AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) != 0 ||
         AiImproved_TritiumToBurn(factionIndex) ||
         !AiImproved_BuildingEnabled(ARM_0332_BUILDING_MDL0302);
}

bool AiImproved_PlantsRunFromStock(FactionRuntimeIndex factionIndex)
{
  return AiImproved_IsActive() && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY &&
         AiImproved_IsAiFaction(factionIndex) &&
         g_GameFactionRuntimeImage.records[factionIndex].tritiumExtractionRateQ4PerTick == 0 &&
         ((int32_t)g_GameFactionRuntimeImage.records[factionIndex].tritiumCurrentQ4 >= AI_IMPROVED_TRITIUM_STOCK_Q4 ||
          AiImproved_AllyHelpsWithTritium(factionIndex) || AiImproved_TritiumDonor(factionIndex) != 0);
}

bool AiImproved_KnowsTritiumSite()
{
  AiTerrainFeatureWorkspaceEntry *entry = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, entry++) {
    if (entry->armyAssetId == ARM_0332_BUILDING_MDL0302) {
      return true;
    }
  }
  return false;
}

bool AiImproved_NeedsTritiumSource(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return false;
  }
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) != 0) {
    return false; /* a pump stands: Xenite first again */
  }
  return AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) != 0 ||
         AiImproved_EnergyShort(factionIndex);
}

bool AiImproved_PioneerShouldSearchTritium(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return false;
  }
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) != 0) {
    return false; /* a pump stands */
  }
  if (AiImproved_KnowsTritiumSite()) {
    return false; /* a deposit is known: the planner or the pioneer's site choice takes it */
  }
  /* v17: the search belongs to the scout (a Wiesel or Dingo); the pioneer only looks while the faction has none */
  if (AiImproved_FactionHasScout(factionIndex)) {
    return false;
  }
  /* mining Xenite without a pump is reason enough to look: waiting for the Energy to run short first wastes the
     whole early game (log of 10.11.2026) */
  return AiImproved_NeedsTritiumSource(factionIndex);
}

/* ---- v17: the search for a missing resource ---- */

static constexpr uint32_t AI_IMPROVED_SCOUT_LOST_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_SCOUT_PAUSE_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_SCOUT_PROPOSE_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

/* The planning faction knows a free deposit for this extractor (a workspace 08 site). */
static bool AiImproved_KnowsSiteFor(PckArmyAssetIdCatalog armyAssetId)
{
  AiTerrainFeatureWorkspaceEntry *entry = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, entry++) {
    if (entry->armyAssetId == armyAssetId) {
      return true;
    }
  }
  return false;
}

/* v17: the original's site scan (workspace 08) only takes a deposit cell with no obstacle in its wide footprint. A
   deposit at the foot of a slope or beside one of the faction's own buildings never gets onto the list, and
   everything that works from the list - the mine candidate, the storage chain, the pioneer, the scout - treats it
   as unknown. Massiver Angriff, faction 5 (site log of 15.11.2026): the Xenite field at 49..53/-11..-14 is seen
   from the first second and lies one to four fields from its buildings, yet the faction reported "keine
   Xenitquelle bekannt" and stood without a mine for the whole game; the user set a silo at 52/-13 and the mine at
   51/-13 there by hand. While the faction has no extractor of a kind and no site for one, the nearest seen deposit
   cell of that kind outside foreign territory within the storage chain's reach (8 fields from a building) is put
   on the list. */
static void AiImproved_AddNearDepositSites(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_IsActive() || worldRuntime == nullptr || worldRuntime->fieldGrid == nullptr ||
      factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  static const PckArmyAssetIdCatalog kinds[2] = {ARM_0330_BUILDING_MDL0303,ARM_0332_BUILDING_MDL0302};
  /* v17f: also for the second deposit of a kind (one extractor stands, Hell: any number) - faction 3 of Massiver
     Angriff left its second Xenite field 0 to 6 fields beside its buildings lying. The cells of a deposit that
     already carries an own extractor of the kind (within the original's axis separation) do not count. */
  const int64_t separation = 4 * (int64_t)Q12_ONE; /* as AiConstructionPlanner_FindExtractorCellInZone */
  for (int kind = 0; kind < 2; kind++) {
    const int standing = AiPrimaryWorkspace_CountAssignedEntriesById(kinds[kind]);
    const int wanted = AiImproved_Level() > AI_IMPROVED_LEVEL_HELL ? 32 :
                       AiImproved_Level() == AI_IMPROVED_LEVEL_HELL ? 8 : 2;
    if (!AiImproved_BuildingEnabled(kinds[kind]) || standing >= wanted ||
        AiImproved_KnowsSiteFor(kinds[kind]) || g_AiWorkspace08Count >= (uint32_t)AI_WORKSPACE08_CAPACITY) {
      continue;
    }
    FieldGridAsset *grid = worldRuntime->fieldGrid;
    FieldGridCell *cell = grid->cells;
    FieldGridCell *best = nullptr;
    int64_t bestDistance = AI_IMPROVED_BRIDGE_MAX_GAP_Q12 + 1;
    const uint32_t cellCount = grid->gridWidth * grid->gridHeight;
    for (uint32_t c = 0; c < cellCount; c++, cell++) {
      if (!Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_OR_TRITIUM_SUPPORT_MASK)) continue;
      if ((Any(cell->flagsAndMaterial & FIELD_CELL_XENITE_SUPPORT) ? 0 : 1) != kind) continue;
      if ((FieldGridCell_OccupancyByte(cell,factionIndex) & FIELD_CELL_OCCUPANCY_PRESENCE_BITS) == 0) continue;
      const int64_t distance = AiImproved_NearestOwnStructureManhattanQ12(cell->worldX,cell->worldY);
      if (distance >= bestDistance) continue;
      if (AiImproved_InForeignTerritory(cell->worldX,cell->worldY)) continue;
      if (AiImproved_BridgeFailed(memory,cell->worldX,cell->worldY)) continue;
      if (standing != 0) {
        bool taken = false;
        AiStructureWorkspaceEntry *own = g_AiWorkspace00Structures;
        for (uint32_t k = 0; k < g_AiWorkspace00Count && !taken; k++, own++) {
          if (own->runtimeSlotAddressOrZero == nullptr || own->armyAssetId != kinds[kind]) continue;
          ModelRuntimeNode *node = own->runtimeSlotAddressOrZero->rootModelNodeOrSavedOffset.modelNode;
          int64_t dx = (int64_t)cell->worldX - (node->worldTransform).translation.x;
          int64_t dy = (int64_t)cell->worldY - (node->worldTransform).translation.y;
          taken = (dx < 0 ? -dx : dx) < separation && (dy < 0 ? -dy : dy) < separation;
        }
        if (taken) continue;
      }
      bestDistance = distance;
      best = cell;
    }
    if (best == nullptr) {
      continue;
    }
    AiTerrainFeatureWorkspaceEntry *entry = &g_AiWorkspace08TerrainFeatureSites[g_AiWorkspace08Count++];
    entry->cell = best;
    entry->unresolved04 = 0;
    entry->armyAssetId = kinds[kind];
    entry->priority = 0;
    const uint32_t loggedBit = 1u << (kind + (standing != 0 ? 2 : 0));
    if ((memory->nearDepositLogged & loggedBit) == 0) {
      memory->nearDepositLogged |= loggedBit;
      AiImproved_Log("Partei %d: %s%s bei %d/%d liegt an einem Hang oder Gebaeude und fehlt in der Platzliste des "
                     "Originals, sie zaehlt jetzt trotzdem (%d Felder zum naechsten eigenen Gebaeude)",factionIndex,
                     standing != 0 ? "weitere " : "",kind == 0 ? "Xenitquelle" : "Tritiumquelle",
                     best->worldX / Q12_ONE,best->worldY / Q12_ONE,(int)(bestDistance / Q12_ONE));
    }
  }
}

uint32_t AiImproved_MissingSourceAsset(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) {
    return 0;
  }
  const int mines = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303);
  const int pumps = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302);
  const bool knowsXenite = AiImproved_KnowsSiteFor(ARM_0330_BUILDING_MDL0303);
  const bool knowsTritium = AiImproved_KnowsSiteFor(ARM_0332_BUILDING_MDL0302);
  const bool xeniteEnabled = AiImproved_BuildingEnabled(ARM_0330_BUILDING_MDL0303);
  const bool tritiumEnabled = AiImproved_BuildingEnabled(ARM_0332_BUILDING_MDL0302);
  if (mines == 0 && xeniteEnabled && !knowsXenite) {
    return ARM_0330_BUILDING_MDL0303; /* Xenite pays for everything else */
  }
  if (pumps == 0 && tritiumEnabled && !knowsTritium && (mines != 0 || AiImproved_EnergyShort(factionIndex))) {
    return ARM_0332_BUILDING_MDL0302;
  }
  /* a second Xenite field is looked for from the third minute on (faction 5 of Massiver Angriff saw its own, ten fields
     from the base, after eleven) */
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_EARLY_DEPOSITS && mines == 1 && xeniteEnabled && !knowsXenite &&
      AiImproved_GameTicks() >= 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND) {
    return ARM_0330_BUILDING_MDL0303;
  }
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_HELL) {
    /* Hell takes every deposit it can get: it keeps looking while it knows no free one */
    if (xeniteEnabled && !knowsXenite) return ARM_0330_BUILDING_MDL0303;
    if (tritiumEnabled && !knowsTritium) return ARM_0332_BUILDING_MDL0302;
  }
  /* v17f: from the eighth minute on the other levels look for a second mine and a second pump too (faction 5 of
     Massiver Angriff had never seen its second and third Xenite field 8 to 15 fields from its base) */
  if (AiImproved_GameTicks() >= 8 * 60 * AI_IMPROVED_TICKS_PER_SECOND && mines != 0 && pumps != 0) {
    if (mines < 2 && xeniteEnabled && !knowsXenite) return ARM_0330_BUILDING_MDL0303;
    if (pumps < 2 && tritiumEnabled && !knowsTritium) return ARM_0332_BUILDING_MDL0302;
  }
  return 0;
}

bool AiImproved_IsScoutAsset(uint32_t armyAssetId)
{
  return (armyAssetId >= ARM_0001_UNIT_MDL0100 && armyAssetId <= ARM_0003_UNIT_MDL0100) ||
         (armyAssetId >= ARM_0010_UNIT_MDL0101 && armyAssetId <= ARM_0019_UNIT_MDL0101);
}

bool AiImproved_FactionHasScout(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  return memory->scoutSlotPlusOne != 0 &&
         AiImproved_TicksSince(AiImproved_GameTicks(),memory->scoutSeenTick) < (int32_t)AI_IMPROVED_SCOUT_LOST_TICKS;
}

void AiImproved_ScoutRelease(FactionRuntimeIndex factionIndex,bool exhausted)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->scoutSlotPlusOne == 0) {
    return;
  }
  memory->scoutSlotPlusOne = 0;
  if (exhausted) {
    const uint32_t until = AiImproved_GameTicks() + AI_IMPROVED_SCOUT_PAUSE_TICKS;
    memory->scoutPauseUntilTick = until == 0 ? 1 : until;
    AiImproved_Log("Partei %d: Erkundung beendet, alles Erreichbare gesehen und keine %s gefunden",factionIndex,
                   memory->scoutMissingAsset == ARM_0330_BUILDING_MDL0303 ? "Xenitquelle" : "Tritiumquelle");
  }
  else {
    AiImproved_Log("Partei %d: Erkundung beendet, %s gefunden",factionIndex,
                   memory->scoutMissingAsset == ARM_0330_BUILDING_MDL0303 ? "Xenitquelle" : "Tritiumquelle");
  }
}

bool AiImproved_ScoutClaim(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7 || armyRuntime == nullptr ||
      armyRuntime->modelNodeRuntime == nullptr || !AiImproved_IsScoutAsset((uint32_t)armyRuntime->armyAssetId)) {
    return false;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const uint32_t slotPlusOne = (uint32_t)AiImproved_SlotIndex(armyRuntime) + 1;
  const uint32_t missing = AiImproved_MissingSourceAsset(factionIndex);
  if (memory->scoutSlotPlusOne == slotPlusOne) {
    if (missing == 0) {
      AiImproved_ScoutRelease(factionIndex,false);
      return false;
    }
    memory->scoutSeenTick = now;
    memory->scoutMissingAsset = missing;
    return true;
  }
  if (missing == 0) {
    return false;
  }
  if (memory->scoutPauseUntilTick != 0) {
    if (AiImproved_TicksSince(memory->scoutPauseUntilTick,now) > 0) {
      return false;
    }
    memory->scoutPauseUntilTick = 0;
  }
  if (memory->scoutSlotPlusOne != 0 &&
      AiImproved_TicksSince(now,memory->scoutSeenTick) < (int32_t)AI_IMPROVED_SCOUT_LOST_TICKS) {
    return false; /* another unit scouts */
  }
  if (AiImproved_UnitRetreating(armyRuntime)) {
    return false;
  }
  memory->scoutSlotPlusOne = slotPlusOne;
  memory->scoutSeenTick = now;
  memory->scoutMissingAsset = missing;
  AiImprovedPioneerMemory *explore = AiImproved_PioneerMemory(armyRuntime);
  if (explore != nullptr) {
    explore->exploreDirectionPlusOne = 0;
    explore->exploreCellPlusOne = 0;
    explore->exploreExhausted = 0;
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
  AiImproved_Log("Partei %d: keine %s bekannt, Einheit %d (ARM %u) geht auf Erkundung",factionIndex,
                 missing == ARM_0330_BUILDING_MDL0303 ? "Xenitquelle" : "Tritiumquelle",
                 AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId);
  return true;
}

bool AiImproved_ScoutPurchaseWanted(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || factionIndex < 1 || factionIndex > 7 ||
      AiImproved_MissingSourceAsset(factionIndex) == 0) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (memory->scoutPauseUntilTick != 0 && AiImproved_TicksSince(memory->scoutPauseUntilTick,now) > 0) {
    return false;
  }
  if (memory->scoutProposedTick != 0 &&
      AiImproved_TicksSince(now,memory->scoutProposedTick) < (int32_t)AI_IMPROVED_SCOUT_PROPOSE_TICKS) {
    return false; /* one is on order */
  }
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, entry++) {
    if (AiImproved_IsScoutAsset((uint32_t)entry->armyAssetId)) {
      return false; /* it has one that can go */
    }
  }
  return true;
}

void AiImproved_NoteScoutProposed(FactionRuntimeIndex factionIndex,uint32_t armyAssetId)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  AiImproved_Log("Partei %d: keine %s bekannt und kein Wiesel oder Dingo da, ARM %u zum Erkunden vorgeschlagen",
                 factionIndex,
                 AiImproved_MissingSourceAsset(factionIndex) == ARM_0330_BUILDING_MDL0303 ? "Xenitquelle" : "Tritiumquelle",
                 (unsigned)armyAssetId);
}

void AiImproved_NoteExploreExhausted(FactionRuntimeIndex factionIndex)
{
  if (factionIndex >= 1 && factionIndex <= 7) {
    g_AiImprovedFactionMemory[factionIndex].exploreExhausted = 1;
  }
}

bool AiImproved_ExploreExhausted(FactionRuntimeIndex factionIndex)
{
  return factionIndex >= 1 && factionIndex <= 7 && g_AiImprovedFactionMemory[factionIndex].exploreExhausted != 0;
}

/* Multiplies the score of the candidates this asset or technology id covers. Returns how many were changed. */
static uint32_t AiImproved_ScaleCandidates(uint32_t entityId,bool technology,uint32_t factor)
{
  uint32_t changed = 0;
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
    if ((kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) != technology) continue;
    if ((entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != entityId) continue;
    int32_t score = (int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
    if (score <= 0 || factor == 0 || score > INT32_MAX / (int32_t)(factor * AI_CANDIDATE_SCORE_ONE)) continue;
    entry->weightedScoreAndKind = (uint32_t)(score * (int32_t)factor * AI_CANDIDATE_SCORE_ONE) | kind;
    changed++;
  }
  return changed;
}

/* Raises the score of this asset's candidates to at least newScore. Returns true when one was found. */
static bool AiImproved_RaiseCandidateTo(uint32_t armyAssetId,int32_t newScore)
{
  bool found = false;
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
    if (kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) continue;
    if ((entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != armyAssetId) continue;
    found = true;
    int32_t score = (int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
    if (score >= newScore || newScore > INT32_MAX / AI_CANDIDATE_SCORE_ONE) continue;
    entry->weightedScoreAndKind = (uint32_t)(newScore * AI_CANDIDATE_SCORE_ONE) | kind;
  }
  return found;
}

/* A building of this asset was bought and waits for its place (workspace 04 of the planning faction). */
static uint32_t AiImproved_CountRequestedAssets(PckArmyAssetIdCatalog armyAssetId);
/* The mission lets this building be built (defined with the reserve base below). */
static bool AiImproved_BuildingEnabled(PckArmyAssetIdCatalog armyAssetId);

/* Takes this asset's candidates off the list of the planning round (the last entry moves into the gap; the
   purchase sorts the list anyway). Returns how many were removed. */
static uint32_t AiImproved_RemoveCandidates(uint32_t armyAssetId)
{
  uint32_t removed = 0;
  uint32_t i = 0;
  while (i < g_AiCandidateWorkspaceEntryCount) {
    AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
    uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
    if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
        (entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) == armyAssetId) {
      *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
      g_AiCandidateWorkspaceEntryCount--;
      removed++;
      continue;
    }
    i++;
  }
  return removed;
}

void AiImproved_BalanceResourceCandidates(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || g_AiKnowledgeData == nullptr) {
    return;
  }
  AiImproved_AskAlliesForTritium(factionIndex);
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY) {
    /* bought towers and walls that find no place do not fill the eight places of the queue */
    uint32_t waitingTowers = 0;
    for (uint32_t i = 0; i < g_AiWorkspace04Count; i++) {
      const uint32_t id = (uint32_t)g_AiWorkspace04RequestedAssets[i].armyAssetId;
      if (id >= 340 && id <= 382) waitingTowers++;
    }
    if (waitingTowers >= 3) {
      for (uint32_t id = 340; id <= 382; id++) AiImproved_RemoveCandidates(id);
    }
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const int32_t mineWeight = (int32_t)g_AiKnowledgeData->parameters.specialSite14aBaseWeight;
  const int mines = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303);
  const int pumps = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302);
  /* v18n turmlimit: a tower that waits for Energy counts as a shortage when the power plants are what is missing
     (their capacity, not the Tritium income, is the smaller of the two) */
  const bool towerWaits = AiImproved_Module(AI_MODULE_TOWER_LIMIT) && AiImproved_TowerWaitsForEnergy(factionIndex);
  const int32_t tritiumIncome = (int32_t)(record->baselineEnergySupplyQ4 >> 4) + record->tritiumExtractionRateQ4PerTick;
  const int32_t plantCapacity = (int32_t)(record->energyGenerationCapacityQ4 >> 4);
  const bool energyShort = AiImproved_EnergyShort(factionIndex) ||
                           (towerWaits && plantCapacity <= tritiumIncome);
  /* v17i: Energy is short although the power plants could carry the whole demand: the Tritium is used up, the
     plants stand still. Another plant changes nothing then (game of 18.11.2026, Kometenhagel faction 2: one pump,
     Tritium at 0 for an hour, 39 power plants for a demand of 127 out of 1990); only Tritium helps. */
  const uint32_t wholeDemand = record->suppliedEnergyDemandQ4 + record->unpoweredEnergyDemandQ4;
  const bool tritiumStarved = energyShort && (int32_t)record->tritiumCurrentQ4 < AI_IMPROVED_TRITIUM_STARVED_Q4 &&
                              record->energyGenerationCapacityQ4 >= wholeDemand &&
                              AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305) != 0;
  if (tritiumStarved) {
    const bool removed = AiImproved_RemoveCandidates(ARM_0310_BUILDING_MDL0305) != 0;
    /* the pump instead, ahead of the list, when one is proposed */
    if (AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0332_BUILDING_MDL0302)) {
      AiImproved_RaiseCandidateTo(ARM_0332_BUILDING_MDL0302,mineWeight);
    }
    if (factionMemory->tritiumStarvedLogged == 0) {
      factionMemory->tritiumStarvedLogged = 1;
      AiImproved_Log("Partei %d: Energie knapp, weil das Tritium fehlt (Lager %d, Pumpen %d, Kraftwerke koennten %u "
                     "von %u liefern), kein weiteres Kraftwerk%s",factionIndex,(int32_t)record->tritiumCurrentQ4 / 16,
                     pumps,record->energyGenerationCapacityQ4 / 16,wholeDemand / 16,
                     removed ? ", Vorschlag gestrichen" : "");
    }
  }
  else {
    factionMemory->tritiumStarvedLogged = 0;
  }
  /* v18n pumpe_zuerst: Energy short for want of Tritium (the power plants stand still, or a tower waits and the
     Tritium income is smaller than the power plants could burn): the pump improvements 1 and 2 come first, as long
     as a pump stands */
  if (AiImproved_Module(AI_MODULE_PUMP_FIRST) && pumps != 0 &&
      (tritiumStarved || (towerWaits && tritiumIncome < plantCapacity)) &&
      Technology_IsUnlockedForFaction(TEC_214_IMPROVE_TRITIUM_PUMP_2,factionIndex) /* true while still locked */) {
    const uint32_t now = AiImproved_GameTicks();
    factionMemory->pumpFirstTick = now == 0 ? 1 : now;
    if (factionMemory->pumpFirstLogged == 0) {
      factionMemory->pumpFirstLogged = 1;
      AiImproved_Log("Partei %d: zu wenig Tritium fuer die Energie, Pumpe verbessern zuerst (Foerderung %d, "
                     "Kraftwerke %d)",factionIndex,record->tritiumExtractionRateQ4PerTick,plantCapacity);
    }
  }
  else if (factionMemory->pumpFirstTick != 0 &&
           AiImproved_TicksSince(AiImproved_GameTicks(),factionMemory->pumpFirstTick) >=
           (int32_t)(2 * 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    factionMemory->pumpFirstTick = 0;
    factionMemory->pumpFirstLogged = 0;
  }

  /* 0. power plants by demand: the original proposes one whenever the Tritium income would feed more generation
     (baseline 40 plus the extraction rate above the capacity), whatever the faction needs. With two pumps that
     made seven power plants for a demand of 118 out of 390 (test of 09.11.2026), four of them 2800 Xenite for
     nothing. With two standing and the capacity a full AI_IMPROVED_POWER_RESERVE_Q4 above the whole demand, the
     candidate is taken off the list; as soon as the demand catches up it is back, and rule 1 puts it first when
     Energy runs short. */
  {
    const uint32_t demand = record->suppliedEnergyDemandQ4 + record->unpoweredEnergyDemandQ4;
    if (!energyShort && AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305) >= 2 &&
        record->energyGenerationCapacityQ4 >= demand + AI_IMPROVED_POWER_RESERVE_Q4) {
      if (AiImproved_RemoveCandidates(ARM_0310_BUILDING_MDL0305) != 0 && factionMemory->powerBrakeLogged == 0) {
        factionMemory->powerBrakeLogged = 1;
        AiImproved_Log("Partei %d: genug Energie (%u von %u gebraucht), kein weiteres Kraftwerk",factionIndex,
                       demand / 16,record->energyGenerationCapacityQ4 / 16);
      }
    }
    else {
      factionMemory->powerBrakeLogged = 0;
    }
  }

  /* 1. a power plant also without a pump, as soon as the faction has Tritium to burn or a pump of its own */
  /* (the stock is a signed amount: the burn of a multi-tick step can take it a little below zero) */
  if (energyShort && !tritiumStarved && (pumps != 0 || AiImproved_TritiumToBurn(factionIndex)) &&
      AiImproved_BuildingEnabled(ARM_0310_BUILDING_MDL0305) &&
      !AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0310_BUILDING_MDL0305) &&
      AiImproved_CountRequestedAssets(ARM_0310_BUILDING_MDL0305) == 0) {
    /* at the mine's weight, and ahead of everything on the list: a factory bought first would only stand switched
       off beside the others (run of 10.11.2026: the heavy factory, at three times the factory weight, went up a
       minute and a half before the first power plant) */
    int32_t plantScore = mineWeight;
    const AiCandidateWorkspaceEntry *listed = g_AiWorkspace13Candidates;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, listed++) {
      const int32_t listedScore = (int32_t)listed->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
      if (listedScore >= plantScore && listedScore < INT32_MAX / AI_CANDIDATE_SCORE_ONE - 1) {
        plantScore = listedScore + 1;
      }
    }
    if (!AiImproved_RaiseCandidateTo(ARM_0310_BUILDING_MDL0305,plantScore)) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0310_BUILDING_MDL0305,(uint32_t)plantScore,1);
    }
    if (factionMemory->powerWithoutPumpLogged == 0) {
      factionMemory->powerWithoutPumpLogged = 1;
      AiImproved_Log("Partei %d: zu wenig Energie, Kraftwerk vorgezogen (Tritium im Lager %d, Pumpen %d)",
                     factionIndex,(int32_t)record->tritiumCurrentQ4 / 16,pumps);
    }
  }
  else if (!energyShort || tritiumStarved) {
    factionMemory->powerWithoutPumpLogged = 0;
  }
  /* levels 5 to 8: while Energy is short the money goes to the power plant, not into research (Mittelpunkt, faction 4: the
     light factory stood without Energy for three minutes beside two researches) */
  if (energyShort && !tritiumStarved && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY &&
      record->primaryAnchorCooldown == 0) {
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
      AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
      if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
          (entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != (uint32_t)TEC_011_PIONEER_VEHICLE) {
        *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
        g_AiCandidateWorkspaceEntryCount--;
        continue;
      }
      i++;
    }
  }

  /* 2. with a mine standing and no pump, the pump goes before a second mine */
  if (mines != 0 && pumps == 0 && !AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0332_BUILDING_MDL0302)) {
    /* Note (v17f): this compares a weight with list scores five times as large (AiImproved_ScoreOfWeight), so it
       raises nothing and only logs. Raised in list scores (6 x the mine weight) the pump bought at 2:33 waited for a
       deposit outside the zone, the first power plant came three minutes later, on the place of the second one,
       and faction 4 of Massiver Angriff kept one power plant for the whole game (runs a_quellen, d_quellen). Left as
       it was tested. */
    if (AiImproved_RaiseCandidateTo(ARM_0332_BUILDING_MDL0302,mineWeight + 1)) {
      if (factionMemory->pumpPriorityLogged == 0) {
        factionMemory->pumpPriorityLogged = 1;
        AiImproved_Log("Partei %d: Xenitmine steht, Tritiumpumpe hat jetzt Vorrang",factionIndex);
      }
    }
    else if (factionMemory->pumpPriorityLogged == 0) {
      /* no candidate at all: the deposit lies outside the building zone, so the pioneer and the storage bridge
         have to reach it first (AiImproved_NeedsTritiumSource steers both there) */
      factionMemory->pumpPriorityLogged = 1;
      AiImproved_Log("Partei %d: Tritiumpumpe faellig, aber keine Quelle in der Bauzone (%s bekannt), "
                     "Pionier und Bruecke steuern Tritium an",factionIndex,
                     AiImproved_KnowsTritiumSite() ? "Quelle" : "keine Quelle");
    }
  }
  else if (pumps != 0) {
    factionMemory->pumpPriorityLogged = 0;
  }

  /* 3. a full Xenite store and too little Energy: power plant and pump before research and army */
  if (energyShort && record->xeniteStorageLimitQ4 != 0 &&
      record->xeniteCurrentQ4 >= record->xeniteStorageLimitQ4 - record->xeniteStorageLimitQ4 / 10) {
    AiImproved_ScaleCandidates(ARM_0310_BUILDING_MDL0305,false,4);
    AiImproved_ScaleCandidates(ARM_0332_BUILDING_MDL0302,false,4);
  }

  /* 4. no Tritium deposit in sight: a second pioneer vehicle searches (it explores and carries its own building
     area), so the one at the Xenite deposit can stay where it is */
  /* v17: the search is the scout's (a Wiesel or Dingo, AiImproved_ScoutClaim; the purchase proposes one when the
     faction has none, AiArmyCandidate_AddScoutAsset). A second pioneer is only pulled forward while the faction has
     no unit that could scout and its one pioneer is gone: the original proposes a pioneer only to a faction that
     has none, so this boost never bought the second one it was written for (the user's Deja Vu game of
     11.11.2026: "Pionier zur Suche vorgezogen" and no pioneer for the rest of the game). */
  if (AiImproved_NeedsTritiumSource(factionIndex) && !AiImproved_KnowsTritiumSite() &&
      !AiImproved_FactionHasScout(factionIndex) && AiImproved_CountOwnUnitsOfAsset(ARM_0050_UNIT_MDL0103) == 0) {
    uint32_t boosted = AiImproved_ScaleCandidates(ARM_0050_UNIT_MDL0103,false,3);
    boosted += AiImproved_ScaleCandidates(TEC_011_PIONEER_VEHICLE,true,3);
    if (boosted != 0 && factionMemory->tritiumSearchLogged == 0) {
      factionMemory->tritiumSearchLogged = 1;
      AiImproved_Log("Partei %d: keine Tritiumquelle bekannt, Pionier vorgezogen",factionIndex);
    }
  }
  else if (pumps != 0 || AiImproved_KnowsTritiumSite()) {
    factionMemory->tritiumSearchLogged = 0;
  }

  /* 5. nothing that needs Energy while there is none to be had: while a mine stands and the faction has neither
     pump nor Tritium, the headquarters' 40 Energy are all it gets - enough for itself, the mine and the light
     factory, as long as nothing else draws on them. A research adds its load to its building for as long as it
     runs, and in the level-7 runs of 10.11.2026 that alone kept the light factory switched off ("ohne Strom:
     ARM 301 (15)") - the factory that has to build the pioneer vehicle, the way to the Tritium. So in this state
       - no research except the pioneer vehicle,
       - no towers while nobody attacks (a tower without Energy does not fire),
       - and, unless the storage is nearly full anyway, no heavy factory, airport, harbour or laboratory: they
         would stand switched off, and their Xenit is what the way to the Tritium needs (heavy factory and airport
         bought in minute 3 and 4, placed in minute 17).
     Units from the light factory, storage buildings and the pioneer are bought as before. */
  if (mines != 0 && !AiImproved_EnergyPossible(factionIndex)) {
    uint32_t held = 0;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
      AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
      if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
          (entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != (uint32_t)TEC_011_PIONEER_VEHICLE) {
        *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
        g_AiCandidateWorkspaceEntryCount--;
        held++;
        continue;
      }
      i++;
    }
    if (record->primaryAnchorCooldown == 0) {
      for (uint32_t id = ARM_0340_BUILDING_MDL0314; id < ARM_0380_BUILDING_MDL0329; id++) {
        held += AiImproved_RemoveCandidates(id);
      }
    }
    if (record->xeniteStorageLimitQ4 == 0 ||
        record->xeniteCurrentQ4 < record->xeniteStorageLimitQ4 - record->xeniteStorageLimitQ4 / 10) {
      for (uint32_t id = ARM_0302_BUILDING_MDL0300; id <= ARM_0306_BUILDING_MDL0310; id++) {
        held += AiImproved_RemoveCandidates(id);
      }
      for (uint32_t id = ARM_0320_BUILDING_MDL0311; id <= ARM_0323_BUILDING_MDL0328; id++) { /* the laboratories */
        held += AiImproved_RemoveCandidates(id);
      }
    }
    if (held != 0 && factionMemory->expansionHeldLogged == 0) {
      factionMemory->expansionHeldLogged = 1;
      AiImproved_Log("Partei %d: keine Tritiumpumpe und kein Tritium zum Verbrennen (nur 40 Energie): Forschung, "
                     "Tuerme, Fabriken, Flughafen und Labore warten",factionIndex);
    }
  }
  else {
    factionMemory->expansionHeldLogged = 0;
  }

  const bool storageNearlyFull = record->xeniteStorageLimitQ4 != 0 &&
      record->xeniteCurrentQ4 >= record->xeniteStorageLimitQ4 - record->xeniteStorageLimitQ4 / 10;
  const uint32_t now = AiImproved_GameTicks();

  /* 6. (v17) the light factory first. It builds the units, the pioneer and the scout; the original proposes it only
     once a Xenite mine stands and while its Energy sum (the headquarters' 40 plus the Tritium income) has 15 to
     spare. Without a pump that sum was used up by research, a laboratory and towers before the factory's turn came:
     the player's faction of Deja Vu had none for the whole game under 16b (30 researches, three towers, no unit
     from minute 15), and in the first mission of the main campaign, which has no deposits at all, the AI bought
     nothing with 4000 Xenit. While the faction has a headquarters and no light factory
       - the factory goes to the top of the list, behind only the way to a resource (mine, pump, storage chain,
         pioneer), whatever the Energy sum says,
       - research (except the pioneer vehicle), laboratories, the other factories and, while nobody attacks, towers
         wait.
     A factory that finds no place for five minutes holds nothing up any more. */
  const bool lightFactoryMissing = AiImproved_BuildingEnabled(ARM_0301_BUILDING_MDL0318) &&
      AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0301_BUILDING_MDL0318) == 0 &&
      AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0300_BUILDING_MDL0301) != 0;
  if (lightFactoryMissing) {
    const bool onItsWay = AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0301_BUILDING_MDL0318) ||
                          AiImproved_CountRequestedAssets(ARM_0301_BUILDING_MDL0318) != 0;
    bool holds = true;
    if (onItsWay) {
      if (factionMemory->lightFactoryWaitSince == 0) {
        factionMemory->lightFactoryWaitSince = now == 0 ? 1 : now;
      }
      holds = AiImproved_TicksSince(now,factionMemory->lightFactoryWaitSince) <
              (int32_t)(5 * 60 * AI_IMPROVED_TICKS_PER_SECOND);
    }
    else {
      factionMemory->lightFactoryWaitSince = 0;
      int32_t factoryScore = mineWeight;
      const AiCandidateWorkspaceEntry *listed = g_AiWorkspace13Candidates;
      for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, listed++) {
        const uint32_t kind = listed->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
        const uint32_t id = listed->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
        /* level 10 needs no income first: the factory goes ahead of the chain as well */
        const bool wayToResource = !AiImproved_EndlessResources(factionIndex) && ((kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ? (id == TEC_011_PIONEER_VEHICLE) :
            (id == ARM_0330_BUILDING_MDL0303 || id == ARM_0332_BUILDING_MDL0302 || id == ARM_0333_BUILDING_MDL0307 ||
             id == ARM_0050_UNIT_MDL0103 || id == ARM_0301_BUILDING_MDL0318));
        const int32_t listedScore = (int32_t)listed->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
        if (!wayToResource && listedScore >= factoryScore && listedScore < INT32_MAX / AI_CANDIDATE_SCORE_ONE - 1) {
          factoryScore = listedScore + 1;
        }
      }
      if (!AiImproved_RaiseCandidateTo(ARM_0301_BUILDING_MDL0318,factoryScore)) {
        AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0301_BUILDING_MDL0318,(uint32_t)factoryScore,1);
      }
      /* levels 5 to 9: with the research given the list is full of dear buildings from the first round on, which
         lifted the factory above the mine; it then took the money or even the mine's place, and two of four factions
         had no mine after ten minutes (Mittelpunkt, run of 29.12.2026). The first mine stays first, as in Hell. */
      if (mines == 0 && AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY && !AiImproved_EndlessResources(factionIndex) &&
          factoryScore < INT32_MAX / AI_CANDIDATE_SCORE_ONE - 2) {
        for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++) { /* its entry may already stand higher */
          const AiCandidateWorkspaceEntry &own = g_AiWorkspace13Candidates[i];
          const int32_t ownScore = (int32_t)own.weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
          if ((own.weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
              (own.entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) == (uint32_t)ARM_0301_BUILDING_MDL0318 &&
              ownScore > factoryScore && ownScore < INT32_MAX / AI_CANDIDATE_SCORE_ONE - 2) {
            factoryScore = ownScore;
          }
        }
        /* the pump too: a mine that is paid but finds its deposit taken gets a new place through the sight of a pump
           (Mittelpunkt, faction 2) */
        AiImproved_RaiseCandidateTo(ARM_0332_BUILDING_MDL0302,factoryScore + 1);
        AiImproved_RaiseCandidateTo(ARM_0330_BUILDING_MDL0303,factoryScore + 2);
      }
    }
    if (holds) {
      uint32_t held = 0;
      for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
        AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
        if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
            (entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != (uint32_t)TEC_011_PIONEER_VEHICLE) {
          *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
          g_AiCandidateWorkspaceEntryCount--;
          held++;
          continue;
        }
        i++;
      }
      if (record->primaryAnchorCooldown == 0) {
        for (uint32_t id = ARM_0340_BUILDING_MDL0314; id < ARM_0380_BUILDING_MDL0329; id++) {
          held += AiImproved_RemoveCandidates(id);
        }
      }
      for (uint32_t id = ARM_0302_BUILDING_MDL0300; id <= ARM_0306_BUILDING_MDL0310; id++) {
        held += AiImproved_RemoveCandidates(id);
      }
      for (uint32_t id = ARM_0320_BUILDING_MDL0311; id <= ARM_0323_BUILDING_MDL0328; id++) {
        held += AiImproved_RemoveCandidates(id);
      }
      (void)held;
    }
    if (factionMemory->lightFactoryFirstLogged == 0) {
      factionMemory->lightFactoryFirstLogged = 1;
      AiImproved_Log("Partei %d: keine leichte Fabrik, sie kommt vor Forschung, Laboren, Tuermen und den anderen "
                     "Fabriken",factionIndex);
    }
  }
  else {
    factionMemory->lightFactoryFirstLogged = 0;
    factionMemory->lightFactoryWaitSince = 0;
  }

  /* 7. (v17) no Xenite mine: the money is kept for the way to one. A faction that founded its base away from
     Xenite spent what it had on a power plant and a silo and was then 150 Xenit short of the 200 for the storage
     building toward its deposit, with no income to ever make them up (Zeitbombe faction 1, Kreuzgang faction 1 and
     Paradis faction 1 in the runs of 11. and 14.11.2026: 0 to 50 Xenit until the end). Without a mine the faction
     therefore buys no power plant (unless Energy is short), no silo, no tank other than the chain's, no
     laboratory, no factory other than the light one, no research except the pioneer vehicle and, while nobody
     attacks, no towers. The mine, the chain, the pioneer, the scout, the light factory and units are bought as
     before. With the storage nearly full there is money for everything and nothing is held. */
  if (mines == 0 && AiImproved_BuildingEnabled(ARM_0330_BUILDING_MDL0303) && !storageNearlyFull &&
      AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0300_BUILDING_MDL0301) != 0) {
    uint32_t held = 0;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
      AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
      if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
          (entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) != (uint32_t)TEC_011_PIONEER_VEHICLE) {
        *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
        g_AiCandidateWorkspaceEntryCount--;
        held++;
        continue;
      }
      i++;
    }
    if (!energyShort) {
      held += AiImproved_RemoveCandidates(ARM_0310_BUILDING_MDL0305);
    }
    held += AiImproved_RemoveCandidates(ARM_0331_BUILDING_MDL0308);
    if (factionMemory->bridgeValid == 0) {
      held += AiImproved_RemoveCandidates(ARM_0333_BUILDING_MDL0307);
    }
    if (record->primaryAnchorCooldown == 0) {
      for (uint32_t id = ARM_0340_BUILDING_MDL0314; id < ARM_0380_BUILDING_MDL0329; id++) {
        held += AiImproved_RemoveCandidates(id);
      }
    }
    for (uint32_t id = ARM_0302_BUILDING_MDL0300; id <= ARM_0306_BUILDING_MDL0310; id++) {
      held += AiImproved_RemoveCandidates(id);
    }
    for (uint32_t id = ARM_0320_BUILDING_MDL0311; id <= ARM_0323_BUILDING_MDL0328; id++) {
      held += AiImproved_RemoveCandidates(id);
    }
    /* 8. (v17) ... and what is bought leaves the price of the mine and of one storage building toward it in the
       store. Massiver Angriff faction 5 (run of 14.11.2026) began with 1750 Xenit, bought the light factory (750),
       the tank toward its Tritium (200) and the pump (600) and stood with 200 Xenit and no mine for the rest of
       the game - the user had seen the same on 12.11. ("faehrt zur Tritiumquelle, aber baut kein Xenit"). The pump
       gives no money, the mine does: until the mine stands only the mine, the storage chain and the pioneer may take
       the last 800 Xenit (and the one scout AiArmyCandidate_AddScoutAsset puts on the list after this). Every Wiesel
       and Dingo used to be let through as a scout: in "Flucht nach vorn" with Ares played by the computer (game of
       27.12.2026) the base army of Dingos took the store down to 90 Xenit and the pioneer waited at the deposit for
       a mine nobody could pay. The units let through in one round share what is above the reserve. Once everything in
       reach is seen and still no Xenite is known, there is nothing to save for and the rule rests (the first mission
       of the main campaign has no deposits at all). */
    const bool xeniteInSight = AiImproved_KnowsSiteFor(ARM_0330_BUILDING_MDL0303) || factionMemory->bridgeValid != 0 ||
                               !AiImproved_ExploreExhausted(factionIndex);
    if (xeniteInSight) {
      AiCandidateWorkspaceEntry probe;
      probe.weightedScoreAndKind = 1;
      probe.entityIdAndMultiplicity = (uint32_t)ARM_0330_BUILDING_MDL0303;
      /* levels 5 to 9: a mine already paid that waits for its place needs no second price */
      const bool minePaid = AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY &&
                            AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0330_BUILDING_MDL0303);
      uint32_t reserve = minePaid ? 0 : (uint32_t)AiCandidateWorkspace_GetEntryXeniteCost(&probe);
      probe.entityIdAndMultiplicity = (uint32_t)ARM_0333_BUILDING_MDL0307;
      reserve += (uint32_t)AiCandidateWorkspace_GetEntryXeniteCost(&probe);
      uint64_t store = (uint64_t)record->xeniteCurrentQ4;
      uint32_t kept = 0;
      for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
        AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
        const uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
        const bool technology = (entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) ==
                                (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY;
        const bool wayToMine = technology ? (id == (uint32_t)TEC_011_PIONEER_VEHICLE) :
            (id == (uint32_t)ARM_0330_BUILDING_MDL0303 || id == (uint32_t)ARM_0333_BUILDING_MDL0307 ||
             id == (uint32_t)ARM_0050_UNIT_MDL0103);
        const uint64_t cost = (uint64_t)(uint32_t)AiCandidateWorkspace_GetEntryXeniteCost(entry);
        if (!wayToMine && store < cost + reserve) {
          *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
          g_AiCandidateWorkspaceEntryCount--;
          kept++;
          continue;
        }
        if (!wayToMine && !technology && id < (uint32_t)ARM_0300_BUILDING_MDL0301) {
          store -= cost;
        }
        i++;
      }
      if (kept != 0 && factionMemory->noMineReserveLogged == 0) {
        factionMemory->noMineReserveLogged = 1;
        AiImproved_Log("Partei %d: keine Xenitmine, %u Xenit bleiben fuer Mine und Lager zurueckgelegt (%u Vorhaben "
                       "warten)",factionIndex,reserve / 16,kept);
      }
    }
    if (held != 0 && factionMemory->noMineHoldLogged == 0) {
      factionMemory->noMineHoldLogged = 1;
      AiImproved_Log("Partei %d: keine Xenitmine, das Geld bleibt fuer den Weg dorthin: Kraftwerk, Silo, Labore, "
                     "Forschung und Tuerme warten",factionIndex);
    }
  }
  else if (mines != 0) {
    factionMemory->noMineHoldLogged = 0;
  }
}

/* The first two mines and pumps that find ground now go before everything else once the light factory stands (a first
   power plant still before them). On Massiver Angriff, level 5, the pioneers of factions 3 and 5 stood three minutes at
   their Tritium: the heavy factory (1500 Xenite) was first on every list and the pump came after five to six minutes
   (Jan, 29.12.2026: "ewig lange dauert bis gar nicht weitere Quellen erschliesst"). */
void AiImproved_ExtractorsFirst(FactionRuntimeIndex factionIndex,WorldRuntimeContext *worldRuntime)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_LEVEL_EARLY_DEPOSITS || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex) || AiImproved_EndlessResources(factionIndex) ||
      AiImproved_DefenceMode(factionIndex) ||
      AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0301_BUILDING_MDL0318) == 0) {
    return;
  }
  const int mines = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303);
  const int pumps = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302);
  PckArmyAssetIdCatalog order[2] = {ARM_0330_BUILDING_MDL0303,ARM_0332_BUILDING_MDL0302};
  if (pumps < mines) std::swap(order[0],order[1]);
  for (PckArmyAssetIdCatalog asset : order) {
    if ((asset == ARM_0330_BUILDING_MDL0303 ? mines : pumps) >= 2 || AiPrimaryWorkspace_HasUnassignedEntryById(asset) ||
        AiImproved_CountRequestedAssets(asset) != 0 || !AiImproved_BuildingEnabled(asset)) continue;
    if (!AiConstructionPlanner_ExtractorFitsNextToPioneer(asset,factionIndex,worldRuntime) &&
        !AiConstructionPlanner_ExtractorFitsInZone(asset,factionIndex,worldRuntime)) continue;
    int32_t highest = 0;
    const AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
      highest = std::max(highest,(int32_t)entry->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE);
    }
    if (highest >= INT32_MAX / AI_CANDIDATE_SCORE_ONE - 3) return;
    if (!AiImproved_RaiseCandidateTo((uint32_t)asset,highest + 1)) continue;
    if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305) == 0) {
      AiImproved_RaiseCandidateTo((uint32_t)ARM_0310_BUILDING_MDL0305,highest + 2);
    }
    return; /* one at a time */
  }
}

/* ---- v17q: Energy (ki.ini module "energie", the user's wish of 23.11.2026) ----
   "auf ihre Energie achten ... wenn die Energie nicht reicht, muss sie nicht unbedingt alle Fabriken bauen. Und wenn
   die Forschungslabore nicht mehr erforderlich werden, abreissen um Energie zu gewinnen." In the test of 17p
   (Massiver Angriff, level 4) faction 2 had too little Energy in 15 of 22 status lines: three power plants for 70
   minutes, a fourth bought and without a place in its land, and laboratories and the AR-R silo switched off.
   So, while Energy cannot grow - no power plant can come: not enabled, no Tritium to burn, the Tritium used up, or
   a bought one has waited three minutes for its place - the faction proposes no factory, laboratory or airport
   whose load does not fit into the Energy left over (pending consumers counted). And while Energy is short and
   cannot grow, a laboratory with nothing left to research is pulled down, one every two minutes; such a
   laboratory is never proposed again. */
static constexpr uint32_t AI_IMPROVED_POWER_PLANT_STUCK_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_LAB_DEMOLISH_PAUSE_TICKS = 2 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

static bool AiImproved_IsEnergyConsumerBuilding(uint32_t id)
{
  return (id >= (uint32_t)ARM_0301_BUILDING_MDL0318 && id <= (uint32_t)ARM_0306_BUILDING_MDL0310) ||
         (id >= (uint32_t)ARM_0320_BUILDING_MDL0311 && id <= (uint32_t)ARM_0323_BUILDING_MDL0328);
}

static bool AiImproved_IsLaboratory(uint32_t id)
{
  return id >= (uint32_t)ARM_0320_BUILDING_MDL0311 && id <= (uint32_t)ARM_0323_BUILDING_MDL0328;
}

/* The asset's whole Energy demand (Q4, the sum over its model tree); 0 for an unknown id. */
static uint32_t AiImproved_AssetEnergyLoadQ4(uint32_t armyAssetId)
{
  ArmyAssetRecordPrefix *asset;
  if (ArmyAssetRegistry_FindById((PckArmyAssetIdCatalog)armyAssetId,&asset) != 0) {
    return 0;
  }
  return reinterpret_cast<ArmyAssetRecord *>(asset)->energyLoadQ4;
}

/* The model definition of the asset's root node (as the construction planner takes it). */
static const ModelDefinition *AiImproved_AssetRootDefinition(uint32_t armyAssetId)
{
  ArmyAssetRecordPrefix *asset;
  if (ArmyAssetRegistry_FindById((PckArmyAssetIdCatalog)armyAssetId,&asset) != 0 || asset->rootNodeOffsetOrPointer == 0) {
    return nullptr;
  }
  return reinterpret_cast<const ModelDefinition *>(ModelDefinitionRegistry_FindById(
       Thandor_U32ToPointer<AiLinkedDefinitionListView>(asset->rootNodeOffsetOrPointer)->definitionIds[0])); /* 32-bit format field */
}

/* Everything this building offers for research the faction has already (a definition without technologies counts
   as not finished: it is no laboratory). */
static bool AiImproved_ResearchFinished(const ModelDefinition *definition,FactionRuntimeIndex factionIndex)
{
  if (definition == nullptr) {
    return false;
  }
  const uint32_t *masks = g_GameFactionRuntimeImage.records[factionIndex].technologyMasks256Bits;
  bool any = false;
  for (int slot = 1; slot <= 28; slot++) {
    const uint32_t technology = definition->researchTechnologyIds[slot];
    if (technology == 0 || technology >= 256) {
      continue;
    }
    any = true;
    if ((masks[technology >> 5] & (1u << (technology & 31))) == 0) {
      return false;
    }
  }
  return any;
}

/* Demolish one completely researched laboratory (never while researching) to free Energy & building space.
   From level 2 on this runs even without an Energy shortage (including starting laboratories on levels 9 & 10). */
static void AiImproved_DemolishFinishedLabIfReady(FactionRuntimeIndex factionIndex, bool energyShort)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < 2 || !AiImproved_Module(AI_MODULE_ENERGY) ||
      factionIndex < 1 || factionIndex > 7 || !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const uint32_t pauseTicks = (energyShort || AiImproved_EndlessEnergy(factionIndex)) ?
      (30u * AI_IMPROVED_TICKS_PER_SECOND) : (60u * AI_IMPROVED_TICKS_PER_SECOND);
  if (memory->laboratoryDemolishedTick != 0 &&
      AiImproved_TicksSince(now,memory->laboratoryDemolishedTick) < (int32_t)pauseTicks) {
    return;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const uint32_t demand = record->suppliedEnergyDemandQ4 + record->unpoweredEnergyDemandQ4;
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr || !AiImproved_IsLaboratory((uint32_t)entry->armyAssetId) ||
        Any(structure->classState.stateFlags & (ARMY_MODEL_STATE_DISMANTLING | ARMY_MODEL_STATE_DISMANTLED |
                                                ARMY_RUNTIME_FLAG_DESTROYED | ENTITY_RUNTIME_FLAG_RESEARCH_RUNNING |
                                                ENTITY_RUNTIME_FLAG_RESEARCH_ASSIGNED)) ||
        !AiImproved_ResearchFinished(structure->definitionOrSavedId.runtimeDefinition,factionIndex)) {
      continue;
    }
    structure->classState.stateFlags = structure->classState.stateFlags | ARMY_MODEL_STATE_DISMANTLING;
    memory->laboratoryDemolishedTick = now == 0 ? 1 : now;
    const ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    AiImproved_Log("Partei %d: %sLabor ARM %u bei %d/%d ist fertig erforscht und wird abgerissen (spart %u MW)",
                   factionIndex, energyShort ? "zu wenig Energie, " : "Bauplatz/Strom sparen: ",
                   (unsigned)entry->armyAssetId,(int)(node->worldTransform.translation.x / Q12_ONE),
                   (int)(node->worldTransform.translation.y / Q12_ONE),
                   AiImproved_AssetEnergyLoadQ4((uint32_t)entry->armyAssetId) / 16);
    (void)demand;
    return;
  }
}

void AiImproved_BalanceEnergy(FactionRuntimeIndex factionIndex)
{
  /* level 9 & 10: Energy never runs out and nothing is left to research, so neither power plants nor labs;
     still demolish finished starting laboratories to free building space. */
  if (AiImproved_EndlessEnergy(factionIndex)) {
    AiImproved_RemoveCandidates(ARM_0310_BUILDING_MDL0305);
    for (uint32_t id = ARM_0320_BUILDING_MDL0311; id <= ARM_0323_BUILDING_MDL0328; id++) {
      if (AiImproved_ResearchFinished(AiImproved_AssetRootDefinition(id),factionIndex)) {
        AiImproved_RemoveCandidates((PckArmyAssetIdCatalog)id);
      }
    }
    AiImproved_DemolishFinishedLabIfReady(factionIndex, false);
    return;
  }
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_ENERGY) || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const uint32_t now = AiImproved_GameTicks();

  /* a laboratory with nothing left to research is never proposed again */
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
    AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
    const uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
    if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
        AiImproved_IsLaboratory(id) && AiImproved_ResearchFinished(AiImproved_AssetRootDefinition(id),factionIndex)) {
      *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
      g_AiCandidateWorkspaceEntryCount--;
      continue;
    }
    i++;
  }
  /* From level 2 on, demolish completely researched laboratories even without Energy shortage. */
  AiImproved_DemolishFinishedLabIfReady(factionIndex, record->unpoweredEnergyDemandQ4 != 0);

  /* can Energy grow? */
  if (AiImproved_CountRequestedAssets(ARM_0310_BUILDING_MDL0305) != 0) {
    if (memory->powerPlantWaitTick == 0) {
      memory->powerPlantWaitTick = now == 0 ? 1 : now;
    }
  }
  else {
    memory->powerPlantWaitTick = 0;
  }
  const uint32_t demand = record->suppliedEnergyDemandQ4 + record->unpoweredEnergyDemandQ4;
  const bool tritiumStarved = record->unpoweredEnergyDemandQ4 != 0 &&
                              (int32_t)record->tritiumCurrentQ4 < AI_IMPROVED_TRITIUM_STARVED_Q4 &&
                              record->energyGenerationCapacityQ4 >= demand;
  const int pumps = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302);
  const char *why = nullptr;
  if (!AiImproved_BuildingEnabled(ARM_0310_BUILDING_MDL0305)) {
    why = "Kraftwerk in dieser Mission nicht erlaubt";
  }
  else if (pumps == 0 && !AiImproved_TritiumToBurn(factionIndex)) {
    why = "keine Pumpe und kein Tritium";
  }
  else if (tritiumStarved) {
    why = "das Tritium ist verbraucht";
  }
  else if (memory->powerPlantWaitTick != 0 &&
           AiImproved_TicksSince(now,memory->powerPlantWaitTick) >= (int32_t)AI_IMPROVED_POWER_PLANT_STUCK_TICKS) {
    why = "das gekaufte Kraftwerk findet seit 3 Minuten keinen Platz";
  }
  if (why == nullptr) {
    memory->energyHeldLogged = 0;
    return;
  }

  /* 1. what the faction proposes must fit into the Energy left over */
  uint32_t pendingQ4 = 0;
  AiRuntimeWorkspaceEntry *request = g_AiWorkspace04RequestedAssets;
  for (uint32_t i = 0; i < g_AiWorkspace04Count; i++, request++) {
    if (AiImproved_IsEnergyConsumerBuilding((uint32_t)request->armyAssetId)) {
      pendingQ4 += AiImproved_AssetEnergyLoadQ4((uint32_t)request->armyAssetId);
    }
  }
  const int64_t spareQ4 = (int64_t)record->energyGenerationCapacityQ4 - (int64_t)demand - (int64_t)pendingQ4;
  uint32_t held = 0;
  uint32_t heldId = 0;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount;) {
    AiCandidateWorkspaceEntry *entry = &g_AiWorkspace13Candidates[i];
    const uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
    if ((entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY &&
        AiImproved_IsEnergyConsumerBuilding(id)) {
      const uint32_t needQ4 = AiImproved_AssetEnergyLoadQ4(id);
      if (needQ4 != 0 && spareQ4 < (int64_t)needQ4) {
        *entry = g_AiWorkspace13Candidates[g_AiCandidateWorkspaceEntryCount - 1];
        g_AiCandidateWorkspaceEntryCount--;
        held++;
        heldId = id;
        continue;
      }
    }
    i++;
  }
  if (held != 0 && memory->energyHeldLogged == 0) {
    memory->energyHeldLogged = 1;
    AiImproved_Log("Partei %d: Energie %u von %u (frei %d), kein Kraftwerk moeglich (%s): Fabrik, Labor, Flughafen "
                   "warten (%u Vorschlaege gestrichen, z. B. ARM %u)",factionIndex,demand / 16,
                   record->energyGenerationCapacityQ4 / 16,(int)(spareQ4 / 16),why,held,heldId);
  }

  /* 2. Energy short: already checked via AiImproved_DemolishFinishedLabIfReady above; run once more on urgent shortage. */
  if (record->unpoweredEnergyDemandQ4 != 0) {
    AiImproved_DemolishFinishedLabIfReady(factionIndex, true);
  }
}

void AiImproved_AddReserveMineCandidate(FactionRuntimeIndex factionIndex)
{
  (void)factionIndex;
  if (AiImproved_Level() < 3 || g_AiKnowledgeData == nullptr) {
    return;
  }
  /* only with a running Xenite economy, and one reserve at a time */
  if (!AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303) ||
      AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0330_BUILDING_MDL0303)) {
    return;
  }
  /* On purpose without a test for a free deposit: the mine is bought ahead and waits ("offen: 330" in the
     protocol) until a deposit comes free - at the latest when the faction's mine is destroyed. It then stands again
     at once and needs neither the money nor the building time of that bad moment. */
  /* v17, level 7 (the user's wish of 12.11.2026: it has no aircraft lock, so it must cover its production from more
     deposits): the reserve mine with twice the weight, and a reserve pump the same way */
  const bool hell = AiImproved_Level() >= 7;
  AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0330_BUILDING_MDL0303,
                                                    g_AiKnowledgeData->parameters.specialSite14aBaseWeight / (hell ? 2 : 4),1);
  if (hell && AiPrimaryWorkspace_HasEntryById(ARM_0332_BUILDING_MDL0302) &&
      !AiPrimaryWorkspace_HasUnassignedEntryById(ARM_0332_BUILDING_MDL0302) &&
      AiImproved_CountRequestedAssets(ARM_0332_BUILDING_MDL0302) == 0 &&
      AiImproved_BuildingEnabled(ARM_0332_BUILDING_MDL0302)) {
    AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0332_BUILDING_MDL0302,
                                                      g_AiKnowledgeData->parameters.specialSite14aBaseWeight / 4,1);
  }
}

/* ---- reserve headquarters and power plant, heavy factory, airport, armour (levels 4..7) ---- */

/* Xenite price of a building (army asset), INT32_MAX when unknown. */
static uint32_t AiImproved_BuildingCostQ4(PckArmyAssetIdCatalog armyAssetId)
{
  AiCandidateWorkspaceEntry entry;
  entry.entityIdAndMultiplicity = (uint32_t)armyAssetId;
  entry.weightedScoreAndKind = 1;
  return (uint32_t)AiCandidateWorkspace_GetEntryXeniteCost(&entry);
}

/* Buildings of this asset the planning faction has bought that wait for their place (workspace 04). Workspace 00
   does not hold them yet, so a rule that only looks there buys the same building again every purchase round until
   the first one stands (seen: four headquarters and eight power plants). */
static uint32_t AiImproved_CountRequestedAssets(PckArmyAssetIdCatalog armyAssetId)
{
  uint32_t count = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace04RequestedAssets;
  for (uint32_t i = 0; i < g_AiWorkspace04Count; i++, entry++) {
    if (entry->armyAssetId == armyAssetId) {
      count++;
    }
  }
  return count;
}

/* Standing, planned and bought-but-not-placed buildings of this asset. */
static uint32_t AiImproved_CountOwnBuildings(PckArmyAssetIdCatalog armyAssetId,bool *outWaiting)
{
  const uint32_t requested = AiImproved_CountRequestedAssets(armyAssetId);
  const bool unassigned = AiPrimaryWorkspace_HasUnassignedEntryById(armyAssetId);
  if (outWaiting != nullptr) {
    *outWaiting = requested != 0 || unassigned;
  }
  return (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(armyAssetId) + requested + (unassigned ? 1 : 0);
}

/* The mission lets this building be built (ArmyAssetRegistry_FindEnabledById reports false for an enabled one). */
static bool AiImproved_BuildingEnabled(PckArmyAssetIdCatalog armyAssetId)
{
  return !ArmyAssetRegistry_FindEnabledById(armyAssetId);
}

void AiImproved_AddReserveBaseCandidates(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || g_AiKnowledgeData == nullptr || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  const AiKnowledgeParameters &parameters = g_AiKnowledgeData->parameters;
  if (!g_AiImprovedWeightsLogged) {
    g_AiImprovedWeightsLogged = true;
    AiImproved_Log("KI-Gewichte: Mine %u, Pumpe %u, Silo %u, Tank %u, leichte Fabrik %u, Fabriken %u, Verteidigung %u, "
                   "Angriff %u, Labor %u, Forschung %u",parameters.specialSite14aBaseWeight,
                   parameters.specialSite14cBaseWeight,parameters.structure14bBaseWeight,parameters.structure14dBaseWeight,
                   parameters.strategicClass12dBaseWeight,parameters.strategicClass12fTo132BaseWeight,
                   parameters.armyVariantABaseWeight,parameters.armyVariantCBaseWeight,
                   parameters.strategicClass141To143BaseWeight,parameters.workspace12BestCandidateBaseWeight);
    static const PckArmyAssetIdCatalog shown[] = {ARM_0300_BUILDING_MDL0301,ARM_0310_BUILDING_MDL0305,
                                                  ARM_0302_BUILDING_MDL0300,ARM_0306_BUILDING_MDL0310,
                                                  ARM_0340_BUILDING_MDL0314,ARM_0345_BUILDING_MDL0315,
                                                  ARM_0392_BUILDING_MDL0309,ARM_0395_BUILDING_MDL0323};
    /* sizes of the buildings on the map (class, footprint radius, support radius), once per asset */
    {
      uint32_t seen[4] = {0,0,0,0};
      for (WorldOwnerListNode *node = g_InGameRuntimeRoot->worldRuntime.ownerListHead; node != nullptr;
           node = node->nextNode) {
        if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) continue;
        ModelRuntimeSlot *model = WorldOwnerNode_ModelRuntime(node);
        ArmyRuntimeSlot *army = model->ownerArmyRuntimeOrSavedOffset.armyRuntime;
        if (army == nullptr) continue;
        const uint32_t id = (uint32_t)army->armyAssetId;
        if (id < 300 || id > 399 || (seen[(id - 300) / 32] & (1u << ((id - 300) % 32))) != 0) continue;
        seen[(id - 300) / 32] |= 1u << ((id - 300) % 32);
        ModelDefinition *definition = model->definitionOrSavedId.runtimeDefinition;
        AiImproved_Log("Gebaeude ARM %u: Klasse %d, Radius %.2f, Bauradius %.2f",id,(int)definition->runtimeClassId,
                       (double)definition->footprintRadius / Q12_ONE,(double)definition->supportRadius / Q12_ONE);
      }
    }
    for (PckArmyAssetIdCatalog id : shown) {
      ArmyAssetRecordPrefix *asset;
      if (ArmyAssetRegistry_FindById(id,&asset) == 0) {
        AiImproved_Log("KI-Gebaeude ARM %d: Merkmale %#x, %u Xenit",(int)id,(unsigned)asset[1].selectionDetailTemplateVariantIndex,
                       AiImproved_BuildingCostQ4(id) / 16);
      }
    }
  }
  if (AiImproved_Level() < AI_IMPROVED_RESERVE_BASE_LEVEL) {
    return;
  }
  /* only with a running Xenite economy */
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) == 0) {
    return;
  }
  /* "gerne schon zu Spielbeginn": the power plant with the weight of a factory (above the army), the headquarters
     a quarter above the attack units, so the faction saves up for it once instead of buying units first; both are
     buildings and so share the headquarters' one building order per purchase round with the other buildings */
  const uint32_t powerPlantWeight = parameters.strategicClass12fTo132BaseWeight;
  const uint32_t headquartersWeight = parameters.armyVariantCBaseWeight * 5 / 4;
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  /* The Tritium side comes first. A power plant burns Tritium, so a second one without a pump and without
     Tritium in store delivers nothing; and the 2500 Xenit and the building order of a second headquarters are
     what the storage chain to the Tritium deposit and the pump need. In the long level-7 run of 10.11.2026 a
     faction bought two power plants and the reserve headquarters in its first four minutes and had no pump after
     forty. The reserve power plant therefore waits for Tritium (a pump or some in store), the reserve
     headquarters for the pump - unless the mission has no pump to build. */
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const bool pumpStands = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) != 0;
  const bool powerPlantUseful = pumpStands || (int32_t)record->tritiumCurrentQ4 > 0;
  /* from level 5 on the light and the first heavy factory come before it: in Jan's game of 29.12.2026 (Lucas 03,
     level 5) two factions paid the 2500 Xenite in their fourth minute, had no factory and never placed it */
  bool factoriesFirst = !AiImproved_EndlessEnergy(factionIndex) && AiImproved_BuildingEnabled(ARM_0310_BUILDING_MDL0305) &&
                        AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305) == 0;
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY && !AiImproved_EndlessResources(factionIndex) &&
      AiImproved_GameTicks() < 20u * 60 * AI_IMPROVED_TICKS_PER_SECOND) {
    const bool lightMissing = AiImproved_BuildingEnabled(ARM_0301_BUILDING_MDL0318) &&
        AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0301_BUILDING_MDL0318) == 0;
    bool heavyEnabled = false;
    bool heavyStands = false;
    for (PckArmyAssetIdCatalog heavy : {ARM_0302_BUILDING_MDL0300,ARM_0303_BUILDING_MDL0316,ARM_0304_BUILDING_MDL0324}) {
      heavyEnabled = heavyEnabled || AiImproved_BuildingEnabled(heavy);
      heavyStands = heavyStands || AiPrimaryWorkspace_CountAssignedEntriesById(heavy) != 0;
    }
    if (lightMissing || (heavyEnabled && !heavyStands)) {
      factoriesFirst = true;
    }
  }
  const bool headquartersAllowed = pumpStands || AiImproved_EndlessResources(factionIndex) ||
                                   !AiImproved_BuildingEnabled(ARM_0332_BUILDING_MDL0302);
  /* a second power plant (one at a time) */
  bool powerPlantWaiting = false;
  const bool powerPlantWanted = AiImproved_BuildingEnabled(ARM_0310_BUILDING_MDL0305) &&
                                AiImproved_CountOwnBuildings(ARM_0310_BUILDING_MDL0305,&powerPlantWaiting) < 2 &&
                                !powerPlantWaiting;
  if (powerPlantWanted && powerPlantUseful) {
    AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0310_BUILDING_MDL0305,powerPlantWeight,1);
    if (memory->reservePowerLogged == 0) {
      memory->reservePowerLogged = 1;
      AiImproved_Log("Partei %d: Reserve-Kraftwerk vorgeschlagen (%d stehen)",factionIndex,
                     AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0310_BUILDING_MDL0305));
    }
  }
  else {
    memory->reservePowerLogged = 0;
  }
  /* a second headquarters, once the storage holds its price (else the purchase would wait for it for good) */
  const uint32_t headquartersCost = AiImproved_BuildingCostQ4(ARM_0300_BUILDING_MDL0301);
  bool headquartersWaiting = false;
  /* and only in a round that can pay it: the candidate stands above the army, and while the faction saved up for
     it the towers and power plants above it took the money round after round - "ARM 300 (2500 Xenit) zu teuer,
     spart" closed every purchase round from minute 7 to minute 16 of the level-7 run of 11.11.2026, and no unit was
     bought in that time. Now it is bought in the first round that has the money and is absent from all others. */
  const bool headquartersWanted = !factoriesFirst &&
       AiImproved_BuildingEnabled(ARM_0300_BUILDING_MDL0301) && g_AiWorkspaceOwnedAsset300Runtime != nullptr &&
       AiImproved_CountOwnBuildings(ARM_0300_BUILDING_MDL0301,&headquartersWaiting) < 2 && !headquartersWaiting &&
       AiImproved_StoreCanHold(factionIndex,headquartersCost) && record->xeniteCurrentQ4 >= headquartersCost;
  if (headquartersWanted && headquartersAllowed) {
    AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0300_BUILDING_MDL0301,headquartersWeight,1);
    if (memory->reserveHeadquartersLogged == 0) {
      memory->reserveHeadquartersLogged = 1;
      AiImproved_Log("Partei %d: Reserve-Hauptquartier vorgeschlagen (%u Xenit)",factionIndex,headquartersCost / 16);
    }
  }
  else {
    memory->reserveHeadquartersLogged = 0;
  }
  /* protocol: what waits for the pump */
  const bool powerPlantHeld = powerPlantWanted && !powerPlantUseful;
  const bool headquartersHeld = headquartersWanted && !headquartersAllowed;
  if (powerPlantHeld || headquartersHeld) {
    if (memory->reserveWaitsLogged == 0) {
      memory->reserveWaitsLogged = 1;
      AiImproved_Log("Partei %d: Reserve-%s auf die Tritiumpumpe",factionIndex,
                     (powerPlantHeld && headquartersHeld) ? "Hauptquartier und -Kraftwerk warten" :
                     headquartersHeld ? "Hauptquartier wartet" : "Kraftwerk wartet");
    }
  }
  else {
    memory->reserveWaitsLogged = 0;
  }
}

bool AiImproved_ReserveHeadquartersCellScore(FactionRuntimeIndex factionIndex,Q12 cellWorldX,Q12 cellWorldY,
                                             uint32_t randomBits,int *outScore)
{
  if (!AiImproved_IsActive() || g_AiWorkspaceOwnedAsset300Runtime == nullptr) {
    return false;
  }
  /* v18o zweite_basis: the headquarters of the second base as near to the old headquarters' place as it fits */
  if (AiImproved_SecondBaseHeadquartersCell(factionIndex,cellWorldX,cellWorldY) == 1) {
    const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex & 7];
    int64_t score = (int64_t)(randomBits & 0x3fff) +
                    4 * AiImproved_ManhattanQ12(cellWorldX,cellWorldY,memory->secondBaseX,memory->secondBaseY);
    if (score > INT32_MAX - 1) score = INT32_MAX - 1;
    *outScore = (int)score;
    return true;
  }
  ModelRuntimeNode *node = g_AiWorkspaceOwnedAsset300Runtime->rootModelNodeOrSavedOffset.modelNode;
  const Q12 headquartersX = (node->worldTransform).translation.x;
  const Q12 headquartersY = (node->worldTransform).translation.y;
  int64_t score = (int64_t)(randomBits & 0xffff) -
                  2 * AiImproved_ManhattanQ12(cellWorldX,cellWorldY,headquartersX,headquartersY);
  Q12 threatX;
  Q12 threatY;
  if (AiImproved_NearestThreat(headquartersX,headquartersY,&threatX,&threatY)) {
    score -= AiImproved_ManhattanQ12(cellWorldX,cellWorldY,threatX,threatY);
  }
  if (score < INT32_MIN + 1) score = INT32_MIN + 1;
  if (score > INT32_MAX - 1) score = INT32_MAX - 1;
  *outScore = (int)score;
  return true;
}

/* ---- v18o: a second base after a victory (ki.ini "zweite_basis", in 18n "noch nicht drin") ----
   Once a faction is out of the game (its lifecycle state is no longer active), the land around its main headquarters
   is free. An AI faction from level 2 with a running economy then founds a second base there:
   1. the pioneer drives to a free deposit within AI_IMPROVED_SECOND_BASE_RADIUS_Q12 of the old headquarters' place
      (AiImproved_SecondBaseDeposit opens it to the pioneer even far beyond the reach of the base), and its mine or
      pump goes next to it as with every far deposit;
   2. as soon as a building of the faction stands there, a headquarters is proposed (when the storage holds its price
      and a large base site in that land is on the list); the construction planner puts it only there, as near to
      the old place as it fits (AiImproved_SecondBaseHeadquartersCell, AiImproved_ReserveHeadquartersCellScore);
   3. once an own headquarters stands there, the second base is done (logged). One second base per faction at a time;
      the nearest free place to the own base is taken. A place another faction has built a headquarters or pioneer
      base near, or that lies in another faction's land, is left alone. */
static constexpr int AI_IMPROVED_SECOND_BASE_LEVEL = 2;
static constexpr int64_t AI_IMPROVED_SECOND_BASE_RADIUS_Q12 = 14 * (int64_t)Q12_ONE;
static constexpr uint32_t AI_IMPROVED_SECOND_BASE_LOG_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

static bool AiImproved_SecondBaseModuleActive(int factionIndex)
{
  return AiImproved_IsActive() && AiImproved_Module(AI_MODULE_SECOND_BASE) &&
         AiImproved_Level() >= AI_IMPROVED_SECOND_BASE_LEVEL && factionIndex >= 1 && factionIndex <= 7 &&
         AiImproved_IsAiFaction(factionIndex);
}

static bool AiImproved_InSecondBaseLand(const AiImprovedFactionMemory *memory,Q12 worldX,Q12 worldY)
{
  return AiImproved_DistanceSquared(worldX,worldY,memory->secondBaseX,memory->secondBaseY) <=
         AI_IMPROVED_SECOND_BASE_RADIUS_Q12 * AI_IMPROVED_SECOND_BASE_RADIUS_Q12;
}

/* the point lies in the land of a third faction (not the own, not the defeated one's, not nobody's) */
static bool AiImproved_SecondBaseForeignLand(int factionIndex,int defeatedFaction,Q12 worldX,Q12 worldY)
{
  const int land = AiImproved_LandValue(factionIndex,worldX,worldY);
  return land >= 0 && (land & 7) != 0 && (land & 7) != factionIndex && (land & 7) != defeatedFaction;
}

/* the state of the second base, from the headquarters and buildings of the planning pass (AiImproved_BeginFactionPlanning) */
static uint32_t AiImproved_UpdateSecondBase(int factionIndex)
{
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (!AiImproved_SecondBaseModuleActive(factionIndex) || g_AiImprovedPlanningFaction != factionIndex ||
      g_AiWorkspaceOwnedAsset300Runtime == nullptr) {
    memory->secondBaseState = 0;
    return 0;
  }
  Q12 baseX = 0;
  Q12 baseY = 0;
  if (!AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    memory->secondBaseState = 0;
    return 0;
  }
  /* the nearest place of a faction that is out of the game */
  int bestFaction = 0;
  int64_t bestDistance = INT64_MAX;
  for (int f = 1; f <= 7; f++) {
    if (f == factionIndex || !g_AiImprovedMainSeedKnown[f] ||
        g_GameFactionRuntimeImage.tail.factionLifecycleStates[f] == FACTION_RUNTIME_LIFECYCLE_ACTIVE) {
      continue;
    }
    const Q12 placeX = g_AiImprovedMainSeedX[f];
    const Q12 placeY = g_AiImprovedMainSeedY[f];
    /* not where an active faction has built a headquarters or pioneer base meanwhile */
    bool taken = false;
    for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount && !taken; i++) {
      const int owner = g_AiImprovedHeadquartersFaction[i];
      if (owner == factionIndex || owner == f || g_AiImprovedHeadquartersSlot[i] == AI_IMPROVED_LOST_HQ_SLOT) continue;
      taken = AiImproved_DistanceSquared(placeX,placeY,g_AiImprovedHeadquartersX[i],g_AiImprovedHeadquartersY[i]) <=
              AI_IMPROVED_SECOND_BASE_RADIUS_Q12 * AI_IMPROVED_SECOND_BASE_RADIUS_Q12;
    }
    if (taken || AiImproved_SecondBaseForeignLand(factionIndex,f,placeX,placeY)) continue;
    /* not the own main base (a faction that once shared the place) */
    if (AiImproved_DistanceSquared(placeX,placeY,baseX,baseY) <=
        4 * AI_IMPROVED_SECOND_BASE_RADIUS_Q12 * AI_IMPROVED_SECOND_BASE_RADIUS_Q12) continue;
    const int64_t distance = AiImproved_DistanceSquared(placeX,placeY,baseX,baseY);
    if (distance < bestDistance) {
      bestDistance = distance;
      bestFaction = f;
    }
  }
  if (bestFaction == 0) {
    memory->secondBaseState = 0;
    return 0;
  }
  if (memory->secondBaseFaction != bestFaction) memory->secondBaseSiteKnown = 0;
  memory->secondBaseFaction = bestFaction;
  memory->secondBaseX = g_AiImprovedMainSeedX[bestFaction];
  memory->secondBaseY = g_AiImprovedMainSeedY[bestFaction];
  /* 3: an own headquarters stands there (not the main one) */
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    if (g_AiImprovedHeadquartersFaction[i] == factionIndex && !g_AiImprovedHeadquartersPioneer[i] &&
        g_AiImprovedHeadquartersSlot[i] != AI_IMPROVED_LOST_HQ_SLOT &&
        AiImproved_InSecondBaseLand(memory,g_AiImprovedHeadquartersX[i],g_AiImprovedHeadquartersY[i])) {
      memory->secondBaseState = 3;
      return 3;
    }
  }
  /* 2: a building of the faction stands there (the pioneer's mine or pump, a pioneer base) */
  for (uint32_t i = 0; i < g_AiImprovedOwnStructureCount; i++) {
    if (AiImproved_InSecondBaseLand(memory,g_AiImprovedOwnStructureX[i],g_AiImprovedOwnStructureY[i])) {
      memory->secondBaseState = 2;
      return 2;
    }
  }
  memory->secondBaseState = 1;
  return 1;
}

static void AiImproved_LogSecondBase(int factionIndex,const char *text)
{
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (memory->secondBaseLoggedState == memory->secondBaseState && memory->secondBaseLogTick != 0 &&
      AiImproved_TicksSince(now,memory->secondBaseLogTick) < (int32_t)AI_IMPROVED_SECOND_BASE_LOG_TICKS) {
    return;
  }
  memory->secondBaseLoggedState = memory->secondBaseState;
  memory->secondBaseLogTick = now == 0 ? 1 : now;
  AiImproved_Log("Partei %d: zweite Basis bei %d/%d (wo Partei %d ihr HQ hatte): %s",factionIndex,
                 memory->secondBaseX / Q12_ONE,memory->secondBaseY / Q12_ONE,(int)memory->secondBaseFaction,text);
}

void AiImproved_AddSecondBaseCandidates(FactionRuntimeIndex factionIndex)
{
  if (factionIndex < 1 || factionIndex > 7) {
    return;
  }
  const uint32_t state = AiImproved_UpdateSecondBase((int)factionIndex);
  if (state == 0) {
    return;
  }
  if (state == 3) {
    AiImproved_LogSecondBase((int)factionIndex,"HQ steht");
    return;
  }
  /* only with a running economy and not while the own base is under attack */
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) == 0 || g_AiKnowledgeData == nullptr ||
      AiImproved_DefenceMode(factionIndex)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (state == 1) {
    /* a free deposit there the pioneer can go to */
    bool deposit = false;
    AiTerrainFeatureWorkspaceEntry *siteEntry = g_AiWorkspace08TerrainFeatureSites;
    for (uint32_t i = 0; i < g_AiWorkspace08Count && !deposit; i++, siteEntry++) {
      if (siteEntry->cell == nullptr) continue;
      deposit = AiImproved_InSecondBaseLand(memory,siteEntry->cell->worldX,siteEntry->cell->worldY) &&
                !AiImproved_PioneerSiteBlocked(factionIndex,siteEntry->cell->worldX,siteEntry->cell->worldY);
    }
    if (!deposit) {
      AiImproved_LogSecondBase((int)factionIndex,"keine freie Quelle dort, wartet");
      return;
    }
    if (AiImproved_PioneerUnderWay()) {
      AiImproved_LogSecondBase((int)factionIndex,"Pionier ist unterwegs");
      return;
    }
    /* the pioneer at the weight of a second mine, before the army and the research */
    const uint32_t weight = (g_AiKnowledgeData->parameters).specialSite14aBaseWeight + 1;
    const bool researched = (g_GameFactionRuntimeImage.records[factionIndex].technologyMasks256Bits[0] & 1u << 11) != 0;
    bool listed = false;
    AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
      const uint32_t kind = entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK;
      const uint32_t id = entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
      if ((kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ? (id == TEC_011_PIONEER_VEHICLE) : (id == ARM_0050_UNIT_MDL0103)) {
        listed = true;
      }
    }
    if (listed) {
      AiImproved_RaiseCandidateTo(ARM_0050_UNIT_MDL0103,AiImproved_ScoreOfWeight(weight));
      AiImproved_RaiseTechnologyCandidateTo(TEC_011_PIONEER_VEHICLE,AiImproved_ScoreOfWeight(weight));
    }
    else if (researched) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0050_UNIT_MDL0103,weight,0);
    }
    else {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(TEC_011_PIONEER_VEHICLE,weight,AI_CANDIDATE_KIND_TECHNOLOGY);
    }
    AiImproved_LogSecondBase((int)factionIndex,researched ? "Pionier vorgeschlagen" : "Pionierfahrzeug wird erforscht");
    return;
  }
  /* state 2: the headquarters, once the storage holds its price and a large site in that land is on the list */
  if (!AiImproved_BuildingEnabled(ARM_0300_BUILDING_MDL0301)) {
    return;
  }
  bool headquartersWaiting = false;
  if (AiImproved_CountOwnBuildings(ARM_0300_BUILDING_MDL0301,&headquartersWaiting) >= 3 || headquartersWaiting) {
    return;
  }
  bool site = false;
  for (uint32_t i = 0; i < g_AiWorkspace10Count && !site; i++) {
    site = AiImproved_InSecondBaseLand(memory,g_AiWorkspace10Cells[i]->worldX,g_AiWorkspace10Cells[i]->worldY);
  }
  memory->secondBaseSiteKnown = site ? 1u : 0u;
  if (!site) {
    AiImproved_LogSecondBase((int)factionIndex,"Fuss gefasst, noch kein Platz fuer das HQ");
    return;
  }
  const GameFactionRuntimeRecord *record = &g_GameFactionRuntimeImage.records[factionIndex];
  const uint32_t headquartersCost = AiImproved_BuildingCostQ4(ARM_0300_BUILDING_MDL0301);
  if (!AiImproved_StoreCanHold(factionIndex,headquartersCost) || record->xeniteCurrentQ4 < headquartersCost) {
    AiImproved_LogSecondBase((int)factionIndex,"spart fuer das HQ");
    return;
  }
  AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0300_BUILDING_MDL0301,
                                                    (g_AiKnowledgeData->parameters).armyVariantCBaseWeight * 5 / 4,1);
  AiImproved_LogSecondBase((int)factionIndex,"HQ vorgeschlagen");
}

bool AiImproved_SecondBaseDeposit(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_SecondBaseModuleActive((int)factionIndex)) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  return memory->secondBaseState == 1 && AiImproved_InSecondBaseLand(memory,worldX,worldY);
}

int AiImproved_SecondBaseHeadquartersCell(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_SecondBaseModuleActive((int)factionIndex)) {
    return 0;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  /* only while a site there is known: else a headquarters bought for the reserve would wait for ever */
  if (memory->secondBaseState != 2 || memory->secondBaseSiteKnown == 0) {
    return 0;
  }
  if (!AiImproved_InSecondBaseLand(memory,worldX,worldY) ||
      AiImproved_SecondBaseForeignLand((int)factionIndex,memory->secondBaseFaction,worldX,worldY)) {
    return 2;
  }
  return 1;
}

int AiImproved_SecondBaseLargeSite(Q12 worldX,Q12 worldY)
{
  const int factionIndex = g_AiImprovedPlanningFaction;
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_SecondBaseModuleActive(factionIndex)) {
    return 0;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->secondBaseState != 2) {
    return 0;
  }
  return AiImproved_InSecondBaseLand(memory,worldX,worldY) &&
         !AiImproved_SecondBaseForeignLand(factionIndex,memory->secondBaseFaction,worldX,worldY) ? 1 : 2;
}

void AiImproved_AddHeavyFactoryCandidate(FactionRuntimeIndex factionIndex,RuntimeToken terrainChoice)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_HEAVY_FACTORY_LEVEL || g_AiKnowledgeData == nullptr ||
      factionIndex < 1 || factionIndex > 7) {
    return;
  }
  /* Technology_IsUnlockedForFaction reports true while the technology is still locked */
  if (Technology_IsUnlockedForFaction(TEC_001_ARMS_FACTORIES,factionIndex)) {
    return;
  }
  static const PckArmyAssetIdCatalog heavyFactories[3] = {ARM_0302_BUILDING_MDL0300,ARM_0303_BUILDING_MDL0316,
                                                          ARM_0304_BUILDING_MDL0324};
  for (int i = 0; i < 3; i++) {
    if (AiPrimaryWorkspace_HasEntryById(heavyFactories[i]) || AiImproved_CountRequestedAssets(heavyFactories[i]) != 0) {
      g_AiImprovedFactionMemory[factionIndex].heavyFactoryLogged = 0;
      return; /* one stands or is on its way */
    }
  }
  /* not before the faction can power it (AiImproved_BalanceResourceCandidates, rule 5) */
  if (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) != 0 &&
      !AiImproved_EnergyPossible(factionIndex)) {
    return;
  }
  PckArmyAssetIdCatalog choice = 0;
  for (int i = 0; i < 3; i++) {
    if ((PckArmyAssetIdCatalog)terrainChoice == heavyFactories[i] && AiImproved_BuildingEnabled(heavyFactories[i])) {
      choice = heavyFactories[i];
    }
  }
  /* the terrain choice was the harbour, the airport or nothing: the heavy factories in turn by faction */
  for (int k = 0; k < 3 && choice == 0; k++) {
    PckArmyAssetIdCatalog candidate = heavyFactories[(factionIndex + k) % 3];
    if (AiImproved_BuildingEnabled(candidate)) {
      choice = candidate;
    }
  }
  if (choice == 0) {
    return;
  }
  AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)choice,
                                                    g_AiKnowledgeData->parameters.strategicClass12fTo132BaseWeight * 3,1);
  if (g_AiImprovedFactionMemory[factionIndex].heavyFactoryLogged == 0) {
    g_AiImprovedFactionMemory[factionIndex].heavyFactoryLogged = 1;
    AiImproved_Log("Partei %d: keine schwere Fabrik, ARM %d vorgeschlagen",factionIndex,(int)choice);
  }
}

bool AiImproved_ScoresAirport()
{
  return AiImproved_ExtrasActive();
}

/* ---- from level 1: aircraft, laser coils, research (the user's wish of 06.11.2026) ---- */

bool AiImproved_ExtrasActive()
{
  return AiImproved_Level() >= AI_IMPROVED_EXTRAS_LEVEL; /* AiImproved_Level is 0 in a network game */
}

static constexpr uint32_t AI_IMPROVED_QUOTA_UNLIMITED = 1000;

/* Aircraft and laser coils a faction keeps: 2 on level 1, one more on each level above (8 in Hell). */
uint32_t AiImproved_AirAndCoilQuota()
{
  /* level 8: twice Hell's; level 9: no limit (the army limit and the free slots still hold) */
  if (AiImproved_Level() > AI_IMPROVED_LEVEL_HELL) {
    return AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE ? AI_IMPROVED_QUOTA_UNLIMITED : 16;
  }
  return AiImproved_ExtrasActive() ? (uint32_t)AiImproved_Level() + 1 : 0;
}

uint32_t AiImproved_AirAndCoilQuotaForFaction(FactionRuntimeIndex factionIndex, bool aircraft)
{
  const uint32_t base = AiImproved_AirAndCoilQuota();
  if (base == 0 || base >= AI_IMPROVED_QUOTA_UNLIMITED) {
    return base;
  }
  const AiBehaviour behaviour = AiImproved_FactionBehaviour(factionIndex);
  if (aircraft) {
    if (behaviour == AI_BEHAVIOUR_AIR_LORD) {
      const uint32_t boosted = base * 2u;
      return boosted < 6u ? 6u : (boosted > 24u ? 24u : boosted);
    }
    if (behaviour == AI_BEHAVIOUR_SUPPLY_HUNTER) {
      const uint32_t boosted = (base * 3u + 1u) / 2u;
      return boosted > 20u ? 20u : boosted;
    }
    if (behaviour == AI_BEHAVIOUR_FORTRESS || behaviour == AI_BEHAVIOUR_SIEGE) {
      return std::max<uint32_t>(1u, base * 2u / 3u);
    }
    return base;
  }
  if (behaviour == AI_BEHAVIOUR_FORTRESS) {
    const uint32_t boosted = base * 2u;
    return boosted > 24u ? 24u : boosted;
  }
  if (behaviour == AI_BEHAVIOUR_BLITZKRIEG) {
    return std::max<uint32_t>(1u, base / 2u);
  }
  if (behaviour == AI_BEHAVIOUR_AIR_LORD) {
    return std::max<uint32_t>(1u, base * 2u / 3u);
  }
  return base;
}

static bool AiImproved_IsAircraftAsset(uint32_t armyAssetId)
{
  return armyAssetId >= AI_IMPROVED_AIRCRAFT_FIRST_ASSET && armyAssetId <= AI_IMPROVED_AIRCRAFT_LAST_ASSET;
}

/* An own aircraft pad (airport, class 22) of workspace 00 as its linked-child view, NULL for anything else. */
static ModelRuntimeLinkedChildSpawnAndBuildView *AiImproved_OwnPad(AiStructureWorkspaceEntry *entry)
{
  ModelRuntimeSlot *slot = entry->runtimeSlotAddressOrZero;
  if (slot == nullptr || slot->definitionOrSavedId.runtimeDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_22 ||
      Any(slot->classState.stateFlags & ARMY_MODEL_STATE_INACTIVE_MASK)) {
    return nullptr;
  }
  return ModelView_Cast<ModelRuntimeLinkedChildSpawnAndBuildView>(slot);
}

/* Hangar slots of a pad (the definition's capacity, at most the 13 slots of the runtime). */
static int AiImproved_PadSlotCount(ModelRuntimeLinkedChildSpawnAndBuildView *pad)
{
  int capacity = (int)pad->modelDefinition->linkedChildSlotCapacity;
  const int slots = (int)(sizeof pad->completedSecondaryArmyAssetIds / sizeof pad->completedSecondaryArmyAssetIds[0]);
  return capacity < 0 ? 0 : (capacity > slots ? slots : capacity);
}

/* Own aircraft. A finished aircraft has no model while it stands in its airport's hangar: it is an asset id in a
   hangar slot of the pad, also while it is out on a mission (the slot is only marked as flying). So the hangar
   slots count, and of workspace 01 only the aircraft queued or in production (no model yet); a flying aircraft's
   model in workspace 01 is already counted by its slot. Without the hangar the quota never filled and the AI bought
   aircraft without end (seen in the first test: 16 Kraehen for a quota of 2). */
static uint32_t AiImproved_CountOwnAircraft()
{
  uint32_t count = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, entry++) {
    if (entry->modelRuntime == nullptr && AiImproved_IsAircraftAsset((uint32_t)entry->armyAssetId)) {
      count++;
    }
  }
  AiStructureWorkspaceEntry *structure = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, structure++) {
    ModelRuntimeLinkedChildSpawnAndBuildView *pad = AiImproved_OwnPad(structure);
    if (pad == nullptr) continue;
    const int slots = AiImproved_PadSlotCount(pad);
    for (int k = 0; k < slots; k++) {
      if (AiImproved_IsAircraftAsset((uint32_t)pad->completedSecondaryArmyAssetIds[k])) {
        count++;
      }
    }
  }
  return count;
}

/* This round's candidate list already holds the entry. */
static bool AiImproved_CandidateListed(uint32_t id,uint32_t kind)
{
  AiCandidateWorkspaceEntry *entry = g_AiWorkspace13Candidates;
  for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, entry++) {
    if ((entry->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK) == id &&
        (entry->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == kind) {
      return true;
    }
  }
  return false;
}

static uint32_t AiImproved_TechnologyCostQ4(uint32_t technologyId)
{
  AiCandidateWorkspaceEntry entry;
  entry.entityIdAndMultiplicity = technologyId;
  entry.weightedScoreAndKind = (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY;
  return (uint32_t)AiCandidateWorkspace_GetEntryXeniteCost(&entry);
}

/* A technology an own structure offers (workspace 12) that the faction may research now, its structure not
   switched off, not waiting for research money and - with the repairs - not busy with another research (the
   purchase would find no free structure for it, see AiPurchaseCandidate_HasEligibleProducer). */
static bool AiImproved_TechnologyResearchable(const AiTechnologyPlanningCandidate *candidate,FactionRuntimeIndex factionIndex)
{
  ModelRuntimeSlot *source = candidate->sourceModelRuntime04;
  const ArmyRuntimeFlags blocking = AiImproved_RepairsActive() ?
       ARMY_MODEL_STATE_BUILD_BLOCKING_MASK : (ARMY_MODEL_STATE_INACTIVE_MASK | ARMY_MODEL_STATE_RESEARCH_UNPAID);
  if (source == nullptr || Any(source->classState.stateFlags & blocking)) {
    return false;
  }
  return Technology_IsAvailableForFaction(candidate->technologyId00,factionIndex);
}

/* A structure that builds things - headquarters (class 11), factory (13), airport (22) - and no second one of its
   kind stands idle beside it. While such a structure researches it builds nothing
   (ARMY_MODEL_STATE_BUILD_BLOCKING_MASK), so research there costs the faction its buildings or its units. */
static bool AiImproved_IsOnlyFreeProducer(ModelRuntimeSlot *source)
{
  if (source == nullptr) {
    return false;
  }
  ModelDefinition *definition = source->definitionOrSavedId.runtimeDefinition;
  const ModelRuntimeClassId classId = definition->runtimeClassId;
  if (classId != MODEL_RUNTIME_CLASS_11 && classId != MODEL_RUNTIME_CLASS_13 && classId != MODEL_RUNTIME_CLASS_22) {
    return false; /* a laboratory, a mine: nothing else to do */
  }
  AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *other = entry->runtimeSlotAddressOrZero;
    if (other == nullptr || other == source || other->definitionOrSavedId.runtimeDefinition != definition ||
        Any(other->classState.stateFlags & ARMY_MODEL_STATE_BUILD_BLOCKING_MASK)) {
      continue;
    }
    const bool idle = (classId == MODEL_RUNTIME_CLASS_22) ? (other->classState.classStateAC == 0) :
                                                            (other->classState.behaviorState == 0);
    if (idle) {
      return false; /* a second one can take the building work */
    }
  }
  return true;
}

/* The cheapest of these technologies an own structure offers now; 0 when none. With keepProducersFree the
   technologies of a headquarters, factory or airport only count while a second idle one of its kind stands. */
static uint32_t AiImproved_CheapestOfferedTechnology(const uint32_t *ids,int idCount,FactionRuntimeIndex factionIndex,
                                                     bool keepProducersFree)
{
  uint32_t best = 0;
  uint32_t bestCost = UINT32_MAX;
  AiTechnologyPlanningCandidate *candidate = g_AiWorkspace12TechnologyCandidates;
  for (uint32_t i = 0; i < g_AiWorkspace12Count; i++, candidate++) {
    uint32_t technologyId = (uint32_t)candidate->technologyId00;
    bool wanted = (ids == nullptr);
    for (int k = 0; k < idCount && !wanted; k++) {
      wanted = ids[k] == technologyId;
    }
    /* walls are only worth their research to a faction that has rows to wall up (v17) */
    if (!wanted ||
        ((technologyId == TEC_216_WALL || technologyId == TEC_217_HIGH_WALL) && !AiMapSites_HasWallPlan(factionIndex)) ||
        AiImproved_CandidateListed(technologyId,(uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ||
        !AiImproved_TechnologyResearchable(candidate,factionIndex)) {
      continue;
    }
    if (keepProducersFree && AiImproved_IsOnlyFreeProducer(candidate->sourceModelRuntime04)) {
      continue;
    }
    uint32_t cost = AiImproved_TechnologyCostQ4(technologyId);
    if (cost < bestCost) {
      bestCost = cost;
      best = technologyId;
    }
  }
  return best;
}

uint32_t AiImproved_WallResearchOffered(FactionRuntimeIndex factionIndex)
{
  static const uint32_t walls[3] = {TEC_215_TANK_OBSTACLE,TEC_216_WALL,TEC_217_HIGH_WALL};
  return AiImproved_CheapestOfferedTechnology(walls,3,factionIndex,true);
}

uint32_t AiImproved_WallSeed()
{
  AiImprovedPersistentState *state = AiImproved_State();
  uint32_t seed = state->graceNoticeMask >> 16;
  if (seed == 0) {
    const char *fixed = getenv("OPEN_THANDOR_AI_WALL_SEED");
    seed = (fixed != nullptr) ? (uint32_t)atoi(fixed) : ((uint32_t)time(nullptr) ^ ((uint32_t)clock() << 7));
    seed &= 0xffff;
    if (seed == 0) seed = 1;
    /* the upper half of the notice mask is free: its bits 0..7 stand for the factions */
    state->graceNoticeMask |= seed << 16;
    AiImproved_Log("Mauern: Zufallswert dieser Partie %u",seed);
  }
  return seed;
}

bool AiImproved_WallsAllowed(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || !AiImproved_IsAiFaction(factionIndex) || !AiMapSites_Loaded() ||
      g_AiWorkspaceOwnedAsset300Runtime == nullptr || !AiImproved_Module(AI_MODULE_WALLS)) {
    return false;
  }
  /* levels 5 to 10: units and heavy factories first, the wall pieces took the headquarters' time */
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_ECONOMY && g_AiWorkspace01Count < 6) {
    return false;
  }
  return AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) > 0 &&
         AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0332_BUILDING_MDL0302) > 0 &&
         (AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0301_BUILDING_MDL0318) > 0 ||
          !AiImproved_BuildingEnabled(ARM_0301_BUILDING_MDL0318));
}

/* v17 (the user's wish of 12.11.2026): once the hangar is full the faction buys no new aircraft for 15 minutes on
   levels 1 to 3 and for 10 minutes on levels 4 to 6, and its vehicles count more in that time (the aircraft had
   outweighed everything: 24 Adler in one game). The lock is renewed for as long as the hangar stays full, so it
   runs from the moment the first aircraft is lost. Level 7 has no lock, but weighs its vehicles up all the time. */
static uint32_t AiImproved_AircraftLockTicks()
{
  const int level = AiImproved_Level();
  if (level >= 7 || level < 1) {
    return 0;
  }
  return (uint32_t)(level >= 4 ? 10 : 15) * 60 * AI_IMPROVED_TICKS_PER_SECOND;
}

bool AiImproved_AircraftLocked(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_ExtrasActive() || factionIndex < 1 || factionIndex > 7) {
    return false;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  return memory->aircraftLockUntilTick != 0 && AiImproved_GameTicks() < memory->aircraftLockUntilTick;
}

bool AiImproved_VehiclesCountMore(FactionRuntimeIndex factionIndex)
{
  return AiImproved_Level() >= 7 || AiImproved_AircraftLocked(factionIndex);
}

uint32_t AiImproved_AircraftWanted(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_IsActive() && !AiImproved_Module(AI_MODULE_AIRCRAFT)) {
    return 0; /* v17k: module "flugzeuge = aus" */
  }
  const uint32_t quota = AiImproved_AirAndCoilQuotaForFaction(factionIndex, true);
  const uint32_t own = AiImproved_CountOwnAircraft();
  uint32_t lockTicks = AiImproved_AircraftLockTicks();
  if (lockTicks != 0 && AiImproved_FactionBehaviour(factionIndex) == AI_BEHAVIOUR_AIR_LORD) {
    lockTicks /= 2u;
  }
  if (lockTicks != 0 && quota != 0 && factionIndex >= 1 && factionIndex <= 7) {
    AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
    const uint32_t now = AiImproved_GameTicks();
    if (own >= quota) {
      memory->aircraftLockUntilTick = now + lockTicks;
      if (memory->aircraftLockLogged == 0) {
        memory->aircraftLockLogged = 1;
        AiImproved_Log("Partei %d: Hangar voll (%u Flugzeuge), danach %u Minuten keine neuen Flugzeuge, die Fahrzeuge "
                       "zaehlen in der Zeit mehr",factionIndex,own,lockTicks / 60 / AI_IMPROVED_TICKS_PER_SECOND);
      }
    }
    else if (memory->aircraftLockUntilTick != 0 && now >= memory->aircraftLockUntilTick) {
      memory->aircraftLockUntilTick = 0;
      memory->aircraftLockLogged = 0;
      AiImproved_Log("Partei %d: Sperre fuer neue Flugzeuge abgelaufen (%u von %u)",factionIndex,own,quota);
    }
    if (memory->aircraftLockUntilTick != 0 && now < memory->aircraftLockUntilTick) {
      return 0;
    }
  }
  return quota > own ? quota - own : 0;
}

uint32_t AiImproved_LaserCoilsWanted(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_IsActive() && !AiImproved_Module(AI_MODULE_LASER_COILS)) {
    return 0; /* v17k: module "laserspulen = aus" */
  }
  const uint32_t quota = AiImproved_AirAndCoilQuotaForFaction(factionIndex, false);
  bool waiting = false;
  const uint32_t own = AiImproved_CountOwnBuildings(ARM_0345_BUILDING_MDL0315,&waiting);
  if (waiting || AiImproved_TowerRoomGone()) {
    return 0; /* one at a time */
  }
  /* no limit from level 9 on, but they grow with the towers and come after the economy: without a limit the
     headquarters built a coil before the pump and the heavy factories (run of 29.12.2026) */
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE) {
    const bool economy = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) != 0 ||
                         AiImproved_EndlessResources(factionIndex);
    const bool heavyFactory = AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0302_BUILDING_MDL0300) +
                              AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0303_BUILDING_MDL0316) +
                              AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0304_BUILDING_MDL0324) != 0;
    const uint32_t extra = AiImproved_FactionBehaviour(factionIndex) == AI_BEHAVIOUR_FORTRESS ? 2u : 1u;
    return economy && heavyFactory && own < extra + AiImproved_CountPlacedDefenceBuildings() / 2 ? 1 : 0;
  }
  return quota > own ? quota - own : 0;
}

bool AiImproved_LaserCoilPlacementWanted(PckArmyAssetIdCatalog armyAssetId)
{
  if (armyAssetId != ARM_0345_BUILDING_MDL0315 || !AiImproved_ExtrasActive()) {
    return false;
  }
  uint32_t quota = AiImproved_AirAndCoilQuota();
  if (g_AiWorkspaceOwnedAsset300Runtime != nullptr) {
    const ArmyRuntimeSlot *hqArmy = g_AiWorkspaceOwnedAsset300Runtime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (hqArmy != nullptr) {
      quota = AiImproved_AirAndCoilQuotaForFaction(hqArmy->factionIndex, false);
    }
  }
  return (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0345_BUILDING_MDL0315) < quota;
}

/* v17h: radar towers (ARM 340, TEC 183). The tower purchase picks the best tower by its weapons (weight profile A), so
   the radar tower, which has none, never won. From level 3 on one tower, from level 6 on two, once the economy stands
   (mine, pump and light factory) and not in defence mode; they go onto the defence places toward the nearest threat
   seen (AiConstructionPlanner_PlaceDefenceTowardThreat). */
uint32_t AiImproved_RadarTowerQuota(void)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < 3 || !AiImproved_Module(AI_MODULE_RADAR)) return 0;
  return AiImproved_Level() >= 6 ? 2u : 1u;
}

bool AiImproved_RadarTowerPlacementWanted(PckArmyAssetIdCatalog armyAssetId)
{
  return armyAssetId == ARM_0340_BUILDING_MDL0314 &&
         (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0340_BUILDING_MDL0314) < AiImproved_RadarTowerQuota();
}

void AiImproved_NoteQuotaCandidate(FactionRuntimeIndex factionIndex,uint32_t armyAssetId,uint32_t own,uint32_t quota)
{
  if (factionIndex < 1 || factionIndex > 7) return;
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t *logged = AiImproved_IsAircraftAsset(armyAssetId) ? &memory->aircraftLogged : &memory->laserCoilLogged;
  if (*logged != own + 1) {
    *logged = own + 1;
    AiImproved_Log("Partei %d: %s ARM %u vorgeschlagen (%u von %u)",factionIndex,
                   AiImproved_IsAircraftAsset(armyAssetId) ? "Flugzeug" : "Laserspule",armyAssetId,own,quota);
  }
}

void AiImproved_AddQuotaResearch(FactionRuntimeIndex factionIndex,bool needAircraftType,bool needLaserCoil,
                                 bool needRadarUnit)
{
  if (!AiImproved_ExtrasActive() || g_AiKnowledgeData == nullptr || g_AiWorkspace12Count == 0 ||
      !AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303)) {
    return;
  }
  const uint32_t weight = g_AiKnowledgeData->parameters.workspace12BestCandidateBaseWeight * 3 / 2;
  if (needLaserCoil) {
    static const uint32_t coil[1] = {TEC_186_LASER_COIL};
    uint32_t technologyId = AiImproved_CheapestOfferedTechnology(coil,1,factionIndex,false);
    if (technologyId != 0) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,weight,AI_CANDIDATE_KIND_TECHNOLOGY);
    }
  }
  if (needRadarUnit) {
    /* the radar Goliath needs the Goliath and the radar */
    static const uint32_t radar[2] = {TEC_021_GOLIATH_TECHNOLOGY,TEC_183_RADAR};
    uint32_t technologyId = AiImproved_CheapestOfferedTechnology(radar,2,factionIndex,false);
    if (technologyId != 0) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,weight,AI_CANDIDATE_KIND_TECHNOLOGY);
    }
  }
  if (needAircraftType) {
    static const uint32_t aircraft[3] = {TEC_075_SP_CROW,TEC_078_B_MINUS_12_HAWK,TEC_081_B_MINUS_18_EAGLE};
    uint32_t technologyId = AiImproved_CheapestOfferedTechnology(aircraft,3,factionIndex,false);
    if (technologyId != 0) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,weight,AI_CANDIDATE_KIND_TECHNOLOGY);
    }
  }
}

/* An anti-aircraft tower (Flakgeschuetz, leichter Turm mit Flak). */
static bool AiImproved_IsAntiAircraftTower(uint32_t armyAssetId)
{
  return armyAssetId == ARM_0362_BUILDING_MDL0314 || armyAssetId == ARM_0371_BUILDING_MDL0312;
}

/* The target of an air strike, among the hostiles the faction sees (workspace 02), neither of a human player while
   the faction's grace period runs. Buildings before units; walls and tank traps never (the first test bombed
   mostly those). Levels 1 and 2: production, economy and research buildings before towers, and every
   anti-aircraft tower within 6 units of a target counts as 30 units of extra distance, so the aircraft go where
   they survive. From level 3 on (the user's wish of 06.11.2026) the nearest building of any kind, also next to
   flak: so the player's flak is worth its research. */
static bool AiImproved_AircraftTarget(FactionRuntimeIndex factionIndex,Q12 fromX,Q12 fromY,Q12 *outX,Q12 *outY,
                                      uint32_t *outAssetId)
{
  const bool grace = AiImproved_GraceActive(factionIndex);
  int64_t bestScore = INT64_MAX;
  bool bestIsStructure = false;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, entry++) {
    ModelRuntimeSlot *hostile = entry->modelRuntime;
    if (hostile == nullptr) continue;
    ArmyRuntimeSlot *owner = hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (owner == nullptr || (grace && AiImproved_IsHumanFaction(owner->factionIndex))) continue;
    ModelDefinition *definition = hostile->definitionOrSavedId.runtimeDefinition;
    if (definition->runtimeClassId == MODEL_RUNTIME_CLASS_21_AIRCRAFT) continue; /* bombs do not hit aircraft */
    const uint32_t assetId = (uint32_t)entry->armyAssetId;
    if (assetId >= ARM_0380_BUILDING_MDL0329 && assetId < ARM_0390_BUILDING_MDL0321) continue; /* walls, tank traps */
    const bool structure = definition->accelerationPerTick == 0;
    if (bestIsStructure && !structure) continue;
    ModelRuntimeNode *node = hostile->rootModelNodeOrSavedOffset.modelNode;
    const Q12 hx = (node->worldTransform).translation.x;
    const Q12 hy = (node->worldTransform).translation.y;
    int64_t score = AiImproved_ManhattanQ12(fromX,fromY,hx,hy);
    /* v17: a target struck three times in a row and still standing is left alone for five minutes (the strikes
       went to the same tower again and again without effect) */
    if (factionIndex >= 1 && factionIndex <= 7) {
      const AiImprovedFactionMemory *airMemory = &g_AiImprovedFactionMemory[factionIndex];
      if (airMemory->airAvoidUntilTick != 0 && AiImproved_GameTicks() < airMemory->airAvoidUntilTick &&
          AiImproved_ManhattanQ12(hx,hy,airMemory->airAvoidX,airMemory->airAvoidY) < 2 * (int64_t)Q12_ONE) {
        continue;
      }
    }
    const bool careful = AiImproved_Level() < AI_IMPROVED_AIR_ALL_BUILDINGS_LEVEL;
    if (careful && structure && assetId >= ARM_0340_BUILDING_MDL0314 && assetId < ARM_0380_BUILDING_MDL0329) {
      score += 20 * (int64_t)Q12_ONE; /* a tower */
    }
    if (structure && AiImproved_FactionBehaviour(factionIndex) == AI_BEHAVIOUR_SUPPLY_HUNTER &&
        AiImproved_IsSupplyOrHqAsset(assetId)) {
      score -= 40 * (int64_t)Q12_ONE;
    }
    AiRuntimeWorkspaceEntry *other = g_AiWorkspace02VisibleHostiles;
    for (uint32_t k = 0; careful && k < g_AiWorkspace02Count; k++, other++) {
      if (other->modelRuntime == nullptr || !AiImproved_IsAntiAircraftTower((uint32_t)other->armyAssetId)) continue;
      ModelRuntimeNode *otherNode = other->modelRuntime->rootModelNodeOrSavedOffset.modelNode;
      if (AiImproved_ManhattanQ12(hx,hy,(otherNode->worldTransform).translation.x,(otherNode->worldTransform).translation.y) <
          6 * (int64_t)Q12_ONE) {
        score += 30 * (int64_t)Q12_ONE;
      }
    }
    if ((structure && !bestIsStructure) || score < bestScore) {
      bestScore = score;
      bestIsStructure = structure;
      *outX = hx;
      *outY = hy;
      *outAssetId = assetId;
    }
  }
  return bestScore != INT64_MAX;
}

void AiImproved_LaunchAircraft(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_ExtrasActive() || !AiImproved_Module(AI_MODULE_AIRCRAFT) || factionIndex < 1 || factionIndex > 7 || !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (memory->aircraftLaunchValid != 0 &&
      AiImproved_TicksSince(now,memory->aircraftLaunchTick) < (int32_t)AI_IMPROVED_AIRCRAFT_LAUNCH_TICKS) {
    return;
  }
  AiStructureWorkspaceEntry *structure = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, structure++) {
    ModelRuntimeLinkedChildSpawnAndBuildView *pad = AiImproved_OwnPad(structure);
    if (pad == nullptr) continue;
    ModelRuntimeLinkedChildPendingSpawnCounts &pending = pad->linkedChildPendingSpawnCounts;
    if (pending.slot0 != 0 || pending.slot1 != 0 || pending.slot2 != 0) continue; /* a launch is under way */
    /* parked aircraft per lane (lane 0 Kraehe, 1 Habicht, 2 Adler, as the player's pad command) */
    const uint32_t flyingMask = ModelView_Cast<ArmyRuntimeLinkedChildMaskSlotView>(pad)->articulatedContact.
                                linkedChildSlotMaskState.linkedChildSlotMask;
    uint32_t parked[3] = {0,0,0};
    const int slots = AiImproved_PadSlotCount(pad);
    for (int k = 0; k < slots; k++) {
      const uint32_t id = (uint32_t)pad->completedSecondaryArmyAssetIds[k];
      if (id == 0 || (flyingMask & (1u << k)) != 0) continue;
      for (int lane = 0; lane < 3; lane++) {
        if (id == g_InGamePointerModePreviewArmyIds[lane == 0 ? 1 : (lane == 1 ? 2 : 4)]) parked[lane]++;
      }
    }
    if (parked[0] + parked[1] + parked[2] == 0) continue;
    ModelRuntimeNode *padNode = pad->rootModelNodeOrSavedOffset.modelNode;
    const Q12 padX = (padNode->worldTransform).translation.x;
    const Q12 padY = (padNode->worldTransform).translation.y;
    Q12 targetX;
    Q12 targetY;
    uint32_t targetAsset;
    if (!AiImproved_AircraftTarget(factionIndex,padX,padY,&targetX,&targetY,&targetAsset)) continue;
    /* the attack run heads from the airport toward the target (the aircraft come in from the own side) */
    const AngleTurn32 heading = (AngleTurn32)(FixedMath_Vector2AngleAndLength(targetY - padY,targetX - padX).angle &
                                              FIXED_ANGLE16_MASK);
    for (int lane = 0; lane < 3; lane++) {
      if (parked[lane] == 0) continue;
      pad->linkedChildSpawnInheritedState[lane].inheritedValue70 = (WorldMotionValue70)targetX;
      pad->linkedChildSpawnInheritedState[lane].inheritedValue74 = (WorldMotionValue74)targetY;
      pad->linkedChildSpawnInheritedState[lane].inheritedValue78 = (WorldMotionValue78)heading;
    }
    pending.slot0 = (uint8_t)parked[0];
    pending.slot1 = (uint8_t)parked[1];
    pending.slot2 = (uint8_t)parked[2];
    memory->aircraftLaunchValid = 1;
    memory->aircraftLaunchTick = now;
    if (memory->airSameCount != 0 &&
        AiImproved_ManhattanQ12(targetX,targetY,memory->airLastX,memory->airLastY) < 2 * (int64_t)Q12_ONE) {
      memory->airSameCount++;
    }
    else {
      memory->airSameCount = 1;
    }
    memory->airLastX = targetX;
    memory->airLastY = targetY;
    if (memory->airSameCount >= 3) {
      memory->airSameCount = 0;
      memory->airAvoidX = targetX;
      memory->airAvoidY = targetY;
      memory->airAvoidUntilTick = now + 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
      AiImproved_Log("Partei %d: dritter Luftangriff in Folge auf %d/%d, das Ziel bleibt danach fuenf Minuten liegen",
                     factionIndex,targetX / Q12_ONE,targetY / Q12_ONE);
    }
    AiImproved_Log("Partei %d: Luftangriff mit %u Flugzeugen (Kraehe %u, Habicht %u, Adler %u) von %d/%d auf ARM %u bei %d/%d",
                   factionIndex,parked[0] + parked[1] + parked[2],parked[0],parked[1],parked[2],padX / Q12_ONE,
                   padY / Q12_ONE,targetAsset,targetX / Q12_ONE,targetY / Q12_ONE);
  }
}

/* v17g: a pioneer vehicle of the planning faction is on the map, bought and waiting for a factory, or in production
   (a factory, class 13, busy with ARM 50: the asset it builds is the 25th word of its slot, as the producer line of
   the protocol shows it). The original only looks at the map, so a second one was bought while the first was
   still being built (Massiver Angriff, level 7: faction 2 bought two pioneers 32 seconds apart). */
static bool AiImproved_PioneerUnderWay()
{
  if (AiSecondaryWorkspace_HasEntryById(ARM_0050_UNIT_MDL0103) || AiImproved_CountRequestedAssets(ARM_0050_UNIT_MDL0103) != 0) {
    return true;
  }
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++) {
    ModelRuntimeSlot *slot = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
    if (slot == nullptr || slot->definitionOrSavedId.runtimeDefinition->runtimeClassId != MODEL_RUNTIME_CLASS_13) continue;
    const int *payload = reinterpret_cast<const int *>(slot);
    if (slot->classState.behaviorState != 0 && payload[24] == (int)ARM_0050_UNIT_MDL0103) {
      return true;
    }
  }
  return false;
}

bool AiImproved_PurchaseOverQuota(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind)
{
  if (!AiImproved_ExtrasActive() || kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) {
    return false;
  }
  if (AiImproved_IsAircraftAsset(entityId)) {
    if (factionIndex >= 1 && factionIndex <= 7) {
      AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
      if (memory->aircraftPurchaseValid != 0 &&
          AiImproved_TicksSince(AiImproved_GameTicks(),memory->aircraftPurchaseTick) <
            (int32_t)AI_IMPROVED_AIRCRAFT_PURCHASE_TICKS) {
        return true;
      }
    }
    return AiImproved_AircraftWanted(factionIndex) == 0;
  }
  if (entityId == ARM_0345_BUILDING_MDL0315) {
    return AiImproved_LaserCoilsWanted(factionIndex) == 0;
  }
  if (entityId == ARM_0104_UNIT_MDL0113) {
    return AiImproved_RadarUnitsWanted(factionIndex) == 0 && AiImproved_Level() >= AI_IMPROVED_RADAR_LEVEL;
  }
  /* v17g: one pioneer vehicle at a time, counted with the one in production, and at most two in ten minutes (a
     pioneer that is shot on its way is not replaced over and over) */
  if (entityId == ARM_0050_UNIT_MDL0103 && AiImproved_IsActive()) {
    if (AiImproved_PioneerUnderWay()) {
      return true;
    }
    if (factionIndex >= 1 && factionIndex <= 7) {
      const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
      if (memory->pioneerBuyTick[1] != 0 &&
          AiImproved_TicksSince(AiImproved_GameTicks(),memory->pioneerBuyTick[1]) <
            (int32_t)((AiImproved_Level() > AI_IMPROVED_LEVEL_HELL ? 3 : 10) * 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
        return true;
      }
    }
  }
  /* v17f: repair units only by their quota (AiImproved_RepairUnitsWanted), whatever list proposed them */
  if (AiImproved_IsRepairAsset(entityId) && AiImproved_RepairRulesActive()) {
    return AiImproved_RepairUnitsWanted(factionIndex) == 0;
  }
  return false;
}

uint32_t AiImproved_RadarUnitsWanted(FactionRuntimeIndex factionIndex)
{
  (void)factionIndex;
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_RADAR_LEVEL || !AiImproved_Module(AI_MODULE_RADAR)) {
    return 0;
  }
  const uint32_t quota = (uint32_t)(AiImproved_Level() - 1) / 2; /* 1 on levels 3 and 4, 2 on 5 and 6, 3 in Hell */
  const uint32_t own = AiImproved_CountOwnUnitsOfAsset(ARM_0104_UNIT_MDL0113);
  return quota > own ? quota - own : 0;
}

bool AiImproved_HandleRadarUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || AiImproved_Level() < AI_IMPROVED_RADAR_LEVEL || armyRuntime == nullptr ||
      armyRuntime->modelNodeRuntime == nullptr || (uint32_t)armyRuntime->armyAssetId != ARM_0104_UNIT_MDL0113) {
    return false;
  }
  Q12 homeX;
  Q12 homeY;
  Q12 threatX;
  Q12 threatY;
  /* nothing hostile seen yet: it explores like any scout */
  if (!AiImproved_FindHomePoint(&homeX,&homeY) || !AiImproved_NearestThreat(homeX,homeY,&threatX,&threatY)) {
    return false;
  }
  const int64_t dx = (int64_t)threatX - homeX;
  const int64_t dy = (int64_t)threatY - homeY;
  const int64_t distance = (int64_t)FixedMath_Vector2AngleAndLength((FixedMathVectorComponent32)dy,
                                                                    (FixedMathVectorComponent32)dx).length;
  if (distance <= 0) {
    return false;
  }
  int64_t postDistance = distance * AI_IMPROVED_RADAR_POST_SHARE_PERCENT / 100;
  if (postDistance > AI_IMPROVED_RADAR_POST_MAX_Q12) postDistance = AI_IMPROVED_RADAR_POST_MAX_Q12;
  const Q12 postX = (Q12)(homeX + dx * postDistance / distance);
  const Q12 postY = (Q12)(homeY + dy * postDistance / distance);
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    return true; /* on its way */
  }
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  if (AiImproved_ManhattanQ12(unitX,unitY,postX,postY) <= AI_IMPROVED_RADAR_POST_SLACK_Q12) {
    return true; /* at its post */
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
  ArmyRuntime_StartRoutedMoveCommand(postY,postX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  AiImproved_Log("Partei %d: Radar-Goliath %d faehrt auf Posten %d/%d (Gegner gesehen bei %d/%d)",factionIndex,
                 AiImproved_SlotIndex(armyRuntime),postX / Q12_ONE,postY / Q12_ONE,threatX / Q12_ONE,threatY / Q12_ONE);
  return true;
}

/* ---- v18n: a guard instead of a tower (ki.ini "wachen_statt_tuerme") ---- */

/* the guard post is given up when nothing waits any more for this long */
static constexpr uint32_t AI_IMPROVED_GUARD_HOLD_TICKS = 3 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* a guard not handled for this long (destroyed, taken into a group) frees the post for another unit */
static constexpr uint32_t AI_IMPROVED_GUARD_LOST_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;
/* a guard of the base side stands this far from home toward the nearest enemy */
static constexpr int64_t AI_IMPROVED_GUARD_BASE_POST_Q12 = 10 * (int64_t)Q12_ONE;

void AiImproved_NoteTowerNoPlace(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY)
{
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_GUARDS)) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  factionMemory->towerNoPlaceX = worldX;
  factionMemory->towerNoPlaceY = worldY;
  factionMemory->towerNoPlaceTick = now == 0 ? 1 : now;
}

/* Where the guard stands: at the remote source that misses its tower, at the source where the tower found no place,
   or, for the base, a little way from home toward the nearest enemy. False when no tower waits. */
static bool AiImproved_GuardPost(FactionRuntimeIndex factionIndex,Q12 *outX,Q12 *outY)
{
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const bool energyWait = AiImproved_Module(AI_MODULE_TOWER_LIMIT) && factionMemory->towerEnergyWaitTick != 0 &&
                          AiImproved_TicksSince(now,factionMemory->towerEnergyWaitTick) <
                          (int32_t)AI_IMPROVED_GUARD_HOLD_TICKS;
  const bool sourceNoPlace = factionMemory->sourceGuardFailedTick != 0 &&
                             AiImproved_TicksSince(now,factionMemory->sourceGuardFailedTick) <
                             (int32_t)AI_IMPROVED_GUARD_HOLD_TICKS;
  const bool baseNoPlace = factionMemory->towerNoPlaceTick != 0 &&
                           AiImproved_TicksSince(now,factionMemory->towerNoPlaceTick) <
                           (int32_t)AI_IMPROVED_GUARD_HOLD_TICKS;
  if (sourceNoPlace) {
    *outX = factionMemory->sourceGuardFailedX;
    *outY = factionMemory->sourceGuardFailedY;
    return true;
  }
  if (!energyWait && !baseNoPlace) {
    return false;
  }
  if (energyWait && AiImproved_CollectUnprotectedRemoteSources(factionIndex,outX,outY) != 0) {
    return true;
  }
  Q12 homeX;
  Q12 homeY;
  Q12 threatX;
  Q12 threatY;
  if (!AiImproved_FindHomePoint(&homeX,&homeY)) {
    return false;
  }
  if (baseNoPlace) {
    threatX = factionMemory->towerNoPlaceX;
    threatY = factionMemory->towerNoPlaceY;
  }
  else if (!AiImproved_NearestThreat(homeX,homeY,&threatX,&threatY)) {
    return false;
  }
  const int64_t dx = (int64_t)threatX - homeX;
  const int64_t dy = (int64_t)threatY - homeY;
  const int64_t distance = (int64_t)FixedMath_Vector2AngleAndLength((FixedMathVectorComponent32)dy,
                                                                    (FixedMathVectorComponent32)dx).length;
  if (distance <= 0) {
    return false;
  }
  const int64_t post = distance < AI_IMPROVED_GUARD_BASE_POST_Q12 ? distance : AI_IMPROVED_GUARD_BASE_POST_Q12;
  *outX = (Q12)(homeX + dx * post / distance);
  *outY = (Q12)(homeY + dy * post / distance);
  return true;
}

bool AiImproved_HandleGuardUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_GUARDS) || factionIndex < 1 || factionIndex > 7 ||
      armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t slotPlusOne = (uint32_t)AiImproved_SlotIndex(armyRuntime) + 1;
  const uint32_t now = AiImproved_GameTicks();
  if (factionMemory->guardSlotPlusOne != 0 && factionMemory->guardSlotPlusOne != slotPlusOne) {
    if (AiImproved_TicksSince(now,factionMemory->guardSeenTick) < (int32_t)AI_IMPROVED_GUARD_LOST_TICKS) {
      return false; /* another unit guards */
    }
    factionMemory->guardSlotPlusOne = 0; /* the guard is gone */
  }
  Q12 postX;
  Q12 postY;
  if (!AiImproved_GuardPost(factionIndex,&postX,&postY)) {
    if (factionMemory->guardSlotPlusOne == slotPlusOne) {
      factionMemory->guardSlotPlusOne = 0;
      AiImproved_Log("Partei %d: Wache %d nicht mehr noetig, zurueck in den Dienst",factionIndex,slotPlusOne - 1);
    }
    return false;
  }
  if (factionMemory->guardSlotPlusOne == 0) {
    /* the first free fighting unit takes the post: not in a group, not moving, armed, no special unit */
    const uint32_t assetId = (uint32_t)armyRuntime->armyAssetId;
    if (Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) ||
        Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || !AiImproved_ArmyArmed(armyRuntime) ||
        assetId == ARM_0050_UNIT_MDL0103 || assetId == ARM_0104_UNIT_MDL0113 || AiImproved_IsScoutAsset(assetId) ||
        AiImproved_IsRepairAsset(assetId) || assetId >= 300) {
      return false;
    }
    factionMemory->guardSlotPlusOne = slotPlusOne;
    AiImproved_Log("Partei %d: Einheit %d bewacht den Turmplatz bei %d/%d, bis dort ein Turm stehen kann",
                   factionIndex,slotPlusOne - 1,postX / Q12_ONE,postY / Q12_ONE);
  }
  factionMemory->guardSeenTick = now == 0 ? 1 : now;
  factionMemory->guardX = postX;
  factionMemory->guardY = postY;
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    return true; /* on its way */
  }
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  if (AiImproved_ManhattanQ12(unitX,unitY,postX,postY) <= AI_IMPROVED_RADAR_POST_SLACK_Q12) {
    return true; /* at its post: its own target search defends it */
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(postY,postX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  return true;
}

/* ---- help for an attacked ally (gefecht.ini "verbuendete_helfen") ---- */

/* the ally's alarm must have been over this long before the helpers go home */
static constexpr int32_t AI_IMPROVED_HELP_LINGER_TICKS = 30 * AI_IMPROVED_TICKS_PER_SECOND;
/* another place counts as a new one from this far on */
static constexpr int64_t AI_IMPROVED_HELP_MOVED_Q12 = 8 * (int64_t)Q12_ONE;
static constexpr uint32_t AI_IMPROVED_HELP_ORDERS = 6;

static bool AiImproved_EscortUnitFits(ArmyRuntimeSlot *armyRuntime);

bool AiImproved_HandleAllyHelpUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (factionIndex < 1 || factionIndex > 7 || armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr ||
      !Diplomacy_PartActive(DiplomacyPart::Help)) {
    return false;
  }
  const uint32_t slotPlusOne = (uint32_t)AiImproved_SlotIndex(armyRuntime) + 1;
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  AiImprovedHelper *helper = nullptr;
  AiImprovedHelper *freeHelper = nullptr;
  uint32_t helpers = 0;
  for (AiImprovedHelper &entry : g_AiImprovedHelpers[factionIndex]) {
    if (entry.slotPlusOne != 0 && entry.slotPlusOne != slotPlusOne &&
        AiImproved_TicksSince(now,entry.seenTick) >= (int32_t)(30 * AI_IMPROVED_TICKS_PER_SECOND)) {
      entry.slotPlusOne = 0; /* lost */
    }
    if (entry.slotPlusOne == slotPlusOne) helper = &entry;
    if (entry.slotPlusOne != 0) helpers++;
    else if (freeHelper == nullptr) freeHelper = &entry;
  }
  FactionRuntimeIndex ally = 0;
  Q12 placeX = 0;
  Q12 placeY = 0;
  const bool wanted = Diplomacy_HelpWanted(factionIndex,&ally,&placeX,&placeY);
  if (helper == nullptr) {
    if (!wanted || freeHelper == nullptr || helpers >= Diplomacy_HelperLimit(factionIndex) ||
        Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || !AiImproved_EscortUnitFits(armyRuntime)) {
      return false;
    }
    helper = freeHelper;
    *helper = AiImprovedHelper{};
    helper->slotPlusOne = slotPlusOne;
    helper->x = placeX;
    helper->y = placeY;
    if (helpers == 0) {
      AiImproved_Log("Partei %d: Hilfe fuer den Verbuendeten Partei %d bei %d/%d",factionIndex,ally,placeX / Q12_ONE,
                     placeY / Q12_ONE);
      Diplomacy_NoteHelpSent(factionIndex,ally);
    }
  }
  helper->seenTick = now;
  if (wanted) {
    helper->wantedTick = now;
    if (AiImproved_ManhattanQ12(placeX,placeY,helper->x,helper->y) > AI_IMPROVED_HELP_MOVED_Q12) {
      helper->x = placeX;
      helper->y = placeY;
      helper->orders = 0;
      helper->orderTick = 0;
    }
  }
  /* its own base under attack, taken into an attack group, or the fight is over: back to the usual duty */
  if (g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0 ||
      Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) ||
      AiImproved_TicksSince(now,helper->wantedTick) >= AI_IMPROVED_HELP_LINGER_TICKS ||
      helper->orders >= AI_IMPROVED_HELP_ORDERS) {
    helper->slotPlusOne = 0;
    return false;
  }
  /* a place of its own around the middle, as at the gathering place */
  static const int8_t offsets[8][2] = {{2,0},{-2,0},{0,2},{0,-2},{2,2},{-2,-2},{2,-2},{-2,2}};
  const uint32_t spot = (uint32_t)(helper - g_AiImprovedHelpers[factionIndex]) & 7;
  const Q12 goalX = helper->x + offsets[spot][0] * (Q12)Q12_ONE;
  const Q12 goalY = helper->y + offsets[spot][1] * (Q12)Q12_ONE;
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  if (AiImproved_ManhattanQ12(unitX,unitY,goalX,goalY) <= 5 * (int64_t)Q12_ONE) {
    return true; /* there: its own target search fights */
  }
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
      (helper->orderTick != 0 &&
       AiImproved_TicksSince(now,helper->orderTick) < (int32_t)(10 * AI_IMPROVED_TICKS_PER_SECOND))) {
    return true;
  }
  helper->orderTick = now;
  helper->orders++;
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(goalY,goalX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  return true;
}

/* ---- levels 8 and up: every deposit is held (Jan's wish of 29.12.2026) ----
   "auch die freien Ressourcen mit Fahrzeugen oder Gebaeuden besetzen und auch mega beschuetzen": armed units stand at
   the faction's own mines and pumps outside the base and at the free deposits it knows (outside foreign land), until a
   mine or pump can stand there; then they stay as its guard, beside the towers (AiImproved_RemoteSourceTowersWanted).
   They join no attack group. Off with ki.ini "wachen_statt_tuerme". */
static constexpr int64_t AI_IMPROVED_GARRISON_SAME_Q12 = 5 * (int64_t)Q12_ONE;
static constexpr uint32_t AI_IMPROVED_GARRISON_ORDERS = 8;

static void AiImproved_CollectGarrisonPosts(FactionRuntimeIndex factionIndex,AiImprovedGarrison *garrison,uint32_t now)
{
  if (garrison->postTick != 0 &&
      AiImproved_TicksSince(now,garrison->postTick) < (int32_t)(10 * AI_IMPROVED_TICKS_PER_SECOND)) {
    return;
  }
  Q12 baseX;
  Q12 baseY;
  if (!AiImproved_FactionBaseCentre(&baseX,&baseY)) {
    return;
  }
  garrison->postTick = now;
  garrison->postCount = 0;
  auto add = [&](Q12 x,Q12 y,bool own) {
    if (garrison->postCount >= AI_IMPROVED_GARRISON_POSTS ||
        AiImproved_ManhattanQ12(baseX,baseY,x,y) < AI_IMPROVED_REMOTE_SOURCE_Q12) {
      return;
    }
    for (uint32_t i = 0; i < garrison->postCount; i++) {
      if (AiImproved_ManhattanQ12(garrison->posts[i].x,garrison->posts[i].y,x,y) < AI_IMPROVED_GARRISON_SAME_Q12) return;
    }
    for (uint32_t i = 0; i < AI_IMPROVED_GARRISON_FAILED; i++) {
      if (garrison->failedTick[i] != 0 &&
          AiImproved_TicksSince(now,garrison->failedTick[i]) < (int32_t)(10 * 60 * AI_IMPROVED_TICKS_PER_SECOND) &&
          AiImproved_ManhattanQ12(garrison->failed[i].x,garrison->failed[i].y,x,y) < AI_IMPROVED_GARRISON_SAME_Q12) {
        return;
      }
    }
    garrison->posts[garrison->postCount++] = AiImprovedGarrisonPost{x,y,own};
  };
  const AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
  for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
    ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
    if (structure == nullptr ||
        (entry->armyAssetId != ARM_0330_BUILDING_MDL0303 && entry->armyAssetId != ARM_0332_BUILDING_MDL0302)) continue;
    const ModelRuntimeNode *node = structure->rootModelNodeOrSavedOffset.modelNode;
    add((node->worldTransform).translation.x,(node->worldTransform).translation.y,true);
  }
  const AiTerrainFeatureWorkspaceEntry *site = g_AiWorkspace08TerrainFeatureSites;
  for (uint32_t i = 0; i < g_AiWorkspace08Count; i++, site++) {
    const FieldGridCell *cell = site->cell;
    if (cell == nullptr || AiImproved_InForeignTerritory(cell->worldX,cell->worldY)) continue;
    add(cell->worldX,cell->worldY,false);
  }
}

bool AiImproved_HandleGarrisonUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL || !AiImproved_Module(AI_MODULE_GUARDS) || factionIndex < 1 ||
      factionIndex > 7 || !AiImproved_IsAiFaction(factionIndex) || armyRuntime == nullptr ||
      armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  AiImprovedGarrison *garrison = &g_AiImprovedGarrisons[factionIndex];
  const uint32_t slotPlusOne = (uint32_t)AiImproved_SlotIndex(armyRuntime) + 1;
  const uint32_t now = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
  AiImproved_CollectGarrisonPosts(factionIndex,garrison,now);
  AiImprovedGarrisonUnit *unit = nullptr;
  AiImprovedGarrisonUnit *freeUnit = nullptr;
  uint32_t units = 0;
  for (AiImprovedGarrisonUnit &entry : garrison->units) {
    if (entry.slotPlusOne != 0 && entry.slotPlusOne != slotPlusOne &&
        AiImproved_TicksSince(now,entry.seenTick) >= (int32_t)(30 * AI_IMPROVED_TICKS_PER_SECOND)) {
      entry.slotPlusOne = 0; /* lost, or back in the base for repair */
    }
    if (entry.slotPlusOne == slotPlusOne) unit = &entry;
    if (entry.slotPlusOne != 0) units++;
    else if (freeUnit == nullptr) freeUnit = &entry;
  }
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  if (unit != nullptr) {
    bool held = false;
    for (uint32_t i = 0; i < garrison->postCount && !held; i++) {
      held = AiImproved_ManhattanQ12(garrison->posts[i].x,garrison->posts[i].y,unit->x,unit->y) <
             AI_IMPROVED_GARRISON_SAME_Q12;
    }
    if (!held) {
      unit->slotPlusOne = 0; /* the mine is lost or the deposit taken by another faction */
      return false;
    }
  }
  else {
    /* levels 8, 9, 10: 3, 4 and 6 units at each post, and at most a third (level 10: half) of the army */
    static const uint32_t s_Guards[AI_IMPROVED_LEVEL_MAXIMUM - AI_IMPROVED_LEVEL_HELL] = {3,4,6};
    const uint32_t wanted = s_Guards[AiImproved_Level() - AI_IMPROVED_LEVEL_INFERNO];
    const uint32_t most = g_AiWorkspace01Count / (AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT ? 2 : 3);
    if (garrison->postCount == 0 || freeUnit == nullptr || units >= most ||
        g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0 ||
        Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || !AiImproved_EscortUnitFits(armyRuntime)) {
      return false;
    }
    /* the post with the fewest guards, the nearest of those */
    const AiImprovedGarrisonPost *best = nullptr;
    uint32_t bestGuards = wanted;
    int64_t bestDistance = INT64_MAX;
    for (uint32_t i = 0; i < garrison->postCount; i++) {
      const AiImprovedGarrisonPost &post = garrison->posts[i];
      uint32_t guards = 0;
      for (const AiImprovedGarrisonUnit &entry : garrison->units) {
        if (entry.slotPlusOne != 0 &&
            AiImproved_ManhattanQ12(entry.x,entry.y,post.x,post.y) < AI_IMPROVED_GARRISON_SAME_Q12) guards++;
      }
      const int64_t distance = AiImproved_ManhattanQ12(unitX,unitY,post.x,post.y);
      if (guards < bestGuards || (guards == bestGuards && guards < wanted && distance < bestDistance)) {
        best = &post;
        bestGuards = guards;
        bestDistance = distance;
      }
    }
    if (best == nullptr) {
      return false;
    }
    unit = freeUnit;
    *unit = AiImprovedGarrisonUnit{};
    unit->slotPlusOne = slotPlusOne;
    unit->x = best->x;
    unit->y = best->y;
    AiImproved_Log("Partei %d: Einheit %d besetzt %s bei %d/%d (%u von %u, %u Einheiten an %u Vorkommen)",factionIndex,
                   slotPlusOne - 1,best->own ? "die eigene Quelle" : "das freie Vorkommen",best->x / Q12_ONE,
                   best->y / Q12_ONE,bestGuards + 1,wanted,units + 1,garrison->postCount);
  }
  unit->seenTick = now;
  /* a place around the deposit, which stays free for the mine or pump */
  static const int8_t offsets[8][2] = {{4,0},{-4,0},{0,4},{0,-4},{3,3},{-3,-3},{3,-3},{-3,3}};
  const uint32_t spot = (uint32_t)(unit - garrison->units) & 7;
  const Q12 goalX = unit->x + offsets[spot][0] * (Q12)Q12_ONE;
  const Q12 goalY = unit->y + offsets[spot][1] * (Q12)Q12_ONE;
  if (AiImproved_ManhattanQ12(unitX,unitY,goalX,goalY) <= 5 * (int64_t)Q12_ONE) {
    unit->orders = 0;
    return true; /* there: its own target search fights */
  }
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) ||
      (unit->orderTick != 0 &&
       AiImproved_TicksSince(now,unit->orderTick) < (int32_t)(10 * AI_IMPROVED_TICKS_PER_SECOND))) {
    return true;
  }
  if (unit->orders >= AI_IMPROVED_GARRISON_ORDERS) {
    /* no way there: the post rests for ten minutes */
    const uint32_t slot = garrison->failedNext++ % AI_IMPROVED_GARRISON_FAILED;
    garrison->failed[slot] = AiImprovedGarrisonPost{unit->x,unit->y,false};
    garrison->failedTick[slot] = now;
    garrison->postTick = 0;
    AiImproved_Log("Partei %d: Vorkommen bei %d/%d nicht erreichbar, 10 Minuten zurueckgestellt",factionIndex,
                   unit->x / Q12_ONE,unit->y / Q12_ONE);
    unit->slotPlusOne = 0;
    return false;
  }
  unit->orderTick = now;
  unit->orders++;
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(goalY,goalX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  return true;
}

/* ---- v18n: new units drive to the gathering place (ki.ini "sammelpunkt_einheiten") ---- */

/* ki.ini "sammeln_draussen" (the user's wish of 29.12.2026), from level 5: a base behind a narrow place gathers its
   army beyond it. Three of four new units drive out at once, one after the other, the fourth stays as a guard; the
   attack then starts from outside instead of pushing the whole army through at the same moment. The place lies at
   least 5 fields beyond the first narrow section of the way to the nearest hostile base, beside the way, with room
   for the army, and out of the reach of the other side's buildings. */
struct AiImprovedOutsidePlace {
  bool tried = false;
  bool found = false;
  Q12 x = 0;
  Q12 y = 0;
  uint32_t tick = 0;
  uint32_t units = 0;
};
static AiImprovedOutsidePlace g_AiImprovedOutside[8];
static constexpr uint32_t AI_IMPROVED_OUTSIDE_AGAIN_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr int64_t AI_IMPROVED_OUTSIDE_FOE_Q12 = 20 * (int64_t)Q12_ONE;

static void AiImproved_ForgetOutsidePlace(int factionIndex)
{
  g_AiImprovedOutside[factionIndex] = AiImprovedOutsidePlace();
}

static bool AiImproved_OutsideNearFoe(int factionIndex,Q12 x,Q12 y)
{
  const int64_t reach = AI_IMPROVED_OUTSIDE_FOE_Q12;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    const int other = g_AiImprovedHeadquartersFaction[i];
    if (other == factionIndex || g_AiImprovedHeadquartersPioneer[i] || AiImproved_FactionsFriendly(factionIndex,other)) continue;
    const int64_t dx = (int64_t)g_AiImprovedHeadquartersX[i] - x;
    const int64_t dy = (int64_t)g_AiImprovedHeadquartersY[i] - y;
    if (dx * dx + dy * dy < reach * reach) return true;
  }
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++) {
    ModelRuntimeSlot *hostile = g_AiWorkspace02VisibleHostiles[i].modelRuntime;
    ArmyRuntimeSlot *army = hostile != nullptr ? hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime : nullptr;
    if (army == nullptr || army->modelNodeRuntime == nullptr || !AiImproved_IsDefenceBuilding(army->armyAssetId)) continue;
    const int64_t dx = (int64_t)(army->modelNodeRuntime->worldTransform).translation.x - x;
    const int64_t dy = (int64_t)(army->modelNodeRuntime->worldTransform).translation.y - y;
    if (dx * dx + dy * dy < reach * reach) return true;
  }
  return false;
}

static void AiImproved_ChooseOutsidePlace(int factionIndex)
{
  AiImprovedOutsidePlace &place = g_AiImprovedOutside[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  if (place.tried && AiImproved_TicksSince(now,place.tick) < (int32_t)AI_IMPROVED_OUTSIDE_AGAIN_TICKS) {
    return;
  }
  const bool before = place.found;
  const Q12 beforeX = place.x;
  const Q12 beforeY = place.y;
  place.tried = true;
  place.tick = now;
  place.found = false;
  int home = -1;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    if (g_AiImprovedHeadquartersFaction[i] == factionIndex && !g_AiImprovedHeadquartersPioneer[i] &&
        g_AiImprovedHeadquartersSlot[i] != AI_IMPROVED_START_AREA_SLOT &&
        g_AiImprovedHeadquartersSlot[i] != AI_IMPROVED_LOST_HQ_SLOT &&
        (home < 0 || g_AiImprovedHeadquartersSlot[i] < g_AiImprovedHeadquartersSlot[home])) {
      home = (int)i;
    }
  }
  if (home < 0) return;
  const Q12 homeX = g_AiImprovedHeadquartersX[home];
  const Q12 homeY = g_AiImprovedHeadquartersY[home];
  int foe = -1;
  double nearest = 1e300;
  for (uint32_t i = 0; i < g_AiImprovedHeadquartersCount; i++) {
    const int other = g_AiImprovedHeadquartersFaction[i];
    if (other == factionIndex || g_AiImprovedHeadquartersPioneer[i] || AiImproved_FactionsFriendly(factionIndex,other)) continue;
    const double dx = (double)g_AiImprovedHeadquartersX[i] - homeX;
    const double dy = (double)g_AiImprovedHeadquartersY[i] - homeY;
    if (dx * dx + dy * dy < nearest) {
      nearest = dx * dx + dy * dy;
      foe = (int)i;
    }
  }
  Q12 wayX[24];
  Q12 wayY[24];
  const int count = foe < 0 ? 0 : Lines_WayBeyondNarrow(homeX,homeY,g_AiImprovedHeadquartersX[foe],
                                                       g_AiImprovedHeadquartersY[foe],wayX,wayY,24);
  const FieldGridAsset *grid = g_InGameRuntimeRoot->worldRuntime.fieldGrid;
  if (count == 0 || grid == nullptr) {
    if (!before && place.units == 0) {
      place.units = 1;
      AiImproved_Log("Partei %d: keine Engstelle vor der Basis mit Platz dahinter, Armee sammelt sich in der Basis",factionIndex);
    }
    return;
  }
  /* the widest even ground 2 to 7 fields beside that part of the way */
  double bestScore = -1e300;
  const uint32_t width = grid->gridWidth;
  const uint32_t cells = width * grid->gridHeight;
  const int64_t radius = AI_IMPROVED_GATHERING_RADIUS_Q12;
  for (uint32_t c = 0; c < cells; c++) {
    const FieldGridCell *cell = &grid->cells[c];
    double toWay = 1e300;
    int step = 0;
    for (int i = 0; i < count; i++) {
      const double d = hypot((double)cell->worldX - wayX[i],(double)cell->worldY - wayY[i]) / (double)Q12_ONE;
      if (d < toWay) {
        toWay = d;
        step = i;
      }
    }
    if (toWay < 2.0 || toWay > 7.0 || AiImproved_GatheringField(grid,c) != 0) continue;
    const int row = (int)(c / width);
    const int column = (int)(c % width);
    uint32_t fields = 0;
    uint32_t even = 0;
    bool closed = false;
    for (int r = row - 8; r <= row + 8 && !closed; r++) {
      for (int col = column - 8; col <= column + 8 && !closed; col++) {
        if (r < 0 || col < 0 || r >= (int)grid->gridHeight || col >= (int)width) {
          closed = true;
          break;
        }
        const uint32_t index = (uint32_t)r * width + (uint32_t)col;
        const int64_t ex = (int64_t)grid->cells[index].worldX - cell->worldX;
        const int64_t ey = (int64_t)grid->cells[index].worldY - cell->worldY;
        if (ex * ex + ey * ey > radius * radius) continue;
        fields++;
        even += AiImproved_GatheringField(grid,index) == 0 ? 1u : 0u;
      }
    }
    if (closed || even * 10 < fields * 7 || AiImproved_OutsideNearFoe(factionIndex,cell->worldX,cell->worldY)) continue;
    const double score = 10.0 * even / fields - 0.5 * step - fabs(toWay - 4.0);
    if (score > bestScore) {
      bestScore = score;
      place.found = true;
      place.x = cell->worldX;
      place.y = cell->worldY;
    }
  }
  if (!place.found && !before && place.units == 0) {
    place.units = 1;
    AiImproved_Log("Partei %d: hinter der Engstelle bei %d/%d kein sicherer ebener Platz, Armee sammelt sich in der Basis",
                   factionIndex,(int)(wayX[0] / Q12_ONE),(int)(wayY[0] / Q12_ONE));
  }
  if (place.found && (!before || place.x != beforeX || place.y != beforeY)) {
    AiImproved_Log("Partei %d: Armee sammelt sich hinter der Engstelle bei %d/%d (%d Felder vom HQ), jede vierte "
                   "Einheit bleibt als Wache",factionIndex,(int)(place.x / Q12_ONE),(int)(place.y / Q12_ONE),
                   (int)(hypot((double)place.x - homeX,(double)place.y - homeY) / (double)Q12_ONE));
  }
}

static void AiImproved_DriveOutside(const AiImprovedOutsidePlace &place,int index,ArmyRuntimeSlot *armyRuntime)
{
  Q12 spotX = place.x;
  Q12 spotY = place.y;
  ModelDefinition *definition = AiImproved_RootDefinition(armyRuntime);
  if (definition == nullptr || !ArmyFormation_GroupSpot(index % 97,definition,place.x,place.y,&spotX,&spotY)) {
    spotX = place.x;
    spotY = place.y;
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(spotY,spotX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  AiImproved_RestartMovementClock(armyRuntime);
  g_AiImprovedUnitMemory[index].outsideTick = AiImproved_GameTicks() == 0 ? 1 : AiImproved_GameTicks();
}

/* sends the unit to the place outside; false: it stays with the place in the base */
static bool AiImproved_SendOutside(int factionIndex,int index,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_Settings().gatherOutside || AiImproved_JamRulesOff() || AiImproved_Level() < AI_IMPROVED_LEVEL_FULL_ECONOMY) {
    return false;
  }
  AiImproved_ChooseOutsidePlace(factionIndex);
  AiImprovedOutsidePlace &place = g_AiImprovedOutside[factionIndex];
  if (!place.found || g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0) {
    return false; /* no such place, or the base is attacked */
  }
  if (place.units++ % 4 == 3) {
    return false; /* the guard */
  }
  AiImproved_DriveOutside(place,index,armyRuntime);
  return true;
}

/* A unit of the army outside without work stays there, or drives back there after an attack. Until 29.12.2026 those that
   were too few for an attack were called back to the guard posts of the base, through the narrow section again
   (hansolo 7, level 8: faction 1 attacked 3 times instead of 29). An attack on the base still calls them. */
static bool AiImproved_KeepsOutside(int factionIndex,ArmyRuntimeSlot *army)
{
  const int index = AiImproved_SlotIndex(army);
  if (index < 0 || g_AiImprovedUnitMemory[index].outsideTick == 0) {
    return false;
  }
  AiImprovedUnitMemory &memory = g_AiImprovedUnitMemory[index];
  const AiImprovedOutsidePlace &place = g_AiImprovedOutside[factionIndex];
  if (!place.found || g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown != 0) {
    return false;
  }
  const uint32_t now = AiImproved_GameTicks();
  const int64_t reach = 9 * (int64_t)Q12_ONE;
  if (AiImproved_TicksSince(now,memory.outsideTick) >= (int32_t)AI_IMPROVED_GUARD_TRAVEL_TICKS &&
      AiImproved_DistanceSquaredQ12((army->modelNodeRuntime->worldTransform).translation.x,
                                    (army->modelNodeRuntime->worldTransform).translation.y,place.x,place.y) > reach * reach) {
    AiImproved_DriveOutside(place,index,army);
  }
  return true;
}

bool AiImproved_HandleRallyUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_RALLY_UNITS) || factionIndex < 1 || factionIndex > 7 ||
      armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr) {
    return false;
  }
  const int index = AiImproved_SlotIndex(armyRuntime);
  if (index < 0 || g_AiImprovedUnitMemory[index].rallyDue == 0) {
    return false;
  }
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    return false; /* still leaving its factory */
  }
  g_AiImprovedUnitMemory[index].rallyDue = 0; /* one drive only, then the usual duty */
  if (!AiImproved_GatheringModuleActive()) {
    return false;
  }
  const AiImprovedGatheringPlace &place = g_AiImprovedGathering[factionIndex];
  const uint32_t assetId = (uint32_t)armyRuntime->armyAssetId;
  if (Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) ||
      !AiImproved_ArmyArmed(armyRuntime) || assetId == ARM_0050_UNIT_MDL0103 || assetId == ARM_0104_UNIT_MDL0113 ||
      AiImproved_IsScoutAsset(assetId) || AiImproved_IsRepairAsset(assetId) || assetId >= 300) {
    return false;
  }
  if (AiImproved_SendOutside((int)factionIndex,index,armyRuntime)) {
    return true;
  }
  if (!place.found) {
    return false;
  }
  /* a spot of its own in the place: eight around the middle, two units apart */
  static const int8_t offsets[8][2] = {{2,0},{-2,0},{0,2},{0,-2},{1,1},{-1,-1},{1,-1},{-1,1}};
  const Q12 spotX = place.x + offsets[index & 7][0] * (Q12)Q12_ONE;
  const Q12 spotY = place.y + offsets[index & 7][1] * (Q12)Q12_ONE;
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(spotY,spotX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  return true;
}

/* ---- v18o: parked units leave the drop shape (ki.ini "tropfenform_ausfahren", in 18n "noch nicht drin") ----
   The drop shape keeps the AI's buildings out of the lane in front of a factory door; its units still stopped in it
   (a new unit stops just outside the door) and blocked the next ones. A unit of the AI that stands still, belongs to
   no group and is no special unit drives out of it once it stands in the shape: to its own spot on the gathering
   place when there is one outside the shape, else 2 fields beyond the shape's tip, straight out of the door. At most
   once every 20 seconds per unit. */
static constexpr uint32_t AI_IMPROVED_DROP_EXIT_TICKS = 20 * AI_IMPROVED_TICKS_PER_SECOND;

bool AiImproved_HandleDropShapeUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_DropShapeActive() || !AiImproved_Module(AI_MODULE_DROP_SHAPE_EXIT) || factionIndex < 1 ||
      factionIndex > 7 || armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr ||
      g_AiImprovedPlanningFaction != (int)factionIndex) {
    return false;
  }
  const uint32_t assetId = (uint32_t)armyRuntime->armyAssetId;
  if (Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) ||
      Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE) || assetId >= 300 ||
      assetId == ARM_0050_UNIT_MDL0103 || AiImproved_IsAircraftAsset(assetId)) {
    return false;
  }
  const int index = AiImproved_SlotIndex(armyRuntime);
  if (index < 0) {
    return false;
  }
  AiImprovedUnitMemory *unitMemory = &g_AiImprovedUnitMemory[index];
  const uint32_t now = AiImproved_GameTicks();
  if (unitMemory->dropShapeTick != 0 &&
      AiImproved_TicksSince(now,unitMemory->dropShapeTick) < (int32_t)AI_IMPROVED_DROP_EXIT_TICKS) {
    return false;
  }
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  Q12 exitX;
  Q12 exitY;
  if (!AiConstruction_PointInDropShape(unitX,unitY,&exitX,&exitY)) {
    return false;
  }
  unitMemory->dropShapeTick = now == 0 ? 1 : now;
  /* the gathering place, a spot of its own there (as AiImproved_HandleRallyUnit), when that lies outside the shapes */
  if (AiImproved_GatheringModuleActive() && g_AiImprovedGathering[factionIndex].found) {
    static const int8_t offsets[8][2] = {{2,0},{-2,0},{0,2},{0,-2},{1,1},{-1,-1},{1,-1},{-1,1}};
    const Q12 spotX = g_AiImprovedGathering[factionIndex].x + offsets[index & 7][0] * (Q12)Q12_ONE;
    const Q12 spotY = g_AiImprovedGathering[factionIndex].y + offsets[index & 7][1] * (Q12)Q12_ONE;
    Q12 ignoredX;
    Q12 ignoredY;
    if (!AiConstruction_PointInDropShape(spotX,spotY,&ignoredX,&ignoredY)) {
      exitX = spotX;
      exitY = spotY;
    }
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (factionMemory->dropExitLogTick == 0 ||
      AiImproved_TicksSince(now,factionMemory->dropExitLogTick) >= (int32_t)(60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    factionMemory->dropExitLogTick = now == 0 ? 1 : now;
    AiImproved_Log("Partei %d: Einheit %d stand vor dem Fabriktor bei %d/%d, faehrt nach %d/%d",factionIndex,index,
                   unitX / Q12_ONE,unitY / Q12_ONE,exitX / Q12_ONE,exitY / Q12_ONE);
  }
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
  ArmyRuntime_StartRoutedMoveCommand(exitY,exitX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  return true;
}

/* ---- v18n: artillery fires on known positions (ki.ini "beschuss") ---- */

/* Haubitze, Moerser and Artillerie (the user's list of 01.12.2026): Dingo, Dachs, Goliath, Hornisse, Orkan, Taifun */
static bool AiImproved_IsArtilleryAsset(uint32_t assetId)
{
  return assetId == ARM_0012_UNIT_MDL0101 || assetId == ARM_0060_UNIT_MDL0111 || assetId == ARM_0101_UNIT_MDL0113 ||
         assetId == ARM_0220_UNIT_MDL0133 || assetId == ARM_0260_UNIT_MDL0152 || assetId == ARM_0280_UNIT_MDL0151;
}

/* An artillery unit of the AI takes a hostile tower it has seen within its reach as its target before anything else
   (its group then meets fewer towers). nullptr = no such tower; the usual target choice goes on. */
ArmyRuntimeSlot *AiImproved_BombardTarget(ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_BOMBARD) || armyRuntime == nullptr ||
      armyRuntime->modelNodeRuntime == nullptr || !AiImproved_IsAiFaction(armyRuntime->factionIndex) ||
      !AiImproved_IsArtilleryAsset((uint32_t)armyRuntime->armyAssetId) || armyRuntime->weaponRangeQ12 <= 0) {
    return nullptr;
  }
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  const int64_t reachQ12 = (int64_t)armyRuntime->weaponRangeQ12;
  ArmyRuntimeSlot *best = nullptr;
  int64_t bestDistance = INT64_MAX;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace02VisibleHostiles;
  for (uint32_t i = 0; i < g_AiWorkspace02Count; i++, entry++) {
    ModelRuntimeSlot *hostile = entry->modelRuntime;
    if (hostile == nullptr) continue;
    ArmyRuntimeSlot *hostileArmy = hostile->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (hostileArmy == nullptr || !AiImproved_IsDefenceBuilding(hostileArmy->armyAssetId) ||
        hostileArmy->armyAssetId == ARM_0340_BUILDING_MDL0314 || hostileArmy->factionIndex == armyRuntime->factionIndex ||
        AiImproved_FactionsFriendly(armyRuntime->factionIndex,hostileArmy->factionIndex) ||
        Any(hostile->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED) ||
        AiImproved_GraceShieldsBuilding((FactionRuntimeIndex)armyRuntime->factionIndex,hostileArmy)) {
      continue;
    }
    /* This runs in every simulation step, but the workspace is as old as the last planning pass: a tower
       destroyed since then has lost its node (crash reports of 24.12.2026, read of address 0x94). */
    ModelRuntimeNode *node = hostile->rootModelNodeOrSavedOffset.modelNode;
    if (node == nullptr) continue;
    const int64_t dx = (int64_t)(node->worldTransform).translation.x - unitX;
    const int64_t dy = (int64_t)(node->worldTransform).translation.y - unitY;
    const int64_t distanceSquared = dx * dx + dy * dy;
    if (distanceSquared > reachQ12 * reachQ12 || distanceSquared >= bestDistance) continue;
    bestDistance = distanceSquared;
    best = hostileArmy;
  }
  if (best != nullptr) {
    AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[armyRuntime->factionIndex & 7];
    if (factionMemory->bombardLogged == 0) {
      factionMemory->bombardLogged = 1;
      AiImproved_Log("Partei %d: Artillerie (ARM %u) beschiesst einen gesehenen Turm (ARM %u)",armyRuntime->factionIndex,
                     (unsigned)armyRuntime->armyAssetId,(unsigned)best->armyAssetId);
    }
  }
  return best;
}

/* ---- v18n: an escort for the pioneer (ki.ini "geleitschutz") ---- */

/* the user's wish of 01.12.2026: from level 2 on, level + 2 units; Dachs or Wolf (level 2-3), Panther, Hornisse
   or Orang (4-5), Gorilla, Hummel or Goliath (6-7), each when researched, else the next weaker ones */
struct AiImprovedEscortRange {
  uint16_t first;
  uint16_t last;
};
static const AiImprovedEscortRange s_AiImprovedEscortTypes[3][3] = {
  {{ARM_0060_UNIT_MDL0111,ARM_0066_UNIT_MDL0111},{ARM_0030_UNIT_MDL0102,ARM_0037_UNIT_MDL0102},{0,0}},
  {{ARM_0080_UNIT_MDL0112,ARM_0087_UNIT_MDL0112},{ARM_0200_UNIT_MDL0131,ARM_0206_UNIT_MDL0131},
   {ARM_0130_UNIT_MDL0121,ARM_0138_UNIT_MDL0121}},
  {{ARM_0150_UNIT_MDL0122,ARM_0156_UNIT_MDL0122},{ARM_0220_UNIT_MDL0133,ARM_0223_UNIT_MDL0133},
   {ARM_0100_UNIT_MDL0113,ARM_0103_UNIT_MDL0113}},
};
/* the escort stays this close to the pioneer and drives this far ahead of it */
static constexpr int64_t AI_IMPROVED_ESCORT_MAX_DISTANCE_Q12 = 5 * (int64_t)Q12_ONE;
static constexpr int64_t AI_IMPROVED_ESCORT_AHEAD_Q12 = 2 * (int64_t)Q12_ONE;
/* at the new site it waits for a tower, at most this long */
static constexpr uint32_t AI_IMPROVED_ESCORT_GUARD_TICKS = 5 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

static uint32_t AiImproved_EscortWanted()
{
  const int level = AiImproved_Level();
  /* Hell's nine are all the memory holds: a larger number would be bought for without end */
  return level >= 2 ? std::min<uint32_t>((uint32_t)level + 2,AI_IMPROVED_ESCORT_MAX) : 0;
}

/* the user's wish of 28.12.2026: while the faction has no Xenite mine its pioneer drives without an escort, so
   nothing is bought or held for it before the first income */
static bool AiImproved_EscortAllowed()
{
  return AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) != 0;
}

/* the pioneer the escort goes with: the one sent last, while it lives (nullptr = none) */
static ArmyRuntimeSlot *AiImproved_EscortedPioneer(FactionRuntimeIndex factionIndex)
{
  const AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (factionMemory->pioneerSentCount == 0 || factionMemory->pioneerSentSlot < 0 ||
      factionMemory->pioneerSentSlot >= ARMY_RUNTIME_SLOT_COUNT || g_ArmyRuntimeSlots == nullptr ||
      AiImproved_TicksSince(AiImproved_GameTicks(),factionMemory->pioneerSentTick) >= (int32_t)AI_IMPROVED_PIONEER_SENT_TICKS) {
    return nullptr;
  }
  ArmyRuntimeSlot *pioneer = &g_ArmyRuntimeSlots[factionMemory->pioneerSentSlot];
  if (pioneer->armyAssetId != ARM_0050_UNIT_MDL0103 || (int)pioneer->factionIndex != (int)factionIndex ||
      pioneer->modelNodeRuntime == nullptr) {
    return nullptr;
  }
  return pioneer;
}

static bool AiImproved_EscortUnitFits(ArmyRuntimeSlot *armyRuntime)
{
  const uint32_t assetId = (uint32_t)armyRuntime->armyAssetId;
  return !Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED) && AiImproved_ArmyArmed(armyRuntime) &&
         assetId != ARM_0050_UNIT_MDL0103 && assetId != ARM_0104_UNIT_MDL0113 && !AiImproved_IsScoutAsset(assetId) &&
         !AiImproved_IsRepairAsset(assetId) && assetId < 300 && !AiImproved_IsAircraftAsset(assetId);
}

/* Purchase: while a pioneer is under way and the escort is short, the escort types of the level (or the next weaker
   ones) are wanted. Called with the reserve base candidates. */
static void AiImproved_AddEscortCandidates(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_ESCORT) || g_AiKnowledgeData == nullptr ||
      factionIndex < 1 || factionIndex > 7 || AiImproved_EscortWanted() == 0 || !AiImproved_EscortAllowed() ||
      (AiImproved_EscortedPioneer(factionIndex) == nullptr && !AiImproved_PioneerUnderWay())) {
    return;
  }
  const AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t members = 0;
  for (uint32_t i = 0; i < AI_IMPROVED_ESCORT_MAX; i++) {
    if (factionMemory->escortSlotPlusOne[i] != 0) members++;
  }
  if (members >= AiImproved_EscortWanted()) {
    return;
  }
  const int level = AiImproved_Level();
  for (int tier = level >= 6 ? 2 : level >= 4 ? 1 : 0; tier >= 0; tier--) {
    uint32_t found = 0;
    for (uint32_t kind = 0; kind < 3; kind++) {
      const AiImprovedEscortRange range = s_AiImprovedEscortTypes[tier][kind];
      for (uint32_t id = range.first; range.first != 0 && id <= range.last; id++) {
        found += AiImproved_ScaleCandidates(id,false,2);
      }
    }
    if (found != 0) {
      return; /* the weapon choice of the planning picks among them */
    }
    /* none on the list: the first researched one of the tier */
    for (uint32_t kind = 0; kind < 3; kind++) {
      const AiImprovedEscortRange range = s_AiImprovedEscortTypes[tier][kind];
      for (uint32_t id = range.first; range.first != 0 && id <= range.last; id++) {
        if (!AiImproved_BuildingEnabled((PckArmyAssetIdCatalog)id)) continue;
        AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)id,
                                                          g_AiKnowledgeData->parameters.strategicClass12fTo132BaseWeight,1);
        return;
      }
    }
  }
}

bool AiImproved_HandleEscortUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_ESCORT) || factionIndex < 1 || factionIndex > 7 ||
      armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr || AiImproved_EscortWanted() == 0) {
    return false;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const uint32_t slotPlusOne = (uint32_t)AiImproved_SlotIndex(armyRuntime) + 1;
  ArmyRuntimeSlot *pioneer = AiImproved_EscortedPioneer(factionIndex);
  /* after the pioneer: guard the site until a tower stands there, at most five minutes */
  bool guardPhase = false;
  if (pioneer == nullptr) {
    if (factionMemory->escortGuardUntilTick == 0 && factionMemory->escortSlotPlusOne[0] != 0) {
      factionMemory->escortGuardUntilTick = (now + AI_IMPROVED_ESCORT_GUARD_TICKS) | 1u;
    }
    guardPhase = factionMemory->escortGuardUntilTick != 0 &&
                 AiImproved_TicksSince(now,factionMemory->escortGuardUntilTick) < 0 &&
                 AiImproved_CountTowersNear(factionMemory->pioneerSentX,factionMemory->pioneerSentY,
                                            AI_IMPROVED_SOURCE_GUARD_Q12) == 0;
  }
  else {
    factionMemory->escortGuardUntilTick = 0;
    if (!AiImproved_EscortAllowed()) {
      if (factionMemory->escortAloneSentTick != factionMemory->pioneerSentTick) {
        factionMemory->escortAloneSentTick = factionMemory->pioneerSentTick;
        AiImproved_Log("Partei %d: Pionier faehrt ohne Geleitschutz, noch keine Xenitmine",factionIndex);
      }
      pioneer = nullptr; /* no new members, and those it has are released below */
    }
  }
  int member = -1;
  for (uint32_t i = 0; i < AI_IMPROVED_ESCORT_MAX; i++) {
    if (factionMemory->escortSlotPlusOne[i] == slotPlusOne) member = (int)i;
    /* a member not handled for 30 seconds is gone */
    else if (factionMemory->escortSlotPlusOne[i] != 0 &&
             AiImproved_TicksSince(now,factionMemory->escortSeenTick[i]) >= (int32_t)(30 * AI_IMPROVED_TICKS_PER_SECOND)) {
      factionMemory->escortSlotPlusOne[i] = 0;
    }
  }
  if (pioneer == nullptr && !guardPhase) {
    if (member >= 0) {
      factionMemory->escortSlotPlusOne[member] = 0;
      if (factionMemory->escortLogged != 0) {
        factionMemory->escortLogged = 0;
        AiImproved_Log("Partei %d: Geleitschutz aufgeloest",factionIndex);
      }
    }
    return false;
  }
  if (member < 0) {
    /* join while short: a free armed unit within 25 fields of the pioneer (not in the guard phase) */
    if (pioneer == nullptr || !AiImproved_EscortUnitFits(armyRuntime)) return false;
    uint32_t members = 0;
    int freeIndex = -1;
    for (uint32_t i = 0; i < AI_IMPROVED_ESCORT_MAX; i++) {
      if (factionMemory->escortSlotPlusOne[i] != 0) members++;
      else if (freeIndex < 0) freeIndex = (int)i;
    }
    const Q12 px = (pioneer->modelNodeRuntime->worldTransform).translation.x;
    const Q12 py = (pioneer->modelNodeRuntime->worldTransform).translation.y;
    if (members >= AiImproved_EscortWanted() || freeIndex < 0 ||
        AiImproved_ManhattanQ12((armyRuntime->modelNodeRuntime->worldTransform).translation.x,
                                (armyRuntime->modelNodeRuntime->worldTransform).translation.y,px,py) >
        25 * (int64_t)Q12_ONE) {
      return false;
    }
    member = freeIndex;
    factionMemory->escortSlotPlusOne[member] = slotPlusOne;
    if (factionMemory->escortLogged == 0) {
      factionMemory->escortLogged = 1;
      AiImproved_Log("Partei %d: Geleitschutz fuer den Pionier nach %d/%d (bis %u Einheiten)",factionIndex,
                     factionMemory->pioneerSentX / Q12_ONE,factionMemory->pioneerSentY / Q12_ONE,
                     AiImproved_EscortWanted());
    }
  }
  if (Any(armyRuntime->aiUnitFlags & AI_UNIT_STATE94_GROUP_ASSIGNED)) {
    factionMemory->escortSlotPlusOne[member] = 0; /* taken into an attack group */
    return false;
  }
  factionMemory->escortSeenTick[member] = now == 0 ? 1 : now;
  /* the goal: two fields ahead of the pioneer toward its site, or the site itself; each member its own spot */
  Q12 goalX = factionMemory->pioneerSentX;
  Q12 goalY = factionMemory->pioneerSentY;
  const Q12 unitX = (armyRuntime->modelNodeRuntime->worldTransform).translation.x;
  const Q12 unitY = (armyRuntime->modelNodeRuntime->worldTransform).translation.y;
  bool tooFar = false;
  if (pioneer != nullptr) {
    const Q12 px = (pioneer->modelNodeRuntime->worldTransform).translation.x;
    const Q12 py = (pioneer->modelNodeRuntime->worldTransform).translation.y;
    const int64_t dx = (int64_t)factionMemory->pioneerSentX - px;
    const int64_t dy = (int64_t)factionMemory->pioneerSentY - py;
    const int64_t distance = (int64_t)FixedMath_Vector2AngleAndLength((FixedMathVectorComponent32)dy,
                                                                      (FixedMathVectorComponent32)dx).length;
    const int64_t ahead = distance < AI_IMPROVED_ESCORT_AHEAD_Q12 ? distance : AI_IMPROVED_ESCORT_AHEAD_Q12;
    goalX = distance > 0 ? (Q12)(px + dx * ahead / distance) : px;
    goalY = distance > 0 ? (Q12)(py + dy * ahead / distance) : py;
    tooFar = AiImproved_ManhattanQ12(unitX,unitY,px,py) > AI_IMPROVED_ESCORT_MAX_DISTANCE_Q12;
  }
  static const int8_t offsets[AI_IMPROVED_ESCORT_MAX][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,-1},{1,-1},{-1,1},{0,0}};
  goalX += offsets[member][0] * (Q12)(3 * Q12_ONE / 2);
  goalY += offsets[member][1] * (Q12)(3 * Q12_ONE / 2);
  const bool moving = Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE);
  const int64_t toGoal = AiImproved_ManhattanQ12(unitX,unitY,goalX,goalY);
  /* a new drive when it fell back more than five fields, or stands more than two fields from its spot; the pioneer
     moves on, so the drive is renewed at most every three seconds */
  const uint32_t renewTicks = 3 * AI_IMPROVED_TICKS_PER_SECOND;
  if ((tooFar || (!moving && toGoal > 2 * (int64_t)Q12_ONE)) &&
      (g_AiImprovedUnitMemory[slotPlusOne - 1].escortOrderTick == 0 ||
       AiImproved_TicksSince(now,g_AiImprovedUnitMemory[slotPlusOne - 1].escortOrderTick) >= (int32_t)renewTicks)) {
    g_AiImprovedUnitMemory[slotPlusOne - 1].escortOrderTick = now == 0 ? 1 : now;
    ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
    armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
    ArmyRuntime_StartRoutedMoveCommand(goalY,goalX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
  }
  return true;
}

/* ---- v17f: repair units ---- */

/* The user's game of 16.11.2026 ("Reparaturmodul nutzen sie auch noch nicht wirklich"): the AI bought the repair
   variants like any other unit - their armour scores well - and sent them into its attacks, where they did nothing
   (run u_quellen, Massiver Angriff: 10 to 26 repair Wolves per faction in 47 minutes, most of them "steht fest" on
   the way to an enemy). Its beam is a weapon with negative damage: aimed at an enemy it repairs the enemy. From level
   3 on the purchase keeps to a small number and these units work in the base, where the damaged units go to wait
   for their repair (AiImproved_HandleDamagedUnit) and where the buildings are hit. */
static constexpr int AI_IMPROVED_REPAIR_LEVEL = 3;
static constexpr uint32_t AI_IMPROVED_REPAIR_MIN_ARMY = 6;
/* below this condition an own unit or building is worth the drive */
static constexpr Q12 AI_IMPROVED_REPAIR_WANTED_CONDITION_Q12 = (Q12)(Q12_ONE * 9 / 10);
/* a repair that brings no half percent in a minute is given up (a destroyed part never comes back, so the condition
   of such a unit stays below full however long the beam works on it; the minute is for the big buildings, whose
   condition rises slowest) */
static constexpr Q12 AI_IMPROVED_REPAIR_PROGRESS_Q12 = (Q12)(Q12_ONE / 200);
static constexpr uint32_t AI_IMPROVED_REPAIR_STALL_TICKS = 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* a given-up target counts again before its time when it was hit since (5 % below its condition then) */
static constexpr Q12 AI_IMPROVED_REPAIR_NEW_DAMAGE_Q12 = (Q12)(Q12_ONE / 20);
static constexpr uint32_t AI_IMPROVED_REPAIR_IGNORE_TICKS = 8 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
/* how far the repair unit looks: the base around the home point, and its own surroundings */
static constexpr int64_t AI_IMPROVED_REPAIR_BASE_RADIUS_Q12 = AI_IMPROVED_HOME_RADIUS_Q12 + 10 * (int64_t)Q12_ONE;
static constexpr int64_t AI_IMPROVED_REPAIR_NEAR_RADIUS_Q12 = 14 * (int64_t)Q12_ONE;
/* one purchase at a time: the next one after this pause (the unit in production is not counted yet) */
static constexpr uint32_t AI_IMPROVED_REPAIR_PURCHASE_TICKS = 2 * 60 * AI_IMPROVED_TICKS_PER_SECOND;

bool AiImproved_IsRepairAsset(uint32_t armyAssetId)
{
  return armyAssetId == ARM_0038_UNIT_MDL0102 || armyAssetId == ARM_0088_UNIT_MDL0112 ||
         armyAssetId == ARM_0139_UNIT_MDL0121 || armyAssetId == ARM_0207_UNIT_MDL0131 ||
         armyAssetId == ARM_0274_UNIT_MDL0152;
}

bool AiImproved_RepairRulesActive()
{
  return AiImproved_IsActive() && AiImproved_Level() >= AI_IMPROVED_REPAIR_LEVEL;
}

uint32_t AiImproved_RepairUnitsWanted(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_RepairRulesActive() || factionIndex < 1 || factionIndex > 7 ||
      !AiImproved_Module(AI_MODULE_REPAIR_UNITS)) {
    return 0;
  }
  uint32_t own = 0;
  uint32_t army = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, entry++) {
    if (AiImproved_IsRepairAsset((uint32_t)entry->armyAssetId)) {
      own++;
    }
    else if (entry->armyAssetId != ARM_0050_UNIT_MDL0103) {
      army++;
    }
  }
  if (army < AI_IMPROVED_REPAIR_MIN_ARMY) {
    return 0;
  }
  const AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  if (memory->repairPurchaseTick != 0 &&
      AiImproved_TicksSince(AiImproved_GameTicks(),memory->repairPurchaseTick) < (int32_t)AI_IMPROVED_REPAIR_PURCHASE_TICKS) {
    return 0;
  }
  /* 2 on levels 3 and 4, 4 on 5 and 6, 6 in Hell (v17g, the user's wish of 16.11.2026: twice the 1/2/3 of 17f) */
  const uint32_t quota = (uint32_t)(AiImproved_Level() - 1) / 2 * 2;
  return quota > own ? quota - own : 0;
}

/* The repair unit gave this own unit or building up for now (and it was not hit since). */
static bool AiImproved_RepairIgnores(const AiImprovedUnitMemory *memory,int slot,uint32_t now)
{
  for (int i = 0; i < AI_IMPROVED_REPAIR_IGNORED; i++) {
    if (memory->repairIgnoredSlotPlusOne[i] != (uint32_t)slot + 1 ||
        AiImproved_TicksSince(memory->repairIgnoredUntilTick[i],now) <= 0) {
      continue;
    }
    if (g_ArmyRuntimeSlots != nullptr &&
        AiImproved_ConditionQ12(&g_ArmyRuntimeSlots[slot]) <
          memory->repairIgnoredConditionQ12[i] - AI_IMPROVED_REPAIR_NEW_DAMAGE_Q12) {
      return false;
    }
    return true;
  }
  return false;
}

static void AiImproved_RepairIgnore(AiImprovedUnitMemory *memory,int slot,uint32_t now,Q12 condition)
{
  int chosen = 0;
  for (int i = 0; i < AI_IMPROVED_REPAIR_IGNORED; i++) {
    if (memory->repairIgnoredSlotPlusOne[i] == (uint32_t)slot + 1 || memory->repairIgnoredSlotPlusOne[i] == 0 ||
        AiImproved_TicksSince(memory->repairIgnoredUntilTick[i],now) <= 0) {
      chosen = i;
      break;
    }
    if (AiImproved_TicksSince(memory->repairIgnoredUntilTick[i],memory->repairIgnoredUntilTick[chosen]) < 0) {
      chosen = i;
    }
  }
  memory->repairIgnoredSlotPlusOne[chosen] = (uint32_t)slot + 1;
  memory->repairIgnoredUntilTick[chosen] = now + AI_IMPROVED_REPAIR_IGNORE_TICKS;
  memory->repairIgnoredConditionQ12[chosen] = condition;
}

/* An own unit or building the repair unit could take on: damaged, alive, not an aircraft, wall or tank trap. */
static bool AiImproved_RepairCandidate(const ArmyRuntimeSlot *repairUnit,ArmyRuntimeSlot *candidate,Q12 *outCondition)
{
  if (candidate == nullptr || candidate == repairUnit || candidate->modelNodeRuntime == nullptr ||
      candidate->factionIndex != repairUnit->factionIndex) {
    return false;
  }
  const uint32_t asset = (uint32_t)candidate->armyAssetId;
  if (asset == ARM_0380_BUILDING_MDL0329 || asset == ARM_0381_BUILDING_MDL0319 || asset == ARM_0382_BUILDING_MDL0320) {
    return false;
  }
  ModelDefinition *definition = AiImproved_RootDefinition(candidate);
  if (definition == nullptr || definition->runtimeClassId == MODEL_RUNTIME_CLASS_21_AIRCRAFT) {
    return false;
  }
  const Q12 condition = AiImproved_ConditionQ12(candidate);
  if (condition <= 0 || condition >= AI_IMPROVED_REPAIR_WANTED_CONDITION_Q12) {
    return false;
  }
  *outCondition = condition;
  return true;
}

/* Another repair unit of the faction works on this target already (one each, so two damaged units get help at once). */
static bool AiImproved_RepairTakenByOther(const ArmyRuntimeSlot *repairUnit,const ArmyRuntimeSlot *candidate)
{
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++) {
    ModelRuntimeSlot *modelRuntime = g_AiWorkspace01Units[i].modelRuntime;
    if (modelRuntime == nullptr || !AiImproved_IsRepairAsset((uint32_t)g_AiWorkspace01Units[i].armyAssetId)) continue;
    const ArmyRuntimeSlot *other = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (other == nullptr || other == repairUnit) continue;
    const int otherSlot = AiImproved_SlotIndex(other);
    if (otherSlot >= 0 && g_AiImprovedUnitMemory[otherSlot].valid &&
        g_AiImprovedUnitMemory[otherSlot].repairTargetSlotPlusOne == (uint32_t)AiImproved_SlotIndex(candidate) + 1) {
      return true;
    }
  }
  return false;
}

bool AiImproved_HandleRepairUnit(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_RepairRulesActive() || armyRuntime == nullptr || armyRuntime->modelNodeRuntime == nullptr ||
      !AiImproved_IsRepairAsset((uint32_t)armyRuntime->armyAssetId)) {
    return false;
  }
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  if (memory == nullptr) {
    return false;
  }
  const uint32_t now = AiImproved_GameTicks();
  /* 1. never an order against another faction (an attack group of the original, or its own target search) */
  ArmyRuntimeSlot *target = armyRuntime->commandTargetArmyRuntime;
  const bool targetOrder = Any(armyRuntime->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) && target != nullptr;
  if (targetOrder && target->factionIndex != armyRuntime->factionIndex) {
    ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
    armyRuntime->assignedTargetArmyRuntime = 0;
    armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
    target = nullptr;
  }
  /* 2. the repair being measured (the order is renewed now and then, by this rule or by the target search, so the
     measure follows the target, not the order): progress of 1 % renews the time, a hit as well; on the way to it
     the time counts from the arrival; without progress for AI_IMPROVED_REPAIR_STALL_TICKS it is given up */
  if (memory->repairTargetSlotPlusOne != 0 && g_ArmyRuntimeSlots != nullptr) {
    const int measuredSlot = (int)memory->repairTargetSlotPlusOne - 1;
    ArmyRuntimeSlot *measured = &g_ArmyRuntimeSlots[measuredSlot];
    const Q12 condition = measured->modelNodeRuntime != nullptr && measured->factionIndex == armyRuntime->factionIndex ?
                          AiImproved_ConditionQ12(measured) : 0;
    if (condition <= 0 || condition >= Q12_ONE) {
      memory->repairTargetSlotPlusOne = 0; /* gone, or repaired */
    }
    else if (condition >= memory->repairReferenceConditionQ12 + AI_IMPROVED_REPAIR_PROGRESS_Q12 ||
             condition < memory->repairReferenceConditionQ12) {
      /* test aid (OPEN_THANDOR_AI_REPAIR_TRACE=1): each measured change, with the distance */
      static const bool trace = getenv("OPEN_THANDOR_AI_REPAIR_TRACE") != nullptr;
      if (trace) {
        Q12 ux = 0, uy = 0, mx = 0, my = 0;
        AiImproved_ArmyPosition(armyRuntime,&ux,&uy);
        AiImproved_ArmyPosition(measured,&mx,&my);
        AiImproved_Log("Partei %d: Reparatureinheit %d: ARM %u von %d %% auf %d %% (Abstand %d Felder, Reichweite %d)",
                       factionIndex,AiImproved_SlotIndex(armyRuntime),(unsigned)measured->armyAssetId,
                       (int)((int64_t)memory->repairReferenceConditionQ12 * 100 / Q12_ONE),
                       (int)((int64_t)condition * 100 / Q12_ONE),
                       (int)(AiImproved_ManhattanQ12(ux,uy,mx,my) / Q12_ONE),(int)(armyRuntime->weaponRangeQ12 / Q12_ONE));
      }
      memory->repairReferenceConditionQ12 = condition;
      memory->repairSinceTick = now;
    }
    else {
      Q12 unitX;
      Q12 unitY;
      Q12 measuredX;
      Q12 measuredY;
      bool onTheWay = false;
      if (AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY) && AiImproved_ArmyPosition(measured,&measuredX,&measuredY)) {
        const int64_t reachQ12 = (int64_t)armyRuntime->weaponRangeQ12 + 2 * (int64_t)Q12_ONE;
        onTheWay = AiImproved_DistanceSquared(unitX,unitY,measuredX,measuredY) > reachQ12 * reachQ12 &&
                   AiImproved_TicksSince(now,memory->lastMovedTick) < (int32_t)AI_IMPROVED_REPAIR_STALL_TICKS;
      }
      if (onTheWay) {
        memory->repairSinceTick = now;
      }
      else if (AiImproved_TicksSince(now,memory->repairSinceTick) >= (int32_t)AI_IMPROVED_REPAIR_STALL_TICKS) {
        AiImproved_RepairIgnore(memory,measuredSlot,now,condition);
        AiImproved_Log("Partei %d: Reparatureinheit %d gibt ARM %u bei Zustand %d %% auf (keine Wirkung mehr)",
                       factionIndex,AiImproved_SlotIndex(armyRuntime),(unsigned)measured->armyAssetId,
                       (int)((int64_t)condition * 100 / Q12_ONE));
        memory->repairTargetSlotPlusOne = 0;
        if (targetOrder && target == measured) {
          ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
          target = nullptr;
        }
      }
    }
  }
  /* the repair order this rule gave goes on while its target is measured (not full, not given up); any other
     order on an own unit or building is dropped and the rule chooses afresh */
  if (target != nullptr && targetOrder && target->factionIndex == armyRuntime->factionIndex) {
    const int targetSlot = AiImproved_SlotIndex(target);
    if (targetSlot >= 0 && memory->repairTargetSlotPlusOne == (uint32_t)targetSlot + 1) {
      return true;
    }
    ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  }
  if (Any(armyRuntime->movementStateFlags & ARMY_MOVEMENT_ACTIVE)) {
    return true; /* on its way */
  }
  Q12 unitX;
  Q12 unitY;
  if (!AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY)) {
    return true;
  }
  Q12 homeX = unitX;
  Q12 homeY = unitY;
  const bool hasHome = AiImproved_FindHomePoint(&homeX,&homeY);
  /* 3. the most damaged own unit or building in the base or near the repair unit (damage first, then the way) */
  ArmyRuntimeSlot *best = nullptr;
  int64_t bestScore = INT64_MIN;
  Q12 bestCondition = 0;
  for (int pass = 0; pass < 2; pass++) {
    const uint32_t count = pass == 0 ? g_AiWorkspace01Count : g_AiWorkspace00Count;
    for (uint32_t i = 0; i < count; i++) {
      ModelRuntimeSlot *modelRuntime;
      if (pass == 0) {
        modelRuntime = g_AiWorkspace01Units[i].modelRuntime;
      }
      else {
        modelRuntime = g_AiWorkspace00Structures[i].runtimeSlotAddressOrZero;
      }
      if (modelRuntime == nullptr) continue;
      ArmyRuntimeSlot *candidate = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
      Q12 condition;
      if (!AiImproved_RepairCandidate(armyRuntime,candidate,&condition)) continue;
      const int slot = AiImproved_SlotIndex(candidate);
      if (slot < 0 || AiImproved_RepairIgnores(memory,slot,now) || AiImproved_RepairTakenByOther(armyRuntime,candidate)) continue;
      Q12 candidateX;
      Q12 candidateY;
      if (!AiImproved_ArmyPosition(candidate,&candidateX,&candidateY)) continue;
      const int64_t way = AiImproved_ManhattanQ12(unitX,unitY,candidateX,candidateY);
      const bool inBase = hasHome && AiImproved_ManhattanQ12(homeX,homeY,candidateX,candidateY) <= AI_IMPROVED_REPAIR_BASE_RADIUS_Q12;
      if (!inBase && way > AI_IMPROVED_REPAIR_NEAR_RADIUS_Q12) continue;
      /* each 10 % of damage is worth 8 fields of way */
      const int64_t score = (int64_t)(Q12_ONE - condition) * 80 - way;
      if (score > bestScore) {
        bestScore = score;
        best = candidate;
        bestCondition = condition;
      }
    }
  }
  if (best != nullptr) {
    /* with a route, as the attack groups get their target (AiUnitGroup_AssignCollectedEntitiesToBestTarget): a plain
       target order only lets the beam work on what is already in reach - the first test run gave such orders, and
       the units it chose stayed at the 75 % of their own repair */
    armyRuntime->movementStateFlags = armyRuntime->movementStateFlags & ~ARMY_MOVEMENT_ROUTED;
    reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)->retryCountdown = 0; /* the army slot as its movement view, as in units.cpp */
    ArmyRuntime_ResolveCommandTargetAndRoute(reinterpret_cast<GameEntityRuntime *>(best),armyRuntime); /* the target's army slot is its entity */
    armyRuntime->movementStateFlags = armyRuntime->movementStateFlags & ~ARMY_MOVEMENT_ROUTED;
    /* the target search of every step leaves the order alone (as with a group target) */
    armyRuntime->commandModeFlags = armyRuntime->commandModeFlags | ARMY_COMMAND_MODE_INTERRUPTED;
    armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
    AiImproved_RestartMovementClock(armyRuntime);
    if (memory->repairTargetSlotPlusOne != (uint32_t)AiImproved_SlotIndex(best) + 1) {
      memory->repairTargetSlotPlusOne = (uint32_t)AiImproved_SlotIndex(best) + 1;
      memory->repairSinceTick = now;
      memory->repairReferenceConditionQ12 = bestCondition;
    }
    memory->repairIdleLogged = 0;
    Q12 bestX = 0;
    Q12 bestY = 0;
    AiImproved_ArmyPosition(best,&bestX,&bestY);
    if (memory->repairLoggedSlotPlusOne != memory->repairTargetSlotPlusOne) {
      memory->repairLoggedSlotPlusOne = memory->repairTargetSlotPlusOne;
      AiImproved_Log("Partei %d: Reparatureinheit %d (ARM %u) repariert ARM %u bei %d/%d (Zustand %d %%)",factionIndex,
                     AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId,(unsigned)best->armyAssetId,
                     bestX / Q12_ONE,bestY / Q12_ONE,(int)((int64_t)bestCondition * 100 / Q12_ONE));
    }
    return true;
  }
  /* 4. nothing to repair: it waits in the base, where the damaged units come to */
  if (hasHome && AiImproved_ManhattanQ12(unitX,unitY,homeX,homeY) > AI_IMPROVED_HOME_RADIUS_Q12) {
    Q12 spotX;
    Q12 spotY;
    AiImproved_HomeSpot(armyRuntime,homeX,homeY,&spotX,&spotY);
    ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
    armyRuntime->aiUnitState = AI_UNIT_COMMANDED_STATE;
    armyRuntime->aiUnitFlags = armyRuntime->aiUnitFlags & ~AI_UNIT_STATE94_GROUP_ASSIGNED;
    ArmyRuntime_StartRoutedMoveCommand(spotY,spotX,reinterpret_cast<ArmyMovementRuntime *>(armyRuntime)); /* the army slot as its movement view, as in units.cpp */
    if (memory->repairIdleLogged == 0) {
      memory->repairIdleLogged = 1;
      AiImproved_Log("Partei %d: Reparatureinheit %d (ARM %u) wartet in der Basis",factionIndex,
                     AiImproved_SlotIndex(armyRuntime),(unsigned)armyRuntime->armyAssetId);
    }
  }
  return true;
}

static void AiImproved_NoteSpentXenite(FactionRuntimeIndex factionIndex,uint32_t xenite);

void AiImproved_OnPurchase(FactionRuntimeIndex factionIndex,uint32_t entityId,uint32_t kind,uint32_t costQ4)
{
  /* v18n eine_hauptfabrik: what the faction pays for units counts against what they destroy */
  if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY && entityId < 300 && factionIndex >= 1 && factionIndex <= 7) {
    AiImproved_NoteSpentXenite(factionIndex,costQ4 / 16);
  }
  if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY && AiImproved_IsAircraftAsset(entityId) && factionIndex >= 1 &&
      factionIndex <= 7) {
    g_AiImprovedFactionMemory[factionIndex].aircraftPurchaseValid = 1;
    g_AiImprovedFactionMemory[factionIndex].aircraftPurchaseTick = AiImproved_GameTicks();
  }
  if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY && AiImproved_IsScoutAsset(entityId) && factionIndex >= 1 &&
      factionIndex <= 7 && AiImproved_MissingSourceAsset(factionIndex) != 0) {
    const uint32_t now = AiImproved_GameTicks();
    g_AiImprovedFactionMemory[factionIndex].scoutProposedTick = now == 0 ? 1 : now;
  }
  if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY && AiImproved_IsRepairAsset(entityId) && factionIndex >= 1 &&
      factionIndex <= 7) {
    const uint32_t now = AiImproved_GameTicks();
    g_AiImprovedFactionMemory[factionIndex].repairPurchaseTick = now == 0 ? 1 : now;
  }
  if (kind != (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY && entityId == ARM_0050_UNIT_MDL0103 && factionIndex >= 1 &&
      factionIndex <= 7) {
    /* the cooldown of the pioneer boost counts from the purchase (AiImproved_BoostPioneerForFarDeposit) */
    const uint32_t now = AiImproved_GameTicks();
    g_AiImprovedFactionMemory[factionIndex].pioneerBoostTick = now == 0 ? 1 : now;
    g_AiImprovedFactionMemory[factionIndex].pioneerBuyTick[1] = g_AiImprovedFactionMemory[factionIndex].pioneerBuyTick[0];
    g_AiImprovedFactionMemory[factionIndex].pioneerBuyTick[0] = now == 0 ? 1 : now;
  }
  if (!AiImproved_LogEnabled()) {
    return;
  }
  if (kind == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) {
    AiImproved_Log("Partei %d: forscht TEC %u (%u Xenit)",factionIndex,entityId,costQ4 / 16);
  }
  else if (AiImproved_IsAircraftAsset(entityId) || entityId == ARM_0345_BUILDING_MDL0315 ||
           entityId == ARM_0306_BUILDING_MDL0310 || entityId == ARM_0300_BUILDING_MDL0301 ||
           entityId == ARM_0104_UNIT_MDL0113 || entityId == ARM_0050_UNIT_MDL0103 ||
           AiImproved_IsRepairAsset(entityId) || entityId == ARM_0395_BUILDING_MDL0323) {
    AiImproved_Log("Partei %d: kauft ARM %u (%u Xenit)",factionIndex,entityId,costQ4 / 16);
  }
}

/* Jan's wish of 24.12.2026: the AI improves the vehicles and weapons it uses to stage I and II (armour, range,
   damage). Until now such a technology only came when it was the round's best or cheapest one. Of the improvements an
   own structure offers now, the one most used by the faction's units (chassis or weapon) for its price; 0 when none.
   A headquarters, factory or airport that has no idle second one only researches once the base army stands. */
static uint32_t AiImproved_StageTechnologyInUse(FactionRuntimeIndex factionIndex)
{
  const bool armyStands = g_AiWorkspace01Count >= AiImproved_BaseArmyUnits();
  uint32_t best = 0;
  uint64_t bestValue = 0;
  const AiTechnologyPlanningCandidate *candidate = g_AiWorkspace12TechnologyCandidates;
  for (uint32_t i = 0; i < g_AiWorkspace12Count; i++, candidate++) {
    const uint32_t technologyId = (uint32_t)candidate->technologyId00;
    /* stages I and II of model n are the definitions 1000 + n and 2000 + n */
    const ModelDefinitionRecordPrefix *stage = ModelDefinitionRegistry_FindByRuntimeClassId(technologyId);
    if (stage == nullptr || (uint32_t)stage->definitionId < 1000 ||
        AiImproved_CandidateListed(technologyId,(uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) ||
        !AiImproved_TechnologyResearchable(candidate,factionIndex) ||
        (!armyStands && AiImproved_IsOnlyFreeProducer(candidate->sourceModelRuntime04))) {
      continue;
    }
    const uint32_t modelId = (uint32_t)stage->definitionId % 1000;
    uint32_t users = 0;
    for (uint32_t k = 0; k < g_AiWorkspace01Count; k++) {
      ModelRuntimeSlot *unit = g_AiWorkspace01Units[k].modelRuntime;
      if (unit == nullptr) continue;
      bool uses = (uint32_t)unit->definitionOrSavedId.definition->definitionId % 1000 == modelId;
      for (uint32_t slot = 0; slot < unit->attachmentCount && !uses; slot++) {
        ModelRuntimeSlot *weapon = unit->attachments[slot].childModelRuntimeOrSavedOffset;
        uses = weapon != nullptr && (uint32_t)weapon->definitionOrSavedId.definition->definitionId % 1000 == modelId;
      }
      if (uses) users++;
    }
    const uint64_t value = ((uint64_t)users << 32) / (AiImproved_TechnologyCostQ4(technologyId) + 1);
    if (bestValue < value) {
      bestValue = value;
      best = technologyId;
    }
  }
  return best;
}

/* The laboratory (ARM 321 ion and laser, 322 cannon and flak, 323 rocket and artillery) that improves the weapons
   most of the faction's units carry and that the mission allows; 0 when no unit has a weapon that can be improved. */
static uint32_t AiImproved_LaboratoryForWeaponsInUse()
{
  static constexpr uint32_t LABORATORIES = 3;
  uint32_t users[LABORATORIES] = {0,0,0};
  for (uint32_t k = 0; k < g_AiWorkspace01Count; k++) {
    const ModelRuntimeSlot *unit = g_AiWorkspace01Units[k].modelRuntime;
    if (unit == nullptr) continue;
    for (uint32_t slot = 0; slot < unit->attachmentCount; slot++) {
      const ModelRuntimeSlot *weapon = unit->attachments[slot].childModelRuntimeOrSavedOffset;
      if (weapon == nullptr) continue;
      const uint32_t modelId = (uint32_t)weapon->definitionOrSavedId.definition->definitionId % 1000;
      const ModelDefinitionRecordPrefix *stage =
           ModelDefinitionRegistry_FindById((PckModelDefinitionIdCatalog)(1000 + modelId));
      if (stage == nullptr) continue;
      const uint32_t technologyId = ((const ModelDefinition *)stage)->requiredTechnologyBit;
      if (technologyId >= 91 && technologyId <= 110) users[0]++;
      else if (technologyId >= 120 && technologyId <= 140) users[1]++;
      else if (technologyId >= 150 && technologyId <= 170) users[2]++;
    }
  }
  uint32_t best = 0;
  uint32_t bestUsers = 0;
  for (uint32_t i = 0; i < LABORATORIES; i++) {
    const uint32_t id = (uint32_t)ARM_0321_BUILDING_MDL0326 + i;
    if (bestUsers < users[i] && AiImproved_BuildingEnabled((PckArmyAssetIdCatalog)id)) {
      bestUsers = users[i];
      best = id;
    }
  }
  return best;
}

void AiImproved_AddLevelExtrasCandidates(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_ExtrasActive() || g_AiKnowledgeData == nullptr || factionIndex < 1 || factionIndex > 7) {
    return;
  }
  const AiKnowledgeParameters &parameters = g_AiKnowledgeData->parameters;
  AiImprovedFactionMemory *memory = &g_AiImprovedFactionMemory[factionIndex];
  /* the airport, once Arms Factories is researched and another factory stands; a hangar holds six aircraft, so
     levels 6 and 7 (7 and 8 aircraft) keep a second one */
  bool airportWaiting = false;
  const uint32_t airQuota = AiImproved_AirAndCoilQuotaForFaction(factionIndex, true);
  uint32_t airportsWanted = (airQuota + AI_IMPROVED_HANGAR_AIRCRAFT - 1) / AI_IMPROVED_HANGAR_AIRCRAFT;
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_APOCALYPSE) {
    /* no limit: another airport whenever the hangars are full */
    airportsWanted = AiImproved_CountOwnAircraft() / AI_IMPROVED_HANGAR_AIRCRAFT + 1;
    if (AiImproved_BehaviourEarlyAirport(factionIndex) && airportsWanted < 2u) {
      airportsWanted = 2u;
    }
  }
  if (!Technology_IsUnlockedForFaction(TEC_001_ARMS_FACTORIES,factionIndex) &&
      AiImproved_BuildingEnabled(ARM_0306_BUILDING_MDL0310) && AiImproved_Module(AI_MODULE_AIRCRAFT) &&
      /* not before the faction can power it (from level 2 on the economy rules hold it back anyway) */
      (!AiImproved_IsActive() || AiImproved_EnergyPossible(factionIndex) ||
       AiPrimaryWorkspace_CountAssignedEntriesById(ARM_0330_BUILDING_MDL0303) == 0) &&
      AiImproved_CountOwnBuildings(ARM_0306_BUILDING_MDL0310,&airportWaiting) < airportsWanted && !airportWaiting) {
    int factories = 0;
    /* v17 (the user's wish of 13.11.2026): where room is short the vehicle factory comes before the airport - no
       airport while a bought factory still waits for its place */
    uint32_t factoriesWaiting = 0;
    /* v17: and the airport only after a heavy factory. With the light factory first (rule 6) the airport came
       at once - Massiver Angriff, run of 15.11.2026: factions 1 and 4 bought it after six minutes for 2200 Xenit
       and then had no heavy factory in forty minutes (16b: after 25 minutes) and faction 4 no second mine (16b:
       after 15). Where the mission allows no heavy factory the light one is enough, as before. */
    int heavyFactories = 0;
    bool heavyPossible = false;
    for (uint32_t id = ARM_0301_BUILDING_MDL0318; id <= ARM_0305_BUILDING_MDL0317; id++) {
      const int standing = AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)id);
      factories += standing;
      factoriesWaiting += AiImproved_CountRequestedAssets((PckArmyAssetIdCatalog)id);
      if (id != (uint32_t)ARM_0301_BUILDING_MDL0318) {
        heavyFactories += standing;
        heavyPossible = heavyPossible || AiImproved_BuildingEnabled((PckArmyAssetIdCatalog)id);
      }
    }
    if (AiImproved_IsActive() && heavyPossible && heavyFactories == 0 && !AiImproved_BehaviourEarlyAirport(factionIndex)) {
      factories = 0;
    }
    if (factories != 0 && (factoriesWaiting == 0 || AiImproved_Level() > AI_IMPROVED_LEVEL_HELL)) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0306_BUILDING_MDL0310,
                                                        parameters.strategicClass12fTo132BaseWeight,1);
      if (memory->airportLogged == 0) {
        memory->airportLogged = 1;
        AiImproved_Log("Partei %d: Flughafen vorgeschlagen",factionIndex);
      }
    }
  }
  else {
    memory->airportLogged = 0;
  }
  /* v17f (the user's game of 16.11.2026: "Radar, Flammenwerfer, also Spezialforschungslabor nutzen sie noch nicht"):
     the original chooses its laboratory among ARM 321 to 323 only (AiStrategicClass_SelectPressureWeightedBuilding),
     never the special laboratory ARM 320. Only there are the flame thrower, the radar, the laser coil, the AR-M silo
     and the repair module researched (TEC 180 to 194) - so the laser coil and radar Goliath quotas above waited for
     research that no building of the AI ever offered. From level 2 on one special laboratory is proposed with a
     laboratory's weight once a laboratory stands or those quotas wait, while mine and pump stand and no defence
     runs. */
  if (AiImproved_IsActive() && AiImproved_Level() >= 2 && AiImproved_BuildingEnabled(ARM_0320_BUILDING_MDL0311) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0332_BUILDING_MDL0302) && !AiImproved_DefenceMode(factionIndex) &&
      AiImproved_Module(AI_MODULE_SPECIAL_LAB)) {
    bool specialWaiting = false;
    const uint32_t special = AiImproved_CountOwnBuildings(ARM_0320_BUILDING_MDL0311,&specialWaiting);
    int laboratories = 0;
    for (uint32_t id = ARM_0321_BUILDING_MDL0326; id <= ARM_0323_BUILDING_MDL0328; id++) {
      laboratories += AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)id);
    }
    /* v17n (the user's wish of 22.11.2026): first a normal laboratory as before, the special one only later in the
       game - once a normal laboratory stands and, where the mission allows one, a heavy factory. Until 17n the
       laser coil, radar and AR-R quotas proposed it even before any normal laboratory. */
    int heavyFactories = 0;
    bool heavyPossible = false;
    for (uint32_t id = ARM_0302_BUILDING_MDL0300; id <= ARM_0305_BUILDING_MDL0317; id++) {
      heavyFactories += AiPrimaryWorkspace_CountAssignedEntriesById((PckArmyAssetIdCatalog)id);
      heavyPossible = heavyPossible || AiImproved_BuildingEnabled((PckArmyAssetIdCatalog)id);
    }
    if (special == 0 && !specialWaiting && laboratories != 0 && (heavyFactories != 0 || !heavyPossible)) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0320_BUILDING_MDL0311,
                                                        parameters.strategicClass141To143BaseWeight,1);
      if (memory->specialLabLogged == 0) {
        memory->specialLabLogged = 1;
        AiImproved_Log("Partei %d: Spezial-Forschungslabor vorgeschlagen (Flammenwerfer, Radar, Laserspule, "
                       "Reparaturmodul)",factionIndex);
      }
    }
  }
  /* v17g (the user's question of 16.11.2026 about the AR rockets): the AR-R silo, whose rocket finds a hostile radar
     even out of sight and destroys it. From level 3 on, once the faction has seen a hostile radar: one silo (two
     from level 6), with 1.5 times the defence weight like the laser coil; while it cannot be built, the research
     TEC 189 at the special laboratory (the laboratory rule above proposes that laboratory for it). */
  if (AiImproved_IsActive() && AiImproved_Level() >= 3 && memory->radarSeenTick != 0 &&
      AiImproved_Module(AI_MODULE_RADAR) &&
      AiImproved_BuildingEnabled(ARM_0395_BUILDING_MDL0323) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303) && !AiImproved_DefenceMode(factionIndex)) {
    bool siloWaiting = false;
    const uint32_t silos = AiImproved_CountOwnBuildings(ARM_0395_BUILDING_MDL0323,&siloWaiting);
    const uint32_t quota = AiImproved_Level() >= 6 ? 2u : 1u;
    if (silos < quota && !siloWaiting) {
      bool producible = false;
      for (uint32_t i = 0; i < g_AiWorkspace11Count; i++) {
        if (g_AiWorkspace11ProducibleAssets[i] != nullptr &&
            (uint32_t)g_AiWorkspace11ProducibleAssets[i]->registryId == (uint32_t)ARM_0395_BUILDING_MDL0323) {
          producible = true;
          break;
        }
      }
      if (producible) {
        AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0395_BUILDING_MDL0323,
                                                          parameters.armyVariantABaseWeight * 3 / 2,1);
        if (memory->arSiloLogged != silos + 1) {
          memory->arSiloLogged = silos + 1;
          AiImproved_Log("Partei %d: AR-R-Silo vorgeschlagen (%u von %u, gegnerisches Radar gesehen)",factionIndex,
                         silos,quota);
        }
      }
      else if (g_AiWorkspace12Count != 0) {
        static const uint32_t antiRadar[1] = {TEC_189_AR_MINUS_M_SILO};
        const uint32_t technologyId = AiImproved_CheapestOfferedTechnology(antiRadar,1,factionIndex,false);
        if (technologyId != 0) {
          AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,
                                                            parameters.workspace12BestCandidateBaseWeight * 3 / 2,
                                                            AI_CANDIDATE_KIND_TECHNOLOGY);
        }
      }
    }
  }
  /* v17h: the radar tower (AiImproved_RadarTowerQuota) */
  if (AiImproved_RadarTowerQuota() != 0 && !AiImproved_DefenceMode(factionIndex) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0332_BUILDING_MDL0302) &&
      AiPrimaryWorkspace_HasEntryById(ARM_0301_BUILDING_MDL0318)) {
    bool towerWaiting = false;
    const uint32_t towers = AiImproved_CountOwnBuildings(ARM_0340_BUILDING_MDL0314,&towerWaiting);
    const uint32_t quota = AiImproved_RadarTowerQuota();
    if (towers < quota && !towerWaiting) {
      bool producible = false;
      for (uint32_t i = 0; i < g_AiWorkspace11Count; i++) {
        if (g_AiWorkspace11ProducibleAssets[i] != nullptr &&
            (uint32_t)g_AiWorkspace11ProducibleAssets[i]->registryId == (uint32_t)ARM_0340_BUILDING_MDL0314) {
          producible = true;
          break;
        }
      }
      if (producible) {
        AiCandidateWorkspace_AddOrAccumulateWeightedEntry(ARM_0340_BUILDING_MDL0314,parameters.armyVariantABaseWeight,1);
        if (memory->radarTowerLogged != towers + 1) {
          memory->radarTowerLogged = towers + 1;
          AiImproved_Log("Partei %d: Radarturm vorgeschlagen (%u von %u)",factionIndex,towers,quota);
        }
      }
      else if (g_AiWorkspace12Count != 0) {
        static const uint32_t radar[1] = {TEC_183_RADAR};
        const uint32_t technologyId = AiImproved_CheapestOfferedTechnology(radar,1,factionIndex,false);
        if (technologyId != 0) {
          AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,parameters.workspace12BestCandidateBaseWeight,
                                                            AI_CANDIDATE_KIND_TECHNOLOGY);
        }
      }
    }
  }
  /* the improvements of what the army drives and shoots with, ahead of other research; not under attack */
  if (AiImproved_Level() >= 2 && g_GameFactionRuntimeImage.records[factionIndex].primaryAnchorCooldown == 0 &&
      !AiImproved_DefenceMode(factionIndex) && AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303)) {
    /* the weapons are improved in the laboratories only; the first one came after 17 to 30 minutes, because the
       headquarters researched towers and mines all the time. With pump, light factory and four units it goes ahead. */
    bool laboratoryKnown = false;
    for (uint32_t id = ARM_0321_BUILDING_MDL0326; id <= ARM_0323_BUILDING_MDL0328; id++) {
      bool waiting = false;
      laboratoryKnown = laboratoryKnown ||
           AiImproved_CountOwnBuildings((PckArmyAssetIdCatalog)id,&waiting) != 0 || waiting;
    }
    if (!laboratoryKnown && g_AiWorkspace01Count >= 4 && AiPrimaryWorkspace_HasEntryById(ARM_0332_BUILDING_MDL0302) &&
        AiPrimaryWorkspace_HasEntryById(ARM_0301_BUILDING_MDL0318) && AiImproved_EnergyPossible(factionIndex)) {
      const uint32_t laboratory = AiImproved_LaboratoryForWeaponsInUse();
      const uint32_t weight = parameters.strategicClass141To143BaseWeight * 3 / 2;
      if (laboratory != 0 && !AiImproved_RaiseCandidateTo(laboratory,AiImproved_ScoreOfWeight(weight))) {
        AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)laboratory,weight,1);
      }
    }
    const uint32_t technologyId = AiImproved_StageTechnologyInUse(factionIndex);
    if (technologyId != 0) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry(technologyId,
                                                        parameters.workspace12BestCandidateBaseWeight * 3 / 2,
                                                        AI_CANDIDATE_KIND_TECHNOLOGY);
    }
  }
  /* research: besides the best one of the round the cheapest one an own structure offers now, below the army
     (x1/2 on level 1 up to x5/4 in Hell), so over the game the AI researches everything it can.
     Not at the only free headquarters, factory or airport: a structure that researches builds nothing, and with a
     new research every round the headquarters never got to build - in the level-7 run of 10.11.2026 one faction
     researched 18 technologies in nine minutes and built no building in that time. Their technologies still come
     through the round's best research, at the original's pace, and through this rule once a second one stands. */
  if (g_AiWorkspace12Count != 0 && AiPrimaryWorkspace_HasEntryById(ARM_0330_BUILDING_MDL0303)) {
    uint32_t technologyId = AiImproved_CheapestOfferedTechnology(nullptr,0,factionIndex,true);
    if (technologyId != 0) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry
        (technologyId,parameters.workspace12BestCandidateBaseWeight * (uint32_t)(AiImproved_Level() + 3) / 8,
         AI_CANDIDATE_KIND_TECHNOLOGY);
    }
  }
}

/* A faction a human player plays; in "zuschauen" the local faction still counts, so the KI-gegen-KI tests show
   the armour. */
static bool AiImproved_IsPlayerFaction(int factionIndex)
{
  if (factionIndex <= 0 || factionIndex > 7) {
    return false;
  }
  /* the local player (also when a test loads a savegame without the frontend's player blocks) */
  if (g_LocalPlayerRuntimeId < 256 && g_SelectionPlayerRuntimeBlockPointers[g_LocalPlayerRuntimeId] != nullptr &&
      (int)g_SelectionPlayerRuntimeBlockPointers[g_LocalPlayerRuntimeId]->factionIndex == factionIndex) {
    return true;
  }
  if (g_FrontendPlayerRuntimeBlocks == nullptr) {
    return false;
  }
  uint32_t count = g_FrontendPlayerRuntimeBlockCount;
  if (count > FRONTEND_PLAYER_RUNTIME_RECORD_ALLOC_COUNT) count = FRONTEND_PLAYER_RUNTIME_RECORD_ALLOC_COUNT;
  for (uint32_t i = 0; i < count; i++) {
    if ((int)g_FrontendPlayerRuntimeBlocks[i].factionAssignment.factionAssignmentIndex == factionIndex) {
      return true;
    }
  }
  return false;
}

/* The placement rules are for the human player's own building; under "zuschauen" the computer builds for the
   local faction and keeps the original's spacing like every other AI faction. */
bool AiImproved_BuildVariantHidden(uint32_t armyAssetId)
{
  /* the vehicles, gliders, walkers and ships without a weapon (not the pioneer, the radar Goliath and the Kraehe,
     which are meant to be unarmed) */
  static const uint16_t unarmed[] = {3,19,39,67,89,105,117,141,157,172,188,208,224,275,284,285,295};
  for (uint16_t id : unarmed) {
    if (id == armyAssetId) {
      return true;
    }
  }
  return false;
}

bool AiImproved_PlayerPlacementInEnemyBase(FactionRuntimeIndex ownerFactionIndex,Q12 worldX,Q12 worldY,
                                           WorldRuntimeContext *worldRuntime)
{
  if (worldRuntime == nullptr || !AiImproved_IsActive() || !AiImproved_SinglePlayer() ||
      AiImproved_Settings().spectate || !AiImproved_IsPlayerFaction((int)ownerFactionIndex)) {
    return false;
  }
  int64_t nearestOwn = INT64_MAX;
  int64_t nearestOpponent = INT64_MAX;
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *modelRuntime = WorldOwnerNode_ModelRuntime(node);
    ArmyRuntimeSlot *ownerArmy = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (ownerArmy == nullptr || ownerArmy->factionIndex == 0) {
      continue;
    }
    ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
    if (definition->accelerationPerTick != 0 || definition->supportRadius <= 0 ||
        definition->runtimeClassId == MODEL_RUNTIME_CLASS_00 || definition->runtimeClassId == MODEL_RUNTIME_CLASS_12 ||
        definition->runtimeClassId == MODEL_RUNTIME_CLASS_23 ||
        Any(modelRuntime->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
      continue;
    }
    ModelRuntimeNode *modelNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
    const int64_t distance = AiImproved_DistanceSquared(worldX,worldY,(modelNode->worldTransform).translation.x,
                                                        (modelNode->worldTransform).translation.y);
    if (ownerArmy->factionIndex == ownerFactionIndex) {
      if (distance < nearestOwn) nearestOwn = distance;
    }
    else if (!AiImproved_OnPlayerSide((int)ownerArmy->factionIndex)) {
      const int64_t zone = (int64_t)definition->supportRadius;
      if (distance < zone * zone && distance < nearestOpponent) nearestOpponent = distance;
    }
  }
  return nearestOpponent < nearestOwn;
}

/* Set while a faction's planning turn runs (AiRuntime_DispatchFactionPlanningPhase). */
static bool g_AiImprovedPlanningTurn = false;

AiImprovedPlanningTurn::AiImprovedPlanningTurn()
{
  g_AiImprovedPlanningTurn = true;
}

AiImprovedPlanningTurn::~AiImprovedPlanningTurn()
{
  g_AiImprovedPlanningTurn = false;
}

bool AiImproved_WallChainFor(uint32_t ownerFactionIndex)
{
  /* Under "zuschauen" the computer builds for the local faction with the original's spacing, but what the user places
     by hand meanwhile follows his own rules (Jan, 31.12.2026: "grosse Mauern nah an nah bauen auch nicht mehr obwohl
     Wert 60 ist" - "zuschauen" was on). */
  return AiImproved_SinglePlayer() && !(AiImproved_Settings().spectate && g_AiImprovedPlanningTurn) &&
         AiImproved_IsPlayerFaction((int)ownerFactionIndex);
}

/* v18c (ki.ini "gegenseite"): the user's wish of 28.11.2026 - while a faction's grace period runs, the player who
   leads a faction of the opposing side cannot attack its buildings, only its vehicles ("in der Friedenszeit kein
   Gebaeude angreifbar, alle Parteien, ausser Fahrzeuge"). A building is a model without acceleration, as for the
   grace period's own building test (AiImproved_OnHostileHit). */
bool AiImproved_GraceShieldsBuilding(FactionRuntimeIndex sourceFactionIndex,const ArmyRuntimeSlot *targetArmyRuntime)
{
  if (targetArmyRuntime == nullptr || !g_AiImprovedSettingsLoaded || !EnemySide_SessionActive()) {
    return false;
  }
  const int targetFaction = targetArmyRuntime->factionIndex;
  if (targetFaction == (int)sourceFactionIndex || !AiImproved_IsHumanFaction((int)sourceFactionIndex) ||
      AiImproved_IsHumanFaction(targetFaction)) {
    return false;
  }
  const ModelDefinition *definition = AiImproved_RootDefinition(targetArmyRuntime);
  return definition != nullptr && definition->accelerationPerTick == 0 && AiImproved_GraceActive(targetFaction);
}

bool AiImproved_KeepMouseActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().keepMouse && !OriginalMode_IsOn();
}

bool AiImproved_Nimm2PurpleActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_SinglePlayer() && !OriginalMode_IsOn();
}

bool AiImproved_ScoreWindowActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().scoreWindow && !OriginalMode_IsOn();
}

bool AiImproved_GrafikSmoothingActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikSmoothing && !OriginalMode_IsOn();
}

bool AiImproved_GrafikOutlinesActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikOutlines && !OriginalMode_IsOn();
}

bool AiImproved_GrafikTextureFilterActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikTextureFilter && !OriginalMode_IsOn();
}

bool AiImproved_GrafikGroundActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikGround && !OriginalMode_IsOn();
}

bool AiImproved_GrafikWaterActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikWater && !OriginalMode_IsOn();
}

bool AiImproved_GrafikSkyActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikSky && !OriginalMode_IsOn();
}

bool AiImproved_GrafikSlopesActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikSlopes && !OriginalMode_IsOn();
}

bool AiImproved_GrafikModelDetailActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikModelDetail && !OriginalMode_IsOn();
}

bool AiImproved_GrafikUltraSmoothingActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikUltraSmoothing && !OriginalMode_IsOn();
}

bool AiImproved_GrafikTextureReliefActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikTextureRelief && !OriginalMode_IsOn();
}

bool AiImproved_GrafikContactShadowsActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikContactShadows && !OriginalMode_IsOn();
}

bool AiImproved_GrafikBloomActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikBloom && !OriginalMode_IsOn();
}

bool AiImproved_GrafikAtmosphereActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().grafikAtmosphere && !OriginalMode_IsOn();
}

bool AiImproved_DiplomacyPartActive(int part)
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().diplomacy[part] && AiImproved_SinglePlayer() &&
         AiImproved_IsActive() && !OriginalMode_IsOn();
}

bool AiImproved_KeepAllianceActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().keepAlliance && AiImproved_SinglePlayer() &&
         !OriginalMode_IsOn();
}

bool AiImproved_TowerSkipsTarget(const ArmyRuntimeSlot *sourceArmyRuntime,const ArmyRuntimeSlot *candidateArmyRuntime)
{
  if (!g_AiImprovedSettingsLoaded || !AiImproved_Settings().towersOnlyUnits || !AiImproved_SinglePlayer() ||
      OriginalMode_IsOn()) {
    return false;
  }
  const ModelDefinition *sourceDefinition = AiImproved_RootDefinition(const_cast<ArmyRuntimeSlot *>(sourceArmyRuntime));
  const ModelDefinition *candidateDefinition =
      AiImproved_RootDefinition(const_cast<ArmyRuntimeSlot *>(candidateArmyRuntime));
  if (sourceDefinition == nullptr || candidateDefinition == nullptr) {
    return false;
  }
  /* a standing shooter (a tower) against a standing target that cannot fire back */
  return sourceDefinition->accelerationPerTick == 0 && candidateDefinition->accelerationPerTick == 0 &&
         !AiImproved_ArmyArmed(candidateArmyRuntime);
}

bool AiImproved_TightBuildingFor(uint32_t ownerFactionIndex)
{
  return AiImproved_WallChainFor(ownerFactionIndex) && AiImproved_Settings().tightBuilding;
}

/* The armour in percent a positive impact of sourceFactionIndex on targetModelRuntime is divided by
   (ThJaNDoR 31.12.2026: separate unit/chassis, building and turret multipliers for levels 7..10).
   Level 6: all 1.3x; Level 7: chassis 1x, buildings 2x, turrets 2x;
   Level 8: chassis 1.5x, buildings 2.5x, turrets 3x;
   Level 9 (+1): chassis 2.5x, buildings 3.5x, turrets 4x;
   Level 10 (x2): chassis 5x, buildings 7x, turrets 8x. */
static uint32_t AiImproved_ArmourPercentAgainst(FactionRuntimeIndex sourceFactionIndex,
                                                const ModelRuntimeSlot *targetModelRuntime,int32_t impactValue)
{
  if (impactValue <= 0 || targetModelRuntime == nullptr || !AiImproved_IsActive() ||
      !AiImproved_Module(AI_MODULE_ARMOUR)) {
    return 100;
  }
  const uint32_t level = AiImproved_Level();
  if (level < 6 || level > AI_IMPROVED_LEVEL_MAXIMUM) {
    return 100;
  }
  ArmyRuntimeSlot *owner = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  if (owner == nullptr) {
    return 100;
  }
  const int targetFactionIndex = owner->factionIndex;
  if (targetFactionIndex < 1 || targetFactionIndex > 7 || targetFactionIndex == (int)sourceFactionIndex ||
      !AiImproved_IsPlayerFaction((int)sourceFactionIndex) || AiImproved_IsPlayerFaction(targetFactionIndex)) {
    return 100;
  }
  const uint32_t assetId = static_cast<uint32_t>(owner->armyAssetId);
  const ModelRuntimeSlot *rootModel = owner->modelRuntimeOrSavedOffset.modelRuntime;
  const ModelDefinition *rootDef = rootModel != nullptr ? rootModel->definitionOrSavedId.runtimeDefinition
                                                        : targetModelRuntime->definitionOrSavedId.runtimeDefinition;
  const bool isBuilding = (assetId >= static_cast<uint32_t>(ARM_0300_BUILDING_MDL0301)) ||
                          (rootDef != nullptr && rootDef->accelerationPerTick == 0);
  const bool isTurret = isBuilding && (assetId == 340u || assetId == 345u || (assetId >= 350u && assetId <= 377u));

  struct ArmourTriple { uint32_t unitPct; uint32_t buildingPct; uint32_t turretPct; };
  static constexpr ArmourTriple s_ArmourTable[AI_IMPROVED_LEVEL_MAXIMUM + 1] = {
      /*  0 */ {100, 100, 100},
      /*  1 */ {100, 100, 100},
      /*  2 */ {100, 100, 100},
      /*  3 */ {100, 100, 100},
      /*  4 */ {100, 100, 100},
      /*  5 */ {100, 100, 100},
      /*  6 */ {130, 130, 130},
      /*  7 */ {100, 200, 200},
      /*  8 */ {150, 250, 300},
      /*  9 */ {250, 350, 400},
      /* 10 */ {500, 700, 800},
  };
  const ArmourTriple &row = s_ArmourTable[level];
  if (isTurret) return row.turretPct;
  if (isBuilding) return row.buildingPct;
  return row.unitPct;
}

int32_t AiImproved_ScaleDamageFromPlayer(FactionRuntimeIndex sourceFactionIndex,ModelRuntimeSlot *targetModelRuntime,
                                         int32_t impactValue)
{
  const uint32_t armorPercent = AiImproved_ArmourPercentAgainst(sourceFactionIndex,targetModelRuntime,impactValue);
  if (armorPercent <= 100) {
    return impactValue;
  }
  int64_t scaled = ((int64_t)impactValue * 100 + armorPercent / 2) / armorPercent;
  if (scaled < 1) scaled = 1;
  if (!g_AiImprovedArmorLogged) {
    g_AiImprovedArmorLogged = true;
    AiImproved_Log("Panzerung %u %%: erster Treffer von Partei %d auf Partei %d, Schaden %d statt %d",armorPercent,
                   (int)sourceFactionIndex,(int)targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime->factionIndex,
                   (int)scaled,impactValue);
  }
  return (int32_t)scaled;
}

/* v18b: the same value for a display (ui/ingame/damage_flap.h) - what AiImproved_ScaleDamageFromPlayer would make of
   impactValue, without its protocol line. */
int32_t AiImproved_PreviewDamageFromPlayer(FactionRuntimeIndex sourceFactionIndex,
                                           const ModelRuntimeSlot *targetModelRuntime,int32_t impactValue)
{
  const uint32_t armorPercent = AiImproved_ArmourPercentAgainst(sourceFactionIndex,targetModelRuntime,impactValue);
  if (armorPercent <= 100) {
    return impactValue;
  }
  const int64_t scaled = ((int64_t)impactValue * 100 + armorPercent / 2) / armorPercent;
  return scaled < 1 ? 1 : (int32_t)scaled;
}

uint32_t AiImproved_CountOwnUnitsOfAsset(PckArmyAssetIdCatalog armyAssetId)
{
  uint32_t count = 0;
  AiRuntimeWorkspaceEntry *entry = g_AiWorkspace01Units;
  for (uint32_t i = 0; i < g_AiWorkspace01Count; i++, entry++) {
    if (entry->armyAssetId == armyAssetId) {
      count++;
    }
  }
  return count;
}

uint32_t AiImproved_OtherTechnologyScore(uint32_t baseCandidateScore)
{
  /* half the score a fully compatible unit technology gets (relation scale 1.0) */
  return ((uint32_t)(AI_TECHNOLOGY_RELATION_SCORE_FACTOR / 2) * baseCandidateScore) >> 8;
}

/* v17k: the candidates of switched-off modules leave the list of the planning round, also those the original AI
   proposed itself (an airport, aircraft). Called last before the purchase (planning.cpp). */
/* ---- v18n: one main factory instead of many (ki.ini "eine_hauptfabrik") ---- */

static const PckArmyAssetIdCatalog s_AiImprovedMainFactories[4] = {(PckArmyAssetIdCatalog)0,ARM_0302_BUILDING_MDL0300,
                                                                   ARM_0303_BUILDING_MDL0316,ARM_0304_BUILDING_MDL0324};
static const char *const s_AiImprovedMainFactoryNames[4] = {"-","Panzerfabrik","Walkerfabrik","Gleiterfabrik"};
/* the user's rules of 01.12.2026: a main factory is changed only after 20 minutes and 10 units of its kind, when in
   the last 10 minutes the faction destroyed less than its units cost; the old one is pulled down once the new one
   stands and 1500 Xenite are in store; a second factory of the same kind while the Energy suffices for it */
static constexpr uint32_t AI_IMPROVED_MAIN_FACTORY_MIN_TICKS = 20 * 60 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_MAIN_FACTORY_MIN_UNITS = 10;
static constexpr int32_t AI_IMPROVED_MAIN_FACTORY_DEMOLISH_XENITE_Q4 = 1500 * 16;
static constexpr uint32_t AI_IMPROVED_MAIN_FACTORY_ENERGY = 30;

static bool AiImproved_MainFactoryRulesActive()
{
  return AiImproved_IsActive() && AiImproved_Module(AI_MODULE_MAIN_FACTORY);
}

/* the minute buckets: those that passed since the last note are emptied */
static void AiImproved_RollEffectMinutes(AiImprovedFactionMemory *factionMemory)
{
  const uint32_t minute = AiImproved_GameTicks() / (60 * AI_IMPROVED_TICKS_PER_SECOND);
  if (minute == factionMemory->effectMinute) {
    return;
  }
  uint32_t steps = minute - factionMemory->effectMinute;
  if (minute < factionMemory->effectMinute || steps > AI_IMPROVED_EFFECT_MINUTES) steps = AI_IMPROVED_EFFECT_MINUTES;
  for (uint32_t k = 1; k <= steps; k++) {
    const uint32_t slot = (factionMemory->effectMinute + k) % AI_IMPROVED_EFFECT_MINUTES;
    factionMemory->killedXenite[slot] = 0;
    factionMemory->spentXenite[slot] = 0;
  }
  factionMemory->effectMinute = minute;
}

static void AiImproved_NoteSpentXenite(FactionRuntimeIndex factionIndex,uint32_t xenite)
{
  if (!AiImproved_MainFactoryRulesActive()) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  AiImproved_RollEffectMinutes(factionMemory);
  factionMemory->spentXenite[factionMemory->effectMinute % AI_IMPROVED_EFFECT_MINUTES] += xenite;
}

/* v18n konter_verluste: a lost unit counts as pressure of the class that destroyed it, so the existing answer
   (weapons against what presses, see planning.cpp) also answers what costs the faction its units, not only what it
   sees. One loss weighs like one to four units in sight, by its price (1 per 250 Xenite). */
static void AiImproved_NoteLoss(ArmyRuntimeSlot *victimArmy)
{
  if (!AiImproved_IsActive() || !AiImproved_Module(AI_MODULE_LOSS_COUNTER) || victimArmy == nullptr) {
    return;
  }
  const int factionIndex = victimArmy->factionIndex;
  const int index = AiImproved_SlotIndex(victimArmy);
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_IsAiFaction(factionIndex) || index < 0 ||
      g_AiImprovedUnitMemory[index].lastShooterClassPlusOne == 0) {
    return;
  }
  const uint32_t channel = g_AiImprovedUnitMemory[index].lastShooterClassPlusOne - 1;
  ArmyAssetRecordPrefix *record = ArmyAssetRegistry_FindRecordById((PckArmyAssetIdCatalog)victimArmy->armyAssetId);
  uint32_t weight = 1;
  if (record != nullptr) {
    weight += reinterpret_cast<ArmyAssetRecord *>(record)->xeniteCostQ4 / 16 / 250;
    if (weight > 4) weight = 4;
  }
  g_GameFactionRuntimeImage.records[factionIndex].aiPressureValues[channel] += (int32_t)(weight * 256);
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if ((factionMemory->lossCounterLoggedChannels & (1u << channel)) == 0) {
    factionMemory->lossCounterLoggedChannels |= 1u << channel;
    AiImproved_Log("Partei %d: Verlust durch Zielklasse %u, Konter dagegen verstaerkt",factionIndex,channel);
  }
}

void AiImproved_OnKill(int sourceFactionIndex,ArmyRuntimeSlot *victimArmy)
{
  AiImproved_NoteLoss(victimArmy);
  if (victimArmy != nullptr && sourceFactionIndex >= 1 && sourceFactionIndex <= 7 && victimArmy->factionIndex != 0 &&
      (int)victimArmy->factionIndex != sourceFactionIndex) {
    const ArmyAssetRecordPrefix *lost = ArmyAssetRegistry_FindRecordById((PckArmyAssetIdCatalog)victimArmy->armyAssetId);
    s_AiImprovedKills[sourceFactionIndex]++;
    if (lost != nullptr) {
      s_AiImprovedKillXenite[sourceFactionIndex] += reinterpret_cast<const ArmyAssetRecord *>(lost)->xeniteCostQ4 / 16;
    }
  }
  if (!AiImproved_MainFactoryRulesActive() || victimArmy == nullptr || !AiImproved_IsAiFaction(sourceFactionIndex) ||
      sourceFactionIndex < 1 || sourceFactionIndex > 7 || victimArmy->factionIndex == 0 ||
      (int)victimArmy->factionIndex == sourceFactionIndex) {
    return;
  }
  ArmyAssetRecordPrefix *record = ArmyAssetRegistry_FindRecordById((PckArmyAssetIdCatalog)victimArmy->armyAssetId);
  if (record == nullptr) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[sourceFactionIndex];
  AiImproved_RollEffectMinutes(factionMemory);
  factionMemory->killedXenite[factionMemory->effectMinute % AI_IMPROVED_EFFECT_MINUTES] +=
       reinterpret_cast<ArmyAssetRecord *>(record)->xeniteCostQ4 / 16;
}

/* the factory kind a unit comes from: 1 tracks, 2 walker, 3 glider, 0 other */
static uint32_t AiImproved_UnitFactoryKind(ModelRuntimeClassId runtimeClass)
{
  if (runtimeClass == MODEL_RUNTIME_CLASS_02_TRACKED) return 1;
  if (runtimeClass == MODEL_RUNTIME_CLASS_03_ARTICULATED_WALKER) return 2;
  if (runtimeClass == MODEL_RUNTIME_CLASS_17_DEPLOYING_GLIDER) return 3;
  return 0;
}

static void AiImproved_NoteMainFactoryUnit(ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_MainFactoryRulesActive() || armyRuntime == nullptr) {
    return;
  }
  const int factionIndex = armyRuntime->factionIndex;
  if (factionIndex < 1 || factionIndex > 7 || !AiImproved_IsAiFaction(factionIndex)) {
    return;
  }
  ModelDefinition *definition = AiImproved_RootDefinition(armyRuntime);
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  if (definition == nullptr || factionMemory->mainKind == 0 || factionMemory->mainSinceTick == 0) {
    return;
  }
  if (AiImproved_UnitFactoryKind(definition->runtimeClassId) == factionMemory->mainKind) {
    factionMemory->mainUnits++;
  }
}

/* Panzer beats Walker, Walker beats Gleiter, Gleiter beats Panzer: the kind that beats most of what the faction saw
   of the enemy's factories and is beaten by least of it; nothing seen = Panzerfabrik */
static uint32_t AiImproved_MainFactoryCounterKind(const AiImprovedFactionMemory *factionMemory)
{
  const uint32_t seen = factionMemory->seenProductionClasses;
  const bool tanks = (seen & (1u << 2)) != 0;
  const bool walkers = (seen & (1u << 3)) != 0;
  const bool gliders = (seen & (1u << 4)) != 0;
  const int scores[4] = {0,(walkers ? 1 : 0) - (gliders ? 1 : 0),(gliders ? 1 : 0) - (tanks ? 1 : 0),
                         (tanks ? 1 : 0) - (walkers ? 1 : 0)};
  uint32_t best = 0;
  for (uint32_t kind = 1; kind <= 3; kind++) {
    if (!AiImproved_BuildingEnabled(s_AiImprovedMainFactories[kind])) continue;
    if (best == 0 || scores[kind] > scores[best]) best = kind;
  }
  return best;
}

/* Jan's wish of 29.12.2026: once the main factory stands, level 8 builds two heavy factories of every kind (tanks,
   walkers, gliders), level 9 four, level 10 any number. One at a time, always of the kind with the fewest, only with Energy for it
   and with enough Xenite left for the army; no factory is pulled down for another kind. */
static constexpr uint32_t AI_IMPROVED_INFERNO_FACTORIES_PER_KIND = 2;
static constexpr uint32_t AI_IMPROVED_APOCALYPSE_FACTORIES_PER_KIND = 4;
static constexpr int32_t AI_IMPROVED_MANY_FACTORIES_XENITE_Q4 = 2000 * 16;

static void AiImproved_AddManyFactoriesCandidate(FactionRuntimeIndex factionIndex)
{
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  uint32_t coming = 0;
  uint32_t total = 0;
  uint32_t fewest = 0;
  uint32_t fewestCount = UINT32_MAX;
  const uint32_t mostPerKind = AiImproved_Level() >= AI_IMPROVED_LEVEL_TWILIGHT ? UINT32_MAX :
                               AiImproved_Level() == AI_IMPROVED_LEVEL_APOCALYPSE ? AI_IMPROVED_APOCALYPSE_FACTORIES_PER_KIND :
                               AI_IMPROVED_INFERNO_FACTORIES_PER_KIND;
  for (uint32_t k = 0; k < 3; k++) {
    const uint32_t kind = (factionMemory->mainKind - 1 + k) % 3 + 1;
    const PckArmyAssetIdCatalog factory = s_AiImprovedMainFactories[kind];
    AiImproved_RemoveCandidates(factory);
    const uint32_t standing = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(factory);
    total += standing;
    coming += AiImproved_CountRequestedAssets(factory) + (AiPrimaryWorkspace_HasUnassignedEntryById(factory) ? 1u : 0u);
    if (AiImproved_BuildingEnabled(factory) && standing < fewestCount) {
      fewest = kind;
      fewestCount = standing;
    }
  }
  if (coming != 0 || fewest == 0 || AiImproved_TowerRoomGone() ||
      fewestCount >= mostPerKind ||
      (int32_t)g_GameFactionRuntimeImage.records[factionIndex].xeniteCurrentQ4 < AI_IMPROVED_MANY_FACTORIES_XENITE_Q4 ||
      AiFactionRuntime_TestPlanningCapacityExceeded(AI_IMPROVED_MAIN_FACTORY_ENERGY,factionIndex) ||
      AiImproved_EnergyShort(factionIndex)) {
    return;
  }
  AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)s_AiImprovedMainFactories[fewest],
                                                    g_AiKnowledgeData->parameters.strategicClass12fTo132BaseWeight,1);
  if (factionMemory->secondFactoryLogged != total + 1) {
    factionMemory->secondFactoryLogged = total + 1;
    AiImproved_Log("Partei %d: weitere schwere Fabrik vorgeschlagen: %s (%u stehen, davon %u dieser Art)",factionIndex,
                   s_AiImprovedMainFactoryNames[fewest],total,fewestCount);
  }
}

/* levels 8 and 9 spread out: with a base army and no attack on the base, new mines, pumps and the pioneer that opens
   far deposits go ahead of units and buildings */
static void AiImproved_PushExpansion(FactionRuntimeIndex factionIndex)
{
  if (AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL || AiImproved_DefenceMode(factionIndex) ||
      g_AiWorkspace01Count < AiImproved_BaseArmyUnits() / 2) {
    return;
  }
  AiImproved_ScaleCandidates(ARM_0330_BUILDING_MDL0303,false,3);
  AiImproved_ScaleCandidates(ARM_0332_BUILDING_MDL0302,false,3);
  AiImproved_ScaleCandidates(ARM_0050_UNIT_MDL0103,false,3);
}

static void AiImproved_PlanMainFactory(FactionRuntimeIndex factionIndex)
{
  /* Technology_IsUnlockedForFaction reports true while the technology is still locked */
  if (!AiImproved_MainFactoryRulesActive() || factionIndex < 1 || factionIndex > 7 || g_AiKnowledgeData == nullptr ||
      Technology_IsUnlockedForFaction(TEC_001_ARMS_FACTORIES,factionIndex)) {
    return;
  }
  AiImprovedFactionMemory *factionMemory = &g_AiImprovedFactionMemory[factionIndex];
  const uint32_t now = AiImproved_GameTicks();
  const AiBehaviour behaviour = AiImproved_FactionBehaviour(factionIndex);
  uint32_t forcedKind = 0;
  if (behaviour == AI_BEHAVIOUR_TANK_SPEC && AiImproved_BuildingEnabled(ARM_0302_BUILDING_MDL0300)) forcedKind = 1;
  else if (behaviour == AI_BEHAVIOUR_WALKER_SPEC && AiImproved_BuildingEnabled(ARM_0303_BUILDING_MDL0316)) forcedKind = 2;
  else if (behaviour == AI_BEHAVIOUR_GLIDER_SPEC && AiImproved_BuildingEnabled(ARM_0304_BUILDING_MDL0324)) forcedKind = 3;
  const uint32_t counter = forcedKind != 0 ? forcedKind : AiImproved_MainFactoryCounterKind(factionMemory);
  if (counter == 0) {
    return;
  }
  if (forcedKind != 0 && factionMemory->mainKind != forcedKind) {
    factionMemory->mainKind = forcedKind;
    factionMemory->mainSinceTick = 0;
    factionMemory->mainUnits = 0;
  }
  if (factionMemory->mainKind == 0) {
    /* a heavy factory the faction already has stays its main factory */
    for (uint32_t kind = 1; kind <= 3 && factionMemory->mainKind == 0; kind++) {
      if (AiPrimaryWorkspace_CountAssignedEntriesById(s_AiImprovedMainFactories[kind]) != 0) {
        factionMemory->mainKind = kind;
      }
    }
    if (factionMemory->mainKind == 0) factionMemory->mainKind = counter;
    factionMemory->mainSinceTick = 0;
    factionMemory->mainUnits = 0;
    AiImproved_Log("Partei %d: Hauptfabrik ist die %s",factionIndex,
                   s_AiImprovedMainFactoryNames[factionMemory->mainKind]);
  }
  PckArmyAssetIdCatalog mainFactory = s_AiImprovedMainFactories[factionMemory->mainKind];
  uint32_t standing = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(mainFactory);
  if (standing != 0 && factionMemory->mainSinceTick == 0) {
    factionMemory->mainSinceTick = now == 0 ? 1 : now;
    factionMemory->mainUnits = 0;
  }
  /* the change: 20 minutes, 10 units, less destroyed than paid in the last 10 minutes, and a better kind known */
  if (factionMemory->mainSinceTick != 0 && counter != factionMemory->mainKind &&
      AiImproved_Level() <= AI_IMPROVED_LEVEL_HELL &&
      AiImproved_TicksSince(now,factionMemory->mainSinceTick) >= (int32_t)AI_IMPROVED_MAIN_FACTORY_MIN_TICKS &&
      factionMemory->mainUnits >= AI_IMPROVED_MAIN_FACTORY_MIN_UNITS) {
    AiImproved_RollEffectMinutes(factionMemory);
    uint32_t killed = 0;
    uint32_t spent = 0;
    for (uint32_t i = 0; i < AI_IMPROVED_EFFECT_MINUTES; i++) {
      killed += factionMemory->killedXenite[i];
      spent += factionMemory->spentXenite[i];
    }
    if (spent != 0 && killed < spent) {
      AiImproved_Log("Partei %d: %s wirkt nicht mehr (in 10 Minuten %u Xenit zerstoert, %u bezahlt, %u Einheiten), "
                     "neue Hauptfabrik %s",factionIndex,s_AiImprovedMainFactoryNames[factionMemory->mainKind],killed,
                     spent,factionMemory->mainUnits,s_AiImprovedMainFactoryNames[counter]);
      factionMemory->mainPreviousKind = factionMemory->mainKind;
      factionMemory->mainKind = counter;
      factionMemory->mainSinceTick = 0;
      factionMemory->mainUnits = 0;
      mainFactory = s_AiImprovedMainFactories[counter];
      standing = (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(mainFactory);
    }
  }
  /* levels 8 and 9: more than the main factory and a second one */
  const bool heavyStands = AiPrimaryWorkspace_CountAssignedEntriesById(s_AiImprovedMainFactories[1]) != 0 ||
                           AiPrimaryWorkspace_CountAssignedEntriesById(s_AiImprovedMainFactories[2]) != 0 ||
                           AiPrimaryWorkspace_CountAssignedEntriesById(s_AiImprovedMainFactories[3]) != 0;
  if (AiImproved_Level() > AI_IMPROVED_LEVEL_HELL && heavyStands) {
    AiImproved_AddManyFactoriesCandidate(factionIndex);
    return;
  }
  /* the planning (terrain choice, level 5 rule, energy and base army rules) proposed a heavy factory: it becomes the
     main factory's kind */
  int32_t proposedScore = 0;
  {
    const AiCandidateWorkspaceEntry *listed = g_AiWorkspace13Candidates;
    for (uint32_t i = 0; i < g_AiCandidateWorkspaceEntryCount; i++, listed++) {
      if ((listed->weightedScoreAndKind & AI_CANDIDATE_KIND_MASK) == (uint32_t)AI_CANDIDATE_KIND_TECHNOLOGY) continue;
      const uint32_t id = listed->entityIdAndMultiplicity & AI_CANDIDATE_ID_MASK;
      if (id != (uint32_t)ARM_0302_BUILDING_MDL0300 && id != (uint32_t)ARM_0303_BUILDING_MDL0316 &&
          id != (uint32_t)ARM_0304_BUILDING_MDL0324) continue;
      const int32_t score = (int32_t)listed->weightedScoreAndKind / AI_CANDIDATE_SCORE_ONE;
      if (score > proposedScore) proposedScore = score;
    }
  }
  /* the second heavy factory (the user's wish of 02.12.2026: of the same or another kind, only with Energy):
     for specialist doctrines, keep a second factory of their own kind; otherwise counter or next kind. */
  uint32_t secondKind = forcedKind != 0 ? forcedKind :
      (counter != factionMemory->mainKind ? counter : (factionMemory->mainKind % 3) + 1);
  if (!AiImproved_BuildingEnabled(s_AiImprovedMainFactories[secondKind])) secondKind = factionMemory->mainKind;
  /* no heavy factory of a third kind */
  for (uint32_t kind = 1; kind <= 3; kind++) {
    if (kind != factionMemory->mainKind && kind != secondKind) AiImproved_RemoveCandidates(s_AiImprovedMainFactories[kind]);
  }
  /* all heavy factories that stand or come */
  uint32_t heavyTotal = 0;
  for (uint32_t kind = 1; kind <= 3; kind++) {
    const PckArmyAssetIdCatalog factory = s_AiImprovedMainFactories[kind];
    heavyTotal += (uint32_t)AiPrimaryWorkspace_CountAssignedEntriesById(factory) + AiImproved_CountRequestedAssets(factory) +
                  (AiPrimaryWorkspace_HasUnassignedEntryById(factory) ? 1u : 0u);
  }
  const uint32_t coming = AiImproved_CountRequestedAssets(mainFactory) +
                          (AiPrimaryWorkspace_HasUnassignedEntryById(mainFactory) ? 1u : 0u);
  const bool energyForSecond = !AiFactionRuntime_TestPlanningCapacityExceeded(AI_IMPROVED_MAIN_FACTORY_ENERGY,
                                                                              factionIndex) &&
                               !AiImproved_EnergyShort(factionIndex);
  const PckArmyAssetIdCatalog secondFactory = s_AiImprovedMainFactories[secondKind];
  if (standing + coming == 0) {
    if (secondKind != factionMemory->mainKind) AiImproved_RemoveCandidates(secondFactory);
    if (proposedScore > 0 && !AiImproved_RaiseCandidateTo(mainFactory,proposedScore)) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)mainFactory,(uint32_t)proposedScore,1);
    }
  }
  else if (standing != 0 && coming == 0 && heavyTotal < 2 && energyForSecond) {
    if (secondKind != factionMemory->mainKind) AiImproved_RemoveCandidates(mainFactory);
    if (!AiImproved_RaiseCandidateTo(secondFactory,(int32_t)g_AiKnowledgeData->parameters.strategicClass12fTo132BaseWeight)) {
      AiCandidateWorkspace_AddOrAccumulateWeightedEntry((RuntimeToken)secondFactory,
                                                        g_AiKnowledgeData->parameters.strategicClass12fTo132BaseWeight,1);
    }
    if (factionMemory->secondFactoryLogged == 0) {
      factionMemory->secondFactoryLogged = 1;
      AiImproved_Log("Partei %d: Energie reicht, zweite schwere Fabrik vorgeschlagen: %s",factionIndex,
                     s_AiImprovedMainFactoryNames[secondKind]);
    }
  }
  else {
    AiImproved_RemoveCandidates(mainFactory);
    AiImproved_RemoveCandidates(secondFactory);
  }
  /* the old main factory goes once the new one stands and 1500 Xenite are in store; it stays as the second
     factory when it is of the second kind and the Energy suffices */
  if (factionMemory->mainPreviousKind != 0 && factionMemory->mainPreviousKind != factionMemory->mainKind &&
      factionMemory->mainPreviousKind == secondKind && !AiImproved_EnergyShort(factionIndex)) {
    AiImproved_Log("Partei %d: alte Hauptfabrik %s bleibt als zweite Fabrik",factionIndex,
                   s_AiImprovedMainFactoryNames[factionMemory->mainPreviousKind]);
    factionMemory->mainPreviousKind = 0;
  }
  if (factionMemory->mainPreviousKind != 0 && factionMemory->mainPreviousKind != factionMemory->mainKind &&
      standing != 0 &&
      (int32_t)g_GameFactionRuntimeImage.records[factionIndex].xeniteCurrentQ4 >= AI_IMPROVED_MAIN_FACTORY_DEMOLISH_XENITE_Q4) {
    const PckArmyAssetIdCatalog oldFactory = s_AiImprovedMainFactories[factionMemory->mainPreviousKind];
    bool found = false;
    AiStructureWorkspaceEntry *entry = g_AiWorkspace00Structures;
    for (uint32_t i = 0; i < g_AiWorkspace00Count; i++, entry++) {
      ModelRuntimeSlot *structure = entry->runtimeSlotAddressOrZero;
      if (structure == nullptr || entry->armyAssetId != oldFactory ||
          Any(structure->classState.stateFlags & (ARMY_MODEL_STATE_DISMANTLING | ARMY_MODEL_STATE_DISMANTLED |
                                                  ARMY_RUNTIME_FLAG_DESTROYED))) {
        continue;
      }
      structure->classState.stateFlags = structure->classState.stateFlags | ARMY_MODEL_STATE_DISMANTLING;
      AiImproved_Log("Partei %d: alte Hauptfabrik %s wird abgerissen, die %s steht",factionIndex,
                     s_AiImprovedMainFactoryNames[factionMemory->mainPreviousKind],
                     s_AiImprovedMainFactoryNames[factionMemory->mainKind]);
      found = true;
      break;
    }
    if (!found) factionMemory->mainPreviousKind = 0;
  }
}

void AiImproved_FilterModuleCandidates(FactionRuntimeIndex factionIndex)
{
  if (!AiImproved_IsActive()) {
    return;
  }
  AiImproved_PlanMainFactory(factionIndex);
  AiImproved_PushExpansion(factionIndex);
  AiImproved_AddEscortCandidates(factionIndex);
  uint32_t removed = 0;
  if (!AiImproved_Module(AI_MODULE_AIRCRAFT)) {
    removed += AiImproved_RemoveCandidates(ARM_0306_BUILDING_MDL0310);
    for (uint32_t id = AI_IMPROVED_AIRCRAFT_FIRST_ASSET; id <= AI_IMPROVED_AIRCRAFT_LAST_ASSET; id++) {
      removed += AiImproved_RemoveCandidates(id);
    }
  }
  if (AiImproved_Level() >= AI_IMPROVED_LEVEL_FULL_PLACING && !AiBaseReach_BaseHasWater(factionIndex)) {
    removed += AiImproved_RemoveCandidates(ARM_0305_BUILDING_MDL0317);
  }
  if (!AiImproved_Module(AI_MODULE_SPECIAL_LAB)) removed += AiImproved_RemoveCandidates(ARM_0320_BUILDING_MDL0311);
  if (!AiImproved_Module(AI_MODULE_LASER_COILS)) removed += AiImproved_RemoveCandidates(ARM_0345_BUILDING_MDL0315);
  if (!AiImproved_Module(AI_MODULE_RADAR)) {
    removed += AiImproved_RemoveCandidates(ARM_0104_UNIT_MDL0113);
    removed += AiImproved_RemoveCandidates(ARM_0284_UNIT_MDL0151);
    removed += AiImproved_RemoveCandidates(ARM_0340_BUILDING_MDL0314);
    removed += AiImproved_RemoveCandidates(ARM_0395_BUILDING_MDL0323);
  }
  if (!AiImproved_Module(AI_MODULE_REPAIR_UNITS)) {
    removed += AiImproved_RemoveCandidates(ARM_0038_UNIT_MDL0102);
    removed += AiImproved_RemoveCandidates(ARM_0088_UNIT_MDL0112);
    removed += AiImproved_RemoveCandidates(ARM_0139_UNIT_MDL0121);
    removed += AiImproved_RemoveCandidates(ARM_0207_UNIT_MDL0131);
    removed += AiImproved_RemoveCandidates(ARM_0274_UNIT_MDL0152);
  }
  if (removed != 0 && factionIndex >= 1 && factionIndex <= 7 &&
      g_AiImprovedFactionMemory[factionIndex].moduleFilterLogged == 0) {
    g_AiImprovedFactionMemory[factionIndex].moduleFilterLogged = 1;
    AiImproved_Log("Partei %d: %u Vorschlaege abgeschalteter Module gestrichen (ki.ini, Module)",factionIndex,removed);
  }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* v17l: target choice of every unit (ki.ini "zielwahl")                                                        */

/* how long a hit makes the shooter the preferred target, and how long an unarmed target is held at a time */
static constexpr uint32_t AI_IMPROVED_ATTACKER_TICKS = 10 * AI_IMPROVED_TICKS_PER_SECOND;
static constexpr uint32_t AI_IMPROVED_UNARMED_HOLD_TICKS = 32;

bool AiImproved_TargetChoiceActive()
{
  return g_AiImprovedSettingsLoaded && AiImproved_Settings().targetChoice && AiImproved_SinglePlayer() &&
         !OriginalMode_IsOn();
}

static bool AiImproved_IgnoresTarget(ArmyRuntimeSlot *sourceArmyRuntime,int candidateSlot,uint32_t now)
{
  const AiImprovedUnitMemory *memory = &g_AiImprovedUnitMemory[AiImproved_SlotIndex(sourceArmyRuntime)];
  if (!memory->valid) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    if (memory->ignoredTargetSlotPlusOne[i] == (uint32_t)candidateSlot + 1 &&
        AiImproved_TicksSince(memory->ignoreUntilTick[i],now) > 0) {
      return true;
    }
  }
  return false;
}

int32_t AiImproved_TargetChoiceScore(ArmyRuntimeSlot *sourceArmyRuntime,ArmyRuntimeSlot *candidateArmyRuntime,
                                     int32_t candidateScore)
{
  if (candidateScore <= 0 || candidateArmyRuntime->factionIndex == sourceArmyRuntime->factionIndex ||
      AiImproved_SlotIndex(sourceArmyRuntime) < 0) {
    return candidateScore;
  }
  const int candidateSlot = AiImproved_SlotIndex(candidateArmyRuntime);
  const ModelDefinition *candidateDefinition = AiImproved_RootDefinition(candidateArmyRuntime);
  if (candidateSlot < 0 || candidateDefinition == nullptr) {
    return candidateScore;
  }
  const uint32_t now = AiImproved_GameTicks();
  if (AiImproved_IgnoresTarget(sourceArmyRuntime,candidateSlot,now)) {
    return 0;
  }
  /* Tiers (the user's wish of 20.11.2026: vehicles always first, above all the ones attacking): whatever stands in a
     higher tier beats everything in a lower one, the original score orders within a tier.
       3 the armed unit or tower that hit this unit in the last 10 s
       2 armed units and towers
       1 unarmed units (radar, scout, pioneer)
       0 buildings that cannot fire back (score halved)
     The top stays below 2^30, so the AI's later x4 for radars and spotters (AiImproved_AdjustTargetScore) cannot
     overflow. */
  static constexpr int64_t TIER_STEP = 0x10000000;
  int64_t score = candidateScore;
  if (score > TIER_STEP - 1) score = TIER_STEP - 1;
  if (AiImproved_ArmyArmed(candidateArmyRuntime)) {
    const AiImprovedUnitMemory *memory = &g_AiImprovedUnitMemory[AiImproved_SlotIndex(sourceArmyRuntime)];
    const bool attacker = memory->valid && memory->attackerSlotPlusOne == (uint32_t)candidateSlot + 1 &&
                          AiImproved_TicksSince(memory->attackerUntilTick,now) > 0;
    score += (attacker ? 3 : 2) * TIER_STEP;
  }
  else if (candidateDefinition->accelerationPerTick != 0) {
    score += TIER_STEP;
  }
  else {
    score /= 2;
    if (score < 1) score = 1;
  }
  return (int32_t)score;
}

uint32_t AiImproved_TargetChoiceHoldTicks(ArmyRuntimeSlot *targetArmyRuntime,uint32_t originalTicks)
{
  if (!AiImproved_TargetChoiceActive() || targetArmyRuntime == nullptr || AiImproved_ArmyArmed(targetArmyRuntime)) {
    return originalTicks;
  }
  return AI_IMPROVED_UNARMED_HOLD_TICKS < originalTicks ? AI_IMPROVED_UNARMED_HOLD_TICKS : originalTicks;
}

void AiImproved_TargetChoiceNoteAutoTarget(ArmyRuntimeSlot *armyRuntime,ArmyRuntimeSlot *targetArmyRuntime)
{
  if (!AiImproved_TargetChoiceActive()) {
    return;
  }
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  const int targetSlot = targetArmyRuntime != nullptr ? AiImproved_SlotIndex(targetArmyRuntime) : -1;
  if (memory != nullptr) {
    memory->autoTargetSlotPlusOne = targetSlot >= 0 ? (uint32_t)targetSlot + 1 : 0;
  }
}

/* The unit attacks a target of its own choice: the automatic choice gave it, and no order came since. */
static bool AiImproved_HasAutomaticTarget(ArmyRuntimeSlot *armyRuntime,const AiImprovedUnitMemory *memory)
{
  ArmyRuntimeSlot *target = armyRuntime->commandTargetArmyRuntime;
  return memory != nullptr && target != nullptr &&
         Any(armyRuntime->commandModeFlags & ARMY_COMMAND_MODE_TARGET_ARMY) &&
         !Any(armyRuntime->commandModeFlags & (ARMY_COMMAND_MODE_INTERRUPTED | ARMY_COMMAND_MODE_SELECTION_ORDER)) &&
         memory->autoTargetSlotPlusOne == (uint32_t)AiImproved_SlotIndex(target) + 1;
}

void AiImproved_TargetChoiceNoteHit(ArmyRuntimeSlot *hitArmyRuntime,ArmyRuntimeSlot *shooterArmyRuntime)
{
  if (hitArmyRuntime == nullptr || shooterArmyRuntime == nullptr || !AiImproved_TargetChoiceActive() ||
      hitArmyRuntime->factionIndex == shooterArmyRuntime->factionIndex || hitArmyRuntime->factionIndex == 0 ||
      !AiImproved_ArmyArmed(shooterArmyRuntime) || !AiImproved_ArmyArmed(hitArmyRuntime)) {
    return;
  }
  const int shooterSlot = AiImproved_SlotIndex(shooterArmyRuntime);
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(hitArmyRuntime);
  if (shooterSlot < 0 || memory == nullptr) {
    return;
  }
  const uint32_t now = AiImproved_GameTicks();
  memory->attackerSlotPlusOne = (uint32_t)shooterSlot + 1;
  memory->attackerUntilTick = now + AI_IMPROVED_ATTACKER_TICKS;
  /* an automatic target that cannot fire back: choose again in the next step (an order stays as it is) */
  ArmyRuntimeSlot *target = hitArmyRuntime->commandTargetArmyRuntime;
  if (AiImproved_HasAutomaticTarget(hitArmyRuntime,memory) && target != shooterArmyRuntime &&
      !AiImproved_ArmyArmed(target) && (int)hitArmyRuntime->commandGeneration > 0) {
    hitArmyRuntime->commandGeneration = 0;
    AiImproved_Log("Partei %d: Einheit %d (ARM %u) von Einheit %d (ARM %u) getroffen, laesst Ziel %d (ARM %u) los "
                   "(Zielwahl)",hitArmyRuntime->factionIndex,AiImproved_SlotIndex(hitArmyRuntime),
                   (unsigned)hitArmyRuntime->armyAssetId,shooterSlot,(unsigned)shooterArmyRuntime->armyAssetId,
                   AiImproved_SlotIndex(target),(unsigned)target->armyAssetId);
  }
}

bool AiImproved_TargetChoiceCheckProgress(ArmyRuntimeSlot *armyRuntime)
{
  if (!AiImproved_TargetChoiceActive()) {
    return false;
  }
  const int factionIndex = armyRuntime->factionIndex;
  /* the AI factions' units are tracked by AiImproved_TrackUnit already */
  if (AiImproved_IsAiFaction(factionIndex) && AiImproved_RepairsActive()) {
    return false;
  }
  ArmyRuntimeSlot *target = armyRuntime->commandTargetArmyRuntime;
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(armyRuntime);
  if (memory == nullptr) {
    return false;
  }
  if (!AiImproved_HasAutomaticTarget(armyRuntime,memory) || target->factionIndex == factionIndex) {
    memory->trackedTargetSlotPlusOne = 0;
    return false;
  }
  const int targetSlot = AiImproved_SlotIndex(target);
  Q12 unitX;
  Q12 unitY;
  Q12 targetX;
  Q12 targetY;
  if (targetSlot < 0 || !AiImproved_ArmyPosition(armyRuntime,&unitX,&unitY) ||
      !AiImproved_ArmyPosition(target,&targetX,&targetY)) {
    return false;
  }
  const uint32_t now = AiImproved_GameTicks();
  const Q12 condition = AiImproved_ConditionQ12(target);
  int64_t reachQ12 = (int64_t)armyRuntime->weaponRangeQ12 + 2 * (int64_t)Q12_ONE;
  const bool inReach = AiImproved_DistanceSquared(unitX,unitY,targetX,targetY) <= reachQ12 * reachQ12;
  if (memory->trackedTargetSlotPlusOne != (uint32_t)targetSlot + 1 || !inReach) {
    /* only time spent in reach counts: on the way the unit may still be moving towards it */
    memory->trackedTargetSlotPlusOne = (uint32_t)targetSlot + 1;
    memory->trackedSinceTick = now;
    memory->trackedReferenceConditionQ12 = condition;
    return false;
  }
  if (condition > memory->trackedReferenceConditionQ12) {
    memory->trackedReferenceConditionQ12 = condition;
  }
  else if (condition <= memory->trackedReferenceConditionQ12 - AI_IMPROVED_PROGRESS_CONDITION_Q12) {
    memory->trackedReferenceConditionQ12 = condition;
    memory->trackedSinceTick = now;
    return false;
  }
  uint32_t stallTicks = AI_IMPROVED_STALL_IN_REACH_TICKS;
  const uint32_t reloadTicks =
      AiImproved_HierarchyMaxReloadTicks((armyRuntime->modelRuntimeOrSavedOffset).modelRuntime,0);
  if (stallTicks < reloadTicks * 3 / 2 + 5 * AI_IMPROVED_TICKS_PER_SECOND) {
    stallTicks = reloadTicks * 3 / 2 + 5 * AI_IMPROVED_TICKS_PER_SECOND;
  }
  if (AiImproved_TicksSince(now,memory->trackedSinceTick) < (int32_t)stallTicks) {
    return false;
  }
  /* in reach and no damage for that long (too steep, behind an edge): leave it for a while */
  int chosen = 0;
  for (int i = 0; i < 3; i++) {
    if (memory->ignoredTargetSlotPlusOne[i] == 0 || AiImproved_TicksSince(memory->ignoreUntilTick[i],now) <= 0) {
      chosen = i;
      break;
    }
    if (AiImproved_TicksSince(memory->ignoreUntilTick[i],memory->ignoreUntilTick[chosen]) < 0) {
      chosen = i;
    }
  }
  memory->ignoredTargetSlotPlusOne[chosen] = (uint32_t)targetSlot + 1;
  memory->ignoreUntilTick[chosen] = now + AI_IMPROVED_IGNORE_UNIT_TICKS;
  memory->trackedTargetSlotPlusOne = 0;
  memory->autoTargetSlotPlusOne = 0;
  ArmyRuntime_ResolveCommandTarget(nullptr,armyRuntime);
  armyRuntime->commandModeFlags = armyRuntime->commandModeFlags & ~ARMY_COMMAND_MODE_AI_COMBAT_TARGET;
  armyRuntime->commandGeneration = 0;
  AiImproved_Log("Partei %d: Einheit %d (ARM %u) bei %d/%d gibt automatisches Ziel %d (ARM %u) bei %d/%d auf: "
                 "in Reichweite kein Schaden (Zielwahl)",factionIndex,AiImproved_SlotIndex(armyRuntime),
                 (unsigned)armyRuntime->armyAssetId,unitX / Q12_ONE,unitY / Q12_ONE,targetSlot,
                 (unsigned)target->armyAssetId,targetX / Q12_ONE,targetY / Q12_ONE);
  return true;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* v17m: walls (ki.ini "mauern_oeffnen", "mauer_tempofix")                                                       */

static bool AiImproved_WallSwitchesUsable()
{
  return g_AiImprovedSettingsLoaded && AiImproved_SinglePlayer() && !OriginalMode_IsOn();
}

bool AiImproved_WallTempoFixActive()
{
  return AiImproved_WallSwitchesUsable() && AiImproved_Settings().wallTempoFix;
}

bool AiImproved_WallPassageActive()
{
  return AiImproved_WallSwitchesUsable() && AiImproved_Settings().wallsPassage;
}

bool AiImproved_WallOpensFor(ArmyRuntimeSlot *wallArmyRuntime,int moverFactionIndex)
{
  if (wallArmyRuntime == nullptr || !AiImproved_WallSwitchesUsable() || !AiImproved_Settings().wallsOpen) {
    return false;
  }
  const int wallFactionIndex = wallArmyRuntime->factionIndex;
  if (wallFactionIndex == moverFactionIndex || !AiImproved_FactionsFriendly(wallFactionIndex,moverFactionIndex) ||
      !AiImproved_FactionsFriendly(moverFactionIndex,wallFactionIndex)) {
    return false;
  }
  AiImprovedUnitMemory *memory = AiImproved_UnitMemory(wallArmyRuntime);
  const uint32_t now = AiImproved_GameTicks();
  if (memory != nullptr && (memory->allyOpenLogTick == 0 ||
                            AiImproved_TicksSince(now,memory->allyOpenLogTick) >= 60 * AI_IMPROVED_TICKS_PER_SECOND)) {
    memory->allyOpenLogTick = now == 0 ? 1 : now;
    Q12 x = 0;
    Q12 y = 0;
    AiImproved_ArmyPosition(wallArmyRuntime,&x,&y);
    AiImproved_Log("Partei %d: Mauer %d (ARM %u) bei %d/%d oeffnet sich fuer Verbuendete der Partei %d",
                   wallFactionIndex,AiImproved_SlotIndex(wallArmyRuntime),(unsigned)wallArmyRuntime->armyAssetId,
                   x / Q12_ONE,y / Q12_ONE,moverFactionIndex);
  }
  return true;
}

static int64_t AiImproved_IntegerSqrt(int64_t value)
{
  if (value <= 0) {
    return 0;
  }
  int64_t root = 0;
  int64_t bit = (int64_t)1 << 62;
  while (bit > value) bit >>= 2;
  while (bit != 0) {
    if (value >= root + bit) {
      value -= root + bit;
      root = (root >> 1) + bit;
    }
    else {
      root >>= 1;
    }
    bit >>= 2;
  }
  return root;
}

bool AiImproved_WallBackOff(WorldRuntimeContext *worldRuntime,int factionIndex,Q12 positionX,Q12 positionY,
                            Q12 targetX,Q12 targetY,Q12 *outX,Q12 *outY)
{
  if (worldRuntime == nullptr || !AiImproved_WallSwitchesUsable() || !AiImproved_Settings().wallsOpen) {
    return false;
  }
  const int64_t towardX = (int64_t)targetX - positionX;
  const int64_t towardY = (int64_t)targetY - positionY;
  const int64_t towardLength = AiImproved_IntegerSqrt(towardX * towardX + towardY * towardY);
  if (towardLength < Q12_ONE) {
    return false;
  }
  /* a wall within 1.75 that does not open for this unit, on the side of the target */
  static constexpr int64_t WALL_NEAR_Q12 = Q12_ONE * 7 / 4;
  bool wallAhead = false;
  for (WorldOwnerListNode *node = worldRuntime->ownerListHead; node != nullptr && !wallAhead; node = node->nextNode) {
    if (node->ownerClassId != WORLD_OWNER_RUNTIME_MODEL) {
      continue;
    }
    ModelRuntimeSlot *modelRuntime = WorldOwnerNode_ModelRuntime(node);
    ModelDefinition *definition = modelRuntime->definitionOrSavedId.runtimeDefinition;
    ArmyRuntimeSlot *wallArmy = modelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
    if (definition->runtimeClassId != MODEL_RUNTIME_CLASS_23 || wallArmy == nullptr ||
        Any(modelRuntime->classState.stateFlags & ARMY_RUNTIME_FLAG_DESTROYED)) {
      continue;
    }
    if (wallArmy->factionIndex == factionIndex ||
        (AiImproved_Settings().wallsOpen && AiImproved_FactionsFriendly(wallArmy->factionIndex,factionIndex) &&
         AiImproved_FactionsFriendly(factionIndex,wallArmy->factionIndex))) {
      continue; /* opens for this unit */
    }
    ModelRuntimeNode *modelNode = modelRuntime->rootModelNodeOrSavedOffset.modelNode;
    const int64_t wallX = (int64_t)(modelNode->worldTransform).translation.x - positionX;
    const int64_t wallY = (int64_t)(modelNode->worldTransform).translation.y - positionY;
    if (wallX * wallX + wallY * wallY <= WALL_NEAR_Q12 * WALL_NEAR_Q12 && wallX * towardX + wallY * towardY > 0) {
      wallAhead = true;
    }
  }
  if (!wallAhead) {
    return false;
  }
  /* three units back, away from the target */
  *outX = (Q12)(positionX - towardX * 3 * Q12_ONE / towardLength);
  *outY = (Q12)(positionY - towardY * 3 * Q12_ONE / towardLength);
  AiImproved_LogPath("Partei %d: Einheit bei %d/%d kommt an einer Mauer nicht weiter (Ziel %d/%d), setzt zurueck "
                     "nach %d/%d",factionIndex,positionX / Q12_ONE,positionY / Q12_ONE,targetX / Q12_ONE,
                     targetY / Q12_ONE,*outX / Q12_ONE,*outY / Q12_ONE);
  return true;
}

/* v17o: ki.ini "boden_angleichen" (single player, never with "Original Thandor") */
bool AiImproved_GroundLevelingActive()
{
  return AiImproved_WallSwitchesUsable() && AiImproved_Settings().groundLeveling;
}

/* v17n: ki.ini "tritium_tempofix" (single player, never with "Original Thandor") */
bool AiImproved_TritiumTempoFixActive()
{
  return AiImproved_WallSwitchesUsable() && AiImproved_Settings().tritiumTempoFix;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* v17n: split routes (ki.ini "wege_teilen")                                                                    */

bool AiImproved_SplitRoutesActive()
{
  /* v17t: with "linien = an" the own pathing spreads every group over the lines of the network itself */
  return AiImproved_IsActive() && AiImproved_Settings().splitRoutes && AiMapSites_Loaded() && !AiImproved_LinesActive();
}

int AiImproved_PlanSplitRoutes(FactionRuntimeIndex factionIndex,ArmyRuntimeSlot **armies,uint32_t armyCount,
                               ModelRuntimeSlot *targetModelRuntime,AiMapRouteVia *outRoutes)
{
  if (!AiImproved_SplitRoutesActive() || armyCount < 4 || targetModelRuntime == nullptr) {
    return 0;
  }
  ArmyRuntimeSlot *targetArmy = targetModelRuntime->ownerArmyRuntimeOrSavedOffset.armyRuntime;
  Q12 targetX;
  Q12 targetY;
  if (targetArmy == nullptr || !AiImproved_ArmyPosition(targetArmy,&targetX,&targetY)) {
    return 0;
  }
  int64_t sumX = 0;
  int64_t sumY = 0;
  uint32_t counted = 0;
  for (uint32_t i = 0; i < armyCount; i++) {
    Q12 x;
    Q12 y;
    if (armies[i] != nullptr && AiImproved_ArmyPosition(armies[i],&x,&y)) {
      sumX += x;
      sumY += y;
      counted++;
    }
  }
  if (counted < 4) {
    return 0;
  }
  const Q12 fromX = (Q12)(sumX / counted);
  const Q12 fromY = (Q12)(sumY / counted);
  /* only for a long way: near targets have no second route worth the detour */
  static constexpr int64_t SPLIT_MIN_DISTANCE_Q12 = 20 * (int64_t)Q12_ONE;
  if (AiImproved_ManhattanQ12(fromX,fromY,targetX,targetY) < SPLIT_MIN_DISTANCE_Q12) {
    AiImproved_Log("Partei %d: Angriffsgruppe (%u Einheiten) bleibt auf einem Weg: Ziel nah (%d Felder)",factionIndex,
                   armyCount,(int)(AiImproved_ManhattanQ12(fromX,fromY,targetX,targetY) / Q12_ONE));
    return 0;
  }
  /* one detour per three units, at most two (three routes with the direct one) */
  const int maxRoutes = armyCount >= 6 ? 2 : 1;
  int percents[2] = {0,0};
  const char *reason = "";
  const int found = AiMapSites_AlternativeRoutes(fromX,fromY,targetX,targetY,maxRoutes,outRoutes,percents,&reason);
  if (found == 0) {
    AiImproved_Log("Partei %d: Angriffsgruppe (%u Einheiten) bleibt auf einem Weg: %s",factionIndex,armyCount,reason);
  }
  if (found > 0) {
    if (found == 1) {
      AiImproved_Log("Partei %d: Angriffsgruppe (%u Einheiten) teilt sich auf 2 Wege, Umweg ueber %d/%d (+%d %%)",
                     factionIndex,armyCount,outRoutes[0].x[0] / Q12_ONE,outRoutes[0].y[0] / Q12_ONE,percents[0]);
    }
    else {
      AiImproved_Log("Partei %d: Angriffsgruppe (%u Einheiten) teilt sich auf 3 Wege, Umwege ueber %d/%d (+%d %%) "
                     "und %d/%d (+%d %%)",factionIndex,armyCount,outRoutes[0].x[0] / Q12_ONE,
                     outRoutes[0].y[0] / Q12_ONE,percents[0],outRoutes[1].x[0] / Q12_ONE,outRoutes[1].y[0] / Q12_ONE,
                     percents[1]);
    }
  }
  return found;
}
