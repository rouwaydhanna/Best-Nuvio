#include "colecoes.h"
#include "rede.h"
#include "js.h"
#include "addons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
static ColFolder folders[COL_MAX];
static int count;
static int contaRecebida;
static ColFolder extras[COL_EXTRA_MAX];
static int nExtras;
static void localiza(char *value,size_t cap,const char *dir) {
  if(!value[0]||strstr(value,"://")||value[0]=='/')return;
  char rel[600];snprintf(rel,sizeof rel,"%s",value);snprintf(value,cap,"%s/%s",dir,rel);
}
int col_n(void) { return count; }
int col_tem_conta(void) { return contaRecebida; }

// GOES UP ON EVERY CHANGE OF THE SET OF FOLDERS. The home decides whether to reassemble by
// a signature, and until now that signature only looked at the CATALOG rows —
// nothing about collections. Since the account's collections arrive AFTER the catalog
// settles, the signature did not change and the reassembly did not happen: the folders
// existed in memory and did not make it to the screen. That is #30.
//
// A counter and not `count`: swapping fifteen folders for another fifteen leaves the
// number the same and the home wrong.
static unsigned revisao;
unsigned col_revisao(void) { return revisao; }
// Removes the extras that are in folders[] and puts back the current ones. Called
// after EVERY rebuild (package or account) and on every change of the set.
static void aplicarExtras(void) {
  int i, k = 0;
  for (i = 0; i < count; i++) if (!folders[i].extra) folders[k++] = folders[i];
  count = k;
  for (i = 0; i < nExtras && count < COL_MAX; i++) folders[count++] = extras[i];
}

int col_extra_definir(const ColFolder *v, int n) {
  int i;
  if (n < 0) n = 0;
  if (n > COL_EXTRA_MAX) n = COL_EXTRA_MAX;
  nExtras = 0;
  for (i = 0; i < n && v; i++) {
    extras[nExtras] = v[i];
    extras[nExtras].extra = 1;
    extras[nExtras].local = 0;   // not from the package: does not compete for the curated art
    nExtras++;
  }
  aplicarExtras();
  // The home only reassembles when THIS number changes. Without the bump, pinning a list on
  // the Home would only show up on the next network cycle.
  revisao++;
  return nExtras;
}

// The account's source comes with addonId and without URL; the URL only exists after the probe
// has read that addon's manifest. Resolving on access leaves the folder ready as soon
// as the probe passes, without anyone needing to notify.
static void resolverBases(ColFolder *v) {
  for (int s = 0; s < v->nSources; s++)
    if (!v->sources[s].prov[0] && !v->sources[s].base[0] && v->sources[s].addonId[0])
      snprintf(v->sources[s].base, sizeof v->sources[s].base, "%s", addons_base_por_id(v->sources[s].addonId));
}
const ColFolder *col_folder(int i) {
  if (i < 0 || i >= count) return NULL;
  resolverBases(&folders[i]);
  return &folders[i];
}
// THE ADDON OF A COLLECTION GROUP, when there is just one. A group is a set of
// folders, each folder with sources from several addons (or TMDB/Trakt), so the
// "collection's addon" does not exist in general — but in practice almost every collection
// points to a single addon, and that is how the rows screen manages to group it
// together with its catalogs instead of in a separate "Collection" block. Returns the
// dominant addonId when it accounts for ALL the group's addon sources,
// otherwise "" (a mixed group stays as "Collection").
int col_grupo_addon(const char *name, char *dst, unsigned n) {
  int i, k;
  char dono[96] = "";
  if (n) dst[0] = 0;
  for (i = 0; i < count; i++) {
    if (strcasecmp(name, folders[i].group)) continue;
    for (k = 0; k < folders[i].nSources; k++) {
      const ColSource *sc = &folders[i].sources[k];
      if (sc->prov[0] || !sc->addonId[0]) continue;   // TMDB/Trakt is not an addon
      if (!dono[0]) snprintf(dono, sizeof dono, "%s", sc->addonId);
      else if (strcmp(dono, sc->addonId)) return 0;   // misto
    }
  }
  if (!dono[0]) return 0;
  snprintf(dst, n, "%s", dono);
  return 1;
}

int col_grupo(const char *name,int *indices,int max) {
  int n=0;for(int i=0;i<count&&n<max;i++) if(!strcasecmp(name,folders[i].group)) indices[n++]=i;return n;
}
// RESOLVES THE BASE BEFORE COMPARING, and this is the real fix for #18.
//
// It was the only reader of `folders[]` that did NOT go through col_folder(), and
// so the only one that saw the raw source. An ACCOUNT source arrives with `addonId` and
// NO URL (see lerColecaoWeb), and the URL only exists after someone reads that
// addon's manifest. The sequence is measured on the C9 and noted in
// descoberta.c (geracaoPedida): desc_iniciar() at 0.9 s, sync applies what
// came from the account at ~2 s, and the manifests are only read at ~7 s — collections and
// addons arrive in the SAME sync_passo block, so the collection is always stored
// before any manifest has been read. That is, at the instant
// col_definir_json stores the source, addons_base_por_id still returns "" — the
// source ends up with an EMPTY base and this function never matched the real base that
// discovery passes it.
//
// Result: the catalog inside a collection was not recognized as such and
// became a loose row on the home, exactly what the reporter of #18 still
// sees after v1.0.11. That version's fix (skipping the catalog that already
// appears in a folder) was right and simply never fired for whoever has an
// ACCOUNT collection — which on Tizen is the only possible path, because
// collections.json does not go in the .wgt (see #10). On the device of whoever fixed it, the
// folders came from the package, with `base` written in the file, and so it worked.
//
// The only path that resolved the base was col_folder(), called from the home's DRAW
// — a race against the discovery thread, which explains "sometimes".
//
// COST, measured and not assumed (tests/colcusto.c on a Mac M-series, -O1, 32 folders
// x 8 sources = 256 sources, 1,000,000 calls in the WORST case, in which nothing matches
// and both sweeps run to the end): 2048 and 2053 ms before, 2101 and 2116 ms
// after. That is ~53 ns more per call, 2.6%, for 256 sources — resolverBases
// becomes a test of `base[0]` per source and does not call addons_base_por_id at all
// once the base has been filled in. The assembly calls this once per declared
// catalog: with Xperience's 605 that is ~32 us more over the whole cycle.
// HOW MANY COLLECTION SOURCES STILL HAVE NO BASE. While the base is "", the source
// matches nothing and its catalog becomes a loose row (#18). The base only
// appears after the addon's manifest is read — on the LG, 14 s after
// startup. This number is what separates "the collection did not arrive" from "the collection
// arrived but cannot be recognized yet", which produce the SAME symptom.
int col_fontes_sem_base(void) {
  int i, s, n = 0;
  for (i = 0; i < count; i++) {
    resolverBases(&folders[i]);
    for (s = 0; s < folders[i].nSources; s++)
      if (!folders[i].sources[s].prov[0] && !folders[i].sources[s].base[0]) n++;
  }
  return n;
}

// THE OTHER SIDE OF THE COMPARISON. REDACTED base: the Xperience source carries a
// JWT in the path and this log goes into a bug report.
void col_despejar_fontes(int max) {
  char seg[120];
  int i, s2, n = 0;
  for (i = 0; i < count && n < max; i++) {
    resolverBases(&folders[i]);
    for (s2 = 0; s2 < folders[i].nSources && n < max; s2++, n++) {
      const ColSource *v = &folders[i].sources[s2];
      // The addonId GOES INTO the dump, and it is the deciding field.
      //
      // A source without a base is not "half ready": it wants an addon the app
      // did not know how to point to. Without the id there is no way to tell whether the addon is not
      // installed, whether its manifest failed, or whether the id changed on both
      // sides — three causes with the same "fontes-sem-base>0". A reporter of #18 sent
      // colecoes=137 and fontes-sem-base=360: without this line there was no way to know
      // WHICH 360.
      if (v->prov[0])
        printf("[col]   fonte[%s/%s]: prov=%s tmdbTipo=%s tmdbId=%ld lista=%ld midia=%s\n",
               folders[i].group, folders[i].title, v->prov, v->tmdbTipo,
               v->tmdbId, v->traktLista, v->midia);
      else
        printf("[col]   fonte[%s/%s]: addon=%s base=%s tipo=%s id=%s\n",
               folders[i].group, folders[i].title,
               v->addonId[0] ? v->addonId : "(sem id)",
               v->base[0] ? rede_url_publica(v->base, seg, sizeof seg)
                          : "(NAO RESOLVIDA)",
               v->type, v->catId);
    }
  }
}

// WHY THIS ROW WAS NOT SWALLOWED. The source dump did not answer
// that: with 137 folders it shows the first 6, all from the SAME folder, and a
// reporter of #18 sent exactly that — six sources from "Streaming/Netflix"
// that have nothing to do with his loose rows. A blind sample is no good
// for comparing two sides.
//
// Here the question is asked the other way round: given the row, HOW FAR it got
// before failing to match. The levels are cumulative and the order is that of the comparison in
// col_por_catalogo:
//
//   0  no source has this base          — the addon is in no collection
//   1  base matches, `type` does not    — the collection asks for movie and the row is series
//   2  base and `type` match, `catId` does not — different catalog id on the two sides
//   3  all three match                  — and then the reason is NOT the matching: the
//                                          group is hidden (see
//                                          dentroDeColecaoVisivelBase)
//
// No URL comes out of here, on purpose. What the reporter needs to send is the
// LEVEL, and the Xperience base carries a JWT in the path — printing it redacted
// would hide precisely the stretch that tells two bases apart, and printing it
// whole would publish their credential in a bug report.
int col_diagnostico(const char *base, const char *type, const char *id,
                    char *grupo, unsigned n) {
  int i, s, melhor = 0;
  if (grupo && n) grupo[0] = 0;
  if (!base || !base[0] || !type || !id) return 0;
  for (i = 0; i < count; i++) {
    resolverBases(&folders[i]);
    for (s = 0; s < folders[i].nSources; s++) {
      const ColSource *v = &folders[i].sources[s];
      int nivel;
      if (v->prov[0]) continue;   // a tmdb/trakt source does not match an addon catalog
      if (strcmp(v->base, base)) continue;
      nivel = 1;
      if (!strcmp(v->type, type)) {
        nivel = 2;
        if (!strcmp(v->catId, id)) nivel = 3;
      }
      if (nivel > melhor) {
        melhor = nivel;
        if (grupo && n) snprintf(grupo, n, "%s", folders[i].group);
        if (melhor == 3) return 3;
      }
    }
  }
  return melhor;
}

const ColFolder *col_por_catalogo(const char *base,const char *type,const char *id) {
  // An empty base asks nothing: without this guard a query without a URL matched
  // ANY source whose base was still empty — a false positive that
  // would hide the wrong row.
  if(!base||!base[0]||!type||!id) return NULL;
  for(int i=0;i<count;i++) { resolverBases(&folders[i]);
    for(int s=0;s<folders[i].nSources;s++) {
      const ColSource *v=&folders[i].sources[s];
      if(!strcmp(v->base,base)&&!strcmp(v->type,type)&&!strcmp(v->catId,id)) return &folders[i];
    } }return NULL;
}
/* Editorial art: JPEG first, PNG after.
 *
 * The generator wrote 4K PNG and the heroes added up to 142 MB — 45% of the whole package,
 * for images WITHOUT an alpha channel (colortype 2, checked in the files), that is,
 * paying the price of PNG without using anything it offers. In JPEG the same art
 * fits in a fraction of that and the TV sees no difference.
 *
 * The order matters and the PNG STAYS as a fallback: whoever already has the old package
 * installed, or whoever regenerates the art with the old tool, keeps the
 * illustrated page instead of falling to the flat background. */
static int arteEditorial(char *saida,size_t n,const char *dir,const char *sub,
                         const char *id,const char *sufixo) {
  snprintf(saida,n,"%s/%s/%s-%s.jpg",dir,sub,id,sufixo);
  if(!access(saida,R_OK)) return 1;
  snprintf(saida,n,"%s/%s/%s-%s.png",dir,sub,id,sufixo);
  return !access(saida,R_OK);
}

int col_carregar(const char *dir) {
  contaRecebida = 0;
  revisao++;
  char path[700];snprintf(path,sizeof path,"%s/collections.json",dir);
  FILE *f=fopen(path,"rb");if(!f)return 0;
  fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);
  if(size<2||size>4000000){fclose(f);return 0;}
  char *body=malloc((size_t)size+1);if(!body){fclose(f);return 0;}
  size_t got=fread(body,1,(size_t)size,f);body[got]=0;fclose(f);count=0;
  for(const char *g=js_array(body,NULL,"groups");g;g=js_prox(js_fim(g))) {
    const char *end=js_fim(g);char group[64],groupId[64]="";js_texto(g,end,"title",group,sizeof group);js_texto(g,end,"id",groupId,sizeof groupId);
    for(const char *p=js_array(g,end,"folders");p&&count<COL_MAX;p=js_prox(js_fim(p))) {
      const char *pe=js_fim(p);ColFolder *v=&folders[count];memset(v,0,sizeof *v);
      snprintf(v->group,sizeof v->group,"%s",group);snprintf(v->groupId,sizeof v->groupId,"%s",groupId);
      js_texto(p,pe,"id",v->id,sizeof v->id);js_texto(p,pe,"title",v->title,sizeof v->title);
      js_texto(p,pe,"cover",v->cover,sizeof v->cover);js_texto(p,pe,"hero",v->hero,sizeof v->hero);js_texto(p,pe,"logo",v->logo,sizeof v->logo);
      localiza(v->cover,sizeof v->cover,dir);localiza(v->hero,sizeof v->hero,dir);localiza(v->logo,sizeof v->logo,dir);
      v->hideTitle=js_num(p,pe,"hideTitle",0);v->frames=js_num(p,pe,"frames",0);
      if(v->frames<0||v->frames>90)v->frames=0;
      snprintf(v->frameDir,sizeof v->frameDir,"%s/collections/%s",dir,v->id);
      /* Local paired artwork survives catalog imports. Activate only a complete pair. */
      char editorial[512];
      if(arteEditorial(editorial,sizeof editorial,dir,"editorial",v->id,"home")&&
         arteEditorial(v->detailHero,sizeof v->detailHero,dir,"editorial",v->id,"detail")) {
        snprintf(v->hero,sizeof v->hero,"%s",editorial);v->editorial=1;
      } else v->detailHero[0]=0;
      char cinematic[512],cinematicDetail[512];
      if(arteEditorial(cinematic,sizeof cinematic,dir,"cinematic",v->id,"home")&&
         arteEditorial(cinematicDetail,sizeof cinematicDetail,dir,"cinematic",v->id,"detail")) {
        snprintf(v->hero,sizeof v->hero,"%s",cinematic);
        snprintf(v->detailHero,sizeof v->detailHero,"%s",cinematicDetail);
        v->editorial=2;
      }
      for(const char *s=js_array(p,pe,"sources");s&&v->nSources<COL_SOURCE_MAX;s=js_prox(js_fim(s))) {
        const char *se=js_fim(s);ColSource *a=&v->sources[v->nSources];
        js_texto(s,se,"title",a->title,sizeof a->title);js_texto(s,se,"base",a->base,sizeof a->base);
        js_texto(s,se,"type",a->type,sizeof a->type);js_texto(s,se,"catId",a->catId,sizeof a->catId);js_texto(s,se,"genre",a->genre,sizeof a->genre);
        if(a->base[0]&&a->type[0]&&a->catId[0])v->nSources++;
      }
      v->local=1;
      if(v->nSources&&v->title[0])count++;
    }
  }free(body);aplicarExtras();return count;
}
void col_cor(const ColFolder *f,float *r,float *g,float *b) {
  *r=.16f;*g=.23f;*b=.30f;if(!f)return;
  if(strstr(f->title,"Netflix")){*r=.52f;*g=.035f;*b=.065f;}
  else if(strstr(f->title,"Prime")){*r=.025f;*g=.32f;*b=.58f;}
  else if(strstr(f->title,"Disney")){*r=.10f;*g=.13f;*b=.46f;}
  else if(strstr(f->title,"Max")||strstr(f->title,"HBO")){*r=.27f;*g=.12f;*b=.44f;}
  else if(strstr(f->title,"Letterboxd")){*r=.07f;*g=.32f;*b=.21f;}
  else if(!strcmp(f->group,"Awards")){*r=.40f;*g=.31f;*b=.095f;}
  else if(!strcmp(f->group,"Directors")){*r=.29f;*g=.24f;*b=.19f;}
}

// ---------------------------------------------------------------- conta

static void tirarManifest(char *base) {
  size_t k = strlen(base);
  if (k > 14 && !strcmp(base + k - 14, "/manifest.json")) base[k - 14] = 0;
  else while (k && base[k - 1] == '/') base[--k] = 0;
}

// A web collection -> N folders in `folders`. Same translation as
// tools/import-collections.mjs, without downloading art: cover/hero/logo stay as URL
// and tex_cache downloads when it draws.
// WHY A FOLDER VANISHES ENTIRELY, counted instead of silent.
//
// A folder only gets in with at least ONE usable source and a title. The discarded
// ones left no trace at all: whoever installed a collection on the account and did not
// see it on the TV had no way to know whether it did not arrive, arrived empty, or
// was rejected here — and the three have different fixes. That is issue #13.
static int fPulProvedor, fPulSemFonte, fPulSemTitulo, fPulCheio, fGifCortado;
static char fPrimeiraPulada[128];

static void lerColecaoWeb(const char *c, const char *ce) {
  char group[64], groupId[64], fundo[512];
  js_texto(c, ce, "title", group, sizeof group);
  js_texto(c, ce, "id", groupId, sizeof groupId);
  js_texto(c, ce, "backdropImageUrl", fundo, sizeof fundo);
  if (!group[0]) return;
  for (const char *p = js_array(c, ce, "folders"); p && count < COL_MAX; p = js_prox(js_fim(p))) {
    const char *pe = js_fim(p); ColFolder *v = &folders[count]; memset(v, 0, sizeof *v);
    snprintf(v->group, sizeof v->group, "%s", group);
    snprintf(v->groupId, sizeof v->groupId, "%s", groupId);
    js_texto(p, pe, "id", v->id, sizeof v->id); js_texto(p, pe, "title", v->title, sizeof v->title);
    js_texto(p, pe, "coverImageUrl", v->cover, sizeof v->cover);
    if (!js_texto(p, pe, "heroBackdropUrl", v->hero, sizeof v->hero)) snprintf(v->hero, sizeof v->hero, "%s", fundo);
    js_texto(p, pe, "titleLogoUrl", v->logo, sizeof v->logo);
    // FOCUS GIF (#29). Stays as a URL, like cover/hero/logo: whoever is going to
    // animate it asks the disk cache (tex_arquivo) for the file at the moment the
    // poster receives focus. The field may simply not come — a folder without
    // animation is the common case, and then `focusGif` stays empty.
    //
    // focusGifEnabled:false TURNS OFF the animation even with the URL present, which is
    // the same rule as tools/import-collections.mjs. Absent counts as on.
    js_texto(p, pe, "focusGifUrl", v->focusGif, sizeof v->focusGif);
    // URL THAT DID NOT FIT (#141): js_texto silently cuts at the field's size, and
    // a cut URL is not a URL — it would download a 404 or something else, and the poster
    // would sit still saying nothing. Full to the last byte = cut:
    // discard and count (the last line says how many).
    if (strlen(v->focusGif) >= sizeof v->focusGif - 1) { v->focusGif[0] = 0; fGifCortado++; }
    if (strlen(v->cover) >= sizeof v->cover - 1) { v->cover[0] = 0; fGifCortado++; }
    { char b[8]; v->hideTitle = js_bruto(p, pe, "hideTitle", b, sizeof b) && strstr(b, "true") ? 1 : 0; }
    { char b[8];
      if (js_bruto(p, pe, "focusGifEnabled", b, sizeof b) && strstr(b, "false")) v->focusGif[0] = 0; }
    const char *src = js_array(p, pe, "sources");
    if (!src) src = js_array(p, pe, "catalogSources");
    for (const char *s = src; s && v->nSources < COL_SOURCE_MAX; s = js_prox(js_fim(s))) {
      const char *se = js_fim(s); ColSource *a = &v->sources[v->nSources]; char prov[16] = "";
      memset(a, 0, sizeof *a);
      js_texto(s, se, "provider", prov, sizeof prov);
      // Non-addon sources (issue #44): the site's editor saves provider "tmdb"
      // (lists, collections, people/directors, companies, networks or a discover
      // with filters) and "trakt" (public lists). They are not addon catalogs:
      // they carry their own fields and whoever fetches the items is vertudo, via
      // desc_vertudo_fonte. Before this the folder ended up with nSources==0 and was
      // discarded entirely — it was the collection "installed on the site" that never
      // showed up on the TV.
      if (!strcasecmp(prov, "tmdb")) {
        js_texto(s, se, "title", a->title, sizeof a->title);
        js_texto(s, se, "tmdbSourceType", a->tmdbTipo, sizeof a->tmdbTipo);
        a->tmdbId = (long)js_num(s, se, "tmdbId", 0.0);
        js_texto(s, se, "mediaType", a->midia, sizeof a->midia);
        js_texto(s, se, "sortBy", a->ordenar, sizeof a->ordenar);
        js_bruto(s, se, "filters", a->filtros, sizeof a->filtros);
        if (!a->title[0])
          snprintf(a->title, sizeof a->title, "%s", a->tmdbTipo[0] ? a->tmdbTipo : "TMDB");
        snprintf(a->prov, sizeof a->prov, "tmdb"); v->nSources++; continue;
      }
      if (!strcasecmp(prov, "trakt")) {
        js_texto(s, se, "title", a->title, sizeof a->title);
        a->traktLista = (long)js_num(s, se, "traktListId", 0.0);
        js_texto(s, se, "mediaType", a->midia, sizeof a->midia);
        js_texto(s, se, "sortBy", a->ordenar, sizeof a->ordenar);
        js_texto(s, se, "sortHow", a->ordem, sizeof a->ordem);
        if (!a->title[0]) snprintf(a->title, sizeof a->title, "Lista Trakt");
        if (a->traktLista <= 0) { fPulProvedor++; continue; }
        snprintf(a->prov, sizeof a->prov, "trakt"); v->nSources++; continue;
      }
      if (prov[0] && strcasecmp(prov, "addon")) { fPulProvedor++; continue; }
      if (!js_texto(s, se, "addonBaseUrl", a->base, sizeof a->base)) js_texto(s, se, "addon_base_url", a->base, sizeof a->base);
      tirarManifest(a->base);
      js_texto(s, se, "addonId", a->addonId, sizeof a->addonId);
      if (!a->base[0]) snprintf(a->base, sizeof a->base, "%s", addons_base_por_id(a->addonId));
      js_texto(s, se, "type", a->type, sizeof a->type);
      if (!js_texto(s, se, "catalogId", a->catId, sizeof a->catId)) js_texto(s, se, "catalog_id", a->catId, sizeof a->catId);
      if (!js_texto(s, se, "title", a->title, sizeof a->title) && !js_texto(s, se, "catalogName", a->title, sizeof a->title))
        snprintf(a->title, sizeof a->title, "%s", a->catId);
      js_texto(s, se, "genre", a->genre, sizeof a->genre);
      if (!strcmp(a->genre, "None")) a->genre[0] = 0;
      // Without base BUT with addonId gets in: the base arrives when the probe reads the manifest.
      if ((a->base[0] || a->addonId[0]) && a->type[0] && a->catId[0]) v->nSources++;
    }
    if (v->nSources && v->title[0]) count++;
    else {
      if (!v->nSources) fPulSemFonte++; else fPulSemTitulo++;
      if (!fPrimeiraPulada[0] && v->title[0])
        snprintf(fPrimeiraPulada, sizeof fPrimeiraPulada, "%s", v->title);
    }
  }
}

// Xperience background URL with a chosen style: covers/<style>/ that is not
// the default. Only the host and the suffix matter; the style name belongs to the CDN.
static int xperienceEstilo(const char *url) {
  const char *c;
  if (!url || !strstr(url, "cdn.xperience-app.com/")) return 0;
  c = strstr(url, "/covers/");
  if (!c || !strstr(c, ".backdrop.")) return 0;
  return strncmp(c, "/covers/default/", 16) != 0;
}

int col_definir_json(const char *json) {
  char *solto = NULL;
  int fundosXp = 0;
  const char *arr, *fim;
  int antes = count, novas;
  if (!json || !*json) return 0;
  // RPC row: [{collections_json: ...}] or {collections_json: ...}.
  { const char *linha = *json == '[' ? js_raiz_array(json) : json;
    const char *cj = linha ? strstr(linha, "\"collections_json\"") : NULL;
    if (cj) {
      const char *v = strchr(cj + 18, ':');
      while (v && (*v == ':' || *v == ' ')) v++;
      if (v && *v == '"') {               // string escapada
        size_t n = strlen(v);
        solto = malloc(n + 1);
        if (!solto) return 0;
        if (!js_texto(cj, NULL, "collections_json", solto, (unsigned)n + 1)) { free(solto); return 0; }
        json = solto;
      } else if (v) json = v;
    } }
  fim = json + strlen(json);
  // MEASURED on the real account: collections_json is the ARRAY directly, not {collections}.
  // js_raiz_array skips the '[' and stops at the first element, as js_array does.
  arr = *json == '[' ? js_raiz_array(json) : js_array(json, fim, "collections");
  if (!arr) { free(solto); return 0; }
  // The account sends the SET and the order. But the package carries the same folders
  // (same id: collections.json is generated from the owner's profile) with editorial art,
  // animation frames and curated settings that the account does not have — the local version
  // of the folder is the one that stays, with the account's group and title. Without this every pull
  // swapped the curated art for the CDN's raw cover.
  ColFolder *antigas = malloc(sizeof(ColFolder) * (size_t)(antes > 0 ? antes : 1));
  if (antigas) memcpy(antigas, folders, sizeof(ColFolder) * (size_t)antes);
  count = 0;
  fPulProvedor = fPulSemFonte = fPulSemTitulo = fPulCheio = fGifCortado = 0;
  fPrimeiraPulada[0] = 0;
  { const char *c = arr;
    for (; c && *c == '{'; c = js_prox(js_fim(c))) {
      if (count >= COL_MAX) { fPulCheio++; continue; }
      lerColecaoWeb(c, js_fim(c));
    } }
  novas = count;
  // A LINE THAT ANSWERS "where is the collection I installed". Each count is a
  // different fix: a provider with no equivalent is a missing feature, a folder with no
  // source is incomplete data on the account side, and a full cap is our limit.
  if (fPulProvedor || fPulSemFonte || fPulSemTitulo || fPulCheio)
    printf("[colecoes] descartadas: %d fonte(s) de provedor nao-addon, "
           "%d pasta(s) sem fonte utilizavel, %d sem titulo, %d alem do teto de "
           "%d%s%s\n",
           fPulProvedor, fPulSemFonte, fPulSemTitulo, fPulCheio, COL_MAX,
           fPrimeiraPulada[0] ? " | primeira: " : "", fPrimeiraPulada);
  if (novas && antigas) {
    int casadas = 0;
    for (int i = 0; i < count; i++) for (int j = 0; j < antes; j++) {
      if (!antigas[j].local || strcmp(antigas[j].id, folders[i].id)) continue;
      ColFolder v = antigas[j];
      snprintf(v.group, sizeof v.group, "%s", folders[i].group);
      snprintf(v.groupId, sizeof v.groupId, "%s", folders[i].groupId);
      snprintf(v.title, sizeof v.title, "%s", folders[i].title);
      // THE ACCOUNT'S GIF ONLY GOES IN WHERE THERE IS NO LOCAL SEQUENCE, and that does not open an
      // exception to the rule above: the local version has no GIF at all to lose.
      // col_carregar never fills in focusGif — in the package the GIF has already become
      // 001.jpg..090.jpg at import and what remains of it is frames+frameDir.
      //
      // So there are two cases, and only one of them changes hands:
      //   frames > 0  — the folder already animates through the curated sequence. Stays as it is.
      //   frames == 0 — there is no animation at all to preserve (117 of the 169
      //                 folders in the package's collections.json are like this, for lack
      //                 of focusGifUrl in the profile at import time).
      //                 Discarding the account's URL here would throw away the only
      //                 animation that exists, with nothing in its place.
      if (!v.frames) snprintf(v.focusGif, sizeof v.focusGif, "%s", folders[i].focusGif);
      // BACKGROUND CHOSEN IN XPERIENCE (19/09/2026). The CDN now has 17
      // background styles per brand, in covers/<style>/<folder>.backdrop.webp
      // (3840x2160), and the owner chooses, in Xperience, per folder or per
      // whole collection. The choice arrives here as heroBackdropUrl. Until then
      // the package version always won — and the imported hero.jpg IS the "default"
      // background, the flat gradient. A chosen style is express intent:
      // it beats the package, including the cinematic pair, and turns off editorial mode
      // so the hero draws full-bleed with the brand logo on top, which is
      // how these backgrounds were made to appear. "default" is not a choice:
      // the package stays, which does not need to download anything.
      if (xperienceEstilo(folders[i].hero)) {
        snprintf(v.hero, sizeof v.hero, "%s", folders[i].hero);
        v.editorial = 0;
        v.detailHero[0] = 0;
        fundosXp++;
      }
      folders[i] = v; casadas++; break;
    }
    printf("[colecoes] %d pastas da conta casaram com a arte do pacote, %d com fundo escolhido no Xperience\n",
           casadas, fundosXp);
  }
  free(antigas);
  if (!novas) {
    count = antes;
    printf("[colecoes] conta veio vazia; mantendo as locais (%d) | %u bytes, comeca \"%.60s\", arr=%s\n",
           antes, (unsigned)strlen(json), json, arr ? "sim" : "nao");
  }
  else {
    contaRecebida = 1;
    // ONLY HERE, and not at the function's entry. Bumping on the way out would make the
    // home's signature change on EVERY sync cycle, even when the account came empty and
    // the local folders were kept — a reassembly per cycle, for free, that
    // restarts animations and redoes focus.
    revisao++;
    // HOW MANY HAVE A GIF (#141): "Netflix animates and Apple TV doesn't" starts here — if
    // the account only sent focusGifUrl for one folder, the rest is not an animation
    // defect. A .gif cover in the URL is only a hint (the decision is by bytes, see
    // gifcolecao.h); it counts here so the log already answers the common case.
    { int comGif = 0, capaGif = 0;
      for (int i = 0; i < count; i++) {
        if (folders[i].focusGif[0]) comGif++;
        else if (strstr(folders[i].cover, ".gif") || strstr(folders[i].cover, "giphy.com/") ||
                 strstr(folders[i].cover, "tenor.com/")) capaGif++;
      }
      printf("[colecoes] %d pastas vindas da conta: %d com focusGifUrl, %d sem ele com capa que parece GIF\n",
             novas, comGif, capaGif);
      if (fGifCortado)
        printf("[colecoes] %d URL(s) de capa/GIF passavam de 511 bytes e foram descartadas\n", fGifCortado); }
  }
  aplicarExtras();
  free(solto);
  return novas;
}

void col_chave_grupo(const char *group, char *dst, unsigned n) {
  for (int i = 0; i < count; i++)
    if (!strcasecmp(folders[i].group, group) && folders[i].groupId[0]) {
      snprintf(dst, n, "collection_%s", folders[i].groupId); return; }
  snprintf(dst, n, "collection_%s", group);
}

int col_tem_chave_grupo(const char *chave) {
  char atual[192];
  if (!chave || strncmp(chave, "collection_", 11)) return 0;
  for (int i = 0; i < count; i++) {
    if (!folders[i].group[0]) continue;
    col_chave_grupo(folders[i].group, atual, sizeof atual);
    if (!strcmp(atual, chave)) return 1;
  }
  return 0;
}
