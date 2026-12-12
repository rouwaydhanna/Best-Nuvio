// THE REMEMBERED SOURCE: signature, matching across episodes, disk and profile.
//
//   bash tests/source_pref.sh
//
// Covers issues #56 (the next episode must stay on the same source) and
// #57 (Resume must not open the sources sheet when there is already a choice), and the
// layer that came after them: the `behaviorHints.bingeGroup` that the addon
// declares, the order between it and the audio signature, and expiry.
//
// It includes the .c on purpose, like tests/update.c and tests/recommend.c:
// normalize(), tokenEm() and the table are static, and the test also needs to
// force a COLD START (`carregado = 0`), which is the only honest way to
// prove the choice comes back from disk and not from memory. The .sh compiles everything
// EXCEPT src/source_pref.c.
//
// WHERE IT WRITES: exclusively to NUVIO_DADOS, and it CHECKS this before
// any write. Without that check the test writes fontepref-p1.txt inside the
// ~/.nuvio of whoever runs it. That has already happened in this repository.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "../src/source_pref.c"

#include "data.h"

static int failures;
#define CHECK(cond, ...) do { \
    if (cond) { printf("ok    "); } else { printf("FALHA "); failures++; } \
    printf(__VA_ARGS__); printf("\n"); } while (0)

// --- fake sources ------------------------------------------------------------
//
// The texts imitate what the addons really send: Torrentio puts the flags
// in the `title` (which becomes `descricao`) along with the file name;
// AIOStreams writes "Dual Audio" in full. THE FILE NAME CHANGES FROM
// EPISODE TO EPISODE — and that is the whole point of the test.
static void source2(Stream *s, const char *provider, const char *label2,
                  const char *description, const char *url, int height_px,
                  int mp4, int dv) {
  memset(s, 0, sizeof *s);
  snprintf(s->provider, sizeof s->provider, "%s", provider);
  snprintf(s->label2, sizeof s->label2, "%s", label2);
  snprintf(s->description, sizeof s->description, "%s", description);
  snprintf(s->url, sizeof s->url, "%s", url);
  s->height_px = height_px;
  s->mp4 = mp4;
  s->dolbyVision = dv;
}

// The same thing, plus the field the addon declares. Kept separate from `fonte` on
// purpose: the lists in sections 1 to 7 have NO bingeGroup at all, and that is how
// we prove that everything that existed before keeps working without the field.
static void sourceBinge(Stream *s, const char *provider, const char *label2,
                       const char *description, const char *url, int height_px,
                       const char *binge) {
  source2(s, provider, label2, description, url, height_px, 0, 0);
  snprintf(s->bingeGroup, sizeof s->bingeGroup, "%s", binge);
}

// AN ADDON'S RESPONSE, with behaviorHints.
//
// WHERE THIS FORMAT COMES FROM: there is, on this machine, no addon response
// recorded with a bingeGroup in it — not in the repository, not in the .wgt/.ipk, nor
// in NuvioWeb-0.3.38-beta (the only bingeGroup there is in JS code and in a
// test mock, scripts/test-plugin-system.mjs). The format here is DEDUCED from the
// web app's reader (streamAutoPlaySelector.js:94, which reads
// stream.behaviorHints.bingeGroup) and from the Stremio convention. What the test
// proves is the READER, not the format.
static const char *JSON_BINGE =
  "{\"streams\":["
    /* 0: the normal case. filename and proxyHeaders coexist with bingeGroup. */
    "{\"name\":\"Torrentio\\n1080p\","
     "\"title\":\"Serie.S01E01.1080p.DUBLADO.mkv\","
     "\"url\":\"https://exemplo.invalido/dub/1.mkv\","
     "\"behaviorHints\":{\"filename\":\"Serie.S01E01.1080p.DUBLADO.mkv\","
       "\"bingeGroup\":\"torrentio|1080p|dublado\","
       "\"proxyHeaders\":{\"request\":{\"Referer\":\"https://exemplo.invalido\"}}}},"
    /* 1: NO behaviorHints at all. The bingeGroup of 2 comes right after in the
       text — and it is what the `bh < fim` guard prevents from being inherited. */
    "{\"name\":\"Torrentio\\n4k\",\"title\":\"Serie.S01E01.2160p.WEB-DL.mp4\","
     "\"url\":\"https://exemplo.invalido/4k/1.mp4\"},"
    /* 2: only the bingeGroup inside behaviorHints. */
    "{\"name\":\"AIOStreams\\n1080p\",\"title\":\"Dual Audio\","
     "\"url\":\"https://exemplo.invalido/dual/1.mkv\","
     "\"behaviorHints\":{\"bingeGroup\":\"aiostreams|realdebrid|1080p\"}},"
    /* 3: NULL bingeGroup. pluginManager.js:341 emits exactly this, so
       it is not an invented case: it must become an empty field, not the word "null". */
    "{\"name\":\"Comet\",\"title\":\"Serie.S01E01.720p.mkv\","
     "\"url\":\"https://exemplo.invalido/sd/1.mkv\","
     "\"behaviorHints\":{\"bingeGroup\":null}},"
    /* 4: SYNTHETIC, and admitted as such — no real addon writes a
       header called bingeGroup. It is here because it is the only way to prove
       that the read is DEPTH 1 inside behaviorHints: a loose search
       would return "NAO-E-ESTE". */
    "{\"name\":\"MediaFusion\",\"title\":\"Serie.S01E01.1080p.mkv\","
     "\"url\":\"https://exemplo.invalido/mf/1.mkv\","
     "\"behaviorHints\":{\"proxyHeaders\":{\"request\":{\"bingeGroup\":\"NAO-E-ESTE\"}},"
       "\"bingeGroup\":\"mediafusion|pt|1080p\"}}"
  "]}";

// The list for one episode. `ep` goes into the file name and the url, which is
// exactly what changes between one episode and the next.
//
//   0  Torrentio 4K DV MP4, no language mark   <- the one the scoring picks
//   1  Torrentio 1080p subtitled (EN)
//   2  AIOStreams 1080p Dual Audio
//   3  Torrentio 1080p DUBBED, Brazil flag  <- the one the person picks
//   4  Other Addon 720p
static int listOfEpisode(Stream *v, int ep, int withDubbed) {
  char d[300], u[200];
  int n = 0;
  snprintf(d, sizeof d, "Serie.S01E%02d.2160p.WEB-DL.DV.HDR.mp4\n1 GB", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/4k/%d.mp4", ep);
  source2(&v[n++], "Torrentio", "Torrentio\n4k", d, u, 2160, 1, 1);

  snprintf(d, sizeof d, "Serie.S01E%02d.1080p.WEB.x264\nEnglish", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/en/%d.mkv", ep);
  source2(&v[n++], "Torrentio", "Torrentio\n1080p", d, u, 1080, 0, 0);

  snprintf(d, sizeof d, "Serie.S01E%02d.1080p.DUAL.mkv\nDual Audio", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/dual/%d.mkv", ep);
  source2(&v[n++], "AIOStreams", "AIOStreams\n1080p", d, u, 1080, 0, 0);

  if (withDubbed) {
    snprintf(d, sizeof d, "Serie.S01E%02d.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado", ep);
    snprintf(u, sizeof u, "https://exemplo.invalido/dub/%d.mkv", ep);
    source2(&v[n++], "Torrentio", "Torrentio\n1080p", d, u, 1080, 0, 0);
  }

  snprintf(d, sizeof d, "Serie.S01E%02d.720p.mkv", ep);
  snprintf(u, sizeof u, "https://exemplo.invalido/sd/%d.mkv", ep);
  source2(&v[n++], "Outro Addon", "Outro Addon 720p", d, u, 720, 0, 0);
  return n;
}

// Cold start: it is what happens when the TV is turned off. The in-memory table
// is gone and the next query has to go to disk.
static void restart(void) { nTab = 0; loaded = 0; }

static int fileExists(const char *dir, const char *name_str) {
  char c[700];
  FILE *f;
  snprintf(c, sizeof c, "%s/%s", dir, name_str);
  f = fopen(c, "rb");
  if (f) fclose(f);
  return f != NULL;
}

int main(void) {
  const char *dir = getenv("NUVIO_DADOS");
  Stream v[6];
  int n, k, auto1;
  char t[SOURCE_PREF_TRACK];

  // THE LOCK, before anything else. See the header.
  if (!dir || !dir[0]) {
    printf("fontepref: NUVIO_DADOS nao esta no ambiente; recusando rodar\n");
    return 2;
  }
  data_start(dir);
  if (strcmp(data_dir(), dir)) {
    printf("fontepref: dados_dir() e \"%s\" e NUVIO_DADOS e \"%s\"; recusando rodar\n",
           data_dir(), dir);
    return 2;
  }
  printf("fontepref: escrevendo em %s\n", data_dir());

  // ------------------------------------------ 0. the field the addon declares
  // THE READER, before anything else: without it there is no layer 1 at all. See the note on
  // JSON_BINGE about where the format came from.
  { Stream *w = NULL;
    int nb = stream_extract(JSON_BINGE, "Fixture", &w);
    CHECK(nb == 5, "as cinco fontes do fixture entraram (%d)", nb);
    if (nb == 5) {
      CHECK(!strcmp(w[0].bingeGroup, "torrentio|1080p|dublado"),
              "bingeGroup lido de dentro de behaviorHints: \"%s\"", w[0].bingeGroup);
      // THE `bh < fim` GUARD. Without it, strstr finds the NEXT source's
      // behaviorHints and this source comes out with another one's bingeGroup — silently.
      CHECK(!w[1].bingeGroup[0],
              "fonte sem behaviorHints NAO herda o da seguinte: \"%s\"", w[1].bingeGroup);
      CHECK(!strcmp(w[2].bingeGroup, "aiostreams|realdebrid|1080p"),
              "behaviorHints so com bingeGroup tambem le: \"%s\"", w[2].bingeGroup);
      CHECK(!w[3].bingeGroup[0],
              "\"bingeGroup\":null vira campo vazio, nao a palavra null: \"%s\"",
              w[3].bingeGroup);
      CHECK(!strcmp(w[4].bingeGroup, "mediafusion|pt|1080p"),
              "a leitura e de profundidade 1: proxyHeaders nao vence: \"%s\"",
              w[4].bingeGroup);
      // What was already read is still read: the new field must not have shifted
      // anything stream_parse.c already extracted from the same object.
      CHECK(!strcmp(w[0].file, "Serie.S01E01.1080p.DUBLADO.mkv"),
              "behaviorHints.filename continua lido: \"%s\"", w[0].file);
      CHECK(w[1].height_px == 2160, "a altura continua saindo do texto (%d)", w[1].height_px);
    }
    free(w); }

  // ---------------------------------------------------------------- assinatura
  source2(&v[0], "Torrentio", "Torrentio\n1080p",
        "Serie.S01E03.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
        "https://x.invalido/a", 1080, 0, 0);
  source_pref_track(&v[0], t, sizeof t);
  CHECK(!strcmp(t, "BR+DUB"), "bandeira e palavra viram uma assinatura so: \"%s\"", t);

  // SAME SOURCE, OTHER ORDER AND WITH ACCENT: the signature must not change. Without
  // the sorting and without normalize(), the same group writing "Dublado 🇧🇷" in the
  // next episode would generate another key and the match would die silently.
  source2(&v[1], "Torrentio", "Torrentio\n1080p",
        "Serie.S01E04.1080p.DUBLADO.mkv\nDUBLAGEM \xf0\x9f\x87\xa7\xf0\x9f\x87\xb7",
        "https://x.invalido/b", 1080, 0, 0);
  source_pref_track(&v[1], t, sizeof t);
  CHECK(!strcmp(t, "BR+DUB"), "ordem invertida da a MESMA assinatura: \"%s\"", t);

  source2(&v[2], "AIOStreams", "AIOStreams\n1080p", "Dual \xc3\x81udio - Portugu\xc3\xaas",
        "https://x.invalido/c", 1080, 0, 0);
  source_pref_track(&v[2], t, sizeof t);
  CHECK(!strcmp(t, "DUAL+POR"), "acento nao muda a assinatura: \"%s\"", t);

  source2(&v[3], "Torrentio", "Torrentio\n4k", "Serie.S01E03.2160p.WEB-DL.mp4",
        "https://x.invalido/d", 2160, 1, 0);
  source_pref_track(&v[3], t, sizeof t);
  CHECK(!t[0], "fonte sem marca de idioma tem assinatura vazia: \"%s\"", t);

  // "Dubai" is not dubbing and "Legacy" is not subtitles: the token boundary is
  // what separates the two, and it has already cost dearly in stream_parse.c.
  source2(&v[4], "Torrentio", "Dubai.Legacy.2024.1080p", "Dubai Legacy",
        "https://x.invalido/e", 1080, 0, 0);
  source_pref_track(&v[4], t, sizeof t);
  CHECK(!t[0], "\"Dubai\"/\"Legacy\" nao viram DUB/LEG: \"%s\"", t);

  // ------------------------------------------------- 1. nada lembrado = de hoje
  source_pref_set_profile(1);
  source_pref_start();
  n = listOfEpisode(v, 1, 1);
  stream_set_list(v, n);
  auto1 = stream_auto();
  CHECK(auto1 == 0, "sem preferencia, o automatico segue a pontuacao (4K DV MP4): %d", auto1);
  CHECK(source_pref_choose("tt1000001:1:1") == -1,
          "sem preferencia, fontepref_escolher devolve -1");
  CHECK(!source_pref_has("tt1000001"), "sem preferencia, fontepref_tem e 0");

  // ------------------------------------------- 2. the remembered one is preferred afterwards
  // The person opens the sheet and picks the DUBBED one (index 3), which the scoring
  // would never pick.
  CHECK(source_pref_store("tt1000001:1:1", stream_item(3)) == 1,
          "a escolha manual e guardada");
  CHECK(source_pref_has("tt1000001:1:9"),
          "a preferencia e do TITULO: qualquer episodio dele a encontra");

  // EPISODIO SEGUINTE: outra lista, outras urls, outros nomes de arquivo.
  n = listOfEpisode(v, 2, 1);
  stream_set_list(v, n);
  k = source_pref_choose("tt1000001:1:2");
  CHECK(k == 3, "no episodio seguinte a lembrada e reencontrada (%d)", k);
  CHECK(k != stream_auto(),
          "e ela NAO e a que a pontuacao escolheria (%d)", stream_auto());
  CHECK(strstr(stream_item(k)->url, "/dub/") != NULL,
          "e a fonte reencontrada e mesmo a dublada: %s", stream_item(k)->url);

  // SAME PROVIDER, OTHER AUDIO, DOES NOT QUALIFY. Source 1 is also "Torrentio
  // 1080p"; matching by provider alone would return the subtitled one — which is the
  // complaint in issue #56, not its solution.
  CHECK(k != 1, "casar por provedor sozinho nao pode devolver a legendada");

  // ---------------------------- 2b. SAME MARK PLUS ONE MORE: still the same
  // The next episode comes as "BR DUB 5.1 Dual" on the same addon: today's track
  // ("BR+DUAL+DUB") CONTAINS the remembered one ("BR+DUB"). Matching here is what keeps
  // the sheet from reopening on Resume with "choose the source" on (rawldon, #72).
  n = listOfEpisode(v, 2, 1);
  snprintf(v[3].description, sizeof v[3].description,
           "Serie.S01E02.1080p.DUBLADO.DUAL.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado Dual Audio");
  stream_set_list(v, n);
  k = source_pref_choose("tt1000001:1:2");
  CHECK(k == 3, "trilha de hoje que contem a lembrada casa (%d)", k);
  // AND WITH ONE MARK FEWER, NO: "Dual Audio" alone does not promise the DUB.
  n = listOfEpisode(v, 2, 1);
  snprintf(v[3].description, sizeof v[3].description, "Serie.S01E02.1080p.DUAL.mkv\nDual Audio");
  stream_set_list(v, n);
  k = source_pref_choose("tt1000001:1:2");
  CHECK(k == -1, "trilha de hoje sem a marca lembrada nao casa (%d)", k);

  // ------------------------------------------ 3. a lembrada sumiu: cai calado
  n = listOfEpisode(v, 3, 0);
  stream_set_list(v, n);
  CHECK(source_pref_choose("tt1000001:1:3") == -1,
          "fonte lembrada que nao existe mais devolve -1");
  CHECK(stream_auto() == 0,
          "e o automatico continua respondendo (%d)", stream_auto());
  CHECK(source_pref_has("tt1000001"),
          "a preferencia NAO e apagada so porque faltou hoje");

  // ---------------------------------------------- 4. sobrevive ao arranque
  CHECK(fileExists(dir, "fontepref-p1.txt"),
          "o arquivo do perfil 1 esta em NUVIO_DADOS");
  restart();
  n = listOfEpisode(v, 4, 1);
  stream_set_list(v, n);
  k = source_pref_choose("tt1000001:1:4");
  CHECK(k == 3, "depois de reiniciar, a escolha volta do disco (%d)", k);
  { const SourcePref *f = source_pref_of_title("tt1000001");
    CHECK(f && !strcmp(f->provider, "Torrentio"), "provedor lido do disco");
    CHECK(f && !strcmp(f->track, "BR+DUB"), "trilha lida do disco: \"%s\"",
            f ? f->track : "(nulo)");
    // Torrentio's label carries a real \n. If it were written raw, the
    // file's line would become two and the next read would lose the table.
    CHECK(f && !strchr(f->label2, '\n'), "o rotulo gravado nao tem quebra de linha"); }

  // -------------------------------------------- 5. outro perfil nao herda
  source_pref_set_profile(2);
  CHECK(!source_pref_has("tt1000001"), "o perfil 2 nao herda a escolha do perfil 1");
  CHECK(source_pref_choose("tt1000001:1:4") == -1,
          "e por isso o perfil 2 segue o automatico");
  // Profile 2 picks ANOTHER source on the SAME title.
  CHECK(source_pref_store("tt1000001", stream_item(2)) == 1,
          "o perfil 2 guarda a escolha dele");
  k = source_pref_choose("tt1000001");
  CHECK(k == 2, "e reencontra a dele, nao a do perfil 1 (%d)", k);
  CHECK(fileExists(dir, "fontepref-p2.txt"), "o perfil 2 tem arquivo proprio");

  source_pref_set_profile(1);
  k = source_pref_choose("tt1000001");
  CHECK(k == 3, "de volta ao perfil 1, a escolha dele esta intacta (%d)", k);

  // ------------------------------------------------- 6. the preferred index
  // stream_prefer stores an index INTO THE CURRENT LIST. A new list must
  // reset it: the same index would point to another source in the next episode.
  stream_prefer(k);
  CHECK(stream_preferred() == k, "stream_preferir guarda o indice");
  n = listOfEpisode(v, 5, 1);
  stream_set_list(v, n);
  CHECK(stream_preferred() == -1, "lista nova zera o indice preferido");
  stream_prefer(99);
  CHECK(stream_preferred() == -1, "indice fora da lista e recusado");

  // ------------------------------- 7. equal bingeGroup beats the heuristic
  // LAYER 1. The person picks a source that declares bingeGroup; in the next
  // episode the SAME source arrives with another provider in the addon registry and
  // WITH NO language mark at all in the text — the audio heuristic would have
  // no way to find it again. The bingeGroup does.
  source_pref_set_profile(3);
  source2(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E01.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/1.mp4", 2160, 1, 1);
  sourceBinge(&v[1], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E01.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/1.mkv", 1080, "torrentio|1080p|leg");
  sourceBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E01.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
             "https://exemplo.invalido/dub/1.mkv", 1080, "torrentio|1080p|dub");
  stream_set_list(v, 3);
  CHECK(stream_auto() == 0, "a pontuacao ainda escolheria a 4K (%d)",
          stream_auto());
  CHECK(source_pref_store("tt1000003:2:1", stream_item(2)) == 1,
          "a escolha com bingeGroup e guardada");
  { const SourcePref *f = source_pref_of_title("tt1000003");
    CHECK(f && !strcmp(f->bingeGroup, "torrentio|1080p|dub"),
            "e o bingeGroup foi junto: \"%s\"", f ? f->bingeGroup : "(nulo)"); }

  // NEXT EPISODE. The remembered source now comes from ANOTHER provider and with
  // no language word at all: only the bingeGroup identifies it.
  source2(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E02.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/2.mp4", 2160, 1, 1);
  sourceBinge(&v[1], "Outro Addon", "Outro Addon 1080p", "Serie.S02E02.1080p.mkv",
             "https://exemplo.invalido/binge/2.mkv", 1080, "torrentio|1080p|dub");
  sourceBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E02.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/2.mkv", 1080, "torrentio|1080p|leg");
  stream_set_list(v, 3);
  { const SourcePref *f = source_pref_of_title("tt1000003");
    CHECK(f && byTrack(f) == -1,
            "a heuristica de audio SOZINHA nao acharia nada hoje (%d)",
            f ? byTrack(f) : -2); }
  k = source_pref_choose("tt1000003:2:2");
  CHECK(k == 1, "o bingeGroup reencontra a fonte mesmo assim (%d)", k);
  CHECK(k >= 0 && strstr(stream_item(k)->url, "/binge/") != NULL,
          "e e mesmo a fonte declarada pelo addon: %s",
          k >= 0 ? stream_item(k)->url : "(nenhuma)");
  CHECK(k != stream_auto(), "e nao e a que a pontuacao escolheria (%d)",
          stream_auto());

  // THE NEW FIELD MUST SURVIVE THE DISK. It went at the END of the line, and
  // an extra column is only worth it if it comes back whole after the TV is turned off.
  restart();
  { const SourcePref *f = source_pref_of_title("tt1000003");
    CHECK(f && !strcmp(f->bingeGroup, "torrentio|1080p|dub"),
            "o bingeGroup volta do disco: \"%s\"", f ? f->bingeGroup : "(nulo)");
    CHECK(f && !strcmp(f->track, "BR+DUB"),
            "e a trilha ao lado dele nao se deslocou: \"%s\"", f ? f->track : "(nulo)");
    CHECK(f && !strchr(f->label2, '\t'),
            "e o rotulo, agora separado por TAB, continua inteiro: \"%s\"",
            f ? f->label2 : "(nulo)"); }
  k = source_pref_choose("tt1000003:2:2");
  CHECK(k == 1, "e depois do arranque frio o bingeGroup ainda casa (%d)", k);

  // 1.0.55 FILE, with SIX fields and without the new column. It must be
  // read in full: if the bingeGroup had gone BEFORE the label, this line's label
  // would land inside the bingeGroup and match nothing.
  { char c[700];
    FILE *g;
    snprintf(c, sizeof c, "%s/fontepref-p5.txt", dir);
    g = fopen(c, "wb");
    if (g) {
      fprintf(g, "# nuvio fontes v1\n");
      fprintf(g, "tt1000005\t%lld\t1080\tBR+DUB\tTorrentio\tTorrentio 1080p\n",
              (long long)time(NULL));
      fclose(g);
    }
    CHECK(g != NULL, "o arquivo de seis campos da 1.0.55 foi escrito");
    source_pref_set_profile(5);
    { const SourcePref *f = source_pref_of_title("tt1000005");
      CHECK(f && !strcmp(f->provider, "Torrentio"),
              "arquivo velho: provedor lido \"%s\"", f ? f->provider : "(nulo)");
      CHECK(f && !strcmp(f->track, "BR+DUB"),
              "arquivo velho: trilha lida \"%s\"", f ? f->track : "(nulo)");
      CHECK(f && !strcmp(f->label2, "Torrentio 1080p"),
              "arquivo velho: o ROTULO nao caiu na coluna nova \"%s\"",
              f ? f->label2 : "(nulo)");
      CHECK(f && !f->bingeGroup[0],
              "arquivo velho: bingeGroup vazio, que e a verdade \"%s\"",
              f ? f->bingeGroup : "(nulo)"); } }
  source_pref_set_profile(3);

  // ------------------------- 8. bingeGroup that changed falls back to the heuristic
  // The addon changed the grouping label (new version, another debrid
  // service) without changing the source. Layer 1 misses the target and layer 2 — the
  // 1.0.55 audio signature — has to catch it.
  source2(&v[0], "Torrentio", "Torrentio\n4k", "Serie.S02E03.2160p.WEB-DL.DV.mp4",
        "https://exemplo.invalido/4k/3.mp4", 2160, 1, 1);
  sourceBinge(&v[1], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E03.1080p.DUBLADO.mkv\n\xf0\x9f\x87\xa7\xf0\x9f\x87\xb7 Dublado",
             "https://exemplo.invalido/dub/3.mkv", 1080, "torrentio|1080p|dub|v2");
  sourceBinge(&v[2], "Torrentio", "Torrentio\n1080p",
             "Serie.S02E03.1080p.LEGENDADO.mkv\nEnglish",
             "https://exemplo.invalido/en/3.mkv", 1080, "torrentio|1080p|leg");
  stream_set_list(v, 3);
  { const SourcePref *f = source_pref_of_title("tt1000003");
    CHECK(f && byBinge(f) == -1,
            "nenhum bingeGroup de hoje casa com o guardado (%d)",
            f ? byBinge(f) : -2); }
  k = source_pref_choose("tt1000003:2:3");
  CHECK(k == 1, "e a assinatura de audio reencontra a dublada mesmo assim (%d)", k);
  CHECK(k >= 0 && strstr(stream_item(k)->url, "/dub/") != NULL,
          "e e mesmo a dublada: %s", k >= 0 ? stream_item(k)->url : "(nenhuma)");

  // -------------------- 9. list without the field behaves as in 1.0.55
  // Stored preference of a source WITHOUT bingeGroup, list WITHOUT bingeGroup:
  // layer 1 must stay inert and the result must be exactly that of the
  // previous version.
  source_pref_set_profile(4);
  n = listOfEpisode(v, 8, 1);
  stream_set_list(v, n);
  CHECK(source_pref_store("tt1000004:1:8", stream_item(3)) == 1,
          "o perfil 4 guarda a dublada de uma lista sem bingeGroup");
  { const SourcePref *f = source_pref_of_title("tt1000004");
    CHECK(f && !f->bingeGroup[0],
            "e o bingeGroup guardado fica vazio: \"%s\"", f ? f->bingeGroup : "(nulo)"); }
  n = listOfEpisode(v, 9, 1);
  stream_set_list(v, n);
  { const SourcePref *f = source_pref_of_title("tt1000004");
    CHECK(f && byBinge(f) == -1, "a camada 1 fica inerte sem o campo (%d)",
            f ? byBinge(f) : -2); }
  k = source_pref_choose("tt1000004:1:9");
  CHECK(k == 3, "e o resultado e o mesmo da 1.0.55 (%d)", k);

  // ----------------------------------------- 10. expired preference
  // The deadline is in SOURCE_PREF_VALIDITY_S. Here the clock does not move: what is
  // moved is the line's stamp, which is the same effect seen from back to front.
  { int idx = find("tt1000004");
    long long now = (long long)time(NULL);
    CHECK(idx >= 0, "a linha do tt1000004 esta na tabela (%d)", idx);

    // AT THE LIMIT IT STILL HOLDS. `>` and not `>=` in won(): one day less than the
    // deadline must not expire.
    table[idx].whenS = now - SOURCE_PREF_VALIDITY_S;
    CHECK(source_pref_has("tt1000004"), "exatamente no prazo ainda vale");

    table[idx].whenS = now - SOURCE_PREF_VALIDITY_S - 24 * 3600;
    CHECK(source_pref_of_title("tt1000004") == NULL,
            "um dia depois do prazo a preferencia some");
    // ISSUE #57 FROM THE OTHER SIDE: it is source_pref_has that decides whether detail.c plays
    // directly or opens the sheet. Once expired, it must go back to asking.
    CHECK(!source_pref_has("tt1000004"), "e fontepref_tem volta a ser 0");
    CHECK(source_pref_choose("tt1000004:1:9") == -1,
            "vencida, fontepref_escolher devolve -1");
    CHECK(stream_auto() == 0, "e o automatico assume (%d)", stream_auto());

    // THE LINE WAS NOT ERASED. Reading does not write; it dies on the next choice
    // or as the oldest when the table fills up.
    CHECK(find("tt1000004") == idx, "mas a linha continua no arquivo (%d)",
            find("tt1000004"));

    // CLOCK GOING BACKWARDS. This TV boots before the network comes up, and then everything that
    // was written looks like it is in the future. That must NOT expire anything — and it is
    // the point where this file deliberately diverges from the web app.
    table[idx].whenS = now + 30LL * 24 * 3600;
    CHECK(source_pref_has("tt1000004"), "carimbo no futuro nao expira (relogio da TV)");

    // NO STAMP holds forever: a line from an old file, or from an atoll that
    // failed. Expiring for lack of a date would erase everyone's choice on the
    // first update.
    table[idx].whenS = 0;
    CHECK(source_pref_has("tt1000004"), "linha sem carimbo nao expira");

    // AND RE-CHOOSING RE-STAMPS. Without the won() exception in source_pref_store,
    // the same choice would be refused for being equal and the line would stay expired
    // forever.
    table[idx].whenS = now - SOURCE_PREF_VALIDITY_S - 24 * 3600;
    CHECK(source_pref_store("tt1000004:1:9", stream_item(3)) == 1,
            "escolher de novo a MESMA fonte recarimba a linha vencida");
    CHECK(source_pref_has("tt1000004"), "e ela volta a valer");
    k = source_pref_choose("tt1000004:1:9");
    CHECK(k == 3, "e volta a ser reencontrada (%d)", k); }

  source_pref_set_profile(1);

  // ------------------------------------------------------- 11. sair da conta
  source_pref_forget();
  CHECK(!fileExists(dir, "fontepref-p1.txt"), "sair da conta apaga o perfil 1");
  CHECK(!fileExists(dir, "fontepref-p2.txt"), "sair da conta apaga o perfil 2");
  CHECK(!fileExists(dir, "fontepref-p3.txt"), "e o perfil 3 tambem");
  CHECK(!fileExists(dir, "fontepref-p4.txt"), "e o perfil 4 tambem");
  CHECK(!fileExists(dir, "fontepref-p5.txt"), "e o arquivo velho do perfil 5");
  CHECK(!source_pref_has("tt1000001"), "e a tabela em memoria fica vazia");
  CHECK(source_pref_choose("tt1000001") == -1, "depois de sair, tudo volta ao automatico");

  printf(failures ? "fontepref: %d falha(s)\n" : "fontepref: tudo ok\n", failures);
  return failures ? 1 : 0;
}
