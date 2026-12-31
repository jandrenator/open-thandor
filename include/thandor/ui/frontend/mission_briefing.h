/*
 * Open Thandor
 * Project: https://github.com/idkFoxes/open-thandor/tree/main
 * File: https://github.com/idkFoxes/open-thandor/blob/main/include/thandor/ui/frontend/mission_briefing.h
 * Reverse engineering by idkFoxes 2026
 */

#ifndef THANDOR_UI_FRONTEND_MISSION_BRIEFING_H
#define THANDOR_UI_FRONTEND_MISSION_BRIEFING_H

#include <thandor/ui/controls/types.h>
#include <thandor/core/contracts.h>

/* Mission briefing text of faction f (1..7) of a level: this + f + level title id * 0x10 (level text page). */
inline constexpr int32_t TEXT_ID_LEVEL_BRIEFING_BASE = 0x230017;
/* Extension code ".flm" (movie) for WidePath_SetExtensionCode, as the WIDE_PATH_EXTENSION_* in core/text/path.h */
#ifndef WIDE_PATH_EXTENSION_FLM
#define WIDE_PATH_EXTENSION_FLM 0x6D6C66
#endif

void FrontendMissionBriefingPage_Initialize(UiRootNode *frontendRoot);

/* Own edition: two smooth sliders on the mission briefing page in single-player (without "Original Thandor"):
   1. AI aggression / attack rhythm (50..200 %, reuses gameSpeedSlider),
   2. Player Xenite & Tritium extraction handicap (50..250 %, dynamically attached second slider).
   In network games or "Original Thandor", the single original 80..120 % slider is restored unchanged. */
struct FrontendUiImage;
void FrontendLevelSlider_Prepare(FrontendUiImage *ui);
bool FrontendLevelSlider_Changed(FrontendUiImage *ui);
void FrontendBriefingSliders_Commit();

#endif /* THANDOR_UI_FRONTEND_MISSION_BRIEFING_H */
