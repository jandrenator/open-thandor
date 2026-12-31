/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/gameplay/ai/base_reach.h
 *
 * Improved AI (version 17d): which open ground of a faction's base a ground vehicle can still drive out of. It works
 * on the pathing scratch grid exactly as the route planning sees it for a vehicle of a given footprint radius class:
 * buildings (low distance bands), slopes and deep water (terrain class bits) and the map edge block, units do not.
 * "Out" is the rim of a disc around the base, and every part of the open ground of about 50 square fields or more
 * (where the disc cuts through a slope); a base without a way out over land (an island) counts from the ground
 * around its headquarters instead.
 *
 * The AI asks it before it places a building: the building must not cut off a part of the base from the way out
 * (a courtyard between buildings and a slope, where the units then gather and stay), and the door of a factory must
 * lead to ground that has the way out - not into a pocket beside the base.
 */

#ifndef THANDOR_GAMEPLAY_AI_BASE_REACH_H
#define THANDOR_GAMEPLAY_AI_BASE_REACH_H

#include <thandor/core/types.h>
#include <thandor/gameplay/army/types.h>
#include <thandor/core/contracts.h>

/* footprint radius class of the ground the AI keeps open: PW Wolf, pioneer, Dachs, Panther and Orang (2); the doors
   of the factories are asked for their widest vehicle first. Traversal class 6 (the land vehicles' classes 4..6
   share the same slope and water limits). */
inline constexpr int AI_BASE_REACH_CLASS_CORE = 2;

/* The next question is about a new state of the grid (a building was placed): forget the prepared ground. */
void AiBaseReach_Invalidate();

/* v17s: a new game or a loaded one - forgets the buildings just placed and the places the rescue has cleared. */
void AiBaseReach_OnSessionStart();

/* v17s: the faction has just placed this building. The scratch grid takes it up only at its next refresh (every 16th
   tick); until then the window treats its ring as closed, so the next building of the same pass is tested against
   it. Forgets the prepared ground like AiBaseReach_Invalidate. */
void AiBaseReach_NotePlaced(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY,uint32_t footprintRadius);

/* Prepares the ground of the planning faction's base (workspace 00, the headquarters) for radiusClass: the window,
   the way out and what is connected to it now. False without buildings or scratch grid: then every test passes. */
bool AiBaseReach_Prepare(FactionRuntimeIndex factionIndex,int radiusClass);

/* A building of this footprint radius at the point: true when every existing factory door and every ground unit of
   the faction that has the way out keeps it and (countSize) no large part of the base is cut off it. Afterwards
   AiBaseReach_PointHasWayOut asks about the ground with this building. Needs AiBaseReach_Prepare with the same
   class. */
bool AiBaseReach_CandidateKeepsGround(Q12 worldX,Q12 worldY,uint32_t footprintRadius,int radiusClass,bool countSize);

/* A second building that appears together with the next candidates (the pioneer next to a new extractor turns into a
   pioneer base where it stands); footprintRadius 0 ends it. */
void AiBaseReach_SetCompanion(Q12 worldX,Q12 worldY,uint32_t footprintRadius);

/* With the candidate of the last AiBaseReach_CandidateKeepsGround: the open cell nearest to this point (a door,
   within 2 fields; units coming out of a blocked cell drive to the nearest open one) has the way out. */
bool AiBaseReach_PointHasWayOut(Q12 worldX,Q12 worldY);

/* the same, but a unit must be able to stand on the point itself (AiBaseReach_PointHasWayOut also accepts a point up
   to two fields inside a cliff or a building) */
bool AiBaseReach_PointIsOpen(Q12 worldX,Q12 worldY);

/* The water around a harbour's place, for the widest ship: false when it cannot be judged. WaterAhead: how many fields
   (0..6) straight out of a harbour door at this place a ship can swim, with a way out. Needs PrepareWater first. */
bool AiBaseReach_PrepareWater(FactionRuntimeIndex factionIndex,Q12 worldX,Q12 worldY);
/* Water for ships within the base window (looked at once a minute): without it a harbour is not worth its Xenit. */
bool AiBaseReach_BaseHasWater(FactionRuntimeIndex factionIndex);
int AiBaseReach_WaterAhead(Q12 worldX,Q12 worldY,Q12 doorX,Q12 doorY);

/* Protocol (status line): how many of the faction's ground units stand in the base window on ground without the
   way out (each with its own radius and traversal class), and how many factory doors open onto such ground
   (class 2). */
void AiBaseReach_CountEnclosed(FactionRuntimeIndex factionIndex,uint32_t *outUnits,uint32_t *outDoors);

/* Planning pass of an AI faction: when a factory door or at least two ground units have been shut in for three looks
   (20 seconds apart), dismantles the tower, lab, storage or power plant whose removal gives them the way out.
   v17s: the cleared place stays free - AiBaseReach_CandidateKeepsGround refuses a building on it. */
void AiBaseReach_FreeShutIn(FactionRuntimeIndex factionIndex);

/* Test aid (OPEN_THANDOR_AI_REACH_DUMP=1): writes basis_<faction>_<minute>.ppm, the base window in class 2:
   way out (green), open without it (red), buildings (grey), terrain (dark), units (blue, yellow when shut in),
   doors (magenta). */
void AiBaseReach_DumpPicture(FactionRuntimeIndex factionIndex);

#endif
