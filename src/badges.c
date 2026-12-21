#include "badges.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "settings.h"
#include "extras.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
static const char *ids[]={"r-4k","r-1080","r-720","q-remux","q-bluray","q-webdl","q-webrip","q-seadex","v-dv","v-hdr10plus","v-hdr10","v-hdr","v-imax-enhanced","v-imax","v-sdr","a-atmos-dv","a-atmos","a-truehd-dv","a-truehd","a-dtsx","a-dtshdma","a-dtshd","a-dts","a-dd-dv","a-ddp","a-dd","c-71","c-51","co-x265","co-x264","co-av1","p-netflix","p-prime","p-appletv","p-disney","p-max","p-hulu","p-peacock","p-paramount","p-crave","p-crunchyroll"};
#define NB (sizeof ids/sizeof ids[0])
static struct {char image[700],name[64];} art[NB];
static uint64_t bit(const char *id){for(size_t i=0;i<NB;i++)if(!strcmp(id,ids[i]))return UINT64_C(1)<<i;return 0;}
static int token(const char *s,const char *t){size_t n=strlen(t);for(const char *p=s;(p=strstr(p,t));p++)if((p==s||!isalnum((unsigned char)p[-1]))&&!isalnum((unsigned char)p[n]))return 1;return 0;}
// "5.1 GB" is a size, not channels.
static int notChannel(const char *q){while(*q==' ')q++;return !strncmp(q,"gb",2)||!strncmp(q,"mb",2)||!strncmp(q,"gib",3)||!strncmp(q,"mib",3);}
static int channels(const char *s,const char *t){for(const char *p=s;(p=strstr(p,t));p++)if((p==s||!isdigit((unsigned char)p[-1]))&&!isdigit((unsigned char)p[3])&&!notChannel(p+3))return 1;return 0;}
uint64_t badges_detect(const char *metadata) {
  char s[4096];size_t n=0;for(;metadata&&metadata[n]&&n<sizeof s-1;n++)s[n]=(char)tolower((unsigned char)metadata[n]);s[n]=0;
  uint64_t m=0;
#define HAS(t) token(s,t)
#define ADD(id) (m|=bit(id))
  int dv=HAS("dv")||HAS("dovi")||HAS("dolby vision")||HAS("dolby.vision")||HAS("dolby-vision")||HAS("dolby_vision");
  int atmos=HAS("atmos"),thd=HAS("truehd")||HAS("true-hd")||HAS("true hd");
  int ddp=HAS("ddp")||strstr(s,"ddp5")||strstr(s,"ddp7")||HAS("dd+")||HAS("eac3")||HAS("eac-3")||HAS("e-ac-3");
  int dd=HAS("ac3")||HAS("ac-3")||HAS("dd5.1")||HAS("dd2.0");
  if((HAS("4k")||HAS("2160p")||HAS("2160")||HAS("uhd"))&&!HAS("1080p")&&!HAS("720p"))ADD("r-4k");
  if(HAS("1080p")||HAS("1080i")||HAS("1080"))ADD("r-1080");
  if(HAS("720p")||HAS("720"))ADD("r-720");
  if(HAS("remux"))ADD("q-remux");else if(HAS("bluray")||HAS("blu-ray"))ADD("q-bluray");
  if(HAS("web-dl")||HAS("webdl")||HAS("web.dl")||HAS("web dl"))ADD("q-webdl");
  if(HAS("webrip")||HAS("web-rip")||HAS("web.rip"))ADD("q-webrip");
  if(HAS("seadex"))ADD("q-seadex");
  if(HAS("hdr10+")||HAS("hdr10plus")||HAS("hdr10p"))ADD("v-hdr10plus");
  else if(HAS("hdr10"))ADD("v-hdr10");else if(HAS("hdr")||HAS("hlg"))ADD("v-hdr");
  if(HAS("imax enhanced")||HAS("imax.enhanced"))ADD("v-imax-enhanced");else if(HAS("imax"))ADD("v-imax");
  if(HAS("sdr"))ADD("v-sdr");
  if(atmos)ADD(dv?"a-atmos-dv":"a-atmos");
  else if(thd)ADD(dv?"a-truehd-dv":"a-truehd");
  else if(ddp||dd)ADD(dv?"a-dd-dv":ddp?"a-ddp":"a-dd");
  else if(dv)ADD("v-dv");
  if(HAS("dts:x")||HAS("dts-x")||HAS("dts.x"))ADD("a-dtsx");
  else if(HAS("dts-hd ma")||HAS("dts-hd.ma")||HAS("dts.hd.ma")||HAS("dts-ma"))ADD("a-dtshdma");
  else if(HAS("dts-hd")||HAS("dts.hd"))ADD("a-dtshd");else if(HAS("dts"))ADD("a-dts");
  // Channels glued to the codec ("DDP5.1", "AAC5.1", "TrueHD7.1") are the
  // scene norm, so only DIGITS around them disqualify (not "15.1 GB").
  if(channels(s,"7.1")||channels(s,"7.0"))ADD("c-71");else if(channels(s,"5.1")||channels(s,"5.0"))ADD("c-51");
  if(HAS("hevc")||HAS("x265")||HAS("h265")||HAS("h.265"))ADD("co-x265");
  if(HAS("avc")||HAS("x264")||HAS("h264")||HAS("h.264"))ADD("co-x264");if(HAS("av1"))ADD("co-av1");
  // Scene tags too ("Show.S01E01.1080p.NF.WEB-DL"): NF, AMZN, DSNP, ATVP, HMAX,
  // PCOK, PMTP are the standard source tags of WEB releases.
  if(HAS("netflix")||HAS("nflx")||HAS("nf"))ADD("p-netflix");
  if(HAS("amzn")||HAS("amazon")||HAS("prime video")||HAS("primevideo"))ADD("p-prime");
  if(HAS("atvp")||HAS("atv+")||HAS("apple tv")||HAS("appletv"))ADD("p-appletv");
  if(HAS("dsnp")||HAS("disney"))ADD("p-disney");if(HAS("hmax")||HAS("hbo")||HAS("max"))ADD("p-max");
  if(HAS("hulu"))ADD("p-hulu");if(HAS("pcok")||HAS("peacock"))ADD("p-peacock");
  if(HAS("pmtp")||HAS("paramount"))ADD("p-paramount");if(HAS("crave"))ADD("p-crave");
  if(HAS("crunchyroll"))ADD("p-crunchyroll");
#undef HAS
#undef ADD
  return m;
}
int badges_has(uint64_t mask,const char *id){uint64_t b=bit(id);return b&&(mask&b);}
uint64_t badges_provider(const char *name){return badges_detect(name)&(~UINT64_C(0)<<31);}
const char *badges_source_hdr(uint64_t mask) {
  if (mask & bit("v-hdr10plus")) return "HDR10+ source";
  if (mask & bit("v-hdr10")) return "HDR10 source";
  if (mask & bit("v-hdr")) return "HDR source";
  return NULL;
}
void badges_load(const char *dir) {
  char path[700];snprintf(path,sizeof path,"%s/badges/index.json",dir);FILE *f=fopen(path,"rb");if(!f)return;
  char body[24000];size_t n=fread(body,1,sizeof body-1,f);body[n]=0;fclose(f);
  for(const char *p=js_array(body,NULL,"badges");p;p=js_next(js_end(p))){char id[48],name[64],file[128];const char *e=js_end(p);
    js_text(p,e,"id",id,sizeof id);js_text(p,e,"name",name,sizeof name);js_text(p,e,"image",file,sizeof file);
    if(strchr(file,'/')||strstr(file,".."))continue;
    for(size_t i=0;i<NB;i++)if(!strcmp(ids[i],id)){snprintf(art[i].image,sizeof art[i].image,"%s/badges/%s",dir,file);snprintf(art[i].name,sizeof art[i].name,"%s",name);}
  }
}
// BADGE ROW, light or dark. The dark one exists because since 16/09 the
// SELECTED row is a LIGHT surface (see the fill comment in streams.c): white
// art on a white row cannot be seen. Owner's report:
// "in the sources the lower badges ... did not change color to black when
// selected".
//
// IT CAN BE TINTED because the 41 art files in badges/ are MONOCHROME WHITE — the
// shape lives in the alpha and the RGB is 255 in all of them (checked file by file).
// So the dark one goes through GFX_BRAND, which takes the shape from the alpha and the color from uCor.
//
// THE LIGHT ONE STAYS ON GFX_TEXT ON PURPOSE. The two modes give the same pixel
// for opaque white art, but diverge on the downscaled edge (GFX_TEXT filters the
// RGB too, GFX_BRAND does not), and the light one is what detail.c, home.c and see_all.c
// already draw today. Changing their mode is not the reported defect.
static float row(uint64_t mask,float x,float y,float maxW,float h,float a,int dark) {
  float start=x;
  // THE DARK INK IS THE RESTING SURFACE of the unselected row
  // (.135,.135,.14 in streams.c). Over the light row it is the ink the app
  // already uses, and not a gray invented just for this row.
  float cr=dark?.135f:1.f,cg=dark?.135f:1.f,cb=dark?.14f:1.f;
  int t1=dark?26:225,t2=dark?28:228,t3=dark?34:235;
  for(size_t i=0;i<NB;i++)if((mask&(UINT64_C(1)<<i))&&art[i].image[0]) {
    GLuint t=tex_get_larg(art[i].image,128);float aspect=tex_aspect(art[i].image),w=aspect>0?h*aspect:80;
    if(w>144)w=144;if(x+w>start+maxW)break;
    if(t&&aspect>0){float height=w/aspect;gfx_rect((GfxRect){x,y+(h-height)*.5f,w,height},t,dark?GFX_BRAND:GFX_TEXT,0,0,0,0,cr,cg,cb,a);}
    else {TxtLine l=txt_line_cut(TXT_MINI,art[i].name,t1,t2,t3,255,w);txt_draw_alpha(l,x,y+(h-l.h)*.5f,a);}
    x+=w+14;
  }return x-start;
}
float badges_draw(uint64_t mask,float x,float y,float maxW,float h,float a) {
  return row(mask,x,y,maxW,h,a,0);
}
float badges_draw_dark(uint64_t mask,float x,float y,float maxW,float h,float a) {
  return row(mask,x,y,maxW,h,a,1);
}

// --- SELOS DE TEXTO ----------------------------------------------------------
float badge_width(const char *text) {
  TxtLine l = txt_line(TXT_CAPTION2, text, 0, 0, 0, 255);
  return (float)l.w + BADGE_PADX * 2.0f;
}
float badge_draw(float x, float y, const char *text, BadgeStyle style, float a) {
  float fr = 0.10f, fg = 0.11f, fb = 0.13f, fa = 0.85f;
  int c = 235;
  TxtLine l;
  GfxRect p;
  switch (style) {
    case BADGE_ERASED: c = 170; break;
    case BADGE_HIGHLIGHT:
      // 18 % of the highlight color over the dark panel: reads as "lit" without
      // competing with the focused row, which is a full highlight.
      settings_accent(&fr, &fg, &fb); fa = 0.18f; break;
    case BADGE_HIGHLIGHT_FULL:
      c = (int)(settings_accent_ink(&fr, &fg, &fb) * 255.0f + 0.5f); fa = 1.0f; break;
    case BADGE_ABOUT_HIGHLIGHT: {
      float t = settings_accent_ink(NULL, NULL, NULL);
      fr = fg = fb = t; fa = 0.12f; c = settings_ink_focus2(); break; }
    default: break;
  }
  l = txt_line(TXT_CAPTION2, text, c, c, c, 255);
  p.x = x; p.y = y; p.w = (float)l.w + BADGE_PADX * 2.0f; p.h = BADGE_H;
  gfx_color(p, 0.5f, fr, fg, fb, fa * a);
  txt_draw_alpha(l, x + BADGE_PADX, y + (BADGE_H - (float)l.h) * 0.5f, a);
  return p.w;
}
static void ratingText(char *dst, size_t n, int rating) {
  // Decimal separator by language: "8,4" in Portuguese, "8.4" in English — in
  // English the comma reads as a broken thousands separator (see recommend.c).
  snprintf(dst, n, settings_lang_english() ? "%d.%d" : "%d,%d", rating / 10, rating % 10);
}
// Settings > Ratings > IMDb off hides every IMDb badge in the app (1.5.51).
int badge_imdb_visible(void) { return settings_mdblist_source(EX_IMDB); }
float badge_imdb_width(int rating) {
  char t[8]; TxtLine l;
  if (rating <= 0 || !badge_imdb_visible()) return 0.0f;
  ratingText(t, sizeof t, rating);
  l = txt_line(TXT_CAPTION2, t, 0, 0, 0, 255);
  return BADGE_IMDB_W + BADGE_IMDB_GAP + (float)l.w;
}
float badge_imdb(float x, float y, int rating, int dark, float a) {
  char t[8]; TxtLine l, lm; GfxRect m;
  int c = dark ? settings_ink_focus() : 235;
  if (rating <= 0 || !badge_imdb_visible()) return 0.0f;
  ratingText(t, sizeof t, rating);
  l = txt_line(TXT_CAPTION2, t, c, c, c, 255);
  m.x = x; m.y = y; m.w = BADGE_IMDB_W; m.h = BADGE_H;
  // #F5C518 is the brand yellow; the text is black because that is how it
  // exists — it follows neither the highlight nor the row's ink.
  gfx_color(m, BADGE_IMDB_R / BADGE_H, 0.961f, 0.773f, 0.094f, a);
  lm = txt_line(TXT_MINI, "IMDb", 10, 10, 10, 255);
  txt_draw_alpha(lm, m.x + (m.w - (float)lm.w) * 0.5f, m.y + (m.h - (float)lm.h) * 0.5f, a);
  txt_draw_alpha(l, x + BADGE_IMDB_W + BADGE_IMDB_GAP, y + (BADGE_H - (float)l.h) * 0.5f, a);
  return BADGE_IMDB_W + BADGE_IMDB_GAP + (float)l.w;
}

// Episode rating: the SAME brand yellow as the IMDb mark, but as an OUTLINE with
// the episode code inside ("S6 E6") — filled yellow is the title, outlined
// yellow is one episode of it. Roro asked for the two side by side (2026-12-06).
static float widthTagEp(const TxtLine *le) {
  return (float)le->w + 2.0f * 9.0f;
}
float badge_imdb_ep_width(const char *tag, int rating) {
  char t[8]; TxtLine l, le;
  if (rating <= 0 || !tag || !tag[0] || !badge_imdb_visible()) return 0.0f;
  ratingText(t, sizeof t, rating);
  l = txt_line(TXT_CAPTION2, t, 0, 0, 0, 255);
  le = txt_line(TXT_MINI, tag, 0, 0, 0, 255);
  return widthTagEp(&le) + BADGE_IMDB_GAP + (float)l.w;
}
float badge_imdb_ep(float x, float y, const char *tag, int rating, int dark, float a) {
  char t[8]; TxtLine l, le; GfxRect m;
  int c = dark ? settings_ink_focus() : 235;
  if (rating <= 0 || !tag || !tag[0] || !badge_imdb_visible()) return 0.0f;
  ratingText(t, sizeof t, rating);
  l = txt_line(TXT_CAPTION2, t, c, c, c, 255);
  le = txt_line(TXT_MINI, tag, 245, 197, 24, 255);
  m.x = x; m.y = y; m.w = widthTagEp(&le); m.h = BADGE_H;
  gfx_color(m, BADGE_IMDB_R / BADGE_H, 0.0f, 0.0f, 0.0f, 0.35f * a);
  gfx_ring(m, BADGE_IMDB_R / BADGE_H, 2.0f, 0.961f, 0.773f, 0.094f, a);
  txt_draw_alpha(le, m.x + (m.w - (float)le.w) * 0.5f, m.y + (m.h - (float)le.h) * 0.5f, a);
  txt_draw_alpha(l, x + m.w + BADGE_IMDB_GAP, y + (BADGE_H - (float)l.h) * 0.5f, a);
  return m.w + BADGE_IMDB_GAP + (float)l.w;
}

// "S6 E6" / "T6 E6" by language.
void badge_imdb_ep_tag(char *dst, size_t n, int season, int episode2) {
  snprintf(dst, n, settings_lang_english() ? "S%d E%d" : "T%d E%d", season, episode2);
}
