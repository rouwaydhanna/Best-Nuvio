#include "mkv.h"
#include "rede.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// How much of the file to download. The Tracks element comes right after SeekHead and
// Info, before the first Cluster — in practice within the first 200 KB.
//
// 320 KB and not 2 MB. The 2 MB was "generous slack" for remuxes with embedded cover art
// before Tracks, and it cost dearly at the only moment this read
// happens: WITH THE VIDEO ALREADY PLAYING, over the same connection and from the same server.
// MEASURED on the owner's TV — the read finished at 45.9 s and the buffer ran
// dry 1.6 s later, dropping to 2.8 s and taking 9 s to recover.
//
// The case the 2 MB covered (cover art before Tracks) is rare; the cost was paid on
// EVERY playback. Losing the language on such a file is better than stuttering
// the video on all of them.
#define MKV_TRECHO  (320L * 1024)

// --- EBML: variable-size integers --------------------------------------
//
// The first byte says, by the position of the highest 1 bit, how many bytes the number
// takes. In the ID that bit IS PART of the value (that is why IDs are written as
// 0x1A45DFA3); in the SIZE it is masked and dropped. Swapping the two is the
// classic mistake of whoever writes this for the first time, and the symptom is the whole
// tree coming out shifted.
static int larguraDe(unsigned char b) {
  int i;
  for (i = 0; i < 8; i++) if (b & (0x80 >> i)) return i + 1;
  return 0;                       // byte 0x00: invalido em EBML
}

// Reads an ID (keeping the marker bit). 0 is the end or invalid data.
static unsigned long lerId(const unsigned char *p, long resta, int *usou) {
  int w, i;
  unsigned long v;
  if (resta < 1) return 0;
  w = larguraDe(p[0]);
  if (w < 1 || w > 4 || resta < w) return 0;
  v = 0;
  for (i = 0; i < w; i++) v = (v << 8) | p[i];
  *usou = w;
  return v;
}

// Reads a SIZE (removing the marker bit). Returns -1 on invalid and -2 on the
// "unknown" size (all data bits set to 1), which Segment uses in a
// live-streamed file — there the read continues INSIDE the element instead of
// jumping over it.
static long lerTam(const unsigned char *p, long resta, int *usou) {
  int w, i;
  unsigned long v;
  int todosUm = 1;
  if (resta < 1) return -1;
  w = larguraDe(p[0]);
  if (w < 1 || w > 8 || resta < w) return -1;
  v = p[0] & (0xFF >> w);
  if ((unsigned char)(p[0] & (0xFF >> w)) != (unsigned char)(0xFF >> w)) todosUm = 0;
  for (i = 1; i < w; i++) {
    if (p[i] != 0xFF) todosUm = 0;
    v = (v << 8) | p[i];
  }
  *usou = w;
  if (todosUm) return -2;
  return (long)v;
}

static unsigned long lerUint(const unsigned char *p, long n) {
  unsigned long v = 0;
  long i;
  if (n < 1 || n > 8) return 0;
  for (i = 0; i < n; i++) v = (v << 8) | p[i];
  return v;
}

static void lerTexto(const unsigned char *p, long n, char *dst, size_t tam) {
  size_t k = (size_t)n;
  if (k > tam - 1) k = tam - 1;
  memcpy(dst, p, k);
  dst[k] = 0;
  // Matroska pads strings with NUL on the right; cutting here prevents the
  // rest of the field from turning into garbage on screen.
  { size_t i; for (i = 0; i < k; i++) if (dst[i] == 0) { dst[i] = 0; break; } }
}

// --- ids que interessam ------------------------------------------------------
#define ID_SEGMENT     0x18538067UL
#define ID_TRACKS      0x1654AE6BUL
#define ID_TRACKENTRY  0xAEUL
#define ID_TRACKNUMBER 0xD7UL
#define ID_TRACKTYPE   0x83UL
#define ID_LANGUAGE    0x22B59CUL     // Language (ISO 639-2), o classico
#define ID_LANG_BCP47  0x22B59DUL     // LanguageBCP47 ("pt-BR"), mais novo
#define ID_NAME        0x536EUL
#define ID_CODECID     0x86UL

// Reads the TrackEntry elements inside an already-located Tracks.
static int lerTracks(const unsigned char *p, long n, MkvFaixa *saida, int max) {
  long o = 0;
  int achou = 0;
  while (o < n && achou < max) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) break;
    if (id == ID_TRACKENTRY) {
      MkvFaixa f;
      long q = 0;
      memset(&f, 0, sizeof f);
      while (q < tam) {
        int vi = 0, vt = 0;
        unsigned long fid = lerId(p + o + q, tam - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = lerTam(p + o + q + vi, tam - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > tam) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_TRACKNUMBER) f.numero = (int)lerUint(v, ftam);
          else if (fid == ID_TRACKTYPE) f.tipo = (int)lerUint(v, ftam);
          else if (fid == ID_LANGUAGE || fid == ID_LANG_BCP47) {
            // BCP47 beats ISO 639-2 when both exist: "pt-BR" says
            // more than "por", and it is what the owner wants to see in the list.
            if (fid == ID_LANG_BCP47 || !f.idioma[0])
              lerTexto(v, ftam, f.idioma, sizeof f.idioma);
          }
          else if (fid == ID_NAME)    lerTexto(v, ftam, f.nome,  sizeof f.nome);
          else if (fid == ID_CODECID) lerTexto(v, ftam, f.codec, sizeof f.codec); }
        q += ftam;
      }
      if (f.numero > 0) saida[achou++] = f;
    }
    o += tam;
  }
  return achou;
}

// --- capitulos ---------------------------------------------------------------
#define ID_CHAPTERS    0x1043A770UL
#define ID_EDITION     0x45B9UL
#define ID_CHAPATOM    0xB6UL
#define ID_CHAPSTART   0x91UL
#define ID_CHAPDISPLAY 0x80UL
#define ID_CHAPSTRING  0x85UL

// ChapterTimeStart is in ABSOLUTE NANOSECONDS, and not in units of
// TimecodeScale — it is the format's exception, and swapping the two would give a number a thousand
// times wrong without looking wrong (a 105 min movie would become 105 ms).
static int lerCapitulos(const unsigned char *p, long n, MkvCap *saida, int max) {
  long o = 0;
  int achou = 0;
  while (o < n && achou < max) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) break;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam < 0) break;
    o += ui + ut;
    if (o + tam > n) break;
    if (id == ID_EDITION) {
      // An edition contains the atoms; descend without skipping.
      achou += lerCapitulos(p + o, tam, saida + achou, max - achou);
    } else if (id == ID_CHAPATOM) {
      MkvCap c;
      long q = 0;
      int temInicio = 0;
      memset(&c, 0, sizeof c);
      while (q < tam) {
        int vi = 0, vt = 0;
        unsigned long fid = lerId(p + o + q, tam - q, &vi);
        long ftam;
        if (!fid) break;
        ftam = lerTam(p + o + q + vi, tam - q - vi, &vt);
        if (ftam < 0) break;
        q += vi + vt;
        if (q + ftam > tam) break;
        { const unsigned char *v = p + o + q;
          if (fid == ID_CHAPSTART) {
            c.inicio = (double)lerUint(v, ftam) / 1000000000.0;
            temInicio = 1;
          } else if (fid == ID_CHAPDISPLAY) {
            // The name lives one level below, in ChapString.
            long r = 0;
            while (r < ftam) {
              int di = 0, dt = 0;
              unsigned long did = lerId(v + r, ftam - r, &di);
              long dtam;
              if (!did) break;
              dtam = lerTam(v + r + di, ftam - r - di, &dt);
              if (dtam < 0) break;
              r += di + dt;
              if (r + dtam > ftam) break;
              if (did == ID_CHAPSTRING) lerTexto(v + r, dtam, c.nome, sizeof c.nome);
              r += dtam;
            }
          } }
        q += ftam;
      }
      if (temInicio) saida[achou++] = c;
    }
    o += tam;
  }
  return achou;
}

// Walks the tree until it finds Tracks. Enters Segment (which is a giant container)
// and SKIPS the rest — without the skip the search would sweep byte by byte and match
// any coincidence inside the video data.
// 1 when the last acharTracks found Tracks CUT OFF by the end of the chunk (incomplete
// list). Only mkv_faixas_do_trecho looks at it: there the chunk is the prefetch one, and an
// incomplete list sends the probe to the network as before.
static int tracksCortado;

static int acharTracks(const unsigned char *p, long n, MkvFaixa *saida, int max,
                       MkvCap *caps, int maxCaps, int *nCaps) {
  long o = 0;
  int nFaixas = 0;
  if (nCaps) *nCaps = 0;
  tracksCortado = 0;
  while (o < n) {
    int ui = 0, ut = 0;
    unsigned long id = lerId(p + o, n - o, &ui);
    long tam;
    if (!id) return 0;
    tam = lerTam(p + o + ui, n - o - ui, &ut);
    if (tam == -1) return 0;
    o += ui + ut;
    if (id == ID_SEGMENT || tam == -2) {
      // Segment: descend into it. Unknown size likewise — there is nowhere
      // to skip to.
      if (id == ID_SEGMENT) continue;
      return 0;
    }
    if (id == ID_TRACKS) {
      long disp = n - o;
      long t = tam > disp ? disp : tam;   // header larger than the downloaded chunk
      nFaixas = lerTracks(p + o, t, saida, max);
      // Tracks cut off by the chunk: the list comes out INCOMPLETE and the match by
      // ordinal (mkv_casar_legendas) will give "none" — saying so in the log is what
      // separates "weird file" from "short chunk" in #92.
      if (tam > disp) {
        tracksCortado = 1;
        printf("[mkv] Tracks tem %ld bytes e o trecho baixado acaba em %ld: %d faixa(s) lidas, lista pode estar incompleta\n",
               tam, disp, nFaixas);
        fflush(stdout);
      }
      // Does NOT return here: Chapters come AFTER Tracks in the file, and leaving on the
      // first find was what left the chapters behind.
      if (!caps || tam > disp) return nFaixas;
      o += tam;
      continue;
    }
    if (id == ID_CHAPTERS && caps && maxCaps > 0) {
      long disp = n - o;
      long t = tam > disp ? disp : tam;
      if (nCaps) *nCaps = lerCapitulos(p + o, t, caps, maxCaps);
      return nFaixas;
    }
    if (o + tam > n) return nFaixas;  // element goes past what we downloaded
    o += tam;
  }
  return nFaixas;
}

// The credits chapter: first by NAME, then by position.
//
// By name it covers releases that label it ("End Credits", "Creditos",
// "Outro"). Without a useful name, the LAST chapter counts — but only when it starts
// in the last quarter of the file: on a disc with a chapter every 5 minutes the last one
// is any random scene, and treating it as credits would put the panel in the middle of the
// third act.
//
// THE LAST NAME THAT MATCHES, and not the first (#115). A remux with "Opening Credits"
// at 90 s and "End Credits" at the end is common, and the first match put the
// related panel at the start of the movie. Scans from back to front.
double mkv_creditos_nomeados(const MkvCap *caps, int n) {
  static const char *NOMES[] = { "credit", "crédit", "credito", "crédito",
                                 "end title", "outro", "encerrament" };
  int i, k;
  for (i = n - 1; i >= 0; i--) {
    char m[64];
    size_t j;
    snprintf(m, sizeof m, "%s", caps[i].nome);
    // Lowercase byte by byte. Works for the ASCII of the labels that matter; the
    // accent of "créditos" is compared as it is, and that is why the list has
    // both forms.
    for (j = 0; m[j]; j++)
      if (m[j] >= 'A' && m[j] <= 'Z') m[j] = (char)(m[j] - 'A' + 'a');
    for (k = 0; k < (int)(sizeof NOMES / sizeof NOMES[0]); k++)
      if (strstr(m, NOMES[k])) return caps[i].inicio;
  }
  return 0.0;
}


int mkv_faixas_e_caps(const char *url, MkvFaixa *saida, int max,
                      MkvCap *caps, int maxCaps, int *nCaps) {
  char *buf;
  long n = 0;
  int achou;
  if (!url || !url[0] || !saida || max < 1) return 0;
  buf = rede_baixar_trecho(url, 20, 0, MKV_TRECHO - 1, &n);
  if (!buf) return 0;
  // EBML signature. Without it it is not Matroska (could be MP4, or an HTML error
  // the server returned with 200), and proceeding would be interpreting garbage.
  if (n < 64 || (unsigned char)buf[0] != 0x1A || (unsigned char)buf[1] != 0x45 ||
      (unsigned char)buf[2] != 0xDF || (unsigned char)buf[3] != 0xA3) {
    free(buf);
    return 0;
  }
  achou = acharTracks((const unsigned char *)buf, n, saida, max,
                      caps, maxCaps, nCaps);
  free(buf);
  printf("[mkv] %d faixas e %d capitulos lidos do cabecalho (%ld bytes)\n",
         achou, (nCaps && caps) ? *nCaps : 0, n);
  fflush(stdout);
  return achou;
}

int mkv_faixas_do_trecho(const unsigned char *buf, long n, MkvFaixa *saida, int max,
                         MkvCap *caps, int maxCaps, int *nCaps) {
  int achou;
  if (nCaps) *nCaps = 0;
  if (!buf || n < 64 || !saida || max < 1 || buf[0] != 0x1A || buf[1] != 0x45 ||
      buf[2] != 0xDF || buf[3] != 0xA3) return 0;
  achou = acharTracks(buf, n, saida, max, caps, maxCaps, nCaps);
  if (tracksCortado) return 0;
  return achou;
}

int mkv_faixas(const char *url, MkvFaixa *saida, int max) {
  return mkv_faixas_e_caps(url, saida, max, NULL, 0, NULL);
}

int mkv_legenda_imagem(const MkvFaixa *f) {
  return f && (!strncmp(f->codec, "S_HDMV", 6) || !strncmp(f->codec, "S_VOBSUB", 8) ||
               !strncmp(f->codec, "S_DVBSUB", 8));
}

// See the note in mkv.h. Pure: no network, no state — and it is what the test
// tests/mkv_legendas.sh exercises with an MKV of several ASS tracks.
int mkv_casar_legendas(const MkvFaixa *fx, int n, const int *tvNum, int nTv,
                       int *idxFx) {
  int leg[MKV_MAX_FAIXAS], nLeg = 0, i, j, ok;
  const int TIPO_LEG = 17;
  if (!fx || !tvNum || !idxFx || nTv < 1) return MKV_CASA_NADA;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  for (j = 0; j < n && nLeg < MKV_MAX_FAIXAS; j++)
    if (fx[j].tipo == TIPO_LEG) leg[nLeg++] = j;
  if (!nLeg) return MKV_CASA_NADA;

  // ORDINAL: the count must match. If the TV hid a track (a codec that
  // it does not read), its ordinal no longer points to the same TrackEntry, and matching
  // this way would silently swap languages.
  // Each ordinal only once: repeated, some TV track is not who it says it is.
  ok = nTv == nLeg;
  { unsigned char visto[MKV_MAX_FAIXAS] = {0};
    for (i = 0; ok && i < nTv; i++) {
      if (tvNum[i] < 0 || tvNum[i] >= nLeg || visto[tvNum[i]]) ok = 0;
      else visto[tvNum[i]] = 1;
    } }
  if (ok) {
    for (i = 0; i < nTv; i++) idxFx[i] = leg[tvNum[i]];
    return MKV_CASA_ORDINAL;
  }

  // The TV may hide the IMAGE subtitles (see MKV_CASA_SEM_IMAGEM in mkv.h).
  // Ported from Nuvio Native Legacy (src/mkv.c).
  { int txt[MKV_MAX_FAIXAS], nTxt = 0;
    for (j = 0; j < nLeg; j++) if (!mkv_legenda_imagem(&fx[leg[j]])) txt[nTxt++] = leg[j];
    if (nTxt != nLeg && nTxt == nTv) {
      unsigned char visto[MKV_MAX_FAIXAS] = {0};
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nLeg || visto[tvNum[i]] || mkv_legenda_imagem(&fx[leg[tvNum[i]]])) ok = 0;
        else visto[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = leg[tvNum[i]];
        return MKV_CASA_SEM_IMAGEM;
      }
      memset(visto, 0, sizeof visto);
      ok = 1;
      for (i = 0; ok && i < nTv; i++) {
        if (tvNum[i] < 0 || tvNum[i] >= nTxt || visto[tvNum[i]]) ok = 0;
        else visto[tvNum[i]] = 1;
      }
      if (ok) {
        for (i = 0; i < nTv; i++) idxFx[i] = txt[tvNum[i]];
        return MKV_CASA_SEM_IMAGEM;
      }
    } }

  ok = 1;
  for (i = 0; ok && i < nTv; i++) {
    int achou = -1;
    for (j = 0; j < nLeg; j++) if (fx[leg[j]].numero == tvNum[i]) { achou = leg[j]; break; }
    if (achou < 0) ok = 0; else idxFx[i] = achou;
  }
  if (ok) return MKV_CASA_NUMERO;
  for (i = 0; i < nTv; i++) idxFx[i] = -1;
  return MKV_CASA_NADA;
}
