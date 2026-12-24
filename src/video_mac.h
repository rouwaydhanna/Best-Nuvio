#ifndef NV_VIDEO_MAC_H
#define NV_VIDEO_MAC_H

#include "video.h"

// Development backend. Only the Mac build with NV_MAC_VIDEO links it.
int mac_video_start(void);
int mac_video_play(const char *url, const char *headers);
void mac_video_pump(void);
void mac_video_stop(void);
void mac_video_pause(int paused);
void mac_video_volume(int pct);
void mac_video_fetch(double seconds);
void mac_video_window(int x, int y, int w, int h);
void mac_video_window_source(int sx, int sy, int sw, int sh,
                            int dx, int dy, int dw, int dh);
void mac_video_draw(void);
void mac_video_draw_alpha(float a);
double mac_video_pos(void);
double mac_video_duration(void);
int mac_video_playing(void);
int mac_video_ready(void);
int mac_video_active(void);
int mac_video_failed(void);
void mac_video_break(void);
int mac_video_finished(void);
int mac_video_width(void);
int mac_video_height(void);
void mac_video_prefer_audio(const char *language);
int mac_video_n_audio(void);
const VideoTrack *mac_video_audio(int i);
int mac_video_audio_current(void);
void mac_video_choose_audio(int i);
int mac_video_n_subtitle(void);
const VideoTrack *mac_video_subtitle(int i);
int mac_video_subtitle_current(void);
void mac_video_choose_subtitle(int i);
int mac_video_subtitle_native(char *dst, int size);

#endif
