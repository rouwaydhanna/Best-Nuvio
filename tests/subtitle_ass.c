// ASS/SSA parser regression (#92). No SDL, no network: reads the fixtures from
// tests/fixtures/ass and checks what the screen will receive through subtitle_cues.
#include "subtitle.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Stub of net.h: subtitle.c calls net_download in the download thread, which this
// test never triggers.
char *net_download(const char *url, int seconds) { (void)url; (void)seconds; return NULL; }

char *net_download_bin_measured_control(const char *u,int s,const char *const *h,const NetControl *c,long *n,NetMeasure *m){(void)u;(void)s;(void)h;(void)c;(void)n;(void)m;return NULL;}

static int failures;
#define OK(cond, ...) do { if (cond) printf("ok   " __VA_ARGS__); else { printf("FALHA " __VA_ARGS__); failures++; } printf("\n"); } while (0)

static char *read_in(const char *name_str) {
  char path_str[400]; FILE *f; long n; char *s;
  snprintf(path_str, sizeof path_str, "tests/fixtures/ass/%s", name_str);
  f = fopen(path_str, "rb"); if (!f) { printf("FALHA abrir %s\n", path_str); exit(1); }
  fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
  s = malloc((size_t)n + 1); if (fread(s, 1, (size_t)n, f) != (size_t)n) exit(1); s[n] = 0; fclose(f);
  return s;
}
static int noTagRaw(const SubtitleCue *v, int n) {
  int i; for (i = 0; i < n; i++) if (strchr(v[i].text, '{') || strchr(v[i].text, '\\')) return 0;
  return 1;
}

int main(void) {
  char *s; SubtitleCue *v; int n;

  s = read_in("simples.ass");
  OK(subtitle_eh_ass(s), "simples: reconhecido como ASS");
  OK(!subtitle_eh_ass("1\n00:00:01,000 --> 00:00:02,000\noi\n"), "SRT nao e ASS");
  n = subtitle_extract_ass(s, &v);
  OK(n == 3, "simples: 3 Dialogue, Comment fora (n=%d)", n);
  OK(n == 3 && !strcmp(v[0].text, "Primeira fala"), "simples: texto do primeiro");
  OK(n == 3 && !strcmp(v[1].text, "Segunda\nlinha dois"), "simples: \\N vira quebra de linha");
  OK(n == 3 && v[0].start == 1.0 && v[0].end_pos == 3.0, "simples: tempos");
  OK(n == 3 && v[0].color == 0xFFFFFF && v[2].color == 0x4080FF, "simples: cor do estilo (&HBBGGRR -> RGB): Default branco, Narrador laranja (c0=%x c2=%x)", n==3?v[0].color:0, n==3?v[2].color:0);
  OK(n == 3 && v[2].italic_on == 1 && v[0].italic_on == 0, "simples: italico do estilo");
  OK(n == 3 && v[0].resX == 1280 && v[0].resY == 720, "simples: PlayRes");
  OK(noTagRaw(v, n), "simples: nenhuma tag crua");
  free(v); free(s);

  s = read_in("posicionado.ass");
  n = subtitle_extract_ass(s, &v);
  OK(n == 4, "posicionado: 4 Dialogue (n=%d)", n);
  OK(n == 4 && v[1].an == 8, "posicionado: \\an8 (an=%d)", n==4?v[1].an:0);
  OK(n == 4 && v[1].bold_on == 1 && v[1].color == 0xFFFF00, "posicionado: estilo Letreiro negrito amarelo (cor=%x)", n==4?v[1].color:0);
  OK(n == 4 && v[2].posX == 640 && v[2].posY == 100, "posicionado: \\pos (%.0f,%.0f)", n==4?v[2].posX:0, n==4?v[2].posY:0);
  OK(n == 4 && v[2].color == 0xFF0000, "posicionado: \\c&H0000FF& = vermelho (cor=%x)", n==4?v[2].color:0);
  OK(n == 4 && !strcmp(v[2].text, "Texto posicionado"), "posicionado: texto limpo");
  OK(n == 4 && !strcmp(v[3].text, "Grito normal sussurro"), "posicionado: \\b/\\i tirados do texto (%s)", n==4?v[3].text:"");
  OK(noTagRaw(v, n), "posicionado: nenhuma tag crua");
  free(v); free(s);

  s = read_in("karaoke.ass");
  n = subtitle_extract_ass(s, &v);
  OK(n == 3, "karaoke: 3 Dialogue (n=%d)", n);
  OK(n == 3 && !strcmp(v[0].text, "Karaoke"), "karaoke: \\k vira texto corrido (%s)", n==3?v[0].text:"");
  OK(n == 3 && !strcmp(v[1].text, "Com transformacao"), "karaoke: \\t e \\fad tirados (%s)", n==3?v[1].text:"");
  OK(n == 3 && v[2].an == 5, "karaoke: \\an5");
  OK(noTagRaw(v, n), "karaoke: nenhuma tag crua");
  free(v); free(s);

  // subtitle_extract reconhece sozinho; SRT continua entrando por ele.
  n = subtitle_extract("1\n00:00:01,000 --> 00:00:02,000\noi\n\n", &v);
  OK(n == 1 && !strcmp(v[0].text, "oi") && v[0].an == 0 && v[0].color == -1, "SRT por legenda_extrair: 1 bloco, sem ancora nem cor");
  free(v);

  // The per-line selector shows 7 lines, but it needs to traverse the WHOLE track.
  // It uses a real connected body to exercise the read protected by the mutex.
  {
    char body_text[2048] = "";
    SubtitleCue window[7];
    int focus, start, total;
    for (int i = 0; i < 15; i++) {
      char line[128];
      snprintf(line,sizeof line,"%d\n00:00:%02d,000 --> 00:00:%02d,900\nFala %d\n\n",
               i+1,i*4,i*4+2,i+1);
      strncat(body_text,line,sizeof body_text-strlen(body_text)-1);
    }
    subtitle_set_body(body_text);
    n = subtitle_lines(28.2,0,window,7,&focus,&start,&total);
    OK(n == 7 && total == 15 && start == 4 && focus == 3 &&
       !strcmp(window[focus].text,"Fala 8"),
       "sincronizacao: abre na fala mais proxima, com 15 disponiveis");
    n = subtitle_lines(28.2,5,window,7,&focus,&start,&total);
    OK(n == 7 && total == 15 && start == 8 && focus == 4 &&
       !strcmp(window[focus].text,"Fala 13"),
       "sincronizacao: percorre alem das sete falas iniciais");
    n = subtitle_lines(28.2,100,window,7,&focus,&start,&total);
    OK(n == 7 && start == 8 && focus == 6 &&
       !strcmp(window[focus].text,"Fala 15"),
       "sincronizacao: para na ultima fala");
    n = subtitle_lines(28.2,-100,window,7,&focus,&start,&total);
    OK(n == 7 && start == 0 && focus == 0 &&
       !strcmp(window[focus].text,"Fala 1"),
       "sincronizacao: volta ate a primeira fala");
    subtitle_disable();
    n = subtitle_lines(28.2,0,window,7,&focus,&start,&total);
    OK(n == 0 && total == 0 && focus == -1,
       "sincronizacao: faixa desligada nao devolve falas antigas");
  }

  // VTT shares the SRT path: WEBVTT header, optional identifier and
  // settings after the end cannot become part of the timestamp.
  n = subtitle_extract("WEBVTT\n\nintro\n00:00:01.000 --> 00:00:02.500 align:start\nola &amp; mundo\n\n", &v);
  OK(n == 1 && !strcmp(v[0].text, "ola & mundo") && v[0].start == 1.0 && v[0].end_pos == 2.5,
     "VTT: 1 cue, settings e entidades preservados");
  free(v);

  // A reduced SSA without sections and with different case/indentation is still recognized
  // as Dialogue, instead of being discarded by the ASS detector.
  n = subtitle_extract("  dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,SSA reduzido\n", &v);
  OK(n == 1 && !strcmp(v[0].text, "SSA reduzido") && subtitle_eh_ass("dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,x\n"),
     "SSA reduzido: detector case-insensitive e com recuo");
  free(v);

  printf(failures ? "legenda_ass: %d falha(s)\n" : "legenda_ass: tudo ok\n", failures);
  return failures ? 1 : 0;
}
