#include "legenda.h"
#include "assrender.h"
#include "rede.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static pthread_mutex_t trava = PTHREAD_MUTEX_INITIALIZER;
static LegendaCue *cues;
static int nCues, ligada;
static unsigned geracao;
// THE LONGEST DURATION IN THE FILE, and the reason it exists is in legenda_cues:
// with blocks sorted by START, finding the ones alive at an instant
// requires looking backwards — and without knowing how far, "backwards" is the whole file,
// on every frame.
static double maiorDur;

static double tempo(const char *s) {
  int h=0,m=0; double seg=0;
  if (sscanf(s,"%d:%d:%lf",&h,&m,&seg)==3) return h*3600.0+m*60.0+seg;
  if (sscanf(s,"%d:%lf",&m,&seg)==2) return m*60.0+seg;
  return -1;
}

static void entidade(char *s) {
  char *r=s,*w=s;
  while (*r) {
    if (*r=='<' ) {
      if (!strncasecmp(r,"<br",3)) { *w++='\n'; }
      while (*r && *r!='>') r++;
      if (*r) r++;
    } else if (!strncmp(r,"&amp;",5))  { *w++='&'; r+=5; }
    else if (!strncmp(r,"&lt;",4))   { *w++='<'; r+=4; }
    else if (!strncmp(r,"&gt;",4))   { *w++='>'; r+=4; }
    else if (!strncmp(r,"&quot;",6)) { *w++='"'; r+=6; }
    else if (!strncmp(r,"&#39;",5))  { *w++='\''; r+=5; }
    else *w++=*r++;
  }
  *w=0;
}

// Cap on blocks. It did not exist, and for SRT it was never missed: a movie has ~1200
// subtitles. An anime ASS has the lines PLUS the signs, and there are
// karaoke files with one line per SYLLABLE — tens of thousands of events, at
// sizeof(LegendaCue) each. On a TV with little RAM that is a way to die
// because of a subtitle file.
#define LEG_MAX_CUES 8000

// Doubles the vector when `n` reaches the capacity. NULL when there is nowhere left
// to grow — the caller stops reading and keeps what it already has, which is better
// than losing the whole file.
static LegendaCue *crescer(LegendaCue *v, int n, int *cap) {
  LegendaCue *nv;
  if (n < *cap) return v;
  if (*cap >= LEG_MAX_CUES) return NULL;
  *cap *= 2;
  if (*cap > LEG_MAX_CUES) *cap = LEG_MAX_CUES;
  nv = realloc(v, (size_t)*cap * sizeof *v);
  return nv ? nv : NULL;
}

// --- SRT / WebVTT ------------------------------------------------------------

int legenda_extrair_srt(const char *corpo, LegendaCue **saida) {
  char *buf,*p,*linha; int n=0,cap=128;
  LegendaCue *v;
  if (saida) *saida=NULL;
  if (!corpo || !saida) return 0;
  buf=strdup(corpo); if(!buf)return 0;
  v=calloc((size_t)cap,sizeof *v); if(!v){free(buf);return 0;}
  p=buf;
  if ((unsigned char)p[0]==0xef && (unsigned char)p[1]==0xbb && (unsigned char)p[2]==0xbf) p+=3;
  while (*p) {
    char *proxima=strchr(p,'\n');
    if(proxima)*proxima++=0;
    { char *q=strchr(p,'\r'); if(q)*q=0; }
    linha=p; p=proxima?proxima:p+strlen(p);
    if (!strstr(linha,"-->")) continue;
    char *seta=strstr(linha,"-->"); *seta=0; seta+=3;
    while(isspace((unsigned char)*seta))seta++;
    for(char *q=linha;*q;q++)if(*q==',')*q='.';
    for(char *q=seta;*q;q++)if(*q==',')*q='.';
    double ini=tempo(linha),fim=tempo(seta);
    if(ini<0||fim<=ini)continue;
    char texto[768]={0}; size_t usado=0;
    while(*p) {
      char *nl=strchr(p,'\n'); if(nl)*nl++=0;
      { char *q=strchr(p,'\r');if(q)*q=0; }
      if(!*p){p=nl?nl:p;break;}
      size_t l=strlen(p),resta=sizeof texto-usado-1;
      if(usado&&resta){texto[usado++]='\n';resta--;}
      if(l>resta)l=resta;memcpy(texto+usado,p,l);usado+=l;texto[usado]=0;
      p=nl?nl:p+strlen(p);
    }
    entidade(texto); if(!texto[0])continue;
    { LegendaCue *nv=crescer(v,n,&cap); if(!nv)break; v=nv; }
    memset(&v[n],0,sizeof v[n]);
    v[n].inicio=ini; v[n].fim=fim; v[n].cor=-1;
    v[n].posX=v[n].posY=-1.0f; v[n].ordem=n;
    snprintf(v[n].texto,sizeof v[n].texto,"%s",texto); n++;
  }
  free(buf);
  if(!n){free(v);return 0;}
  *saida=v;return n;
}

// --- ASS / SSA ---------------------------------------------------------------
//
// What a fansub ASS has and an SRT does not: POSITION (the line at the bottom, the
// translated sign over the poster), per-line STYLE (the italics of a
// thought), COLOR per style and several events AT THE SAME TIME. These are the
// four things that the issue #92 report describes as "flickers" and "half of the
// lines disappear": the TV pipeline sees a positioned format and draws it
// as if it were running text.
//
// The full production path is in assrender.c and uses libass when
// NV_ASS_LIBASS was turned on in the target (the static dependencies are prepared
// by tools/Dockerfile and tools/build-ass-wasm.sh). This parser remains
// as a verifiable fallback for SRT/VTT and for diagnostics when an ASS track
// arrives incomplete or the backend is not present. In this fallback the subset
// below is intentionally small; it is not used when libass accepted the
// original document.

#define ASS_MAX_ESTILOS 96

typedef struct {
  char nome[72];
  int  an, negrito, italico, cor;
} AssEstilo;

static char *trim(char *s) {
  char *f;
  while (isspace((unsigned char)*s)) s++;
  f = s + strlen(s);
  while (f > s && isspace((unsigned char)f[-1])) *--f = 0;
  return s;
}

// "&H00FF8000" or "&HFF8000&" -> 0xRRGGBB. ASS stores BGR, and swapping the
// channels here is what keeps a yellow sign from coming out blue.
static int corAss(const char *s, int *rgb) {
  unsigned long v; char *fim;
  while (isspace((unsigned char)*s)) s++;
  if (*s=='&' && (s[1]=='H'||s[1]=='h')) s+=2;
  else if (*s=='H'||*s=='h') s++;
  if (!isxdigit((unsigned char)*s)) return 0;
  v = strtoul(s,&fim,16);
  if (fim==s) return 0;
  *rgb = (int)(((v & 0xFFUL)<<16) | (((v>>8) & 0xFFUL)<<8) | ((v>>16) & 0xFFUL));
  return 1;
}

// Alignment of the old SSA (1..11, with 9/10/11 in the middle of the screen) to the \an of
// ASS (1..9). "[V4 Styles]" files and the \a tag use the old table, and reading one
// as the other puts the footer line in the middle of the screen.
static int anDeLegado(int a) {
  int col = ((a-1)%4)+1;      /* 1 esq, 2 centro, 3 dir */
  if (col>3) col=2;
  if (a>=9)  return 3+col;    /* meio  -> 4,5,6 */
  if (a>=5)  return 6+col;    /* topo  -> 7,8,9 */
  return col;                 /* base  -> 1,2,3 */
}

// Index of the column `nome` in a "Format: a, b, c" line. -1 if there is none.
static int colunaDe(const char *fmt, const char *nome) {
  const char *p = strchr(fmt,':');
  int i = 0;
  if (!p) return -1;
  p++;
  while (*p) {
    const char *ini = p, *fim;
    while (*p && *p!=',') p++;
    fim = p;
    while (ini<fim && isspace((unsigned char)*ini)) ini++;
    while (fim>ini && isspace((unsigned char)fim[-1])) fim--;
    if ((int)strlen(nome)==(int)(fim-ini) && !strncasecmp(ini,nome,(size_t)(fim-ini)))
      return i;
    if (*p==',') p++;
    i++;
  }
  return -1;
}

// Pointer to the field `idx` of a "Dialogue: a,b,c,..." line. The LAST
// field (the text) may have commas — almost always does —, and that is why this
// function returns the rest of the line instead of cutting it out.
static const char *campoAss(const char *linha, int idx) {
  const char *p = strchr(linha,':');
  int i;
  if (!p) return NULL;
  p++;
  for (i=0;i<idx;i++) {
    p = strchr(p,',');
    if (!p) return NULL;
    p++;
  }
  return p;
}

static void copiaCampo(const char *p, char *dst, size_t tam) {
  size_t n = 0;
  if (!p) { if (tam) dst[0]=0; return; }
  while (p[n] && p[n]!=',' && n<tam-1) { dst[n]=p[n]; n++; }
  dst[n]=0;
}

// A sequence of tags between braces. Returns 1 when the event must be
// DISCARDED (vector drawing).
static int tagsAss(const char *t, size_t n, LegendaCue *c) {
  size_t i = 0;
  int descarta = 0;
  while (i < n) {
    if (t[i] != '\\') { i++; continue; }
    i++;
    if (i >= n) break;
    // THE ORDER OF THE COMPARISONS IS THE FIX: "an" before "a" (otherwise \an8 reads
    // as legacy alignment 8), "pos" before "p" (otherwise \pos becomes a vector
    // drawing and the whole event vanishes), and \c only when it comes right before &H
    // (otherwise \clip matches as the color).
    if (!strncasecmp(t+i,"an",2) && i+2<n && isdigit((unsigned char)t[i+2])) {
      int a = t[i+2]-'0';
      if (a>=1 && a<=9) c->an = (short)a;
      i += 3;
    } else if (!strncasecmp(t+i,"pos(",4)) {
      float x,y;
      if (sscanf(t+i+4,"%f,%f",&x,&y)==2) { c->posX=x; c->posY=y; }
      i += 4;
    } else if (!strncasecmp(t+i,"move(",5)) {
      // \move animates from (x1,y1) to (x2,y2). Without animation, the right place to
      // stop is the START: it is where the fansub wanted the line to appear.
      float x,y;
      if (sscanf(t+i+5,"%f,%f",&x,&y)==2) { c->posX=x; c->posY=y; }
      i += 5;
    } else if ((t[i]=='a'||t[i]=='A') && i+1<n && isdigit((unsigned char)t[i+1])) {
      int a = atoi(t+i+1);
      if (a>=1 && a<=11) c->an = (short)anDeLegado(a);
      i += 2;
    } else if ((t[i]=='i'||t[i]=='I') && i+1<n && (t[i+1]=='0'||t[i+1]=='1')) {
      c->italico = (short)(t[i+1]=='1');
      i += 2;
    } else if ((t[i]=='b'||t[i]=='B') && i+1<n && isdigit((unsigned char)t[i+1])) {
      // \b1 turns on, \b0 turns off, \b700 is a weight — anything above zero
      // is "bolder than normal", which is all this renderer knows how
      // to do.
      c->negrito = (short)(atoi(t+i+1) > 0);
      i += 2;
    } else if ((t[i]=='c'||t[i]=='C') && i+1<n && (t[i+1]=='&'||t[i+1]=='H')) {
      int rgb; if (corAss(t+i+1,&rgb)) c->cor = rgb;
      i += 2;
    } else if (t[i]=='1' && i+1<n && (t[i+1]=='c'||t[i+1]=='C')) {
      int rgb; if (corAss(t+i+2,&rgb)) c->cor = rgb;
      i += 2;
    } else if ((t[i]=='p'||t[i]=='P') && i+1<n && isdigit((unsigned char)t[i+1])) {
      if (atoi(t+i+1) > 0) descarta = 1;
      i += 2;
    } else {
      i++;
    }
  }
  return descarta;
}

// Event text -> drawable text. Strips the tags, applies the ones this
// renderer understands and resolves \N (hard break), \n and \h.
static int textoAss(const char *bruto, char *dst, size_t tam, LegendaCue *c) {
  size_t w = 0;
  const char *s = bruto;
  int descarta = 0;
  while (*s && w < tam-1) {
    if (*s=='{') {
      const char *f = strchr(s,'}');
      size_t n = f ? (size_t)(f-s-1) : strlen(s+1);
      if (tagsAss(s+1,n,c)) descarta = 1;
      if (!f) break;
      s = f+1;
      continue;
    }
    if (*s=='\\' && (s[1]=='N'||s[1]=='n')) {
      // \N is a hard break. \n only breaks when the file asks for a manual break
      // (WrapStyle 2) and, otherwise, libass itself treats it as a space — which
      // is what we do, because breaking where the fansub did not want it splits the line
      // into two lines in the middle of a sentence.
      if (s[1]=='N') dst[w++]='\n';
      else if (w && dst[w-1]!=' ' && dst[w-1]!='\n') dst[w++]=' ';
      s += 2;
      continue;
    }
    if (*s=='\\' && s[1]=='h') { dst[w++]=' '; s+=2; continue; }
    dst[w++] = *s++;
  }
  dst[w]=0;
  // A stray space at the ends is common after stripping the tags.
  { char *t = trim(dst); if (t!=dst) memmove(dst,t,strlen(t)+1); }
  return !descarta;
}

int legenda_eh_ass(const char *corpo) {
  const char *p;
  if (!corpo) return 0;
  if ((unsigned char)corpo[0]==0xef && (unsigned char)corpo[1]==0xbb &&
      (unsigned char)corpo[2]==0xbf) corpo += 3;
  // Header OR events: there are files served without [Script Info] and files
  // with the section and no Dialogue at all. Either one already rules out the
  // SRT path, which requires "-->" on the time line.
  p = corpo;
  while (*p) {
    const char *q = p;
    while (*q && *q != '\n' && isspace((unsigned char)*q)) q++;
    if (!strncasecmp(q, "[Script Info]", 13) ||
        !strncasecmp(q, "[Events]", 8) ||
        !strncasecmp(q, "[V4+ Styles]", 13) ||
        !strncasecmp(q, "[V4 Styles]", 12)) return 1;
    // Some servers deliver a reduced ASS/SSA, without sections. The detection
    // has to follow the parser (case-insensitive and accepting indentation), otherwise
    // `dialogue:` falls into the SRT path and disappears without a diagnostic.
    if (!strncasecmp(q, "Dialogue:", 9)) return 1;
    p = strchr(p, '\n');
    if (!p) break;
    p++;
  }
  return 0;
}

static int cmpCue(const void *a, const void *b) {
  const LegendaCue *x=a,*y=b;
  if (x->inicio < y->inicio) return -1;
  if (x->inicio > y->inicio) return 1;
  return x->ordem - y->ordem;
}

int legenda_extrair_ass(const char *corpo, LegendaCue **saida) {
  char *buf,*p;
  LegendaCue *v;
  AssEstilo est[ASS_MAX_ESTILOS];
  int nEst=0, n=0, cap=128;
  int secao=0;            /* 1 info, 2 estilos, 3 eventos */
  int legado=0;           /* [V4 Styles] usa o alinhamento antigo */
  float resX=0, resY=0;
  int cNome=0,cCor=1,cNeg=2,cIta=3,cAlin=4;   /* colunas de Style: */
  int temFmtEstilo=0;
  int cIni=1,cFim=2,cEstilo=3,cTexto=9;       /* colunas de Dialogue: */

  if (saida) *saida=NULL;
  if (!corpo || !saida) return 0;
  buf=strdup(corpo); if(!buf) return 0;
  v=calloc((size_t)cap,sizeof *v); if(!v){free(buf);return 0;}
  p=buf;
  if ((unsigned char)p[0]==0xef && (unsigned char)p[1]==0xbb && (unsigned char)p[2]==0xbf) p+=3;

  while (*p) {
    char *prox=strchr(p,'\n'), *linha;
    if (prox) *prox++=0;
    { char *q=strchr(p,'\r'); if(q)*q=0; }
    linha=trim(p);
    p = prox ? prox : p+strlen(p);
    if (!*linha) continue;

    if (linha[0]=='[') {
      if (!strncasecmp(linha,"[Script Info]",13)) secao=1;
      else if (!strncasecmp(linha,"[V4+ Styles]",13) ||
               !strncasecmp(linha,"[V4 Styles]",12)) {
        secao=2; legado = !strchr(linha,'+');
      }
      else if (!strncasecmp(linha,"[Events]",8)) secao=3;
      else secao=0;
      continue;
    }
    if (secao==1) {
      if (!strncasecmp(linha,"PlayResX:",9)) resX=(float)atof(linha+9);
      else if (!strncasecmp(linha,"PlayResY:",9)) resY=(float)atof(linha+9);
      continue;
    }
    if (secao==2) {
      if (!strncasecmp(linha,"Format:",7)) {
        // The Style: columns are NOT fixed — SSA v4 has TertiaryColour
        // where ASS v4+ has OutlineColour, and reading by fixed position swaps the color
        // of the line with the outline color in half of the files.
        int k;
        temFmtEstilo=1;
        k=colunaDe(linha,"Name");          if(k>=0) cNome=k;
        k=colunaDe(linha,"PrimaryColour"); if(k>=0) cCor=k;
        k=colunaDe(linha,"Bold");          if(k>=0) cNeg=k;
        k=colunaDe(linha,"Italic");        if(k>=0) cIta=k;
        k=colunaDe(linha,"Alignment");     if(k>=0) cAlin=k;
        continue;
      }
      if (!strncasecmp(linha,"Style:",6) && nEst<ASS_MAX_ESTILOS && temFmtEstilo) {
        AssEstilo *e=&est[nEst];
        char tmp[96];
        memset(e,0,sizeof *e);
        e->cor=-1;
        copiaCampo(campoAss(linha,cNome),e->nome,sizeof e->nome);
        { char *t=trim(e->nome); if(t!=e->nome) memmove(e->nome,t,strlen(t)+1); }
        copiaCampo(campoAss(linha,cCor),tmp,sizeof tmp);
        corAss(tmp,&e->cor);
        copiaCampo(campoAss(linha,cNeg),tmp,sizeof tmp); e->negrito = atoi(trim(tmp))!=0;
        copiaCampo(campoAss(linha,cIta),tmp,sizeof tmp); e->italico = atoi(trim(tmp))!=0;
        copiaCampo(campoAss(linha,cAlin),tmp,sizeof tmp);
        { int a=atoi(trim(tmp));
          if (a>=1 && a<=11) e->an = legado ? anDeLegado(a) : (a<=9?a:0); }
        if (e->nome[0]) nEst++;
        continue;
      }
      continue;
    }
    // There is reduced SSA with no sections or Format: in old addons. When the
    // line already identifies itself as Dialogue, the default indices above are enough;
    // anywhere else we preserve the normal separation of sections.
    if (secao!=3 && strncasecmp(linha,"Dialogue:",9)) continue;

    if (!strncasecmp(linha,"Format:",7)) {
      int k;
      k=colunaDe(linha,"Start"); if(k>=0) cIni=k;
      k=colunaDe(linha,"End");   if(k>=0) cFim=k;
      k=colunaDe(linha,"Style"); if(k>=0) cEstilo=k;
      k=colunaDe(linha,"Text");  if(k>=0) cTexto=k;
      continue;
    }
    // "Comment:" is the line the fansub TURNED OFF. Drawing it is showing the
    // translator's draft.
    if (strncasecmp(linha,"Dialogue:",9)) continue;
    {
      char ini[64],fim[64],nomeEst[72],texto[768];
      LegendaCue c;
      const char *pt;
      double a,b;
      copiaCampo(campoAss(linha,cIni),ini,sizeof ini);
      copiaCampo(campoAss(linha,cFim),fim,sizeof fim);
      copiaCampo(campoAss(linha,cEstilo),nomeEst,sizeof nomeEst);
      pt = campoAss(linha,cTexto);
      if (!pt) continue;
      a=tempo(trim(ini)); b=tempo(trim(fim));
      if (a<0 || b<=a) continue;

      memset(&c,0,sizeof c);
      c.cor=-1; c.posX=c.posY=-1.0f;
      { char *nm=trim(nomeEst); int i;
        for (i=0;i<nEst;i++)
          if (!strcasecmp(est[i].nome,nm)) {
            c.an=(short)est[i].an; c.negrito=(short)est[i].negrito;
            c.italico=(short)est[i].italico; c.cor=est[i].cor;
            break;
          } }
      // The tags of the LINE ITSELF come after the style and override it: that is how
      // a {\i1} in a normal dialogue becomes a thought.
      if (!textoAss(pt,texto,sizeof texto,&c)) continue;
      if (!texto[0]) continue;
      c.inicio=a; c.fim=b; c.resX=resX; c.resY=resY; c.ordem=n;
      snprintf(c.texto,sizeof c.texto,"%s",texto);
      { LegendaCue *nv=crescer(v,n,&cap); if(!nv) break; v=nv; }
      v[n++]=c;
    }
  }
  free(buf);
  if (!n) { free(v); return 0; }
  // SORT BY TIME. The file usually comes in order, but "usually" will not do
  // as an invariant for legenda_cues' binary search — and an ASS with signs
  // inserted after the translation comes out of order often.
  qsort(v,(size_t)n,sizeof *v,cmpCue);
  *saida=v; return n;
}

int legenda_extrair(const char *corpo, LegendaCue **saida) {
  if (legenda_eh_ass(corpo)) return legenda_extrair_ass(corpo,saida);
  return legenda_extrair_srt(corpo,saida);
}

typedef struct { char url[1400]; unsigned g; } Pedido;
static void *baixar(void *u) {
  Pedido *p=u; char *corpo=rede_baixar(p->url,20); LegendaCue *v=NULL;
  int ass=corpo?legenda_eh_ass(corpo):0;
  int n=corpo?legenda_extrair(corpo,&v):0;
  double dur=0;
  int aceitarAss=0;
  int i;
  for(i=0;i<n;i++){ double d=v[i].fim-v[i].inicio; if(d>dur)dur=d; }
  pthread_mutex_lock(&trava);
  if(p->g==geracao&&ligada){
    free(cues);cues=v;nCues=n;maiorDur=dur;v=NULL;
    aceitarAss=ass;
    assrender_geracao(geracao);
  }
  pthread_mutex_unlock(&trava);
  /* The legacy parser keeps filling cues for SRT/VTT and for
   * diagnostics. When the ASS document arrived whole, libass receives the
   * original body, without going through the 768-byte limit of a cue. */
  if (aceitarAss) {
    assrender_carregar(corpo, strlen(corpo), p->g);
    fprintf(stderr, "[legenda] %s\n", assrender_diagnostico());
  } else if (ass && p->g == geracao) {
    // Only the current owner clears: a LATE download of another track (the person already
    // switched) erased the new track's libass.
    assrender_limpar();
  }
  free(corpo);
  free(v);
  printf("[legenda] %s: %d blocos%s\n",ass?"ASS/SSA":"SubRip",n,n?"":" (falha)");
  fflush(stdout);
  free(p);return NULL;
}

void legenda_carregar(const char *url) {
  Pedido *p; pthread_t fio;
  if(!url||!*url)return;
  p=calloc(1,sizeof *p);if(!p)return;
  pthread_mutex_lock(&trava);
  ligada=1;p->g=++geracao;free(cues);cues=NULL;nCues=0;maiorDur=0;
  pthread_mutex_unlock(&trava);
  assrender_geracao(p->g);
  assrender_limpar_fontes();
  snprintf(p->url,sizeof p->url,"%s",url);
  if(pthread_create(&fio,NULL,baixar,p)==0)pthread_detach(fio);else free(p);
}

// The SAME path as baixar(), without network: the body is already in hand. It serves the
// capture test (tests/legenda_ass_shot.c) and whoever one day delivers cues
// coming from inside the MKV (#92, phase 3).
static unsigned definirCorpo(const char *corpo, int checar, unsigned dono) {
  LegendaCue *v=NULL; int n, i; double dur=0; int ass; unsigned g;
  if(!corpo)return 0;
  ass=legenda_eh_ass(corpo);
  n=legenda_extrair(corpo,&v);
  for(i=0;i<n;i++){ double d=v[i].fim-v[i].inicio; if(d>dur)dur=d; }
  pthread_mutex_lock(&trava);
  if(checar && geracao!=dono){ pthread_mutex_unlock(&trava); free(v); return 0; }
  ligada=1;geracao++;g=geracao;free(cues);cues=v;nCues=n;maiorDur=dur;
  pthread_mutex_unlock(&trava);
  assrender_geracao(g);
  assrender_limpar();
  if (ass) {
    assrender_carregar(corpo, strlen(corpo), g);
    fprintf(stderr, "[legenda] %s\n", assrender_diagnostico());
  }
  return g;
}

void legenda_definir_corpo(const char *corpo) { definirCorpo(corpo, 0, 0); }

unsigned legenda_definir_corpo_se(const char *corpo, unsigned dono) {
  return definirCorpo(corpo, 1, dono);
}

unsigned legenda_geracao(void) {
  unsigned g;
  pthread_mutex_lock(&trava); g=geracao; pthread_mutex_unlock(&trava);
  return g;
}

int legenda_ligada_em(unsigned dono) {
  int ok;
  pthread_mutex_lock(&trava); ok=ligada&&geracao==dono; pthread_mutex_unlock(&trava);
  return ok;
}

/* Next batch of the track `dono`. Unlike legenda_atualizar_corpo, it NEVER
 * falls into the full path: subtitles off or owned by another is the answer of
 * a track that already left, and it discards. */
int legenda_atualizar_corpo_se(const char *corpo, unsigned dono) {
  LegendaCue *v=NULL; int n, i; double dur=0; int ass;
  if(!corpo||!legenda_ligada_em(dono))return 0;
  ass=legenda_eh_ass(corpo);
  n=legenda_extrair(corpo,&v);
  for(i=0;i<n;i++){ double d=v[i].fim-v[i].inicio; if(d>dur)dur=d; }
  pthread_mutex_lock(&trava);
  if(!ligada||geracao!=dono){ pthread_mutex_unlock(&trava); free(v); return 0; }
  free(cues);cues=v;nCues=n;maiorDur=dur;
  pthread_mutex_unlock(&trava);
  if (ass) assrender_atualizar(corpo, strlen(corpo), dono);
  return 1;
}

/* Next batch of the SAME track (#92): swaps the cues and the libass document
 * without changing the generation. legenda_definir_corpo on every batch erased the frame on
 * screen, turned libass off for a few frames (the old overlay drew the
 * line with another font in that interval) and resent the fonts: a flicker per
 * batch. Off (first batch, or after a switch), it falls into the full path. */
void legenda_atualizar_corpo(const char *corpo) {
  LegendaCue *v=NULL; int n, i; double dur=0; int ass, ok; unsigned g=0;
  if(!corpo)return;
  ass=legenda_eh_ass(corpo);
  n=legenda_extrair(corpo,&v);
  for(i=0;i<n;i++){ double d=v[i].fim-v[i].inicio; if(d>dur)dur=d; }
  pthread_mutex_lock(&trava);
  ok=ligada;
  if(ok){ g=geracao; free(cues);cues=v;nCues=n;maiorDur=dur; v=NULL; }
  pthread_mutex_unlock(&trava);
  if(!ok){ free(v); legenda_definir_corpo(corpo); return; }
  if (ass) assrender_atualizar(corpo, strlen(corpo), g);
}

void legenda_desligar(void) {
  pthread_mutex_lock(&trava);
  ligada=0;geracao++;free(cues);cues=NULL;nCues=0;maiorDur=0;
  pthread_mutex_unlock(&trava);
  assrender_geracao(geracao);
  assrender_limpar_fontes();
}

// First block whose START is past `t`. With the vector sorted, everything that
// can be alive at `t` is BEFORE here.
static int primeiroDepois(double t) {
  int lo=0,hi=nCues;
  while(lo<hi){int m=(lo+hi)/2; if(cues[m].inicio<=t) lo=m+1; else hi=m;}
  return lo;
}

int legenda_falas(double posSeg, int deslocamento, LegendaCue *dst, int max,
                  int *foco, int *inicio, int *total) {
  int k, alvo, primeiro, n;
  long escolhido;
  if (foco) *foco = -1;
  if (inicio) *inicio = 0;
  if (total) *total = 0;
  if (!dst || max <= 0) return 0;
  pthread_mutex_lock(&trava);
  if (!ligada || !cues || nCues <= 0) {
    pthread_mutex_unlock(&trava);
    return 0;
  }
  k = primeiroDepois(posSeg);
  // Picks the really nearest line, including at the ends of the track.
  alvo = k;
  if (alvo >= nCues) alvo = nCues - 1;
  else if (alvo > 0 && posSeg - cues[alvo-1].inicio <= cues[alvo].inicio - posSeg)
    alvo--;
  escolhido = (long)alvo + deslocamento;
  if (escolhido < 0) escolhido = 0;
  if (escolhido >= nCues) escolhido = nCues - 1;
  alvo = (int)escolhido;
  primeiro = alvo - max / 2;
  if (primeiro < 0) primeiro = 0;
  if (primeiro + max > nCues) primeiro = nCues > max ? nCues - max : 0;
  n = nCues - primeiro;
  if (n > max) n = max;
  memcpy(dst, cues + primeiro, (size_t)n * sizeof *dst);
  if (foco) *foco = alvo - primeiro;
  if (inicio) *inicio = primeiro;
  if (total) *total = nCues;
  pthread_mutex_unlock(&trava);
  return n;
}

int legenda_cues(double posSeg, int atrasoMs, LegendaCue *dst, int max) {
  double t = posSeg + (double)atrasoMs/1000.0;
  int achados=0, i, k;
  if (!dst || max<=0) return 0;
  pthread_mutex_lock(&trava);
  k = primeiroDepois(t);
  // WALKS BACKWARDS and stops at the first block that started before the window of the
  // file's longest duration: from there back no block exists that could still
  // be on the air. Without this limit the scan would be the whole file, on every
  // frame — and an anime ASS has thousands of events.
  for (i=k-1; i>=0 && achados<max; i--) {
    if (cues[i].inicio < t - maiorDur) break;
    if (t >= cues[i].inicio && t <= cues[i].fim) dst[achados++]=cues[i];
  }
  pthread_mutex_unlock(&trava);
  // The scan returns from the NEWEST to the oldest; whoever draws expects the
  // file's order.
  for (i=0;i<achados/2;i++) {
    LegendaCue tmp=dst[i]; dst[i]=dst[achados-1-i]; dst[achados-1-i]=tmp;
  }
  return achados;
}

int legenda_texto(double posSeg,int atrasoMs,char *dst,size_t tam) {
  LegendaCue c;
  if(!dst||!tam)return 0;
  dst[0]=0;
  if(legenda_cues(posSeg,atrasoMs,&c,1)!=1)return 0;
  snprintf(dst,tam,"%s",c.texto);
  return 1;
}
