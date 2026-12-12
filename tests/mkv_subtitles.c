// #92: casamento legenda da TV <-> TrackEntry num MKV de varias legendas, e
// sonda de codecs e ordinais pela faixa certa. O MKV vem de tests/mkv_subtitles.sh:
//   TrackNumber 1 video, 2 audio, 3 ASS "Faixa A" (eng), 4 SRT "Faixa B" (por),
//   5 ASS "Faixa C" (spa).
// A LG lista essas legendas com trackNum 0, 1, 2 (MEDIDO na C9 num Erai-raws
// de 8 legendas: 0..7 contra TrackNumber 3..10).
#include "../src/mkv.h"
#include "../src/video.h"
#include "../src/net.h"
#include "../src/data.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
static void ok(int c, const char *o) {
  printf("  %-60s %s\n", o, c ? "ok" : "FALHOU");
  if (!c) failures++;
}
int main(int argc, char **argv) {
  MkvTrack fx[MKV_MAX_TRACKS];
  int n, idx[8], mode;
  if (argc < 2) { fprintf(stderr, "uso: %s url\n", argv[0]); return 2; }
  data_start(NULL);

  printf("[1] cabecalho do MKV de varias legendas\n");
  n = mkv_tracks(argv[1], fx, MKV_MAX_TRACKS);
  ok(n == 5, "5 TrackEntry (video, audio, 3 legendas)");
  ok(n == 5 && fx[2].number == 3 && fx[3].number == 4 && fx[4].number == 5,
     "legendas com TrackNumber 3, 4, 5");
  ok(n == 5 && !strcmp(fx[2].codec, "S_TEXT/ASS") && !strcmp(fx[3].codec, "S_TEXT/UTF8") &&
     !strcmp(fx[4].codec, "S_TEXT/ASS"), "codecs ASS, SRT, ASS");

  printf("\n[2] trackNum da LG (ordinal) -> TrackEntry\n");
  { int tv[3] = { 0, 1, 2 };
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_ORDINAL, "trackNum 0,1,2 casa por ORDINAL");
    ok(idx[0] == 2 && idx[1] == 3 && idx[2] == 4, "0->TrackNumber 3, 1->4, 2->5");
    ok(!strcmp(fx[idx[0]].codec, "S_TEXT/ASS") && !strcmp(fx[idx[1]].codec, "S_TEXT/UTF8"),
       "a PRIMEIRA legenda leva o selo ASS (era a que ficava sem, o English do #92)"); }
  { int tv[3] = { 2, 0, 1 };     // a TV lista fora de ordem: o ordinal vale, a posicao nao
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_ORDINAL && idx[0] == 4 && idx[1] == 2 && idx[2] == 3,
       "lista fora de ordem casa pelo valor, nao pela posicao"); }
  { int tv[3] = { 3, 4, 5 };     // leitura antiga, se alguma TV entregar TrackNumber
    mode = mkv_match_subtitles(fx, n, tv, 3, idx);
    ok(mode == MKV_MATCH_NUMBER && idx[0] == 2 && idx[2] == 4, "TrackNumber 3,4,5 ainda casa");
  }
  { int tv[2] = { 0, 1 };        // a TV escondeu uma faixa: ordinal nao e confiavel
    mode = mkv_match_subtitles(fx, n, tv, 2, idx);
    ok(mode == MKV_MATCH_NOTHING && idx[0] == -1 && idx[1] == -1, "contagem diferente: nao casa nada");
  }
  { int tv[3] = { 0, 0, 1 };
    ok(mkv_match_subtitles(fx, n, tv, 3, idx) == MKV_MATCH_NOTHING, "ordinal repetido: nao casa nada"); }
  { int tv[3] = { 1, 2, 3 };     // nem ordinal (3 fora) nem TrackNumber (1, 2 nao sao legenda)
    ok(mkv_match_subtitles(fx, n, tv, 3, idx) == MKV_MATCH_NOTHING,
       "trackNum que cairia no video/audio nao casa"); }

  printf("\n[3] release com 43 legendas: transicao para o overlay do app\n");
  {
    MkvTrack many[45] = {{0}};
    int tv[43], pairs[43], complete=1;
    many[0].kind=1;many[0].number=1;
    many[1].kind=2;many[1].number=2;
    for(int i=0;i<43;i++) {
      many[i+2].kind=17;many[i+2].number=i+3;
      snprintf(many[i+2].codec,sizeof many[i+2].codec,"S_TEXT/UTF8");
      tv[i]=i;
    }
    ok(NV_TRACK_MAX>=43,"painel comporta todas as 43 legendas");
    ok(MKV_MAX_TRACKS>NV_TRACK_MAX,"cabecalho reserva espaco para video e audio");
    ok(mkv_match_subtitles(many,45,tv,32,pairs)==MKV_MATCH_NOTHING,
       "antigo corte em 32 bloqueava todos os ordinais");
    mode=mkv_match_subtitles(many,45,tv,43,pairs);
    for(int i=0;i<43;i++)if(pairs[i]!=i+2)complete=0;
    ok(mode==MKV_MATCH_ORDINAL&&complete,"43 legendas recebem o codec e o ordinal corretos");
  }

  printf("\n%s (%d falha%s)\n", failures ? "FALHOU" : "tudo ok", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
