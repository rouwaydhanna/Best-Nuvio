#ifndef NV_SUBTITLE_H
#define NV_SUBTITLE_H
#include <stddef.h>
#define SUBTITLE_SIMULTANEOUS 8
enum { SUB_OFF, SUB_LOADING, SUB_READY, SUB_ERROR };
typedef struct {
  double start,end_pos;
  char text[768];
  short an,bold_on,italic_on;
  int color;
  float posX,posY,resX,resY;
  int order;
} SubtitleCue;
/* A positive delay displays a cue later: file time = media time - delay. */
void subtitle_load(const char *url);
void subtitle_load_headers(const char *url,const char *headers);
void subtitle_disable(void);
void subtitle_set_body(const char *body_text);
void subtitle_update_body(const char *body_text);
unsigned subtitle_gen(void);
/* Installs a complete official extraction window, including a silent one. */
int subtitle_install_window(const char *body_text,unsigned gen);
int subtitle_on_em(unsigned gen);
unsigned subtitle_set_body_if(const char *body_text,unsigned gen);
int subtitle_update_body_if(const char *body_text,unsigned gen);
int subtitle_state(void);
/* A track in all caps is shown in normal letters (sub_case.c); on by itself. */
void subtitle_normal_case(int on);
/* The characters' names, one role per line, so that they keep their capitals. */
void subtitle_names(const char *roles);
void subtitle_pump(void);
char *subtitle_decode(const void *bytes,size_t size2);
int subtitle_text(double posSec,int delayMs,char *dst,size_t size);
int subtitle_cues(double posSec,int delayMs,SubtitleCue *dst,int max);
int subtitle_lines(double posSec,int offset,SubtitleCue *dst,int max,int *focus,int *start,int *total);
int subtitle_extract(const char *body_text,SubtitleCue **out2);
/* Start/end (file time) of the loaded cues that touch [ini,fim]; for autosync. */
int subtitle_times(double ini,double end_pos,double *starts,double *ends,int max);
int subtitle_extract_srt(const char *body_text,SubtitleCue **out2);
int subtitle_extract_ass(const char *body_text,SubtitleCue **out2);
int subtitle_eh_ass(const char *body_text);
#endif
