/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/ui/ingame/hud.h
 * Reverse engineering by idkFoxes 2026
 */

#ifndef THANDOR_UI_INGAME_HUD_H
#define THANDOR_UI_INGAME_HUD_H

#include <thandor/ui/controls/types.h>
#include <thandor/ui/ingame/types.h>
#include <thandor/core/contracts.h>

/* Diplomacy panel texts (InGameOtherPlayerCommand_RebuildTargetEntries, see the diplomacyRow* labels in
   InGameUiImage): the player number is 0x2190 + faction index, the relation label 0x21A3 + the 4-bit
   relation state of the faction record's packedRelationStates. */
inline constexpr int32_t TEXT_ID_PLAYER_NUMBER_BASE = 0x2190;
inline constexpr int32_t TEXT_ID_DIPLOMATIC_RELATION_BASE = 0x21A3;

/* Faction status lines of the HUD (InGameHud_UpdateStatusCountersAndSessionPrompts): template with the faction
   name (selector 0), the roster (1) and the score (2); the roster text with the player list (selector 0), or
   the text used without players */
inline constexpr int32_t TEXT_ID_FACTION_STATUS_TEMPLATE = 0x21D2;
inline constexpr int32_t TEXT_ID_FACTION_ROSTER_TEMPLATE = 0x21D3;
inline constexpr int32_t TEXT_ID_FACTION_NO_ROSTER = 0x21D4;

/* Player status lines of a network game (InGamePanel_RebuildPlayerStatusRows), by readyOrWaitState zero or not;
   selector 0 = player name */
inline constexpr int32_t TEXT_ID_PLAYER_STATUS_STATE_ZERO = 0xFF05;
inline constexpr int32_t TEXT_ID_PLAYER_STATUS_STATE_SET = 0xFF06;

void InGameMapAction_RecenterViewFromGridCoordinates(UiNodeBase *mapControl);

void InGameHud_UpdateStatusCountersAndSessionPrompts();

void InGamePanel_RebuildPlayerStatusRows(void *inGameRoot);

void InGameOtherPlayerCommand_RebuildTargetEntries(UiNodeBase *node);

void InGameOtherPlayerCommand_DispatchSelectedTarget(UiCommandSpriteButtonControl *control);

/* The relation icon a right press on the open diplomacy panel hits, else UI_NODE_NONE (own edition). */
UiNodeBase *InGameDiplomacyPanel_RightPressTarget(UiPixelCoordinate pointerY,UiPixelCoordinate pointerX,
          UiImageControl *hoverTarget);

/* open-thandor v18d (ki.ini "friedensvertrag"): per frame - rebuilds the diplomacy panel when a peace treaty began or
   ended and keeps the treaty rows' time text running (hud.cpp). */
void InGameDiplomacyPanel_UpdatePeaceTreaties(UiNodeBase *rootNode);

void InGameHud_UpdateCurrentFactionMetricCache();

extern uint16_t *g_InGamePlayerListTextScratchUtf16;
extern InGamePlayerStatusTextSlot g_InGamePlayerStatusTextSlots[8];
extern uint16_t g_EmptyFrontendPlayerNameUtf16[1];

extern uint32_t g_InGameReadyStateToggleFlags;

extern uint16_t *g_InGameFactionStatusTextScratchUtf16;
/* Jdnr "punkte_fenster" (AiImproved_ScoreWindowActive, from Open Thandor Rust): the widest line of the faction status
   text in logical pixels and a copy of the text with every colour black (the outline), both from the last
   InGameHud_UpdateStatusCountersAndSessionPrompts; the copy is empty while the switch is off. */
extern int32_t g_InGameFactionStatusWidestLine;
uint16_t *InGameHud_FactionStatusOutlineText();

extern uint16_t g_FrontendCurrentFactionPrimaryResourceTextUtf16[16]; /* decimal xenite amount, bound to a template text control */

#endif /* THANDOR_UI_INGAME_HUD_H */
