#ifndef BN_SUBTITLE_ENGINE_H
#define BN_SUBTITLE_ENGINE_H
/* Selection and window ownership, independent of the track-selection panel.
 * Embedded Android cues belong to Media3. webOS/Mac windows are extracted by
 * the unmodified official Nuvio service. All app cues use video media time. */
void subtitle_engine_reset(void);
void subtitle_engine_select(int embedded, const char *externalUrl);
void subtitle_engine_select_headers(int embedded,const char *externalUrl,const char *headers);
void subtitle_engine_tick(double mediaSeconds, int delayMs);
int subtitle_engine_selected(void);
int subtitle_engine_native(void);
int subtitle_engine_loading(void);
int subtitle_engine_take_error(void);
/* Last reason the app could not draw the selected embedded track itself, so
 * the TV draws it ("" = the app draws it or no reason yet). */
const char *subtitle_engine_reason(void);
/* 1 when the selected embedded track is an image track (PGS) the app draws. */
int subtitle_engine_image(void);
/* Owner of the PGS frames to draw (imgsub_draw), 0 = none. Any thread. */
unsigned subtitle_engine_image_owner(void);
/* Starts the app's local service (port 2742) if it is asleep. Blocks: from a thread. */
void tv_service_wake(void);
/* Writes "headers":{...} from "Name: value" lines into an open JSON object. */
#include "jsw.h"
void subtitle_engine_json_headers(Jsw *w, const char *lines);

#endif
