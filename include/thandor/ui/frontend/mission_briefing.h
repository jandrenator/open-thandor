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

/* Own edition v18h: the opponent slider of the mission page. Prepare sets its range (0..7 = the AI level of ki.ini in
   a single player game without "Original Thandor", otherwise the original's 80..120 %) and the group's title;
   Changed writes the level after a move and is false when the slider is the original's. */
struct FrontendUiImage;
void FrontendLevelSlider_Prepare(FrontendUiImage *ui);
bool FrontendLevelSlider_Changed(FrontendUiImage *ui);

#endif /* THANDOR_UI_FRONTEND_MISSION_BRIEFING_H */
