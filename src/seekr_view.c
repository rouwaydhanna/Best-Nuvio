#include "seekr_view.h"
#include "layout.h"
#include "text.h"
#include <math.h>
#include <stdio.h>

GfxRect seekr_view_rail(float y){return (GfxRect){224.0f,y,NV_SCREEN_W-448.0f,6.0f};}
static void time_(char *dest,size_t n,double seconds) {
  int s=(int)fmax(0,fmin(seconds,86400));
  if(s>=3600)snprintf(dest,n,"%d:%02d:%02d",s/3600,s/60%60,s%60);
  else snprintf(dest,n,"%d:%02d",s/60,s%60);   // same m:ss as the normal bar
}
void seekr_view_draw(const SeekrPreview q[SEEKR_PREVIEWS],double pos,double dur,
                        float y,float alpha,float r,float g,float b,float grows) {
  const float width=480.0f,height_px=270.0f,step=490.0f;
  float top=y-height_px-90.0f;
  // Os cartoes de fora continuam alem da tela, como uma faixa de filme.
  // O framebuffer corta suas bordas sem alterar a proporcao das imagens.
  for(int k=0;k<SEEKR_PREVIEWS;k++) {
    if(!q[k].valid)continue;
    int center=k==SEEKR_PREVIEWS/2;
    float w=center?width:width-12.0f,h=w*9.0f/16.0f;
    GfxRect tile={NV_SCREEN_W*.5f+(k-SEEKR_PREVIEWS/2)*step-w*.5f,top+(height_px-h)*.5f,w,h};
    if(q[k].tex) {
      gfx_tex_aspect_current=q[k].aspect;
      gfx_rect(tile,q[k].tex,GFX_CARD,0,0,0,14.0f/h,1,1,1,alpha*(center?1.0f:.86f));
      gfx_tex_aspect_current=0;
    } else gfx_color(tile,14.0f/h,.11f,.12f,.14f,.90f*alpha);
    if(center)gfx_ring_outside(tile,14.0f/h,3.0f,3.0f,.98f,.98f,1.0f,alpha);
  }
  // While seeking the bar swells from 6 to 16 px around the same centre line
  // and gets a knob, so it is obvious from the sofa that something is moving.
  GfxRect rail=seekr_view_rail(y);
  float hc=rail.h+10.0f*grows;
  rail.y-= (hc-rail.h)*.5f; rail.h=hc;
  gfx_color(rail,.5f,.88f,.92f,.97f,(.55f+.2f*grows)*alpha);
  float fraction=dur>0?(float)fmax(0,fmin(pos/dur,1)):0;
  if(fraction>0)gfx_color((GfxRect){rail.x,rail.y,rail.w*fraction,rail.h},.5f,r,g,b,alpha);
  { float d=22.0f+14.0f*grows, mx=rail.x+rail.w*fraction, my=rail.y+rail.h*.5f;
    gfx_color((GfxRect){mx-d*.5f-3,my-d*.5f-3,d+6,d+6},.5f,0,0,0,.6f*alpha);
    gfx_color((GfxRect){mx-d*.5f,my-d*.5f,d,d},.5f,.98f,.98f,.98f,alpha); }
  char current[24],total[24];time_(current,sizeof current,pos);time_(total,sizeof total,dur);
  TxtLine left=txt_line(TXT_PG_CLOCK,current,244,248,252,255);
  TxtLine dir=txt_line(TXT_PG_CLOCK,total,244,248,252,255);
  txt_draw_alpha(left,rail.x-28.0f-left.w,y+(rail.h-left.h)*.5f,alpha);
  txt_draw_alpha(dir,rail.x+rail.w+28.0f,y+(rail.h-dir.h)*.5f,alpha);
}
