/*
 * Open Thandor
 * File: include/thandor/assets/text/enemy_side_texts.h
 * The mission texts of the opposing side (Jdnr, Jan 28.12.2026; not part of the original game).
 */

#ifndef THANDOR_ASSETS_TEXT_ENEMY_SIDE_TEXTS_H
#define THANDOR_ASSETS_TEXT_ENEMY_SIDE_TEXTS_H

#include <stdint.h>
#include <thandor/assets/text/resources.h>

/* The campaigns "Nimm 2" and "Luke" seen from faction 3 and the main campaign seen from the opponents of Ares (switch "gegenseite", gameplay/session/enemy_side.h). The
   original only has the placeholder "Langtext fuer die 3. Partei." there. German for German, English for every other
   language. The texts replace the level text lines f (short) and 7 + f (long) of the opposing factions f, so every
   page that shows them (briefing, mission help in the game) finds them under the original's id. */

/* true when the level with this title text index has a text for the faction */
bool EnemySideTexts_Has(uint32_t titleIndex,uint32_t faction);

/* The first faction the level's texts are written for (all of them share one text), 0 for a level without one. */
uint32_t EnemySideTexts_Faction(uint32_t titleIndex);

/* The objective line in the game shows the short text; false: the generated one (or there is no text). */
bool EnemySideTexts_ShortIsObjective(uint32_t titleIndex,uint32_t faction);

/* The mission title of the opposing side, nullptr for a level without one. */
uint16_t *EnemySideTexts_Title(uint32_t titleIndex);

/* The text id of the campaign's name on the opposing side, for a level EnemySideTexts_Has knows. */
TextResourceId EnemySideTexts_CampaignTitle(uint32_t titleIndex);

/* TextResource_TryResolve: the text of a level description id this module replaces; false for any other id. */
bool EnemySideTexts_TryResolve(TextResourceId resourceId,uint16_t **outText);

/* The enemy of "Nimm 2" plays in purple (Alderaden) or in the colour chosen for it, but the original texts call it
   Golrathen: the text with the name of its colour (a copy), or text itself while it is grey. The first form only for
   the level texts of that campaign. */
uint16_t *EnemySideTexts_NameNimm2Enemy(TextResourceId resourceId,uint16_t *text);
uint16_t *EnemySideTexts_NameEnemy(uint16_t *text);

#endif /* THANDOR_ASSETS_TEXT_ENEMY_SIDE_TEXTS_H */
