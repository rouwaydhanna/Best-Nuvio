#include "disponivel.h"
#include "cartaorot.h"
#include "vertudo.h"
#include "arteausente.h"
#include "ajustes.h"
#include "idioma.h"
#include "badges.h"
#include "descoberta.h"
#include "catalogo.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "layout.h"
#include "anim.h"
#include "ajustes.h"
#include "diretor.h"
#include "addons.h"
#include "nuvem.h"
#include "seriealias.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

// MEASUREMENTS from the web (catalogSeeAllScreen, .seeall-card): poster 248 wide
// and radius 12. At 1920, 5 columns fit with the screen gutter on both sides.
#define VT_COLS      (timeline ? 1 : 5)
#define VT_CARD_W  248.0f
#define VT_CARD_H  (timeline ? 236.0f : VT_CARD_W * 1.5f)
#define VT_GAP_X    16.0f                 // .seeall-grid: gap 20px 16px
#define VT_GAP_Y    (20.0f + 40.0f)       // gap + the title line under the poster
#define VT_TOPO    (collection ? 332.0f : 244.0f)

// DETAIL PANEL, on the right. Measurements from the web (.seeall-detail), which anchors it
// explicitly to the real 1920x1080 screen: top 170, right 104, width 336.
//
// FIXED and not scrolling along: the CSS itself notes that `position: sticky` doesn't
// exist in the TV's Chromium 53 and that without `fixed` the panel vanished as soon as the owner
// scrolled down. Here there is no flow at all — it simply doesn't receive scrollY.
#define VT_PAN_W   336.0f
#define VT_PAN_X   (NV_TELA_W - 104.0f - VT_PAN_W)
#define VT_PAN_Y   VT_TOPO
#define VT_PAN_ART_H 330.0f
#define VT_PAN_ART_W 220.0f

static int   aberta, foco, pedAbrir = -1;
static float anim, scrollY, velY;
static char  titulo[96];
static const ColFolder *collection;
static int source, tabFocus, tabCursor, timeline, ranked;
static float tabAnim[COL_SOURCE_MAX];
static int order[VT_MAX], orderN=-1;
static char catalogId[96];
static int expFoco = -1;
static char expId[64];
static char expTitulo[160];
// See all keeps its info panel on the right: the focused poster does not
// expand here (Roro, 09/12: the panel vanished when it did).
#ifndef NV_VT_EXPANDE
#define NV_VT_EXPANDE 0
#endif
static Uint32 expDesde;
static float expAbre;
// The chosen source HAS NO ADDRESS yet: its addon isn't installed
// on this TV, or the manifest probe hasn't responded yet. See openSource.
static int semFonte;
static int grupo(const char *nome) {
  return collection && !strcmp(collection->group, nome);
}
static void corColecao(float *r,float *g,float *b) {
  col_cor(collection,r,g,b);
  // Services keep their brand. Editorial families without a brand of their own use
  // color only for selection/state, keeping the surfaces neutral.
  if (grupo("Genres")) {*r=.075f;*g=.34f;*b=.285f;}
  else if (grupo("Themes")) {*r=.34f;*g=.13f;*b=.38f;}
  else if (grupo("Film Collections") || grupo("TV Collections"))
    {*r=.12f;*g=.27f;*b=.40f;}
}

// The source tabs belong to the same selection flow as the sources sheet.
// Keeps the accent recognizable, but blends it into the background so it doesn't become
// a loose blue/white strip over the artwork. The exception for near-white tones
// preserves the readability of the dark ink in the White and Graphite themes.
static void corFocoFonte(float *r, float *g, float *b) {
  float ar, ag, ab, k = 0.74f;
  ajustes_acento(&ar, &ag, &ab);
  if (0.2126f * ar + 0.7152f * ag + 0.0722f * ab > 0.88f) k = 0.88f;
  *r = 0.055f + (ar - 0.055f) * k;
  *g = 0.058f + (ag - 0.058f) * k;
  *b = 0.068f + (ab - 0.068f) * k;
}

static void focoAbaFonte(GfxRect r, float f, float a) {
  float ar, ag, ab, sr, sg, sb;
  GfxRect luz;
  if (f <= 0.01f) return;
  ajustes_acento(&ar, &ag, &ab);
  luz = (GfxRect){r.x - r.h * 0.45f, r.y - r.h * 0.45f,
                  r.w + r.h * 0.90f, r.h * 2.0f};
  gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f,
           ar, ag, ab, 0.16f * f * a);
  corFocoFonte(&sr, &sg, &sb);
  gfx_cor(r, NV_RAIO_PILL, sr, sg, sb, f * a);
  gfx_rect(r, 0, GFX_BRILHO_TOPO, NV_RAIO_PILL, 0.24f, 0, 0.5f,
           1, 1, 1, 0.10f * f * a);
}
static const char *rotuloGrupo(void) {
  if (grupo("Directors")) return "FILMOGRAFIA";
  if (grupo("Awards")) return "PRÊMIOS E CÂNONE";
  if (grupo("Genres")) return "GÊNERO";
  if (grupo("Themes")) return "TEMA";
  if (grupo("Streaming")) return "STREAMING";
  if (ranked) return "RANKING";
  return "COLEÇÃO";
}
static const char *legendaGrupo(void) {
  if (timeline) return "Filmografia em ordem cronológica";
  if (grupo("Awards")) return ranked ? "Ranking na ordem original" : "Lista de prêmios configurada pelo usuário";
  if (grupo("Genres")) return "Títulos do gênero no seu catálogo";
  if (grupo("Themes")) return "Uma curadoria por tema e atmosfera";
  if (grupo("Streaming")) return "Catálogo organizado por serviço";
  return ranked ? "Ordem original do ranking" : "Seleção do seu catálogo";
}

static int yearOf(const CatItem *it) {
  for(const char *s=it->meta;*s;s++)if((*s=='1'||*s=='2')&&strlen(s)>=4&&s[1]>='0'&&s[1]<='9'&&s[2]>='0'&&s[2]<='9'&&s[3]>='0'&&s[3]<='9')return atoi(s);
  return 9999;
}
static int viewItem(int i,CatItem *out) {return desc_vertudo_item(timeline&&i<orderN?order[i]:i,out);}
// THE SOURCE ADDRESS, which may not exist yet.
//
// A folder that came from the ACCOUNT stores the addonId (the manifest's "id") and,
// often, no URL: what resolves it is the addon map, and it only knows the id
// after the probe has read that addon's manifest. A folder that came from the
// PACKAGE already carries the written base.
static const char *baseDaFonte(const ColSource *s) {
  if (s->base[0]) return s->base;
  return s->addonId[0] ? addons_base_por_id(s->addonId) : "";
}

static void openSource(void) {
  const ColSource *s=&collection->sources[source];
  const char *base=baseDaFonte(s);
  snprintf(catalogId,sizeof catalogId,"%s",s->catId);
  ranked=strstr(s->catId,"top100")||strstr(s->catId,"top250")||strstr(s->catId,"top10");
  foco=0;scrollY=velY=0;orderN=-1;
  expFoco=-1;expId[0]=expTitulo[0]=0;expDesde=0;expAbre=0;
  // NON-ADDON SOURCE (issue #44): "tmdb"/"trakt" coming from the site. It has no catalog
  // base — the content is requested directly from the service by
  // desc_vertudo_fonte. "No source" here means service not configured
  // on this TV (no TMDB key / no Trakt client id), not a missing
  // addon.
  if (s->prov[0]) {
    semFonte = !strcmp(s->prov,"tmdb") ? !desc_chave_tmdb()[0]
                                      : !nuvem_trakt_cliente()[0];
    snprintf(catalogId,sizeof catalogId,"%s",s->title);
    if (semFonte) {
      printf("[vertudo] fonte %s sem servico configurado: %s\n",
             s->prov, s->title);
      fflush(stdout);
      return;
    }
    desc_vertudo_fonte(s);
    return;
  }
  // AN EMPTY BASE DOESN'T BECOME A REQUEST.
  //
  // desc_vertudo_filtro only refuses a NULL pointer, and `base` is an array inside
  // ColSource — never null, sometimes empty. With it empty the built URL became
  // "/catalog/movie/<id>.json", a RELATIVE path: on Tizen the XHR resolves
  // that against the widget's own origin, the response is index.html and nothing
  // decodes. The result on screen was the collection opening without a single poster and
  // with no explanation (issue #10). Now the screen SAYS what is missing.
  semFonte = !base[0];
  if (semFonte) {
    printf("[vertudo] fonte sem endereco: addonId=\"%s\" cat=%s/%s\n",
           s->addonId, s->type, s->catId);
    fflush(stdout);
    return;
  }
  desc_vertudo_filtro(base,s->type,s->catId,s->genre);
}

void vertudo_colecao(const ColFolder *folder) {
  int i;
  if(!folder||!folder->nSources)return;
  memset(tabAnim, 0, sizeof tabAnim);
  collection=folder;source=tabCursor=0;tabFocus=folder->nSources>1;aberta=1;pedAbrir=-1;
  timeline=!strcmp(folder->group,"Directors");
  // START ON THE FIRST SOURCE THAT HAS AN ADDRESS, and not stubbornly on source 0.
  // In a folder with several tabs it's common for only some of the addons to be installed
  // here; opening on the dead tab makes the whole folder look empty.
  for (i = 0; i < folder->nSources; i++)
    if (folder->sources[i].prov[0] || baseDaFonte(&folder->sources[i])[0])
      { source = tabCursor = i; break; }
  snprintf(titulo,sizeof titulo,"%s",folder->title);openSource();
}

void vertudo_abrir(const char *base, const char *tipo, const char *catId,
                   const char *tit) {
  aberta = 1; foco = 0; scrollY = 0.0f; velY = 0.0f; pedAbrir = -1;
  expFoco=-1;expId[0]=expTitulo[0]=0;expDesde=0;expAbre=0;
  memset(tabAnim, 0, sizeof tabAnim);
  snprintf(titulo, sizeof titulo, "%s", tit ? tit : "");
  collection=col_por_catalogo(base,tipo,catId);timeline=collection&&!strcmp(collection->group,"Directors");
  source=tabCursor=tabFocus=0;orderN=-1;
  if(collection) {
    for(int i=0;i<collection->nSources;i++)if(!strcmp(collection->sources[i].catId,catId)&&!strcmp(collection->sources[i].type,tipo)){source=tabCursor=i;break;}
    snprintf(titulo,sizeof titulo,"%s",collection->title);
  }
  snprintf(catalogId,sizeof catalogId,"%s",catId);
  ranked=strstr(catId,"top100")||strstr(catId,"top250")||strstr(catId,"top10");
  desc_vertudo_abrir(base, tipo, catId);
}

int vertudo_aberta(void) { return aberta; }
int vertudo_pediu_abrir(void) { int v = pedAbrir; pedAbrir = -1; return v; }

static int nItens(void) { return desc_vertudo_n(); }

void vertudo_evento(const SDL_Event *e) {
  int n = nItens(), k;
  if (!aberta || e->type != SDL_KEYDOWN) return;
  k = e->key.keysym.sym;
  if (k == SDLK_AC_BACK || k == SDLK_ESCAPE || k == SDLK_BACKSPACE ||
      e->key.keysym.scancode == NV_SCANCODE_BACK) { aberta = 0; return; }
  if(collection&&tabFocus) {
    if(k==SDLK_LEFT&&tabCursor>0)tabCursor--;
    if(k==SDLK_RIGHT&&tabCursor+1<collection->nSources)tabCursor++;
    if(k==SDLK_RETURN||k==SDLK_KP_ENTER){source=tabCursor;openSource();tabFocus=0;}
    if(k==SDLK_DOWN&&n>0)tabFocus=0;
    return;
  }
  if(k==SDLK_UP&&foco<VT_COLS&&collection){tabFocus=1;tabCursor=source;return;}
  if((k==SDLK_RETURN||k==SDLK_KP_ENTER)&&desc_vertudo_erro()){desc_vertudo_mais();return;}
  if (n < 1) return;
  if (k == SDLK_RIGHT && foco + 1 < n) foco++;
  else if (k == SDLK_LEFT && foco > 0) foco--;
  else if (k == SDLK_DOWN) { if (foco + VT_COLS < n) foco += VT_COLS;
                             else foco = n - 1; }
  else if (k == SDLK_UP) { if (foco >= VT_COLS) foco -= VT_COLS; }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // The grid item is NOT in the global catalog — it came from a page that
    // only this screen read. It enters via cat_acrescentar so that the title screen
    // can open it by index, which is how the whole app works.
    CatItem it;
    if (viewItem(foco, &it)) {
      // Different collection sources may deliver the same arc by IMDb or
      // TMDB. Apply the map before choosing between opening and resolving the ID.
      seriealias_aplicar(&it);
      // TMDB source item (issue #44): the id is "tmdb:<n>", not imdb. What
      // resolves it is the on-demand path already used by the cast filmography:
      // external_ids -> imdb -> Cinemeta meta -> cat_acrescentar, and the
      // main loop's desc_titulo_pronto opens the detail.
      // The anthology already came with card, artwork and the main series' ID. Resolving
      // the arc's tmdb: again discards that identity and may open nothing.
      if (!strncmp(it.imdb, "tmdb:", 5) && !it.imdbFonte[0]) {
        desc_pedir_titulo_tmdb(atol(it.imdb + 5),
                               !strcmp(it.tipo, "series") ? "tv" : "movie");
      } else {
        int idx = it.imdb[0] ? cat_indice_por_imdb(it.imdb) : -1;
        if (idx < 0) idx = cat_acrescentar(&it);
        if (idx >= 0) pedAbrir = idx; // keeps the list and the position when going back
      }
    }
  }
  // Nearing the end, requests the next page. Before the owner sees the emptiness,
  // and not when he is already looking at it.
  if (foco >= n - VT_COLS * 2) desc_vertudo_mais();
}

void vertudo_atualizar(float dt, Uint32 agora) {
  float alvo, maxY;
  int n = nItens(), linhas;
  anim = anim_mola(anim, aberta ? 1.0f : 0.0f, dt, NV_MOLA_TELA);
  if (!aberta) return;
  // THE PROBE MAY ARRIVE AFTER THE SCREEN. While the source has no address,
  // rechecking per frame costs a scan of a few strings (addons_n is
  // dozens, not thousands) and ONLY happens in the error state — so the collection
  // fills in by itself when the manifest responds, instead of requiring leaving and
  // entering again.
  if (semFonte && collection) {
    const ColSource *s = &collection->sources[source];
    if (baseDaFonte(s)[0]) openSource();
  }
  for (int i = 0; i < COL_SOURCE_MAX; i++) {
    float alvoTab = collection && tabFocus && i == tabCursor ? 1.0f : 0.0f;
    tabAnim[i] = anim_mola(tabAnim[i], alvoTab, dt,
                           alvoTab > tabAnim[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  if(timeline&&n!=orderN) {
    int old=orderN>0&&foco<orderN?order[foco]:-1;int years[VT_MAX];
    for(int i=0;i<n;i++){CatItem it;order[i]=i;years[i]=desc_vertudo_item(i,&it)?yearOf(&it):9999;}
    for(int i=1;i<n;i++){int v=order[i],j=i;while(j>0&&years[order[j-1]]>years[v]){order[j]=order[j-1];j--;}order[j]=v;}
    orderN=n;if(old>=0)for(int i=0;i<n;i++)if(order[i]==old){foco=i;break;}
  }
  { CatItem it;
    int pronto = n > 0 && !timeline && !tabFocus &&
                 NV_VT_EXPANDE && ajustes_expandir_poster() && viewItem(foco, &it) &&
                 it.backdrop[0];
    if (!pronto) { expFoco=-1; expId[0]=expTitulo[0]=0; expDesde=0; expAbre=0; }
    else {
      if (expFoco != foco || strcmp(expId, it.imdb) ||
          strcmp(expTitulo, it.titulo)) {
        expFoco=foco;
        snprintf(expId,sizeof expId,"%s",it.imdb);
        snprintf(expTitulo,sizeof expTitulo,"%s",it.titulo);
        expDesde=agora; expAbre=0;
      }
      // The transition starts when the backdrop is ready, without erasing the collection's
      // artwork while the network is still responding.
      if (agora-expDesde >= (Uint32)(ajustes_expandir_poster_atraso()*1000.0f)
          && tex_obter_hero(it.backdrop))
        expAbre=ajustes_animacoes_reduzidas()?1.0f:
                anim_mola(expAbre,1.0f,dt,NV_MOLA_TELA);
    } }
  linhas = (n + VT_COLS - 1) / VT_COLS;
  // Aims the focused row at 30% of the usable height, as the rest of the app does.
  alvo = VT_TOPO + (float)(foco / VT_COLS) * (VT_CARD_H + VT_GAP_Y)
       - NV_TELA_H * 0.30f;
  if(tabFocus)alvo=0;
  maxY = VT_TOPO + (float)linhas * (VT_CARD_H + VT_GAP_Y) - NV_TELA_H + 120.0f;
  if (maxY < 0.0f) maxY = 0.0f;
  if (alvo < 0.0f) alvo = 0.0f;
  if (alvo > maxY) alvo = maxY;
  scrollY = anim_mola2(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL);
}

// RIGHT PANEL: what the grid alone doesn't say — synopsis, genres, rating.
//
// Without it the owner sees 50 posters and no information; it was what was missing for the
// screen to stop being just a wall of images.
static void painel(float a) {
  CatItem it;
  float y = VT_PAN_Y;
  if (!viewItem(foco, &it)) return;

  // The side context uses the poster, never repeats the timeline's scene.
  // Keeps the 2:3 geometry even without artwork so as not to shift the metadata.
  { GfxRect r = { VT_PAN_X, y, VT_PAN_ART_W, VT_PAN_ART_H };
    const char *arte = it.poster[0] ? it.poster : it.backdrop;
    float raio = 12.0f / VT_PAN_ART_W;
    GLuint t = arte[0] ? tex_obter_larg(arte, VT_PAN_ART_W) : 0;
    gfx_cor(r, raio, 1, 1, 1, 0.05f * a);
    if (t) {
      gfx_tex_aspect_atual = tex_aspecto(arte);
      gfx_rect(r, t, GFX_CARD, 0, 0, 0, raio, 0, 0, 0, a);
      gfx_tex_aspect_atual = 0.0f;
    } else {
      TxtLinha falta = txt_linha_corta(TXT_COND_HERO_META, "Sem pôster", 185, 191, 204, 255, r.w-24);
      txt_desenhar_alpha(falta, r.x+(r.w-falta.w)*.5f, r.y+(r.h-falta.h)*.5f, a);
    } }
  y += VT_PAN_ART_H + 18.0f;
  float badgeW=badges_desenhar(badges_provedor(it.provNome),VT_PAN_X,y,VT_PAN_W,28,a);
  if(badgeW>0)y+=40;

  // LOGO in place of the title when it exists (max 264x82 on the web); the written name
  // in the interface font only when there is no logo.
  { GLuint tl = it.logo[0] ? tex_obter_larg(it.logo, 264.0f) : 0;
    float ap = it.logo[0] ? tex_aspecto(it.logo) : 0.0f;
    if (tl && ap > 0.0f) {
      float wL = 264.0f, hL = wL / ap;
      if (hL > 82.0f) { hL = 82.0f; wL = hL * ap; }
      { GfxRect rl = { VT_PAN_X, y, wL, hL };
        GfxModo m = tex_marca_escura(it.logo) ? GFX_MARCA : GFX_TEXTO;
        gfx_tex_aspect_atual = 0.0f;
        gfx_rect(rl, tl, m, 0, 0, 0, 0.0f, 1, 1, 1, a); }
      y += hL + 4.0f;
    } else {
      TxtLinha t = txt_linha_corta(TXT_COND_HEADLINE, it.titulo, 245, 245, 245, 255,
                                   VT_PAN_W);
      txt_desenhar_alpha(t, VT_PAN_X, y, a);
      y += t.h + 6.0f;
    } }

  if (it.genero[0]) {
    TxtLinha t = txt_linha_corta(TXT_COND_CAPTION, it.genero, 220, 231, 244, 255,
                                 VT_PAN_W);
    txt_desenhar_alpha(t, VT_PAN_X, y, a * 0.72f);
    y += t.h + 6.0f;
  }
  // Rating pill, in the IMDb yellow the web uses (245,197,24).
  if (it.nota > 0) {
    char n[16];
    snprintf(n, sizeof n, "%.1f", it.nota / 10.0f);
    { TxtLinha t = txt_linha(TXT_COND_CAPTION, n, 23, 19, 10, 255);
      GfxRect r = { VT_PAN_X, y + 8.0f, t.w + 26.0f, t.h + 8.0f };
      gfx_cor(r, 8.0f / (t.h + 8.0f), 0.961f, 0.773f, 0.094f, 0.92f * a);
      txt_desenhar_alpha(t, VT_PAN_X + 13.0f, y + 12.0f, a);
      y += r.h + 14.0f; }
  }
  if (it.meta[0]) {
    TxtLinha t = txt_linha_corta(TXT_COND_DET_META2, it.meta, 240, 240, 240, 255,
                                 VT_PAN_W);
    txt_desenhar_alpha(t, VT_PAN_X, y, a * 0.92f);
    y += t.h + 12.0f;
  }
  if (it.sinopse[0]) {
    // As far as fits without passing the usable base (the web cuts at
    // max-height: 100% - 210).
    int linhas = (int)((NV_TELA_H - 48.0f - y) / 34.0f);
    if (linhas > 8) linhas = 8;
    if (linhas > 0)
      txt_bloco(TXT_COND_DET_META2, it.sinopse, 236, 236, 236,
                VT_PAN_X, y, VT_PAN_W, 34.0f, a * 0.86f, linhas);
  }
}

static const char *retratoLocal(const ColFolder *folder) {
  static char caminho[700];
  if (!folder || !folder->frameDir[0]) return "";
  snprintf(caminho, sizeof caminho, "%s/portrait.png", folder->frameDir);
  if (access(caminho, R_OK) == 0) return caminho;
  snprintf(caminho, sizeof caminho, "%s/portrait.jpg", folder->frameDir);
  return access(caminho, R_OK) == 0 ? caminho : "";
}

// A single full-width artwork, dissolving into the same color as the body. Directors uses
// the local vertical portrait when the package already has it; this collection's horizontal
// hero is a neutral placeholder and only adds a layer with no information.
// Uses the existing shaders and cache, without blur or new per-frame textures.
static void themeBackground(float a) {
  if(collection) {
    if(collection->editorial) {
      GLuint art=tex_obter_hero(collection->detailHero);
      /* The content starts at 332; the separate detail illustration ends at 320. */
      GfxRect header={0,0,1920,320};
      if(collection->editorial==2&&tex_aspecto(collection->detailHero)>0) {
        float aspect=tex_aspecto(collection->detailHero);
        header.w=fminf(1920,header.h*aspect);header.h=header.w/aspect;
        header.x=1920-header.w;
      }
      if(art)gfx_rect(header,art,collection->editorial==2?GFX_EDITORIAL:GFX_TEXTO,0,0,0,0,1,1,1,a);
      return;
    }
    if(grupo("Directors")) {
      const char *foto=retratoLocal(collection);
      if(!foto[0]) {
        diretor_pedir(collection->title);
        foto=diretor_foto(collection->title);
      }
      GLuint tp=foto[0]?tex_obter_larg(foto,260.0f):0;
      if(tp) {
        // The selected item's panel starts at VT_PAN_Y. The portrait occupies
        // only the header and ends before it, without crossing poster or
        // synopsis like a second layer.
        GfxRect rp={1660,18,260,300};
        gfx_tex_aspect_atual=tex_aspecto(foto);
        gfx_rect(rp,tp,GFX_RETRATO,
                 0,0,0,0,0,0,0,a*.88f);
        gfx_tex_aspect_atual=0;
      }
    } else {
      const char *art=collection->hero[0]?collection->hero:collection->cover;
      GLuint tex=art[0]?tex_obter_hero(art):0;
      if(tex) {
        gfx_tex_aspect_atual=tex_aspecto(art);
        gfx_rect((GfxRect){0,0,NV_TELA_W,620},tex,GFX_HERO_CHEIO,
                 0,0,0,0,0,0,0,a*.38f);
        gfx_tex_aspect_atual=0;
      }
    }
  }
}

static void focoBackground(float a) {
  CatItem it;
  if (expAbre <= 0.01f || !viewItem(foco,&it) || !it.backdrop[0]) return;
  GLuint tex=tex_obter_hero(it.backdrop);
  if (!tex) return;
  gfx_tex_aspect_atual=tex_aspecto(it.backdrop);
  gfx_rect((GfxRect){0,0,NV_TELA_W,640},tex,GFX_HERO_CHEIO,
           0,0,0,0,0,0,0,a*expAbre);
  gfx_tex_aspect_atual=0;
}

static void focoHeader(float a,float x0) {
  CatItem it;
  if (expAbre <= 0.01f || !viewItem(foco,&it)) return;
  a*=expAbre;
  { GLuint tl=it.logo[0]?tex_obter_larg(it.logo,500):0;
    float ap=tl?tex_aspecto(it.logo):0;
    if (tl && ap>0) {
      float w=500,h=w/ap;
      if(h>95){h=95;w=h*ap;}
      gfx_rect((GfxRect){x0,54,w,h},tl,
               tex_marca_escura(it.logo)?GFX_MARCA:GFX_TEXTO,
               0,0,0,0,1,1,1,a);
    } else {
      TxtLinha t=txt_linha_corta(TXT_COND_TITULO1,it.titulo,245,245,247,255,880);
      txt_desenhar_alpha(t,x0,52,a);
    } }
  { char info[340];
    const char *tipo=!strcmp(it.tipo,"series")?i18n("Série"):i18n("Filme");
    snprintf(info,sizeof info,"%s%s%s",it.genero[0]?it.genero:tipo,
             it.meta[0]?"  ·  ":"",it.meta);
    TxtLinha m=txt_linha_corta(TXT_COND_HERO_META,info,209,213,220,255,920);
    txt_desenhar_alpha(m,x0,158,a); }
  if(it.sinopse[0])
    txt_bloco(TXT_COND_DET_META2,it.sinopse,236,238,241,x0,201,900,31,a,3);
}

static void themeHeader(float a,float x0) {
  float r,g,b;corColecao(&r,&g,&b);
  TxtLinha eyebrow=txt_linha(TXT_COND_HERO_META,rotuloGrupo(),197,202,211,255);
  txt_desenhar_alpha(eyebrow,x0,40,a);
  int ehDiretor=collection&&!strcasecmp(collection->group,"Directors");
  // A director collection's wordmark may contain a head or composed
  // lettering. In the filmography header, the textual name and the clean portrait
  // keep the identity legible without duplicating the same visual information.
  GLuint logo=!ehDiretor&&collection&&!collection->editorial&&collection->logo[0]
             ?tex_obter_larg(collection->logo,560):0;
  float aspect=logo?tex_aspecto(collection->logo):0;
  if(logo&&aspect>0) {
    // Official wordmark, large enough to read from a distance. The transparent
    // PNG is imported at up to 800px, so 560px neither interpolates
    // upward nor loses the brand's original silhouette.
    float w=560.0f,h=w/aspect;if(h>108){h=108;w=h*aspect;}
    gfx_rect((GfxRect){x0,83,w,h},logo,tex_marca_escura(collection->logo)?GFX_MARCA:GFX_TEXTO,0,0,0,0,.96f,.97f,.98f,a);
  } else {TxtLinha title=txt_linha_corta(TXT_COND_TITULO1,titulo,242,243,247,255,940);txt_desenhar_alpha(title,x0,80,a);}
  char caption[180];int n=nItens();
  if(semFonte) {
    const char *pv=collection&&source<collection->nSources?collection->sources[source].prov:"";
    snprintf(caption,sizeof caption,"%s",
      !strcmp(pv,"tmdb")?i18n("O TMDB não está configurado nesta TV."):
      !strcmp(pv,"trakt")?i18n("O Trakt não está configurado nesta TV."):
      i18n("O addon desta coleção não está instalado nesta TV."));
  }
  else if(desc_vertudo_erro())snprintf(caption,sizeof caption,"Não foi possível carregar. OK para tentar novamente.");
  else if(!n)snprintf(caption,sizeof caption,"%s",desc_vertudo_carregando()?"Carregando títulos…":"Nenhum título nesta lista.");
  else snprintf(caption,sizeof caption,i18n("%d títulos%s  ·  %s"),n,desc_vertudo_fim()?"":i18n(" carregados"),i18n(legendaGrupo()));
  TxtLinha sub=txt_linha_corta(TXT_COND_DET_META2,caption,196,202,213,255,960);txt_desenhar_alpha(sub,x0,192,a);
  if(collection&&collection->nSources>1) {
    // TABS IN THE APP'S STANDARD (09/19/2026, "make it look more like the rest").
    // Before: a fixed 304x58 pill with ring, underline and scale on focus —
    // three signals that the rest of the app has already abandoned (see NV_COR_FOCO in
    // layout.h and the Salvos panel's tabs). Now it is the same grammar as the
    // Salvos tabs: width by the text, 52 high, FOCUS = fill
    // in the graded highlight color, with contrasting ink and no ring; OPEN without
    // focus keeps a lower mark of the same family; the others stay
    // almost transparent. `tabAnim` crosses between rest and focus instead of
    // scaling.
    const float H=52.0f,PAD=22.0f,GAP=12.0f,W=NV_TELA_W-x0-90;
    float larg[COL_SOURCE_MAX],pos[COL_SOURCE_MAX],px=0;
    static char rot[COL_SOURCE_MAX][180];
    int nAbas=collection->nSources;
    for(int i=0;i<nAbas;i++) {
      const ColSource *s=&collection->sources[i];
      const char *nome=s->title;
      // WITH NO TITLE ON THE ACCOUNT, the name comes from the manifest (#76): colecoes.c leaves the
      // catId in place of the title when the export didn't bring one, and "mdblist.13914"
      // is not a tab name. If the manifest hasn't passed yet, the id stays.
      if(!nome[0]||!strcmp(nome,s->catId)) {
        const char *m=desc_nome_catalogo(baseDaFonte(s),s->type,s->catId);
        if(m[0]) nome=m;
      }
      snprintf(rot[i],sizeof rot[i],"%s · %s",nome,i18n(!strcmp(s->type,"series")?"Séries":"Filmes"));
      // Measured with the rest color; the right color is reapplied at drawing (the
      // line cache keeps both).
      larg[i]=txt_linha_corta(TXT_COND_HERO_META,rot[i],176,176,176,255,420).w+PAD*2;pos[i]=px;px+=larg[i]+GAP;
    }
    // SCROLLING BY CURSOR, not by index: the tabs have different widths,
    // so "six at a time" no longer exists. The tab with the cursor (or the open one,
    // when the cursor is on the grid) enters whole; the scroll only moves what
    // it needs to, and the rest of the strip stays where it was.
    static float rol; int alvo=tabFocus?tabCursor:source;
    float ini=pos[alvo],fim=pos[alvo]+larg[alvo];
    if(fim-rol>W)rol=fim-W; if(ini-rol<0)rol=ini;
    if(rol<0)rol=0;
    gfx_recorte(x0-6,244,W+12,H+12);
    for(int i=0;i<nAbas;i++) {
      float x=x0+pos[i]-rol;
      if(x+larg[i]<x0-6||x>x0+W+6)continue;
      int f=tabFocus&&tabCursor==i,selecionada=source==i;
      float fa=tabAnim[i];
      GfxRect pill={x,253,larg[i],H};
      if (selecionada) {
        float sr, sg, sb; corFocoFonte(&sr, &sg, &sb);
        gfx_cor(pill, NV_RAIO_PILL, sr, sg, sb,
                a * (0.62f + 0.38f * fa));
      } else gfx_cor(pill,NV_RAIO_PILL,1,1,1,.04f*a*(1-fa));
      if(fa>.001f) focoAbaFonte(pill, fa, a);
      int cor=f?ajustes_tinta_foco():selecionada?ajustes_tinta_foco2():176;
      TxtLinha t=txt_linha_corta(TXT_COND_HERO_META,rot[i],cor,cor,cor,255,420);
      txt_desenhar_alpha(t,x+PAD,pill.y+(H-t.h)*.5f,a);
    }gfx_sem_recorte();
  }
}

static void timelineCard(int i,float cy,float a,float x0) {
  CatItem it;if(!viewItem(i,&it))return;
  int sel=i==foco&&!tabFocus;float r,g,b;corColecao(&r,&g,&b);
  // The line organizes the chronology; it is not a decorative card border.
  gfx_cor((GfxRect){x0+109,cy-30,2,VT_CARD_H+VT_GAP_Y},0,.48f,.47f,.46f,a*.6f);
  gfx_cor((GfxRect){x0+102,cy+24,16,16},.5f,sel?.95f:r,sel?.95f:g,sel?.97f:b,a);
  char year[16];int y=yearOf(&it);if(y==9999)snprintf(year,sizeof year,"—");else snprintf(year,sizeof year,"%d",y);
  TxtLinha yr=txt_linha(TXT_COND_CW_TITULO,year,219,210,195,255);txt_desenhar_alpha(yr,x0,cy+14,a);
  float x=x0+158;GfxRect card={x,cy,1000,VT_CARD_H};
  if(sel)gfx_cor((GfxRect){x-4,cy-4,1008,VT_CARD_H+8},.045f,.94f,.95f,.97f,a);
  gfx_cor(card,.04f,.09f,.095f,.105f,a);
  const char *art=it.backdrop[0]?it.backdrop:it.poster;GLuint tex=art[0]?tex_obter_larg(art,390):0;
  if(tex){gfx_tex_aspect_atual=tex_aspecto(art);gfx_rect((GfxRect){x+12,cy+12,376,212},tex,GFX_CARD,0,0,0,.04f,0,0,0,a);gfx_tex_aspect_atual=0;}
  else { gfx_cor((GfxRect){x+12,cy+12,376,212},.04f,.16f,.16f,.18f,a);
         txt_desenhar_alpha(txt_linha(TXT_COND_MINI,"Sem arte",184,188,198,255),
                            x+158,y+104,a*.9f); }
  TxtLinha name=txt_linha_corta(TXT_COND_CW_TITULO,it.titulo,242,243,247,255,550);txt_desenhar_alpha(name,x+418,cy+22,a);
  TxtLinha genre=txt_linha_corta(TXT_COND_HERO_META,it.genero,187,194,207,255,550);txt_desenhar_alpha(genre,x+418,cy+64,a);
  txt_bloco(TXT_COND_DET_META2,it.sinopse,209,214,225,x+418,cy+106,545,30,a,3);
}

void vertudo_desenhar(Uint32 agora) {
  float a = anim, x0 = ajustes_conteudo_x();
  int n = nItens(), i;
  (void)agora;
  if (a < 0.01f) return;
  { GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
    gfx_cor(tela, 0.0f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, a); }
  if(expAbre<0.99f) themeBackground(a*(1.0f-expAbre));
  focoBackground(a);

  // THE GRID IS CLIPPED BELOW THE HEADER.
  //
  // The header was already drawn at a fixed position, but the posters passed BEHIND
  // it when scrolling — the title sat over moving image and became
  // "background". The clipping solves it without needing an opaque strip: what goes up past the
  // top is simply not drawn.
  gfx_recorte(0.0f, VT_TOPO - 12.0f, NV_TELA_W, NV_TELA_H - VT_TOPO + 12.0f);
  for (i = 0; i < n; i++) {
    float cx = x0 + (float)(i % VT_COLS) * (VT_CARD_W + VT_GAP_X);
    float cy = VT_TOPO + (float)(i / VT_COLS) * (VT_CARD_H + VT_GAP_Y) - scrollY;
    CatItem it;
    GLuint t;
    // SAME radius as the home posters: `posterCardCornerRadiusDp` (12dp x 2 =
    // 24px), a fraction of the SMALLER side because the shader's SDF is normalized. The
    // fixed NV_RAIO_CARD that was here gave a different corner from the rest of the
    // app, and the grid read as another screen.
    float raio = ajustes_raio_poster_px() / VT_CARD_W;
    int sel = (i == foco);
    float extra=(VT_CARD_H*16.0f/9.0f-VT_CARD_W)*expAbre;
    if (extra<0) extra=0;
    if (expAbre>0 && i/VT_COLS==foco/VT_COLS && i%VT_COLS>foco%VT_COLS)
      cx+=extra;
    float abre=sel&&!tabFocus?expAbre:0.0f;
    float cardW=VT_CARD_W+(sel&&!tabFocus?extra:0.0f);
    if (cy > NV_TELA_H || cy + VT_CARD_H + 40.0f < VT_TOPO - 12.0f) continue;
    if(timeline){timelineCard(i,cy,a,x0);continue;}
    if (!viewItem(i, &it)) continue;
    { GfxRect r = { cx, cy, cardW, VT_CARD_H };
      if (sel && !tabFocus) {
        GfxRect anel = { cx - 4, cy - 4, cardW + 8, VT_CARD_H + 8 };
        gfx_cor(anel, ajustes_raio_poster_px() / (cardW + 8.0f), 1, 1, 1, a);
      }
      const char *art=abre>0.5f&&it.backdrop[0]?it.backdrop:
                      it.poster[0]?it.poster:it.backdrop;
      if (abre>0.01f && abre<=0.5f && it.backdrop[0])
        (void)tex_obter_larg(it.backdrop,VT_CARD_H*16.0f/9.0f);
      t = art[0] ? tex_obter_larg(art,cardW) : 0;
      if (!t && abre>0.5f && it.poster[0]) {
        art=it.poster;
        t=tex_obter_larg(art,VT_CARD_W);
      }
      if (t) {
        gfx_tex_aspect_atual = tex_aspecto(art);
        gfx_rect(r, t, GFX_CARD, sel ? 1.0f : 0.0f, 0, 0, raio, 0, 0, 0, a);
        gfx_tex_aspect_atual = 0.0f;
      } else {
        // Skeleton while the artwork doesn't arrive — the same color as the rest of the app.
        if (art[0] && !tex_falhou(art))
          gfx_esqueleto(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                        NV_COR_ESQUELETO_B, a);
        else if (ajustes_estilo16())
          arte_ausente_desenhar(r, raio, it.titulo, 0, a);
        else
          gfx_cor(r, raio, NV_COR_ESQUELETO_R, NV_COR_ESQUELETO_G,
                  NV_COR_ESQUELETO_B, a);
      } }
    // AVAILABILITY BADGES, as on the Home cards (Roro, 09/12: See all lacked
    // the source labels). Same cache, so cards seen on Home show at once.
    cartao_rotulos(&it, cx, cy, cardW, VT_CARD_H, sel && !tabFocus ? 1.0f : 0.0f, a);
    if (abre>0.5f) {
      GfxRect card={cx,cy,cardW,VT_CARD_H};
      gfx_rect(card,0,GFX_VEU,0,0,0,raio,0,0,0,a*abre*.76f);
      { GLuint logo=it.logo[0]?tex_obter_larg(it.logo,cardW*.40f):0;
        float ap=logo?tex_aspecto(it.logo):0;
        if(logo&&ap>0) {
          float w=cardW*.40f,h=w/ap;
          if(h>78){h=78;w=h*ap;}
          gfx_rect((GfxRect){cx+20,cy+VT_CARD_H-h-20,w,h},logo,
                   tex_marca_escura(it.logo)?GFX_MARCA:GFX_TEXTO,
                   0,0,0,0,1,1,1,a*abre);
        } else {
          TxtLinha name=txt_linha_corta(TXT_COND_CALLOUT,it.titulo,250,250,252,255,cardW-40);
          txt_desenhar_alpha(name,cx+20,cy+VT_CARD_H-name.h-20,a*abre);
        } }
    }
    { int c = sel ? 255 : 214;
      TxtLinha l = txt_linha_corta(TXT_COND_DET_META2, it.titulo, c, c, c, 255,
                                   VT_CARD_W);
      txt_desenhar_alpha(l, cx, cy + VT_CARD_H + 10.0f,
                         a * (sel ? 1.0f-abre : 0.86f)); }
    if(ranked) {
      char rank[8];snprintf(rank,sizeof rank,"%d",i+1);
      TxtLinha edge=txt_linha(TXT_RANK,rank,234,236,241,255),ink=txt_linha(TXT_RANK,rank,17,18,22,255);
      float x=cx-10,y=cy+VT_CARD_H-edge.h;
      for(int dx=-2;dx<=2;dx+=2)for(int dy=-2;dy<=2;dy+=2)txt_desenhar_alpha(edge,x+dx,y+dy,a);
      txt_desenhar_alpha(ink,x,y,a);
    }
  }
  // Badge preload: the cards around the focus, nearest first (disponivel.h).
  if (n > 0 && !timeline && disp_quer_candidatos(SDL_GetTicks(), 500000 + foco)) {
    int de = foco - 2 * VT_COLS, ate = foco + 3 * VT_COLS;
    if (de < 0) de = 0;
    if (ate > n) ate = n;
    for (int k = de; k < ate; k++) {
      CatItem ci;
      if (viewItem(k, &ci)) disp_candidato(&ci, k > foco ? k - foco : foco - k);
    }
    disp_passo();
  }
  if(!n&&desc_vertudo_carregando())for(int i=0;i<5;i++)
    gfx_cor((GfxRect){x0+i*264,VT_TOPO,248,372},.06f,.12f,.13f,.15f,a);
  gfx_sem_recorte();

  // HEADER over the clipping, so it never competes with the artwork.
  themeHeader(a*(1.0f-expAbre),x0);
  focoHeader(a,x0);

  if (n > 0 && expAbre < 0.99f) painel(a*(1.0f-expAbre));
}
