// Issue #132: "only 1 source listed, and the addons have more".
//
// The Sources sheet lists EVERYTHING the addons sent (the list from
// stream_definir_lista). What can remove a row from it is only what the person turns on in
// the sheet itself (provider, type, resolution) and the discarding of url-less torrents when there is
// no debrid at all (a row that would never play). Nothing automatic goes in
// here: neither "Fonte automatica" (Melhor fonte / Primeira da lista), nor
// "Qualidade maxima", nor the candidates the verification rejected, nor the
// TorBox not-cached mark.
//
// No network and no video SDL: only the in-memory list and the sheet's count.
#include "streams.h"
#include "ajustes.h"
#include "debrid.h"
#include "video.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define N_A 7   // "AIOStreams": direct, with a not-cached one in the middle
#define N_B 9   // "Torrentio": only infoHash (torrent without url)
#define N_C 4   // "MediaFusion": direct, a 4K above the cap
#define N_TOTAL (N_A + N_B + N_C)

static void direta(Stream *s, const char *prov, int k, int altura, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s %dp #%d", prov, altura, k);
  snprintf(s->url, sizeof s->url, "https://%s.invalid/p/%d.%s", prov, k, mp4 ? "mp4" : "mkv");
  s->altura = altura;
  s->mp4 = mp4;
  s->fileIdx = -1;
}
static void torrent(Stream *s, const char *prov, int k, int altura) {
  memset(s, 0, sizeof *s);
  snprintf(s->provedor, sizeof s->provedor, "%s", prov);
  snprintf(s->rotulo, sizeof s->rotulo, "%s %dp #%d", prov, altura, k);
  snprintf(s->infoHash, sizeof s->infoHash, "%040d", k + 1);
  s->altura = altura;
  s->fileIdx = k;
}

static int montar(Stream *l) {
  int q = 0, k;
  for (k = 0; k < N_A; k++) {
    direta(&l[q], "AIOStreams", k, k % 2 ? 1080 : 2160, k == 3);
    snprintf(l[q].addonNome, sizeof l[q].addonNome, "%s", "AIOStreams | Idioma Original");
    l[q].foraCache = (k == 1 || k == 4);   // the AIOStreams "⏳"
    q++;
  }
  for (k = 0; k < N_B; k++) torrent(&l[q++], "Torrentio", k, 1080);
  for (k = 0; k < N_C; k++) direta(&l[q++], "MediaFusion", k, k ? 720 : 2160, 0);
  return q;
}

// Test settings in their own directory: "Fonte automatica" and "Qualidade
// maxima" are read from ajustes.txt as on the TV.
static void ajustes(const char *dir, int primeira, int qualidade) {
  char caminho[512];
  FILE *f;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dir);
  f = fopen(caminho, "w");
  assert(f);
  fprintf(f, "fonteAutoLocal %d\nqualidade %d\n", primeira, qualidade);
  fclose(f);
  ajustes_dir(dir);
  assert(ajustes_fonte_primeira() == primeira);
}

static void tecla(SDL_Keycode k) {
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = k;
  stream_folha_evento(&e);
}

// The whole sheet, with what the automatic mode really does with the list: the
// remembered preferred one, the source playing, and the candidates that failed.
static void conferirFolhaCheia(const Stream *l, int n, const char *cenario) {
  int i;
  stream_definir_lista(l, n);
  assert(stream_n() == N_TOTAL);
  // What the serial verification (fonteauto) does with one that did not work, and
  // what tentarProximaFonteVOD does with one that stalled: it leaves the QUEUE, not the list.
  for (i = 0; i < N_TOTAL; i += 2) stream_automatico_excluir(i);
  stream_preferir(5);
  stream_definir_atual(N_A + 2);
  stream_folha_abrir();
  if (stream_folha_n() != N_TOTAL) {
    printf("fontes_lista: %s: a folha mostra %d de %d fontes\n", cenario,
           stream_folha_n(), N_TOTAL);
    exit(1);
  }
  // Every row is still pickable from the sheet, including the ones rejected by
  // the automatic mode and the not-cached ones: going down to the end and pressing OK picks the last.
  for (i = 0; i < N_TOTAL + 3; i++) tecla(SDLK_DOWN);
  tecla(SDLK_RETURN);
  { int esc = -1;
    assert(stream_folha_escolheu(&esc));
    assert(esc == N_TOTAL - 1); }
  printf("fontes_lista: %s: %d de %d na folha\n", cenario, stream_folha_n(), N_TOTAL);
}

int main(void) {
  Stream l[N_TOTAL];
  char dir[] = "/tmp/nuvio-fontes-lista-XXXXXX";
  int n;
  assert(mkdtemp(dir));
  n = montar(l);
  assert(n == N_TOTAL);

  // With debrid: url-less torrents stay (debrid_resolver resolves them).
  debrid_definir_chave("torbox", "chave-de-teste");
  assert(debrid_ativo());

  ajustes(dir, 0, 0);   // Melhor fonte, no cap
  conferirFolhaCheia(l, n, "melhor fonte");
  ajustes(dir, 1, 0);   // Primeira da lista
  conferirFolhaCheia(l, n, "primeira da lista");
  ajustes(dir, 1, 2);   // Primeira da lista + 1080p cap: cap and preference
  conferirFolhaCheia(l, n, "primeira da lista, teto 1080p");
  ajustes(dir, 0, 3);   // Melhor fonte + teto 720p
  conferirFolhaCheia(l, n, "melhor fonte, teto 720p");

  // The addons stay in the strip above the list; the other filters stay in the panel.
  stream_definir_lista(l, n);
  stream_folha_abrir();
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_UP);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_A);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_B);
  tecla(SDLK_RIGHT);
  assert(stream_folha_n() == N_C);
  tecla(SDLK_ESCAPE);
  stream_folha_abrir();   // reabrir volta a "Todos"
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: filtro de provedor e escolha da pessoa, e reabrir volta a todas");

  // Type and resolution are independent: a 1080p torrent stays visible after
  // turning on both, and reopening clears the filters.
  stream_folha_abrir();
  tecla(SDLK_UP);        // addons
  tecla(SDLK_UP);        // Filtros e Recarregar
  tecla(SDLK_RETURN);     // abre Filtros
  tecla(SDLK_RIGHT);      // Torrent
  tecla(SDLK_RETURN);
  assert(stream_folha_n() == N_B);
  tecla(SDLK_DOWN);       // resolution
  tecla(SDLK_RIGHT);
  tecla(SDLK_RIGHT);      // 1080p
  tecla(SDLK_RETURN);
  assert(stream_folha_n() == N_B);
  tecla(SDLK_ESCAPE);
  assert(stream_folha_n() == N_B);
  tecla(SDLK_ESCAPE);
  stream_folha_abrir();
  assert(stream_folha_n() == N_TOTAL);
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: filtros de tipo e resolução funcionam e não persistem");

  // Reload has its own button at the top of the sources screen.
  stream_folha_abrir();
  tecla(SDLK_UP); tecla(SDLK_UP); tecla(SDLK_RIGHT); tecla(SDLK_RETURN);
  assert(stream_folha_aberta());
  assert(stream_folha_recarregar());
  assert(!stream_folha_recarregar());
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: Recarregar acessível no topo");

  // With more addons than visible space, the control reaches the last tab.
  {
    Stream muitos[7];
    for (int i=0;i<7;i++) {
      char prov[32];
      snprintf(prov,sizeof prov,"Addon %d",i);
      direta(&muitos[i],prov,i,1080,0);
    }
    stream_definir_lista(muitos,7);
    stream_folha_abrir();
    tecla(SDLK_UP);
    for (int i=0;i<7;i++) tecla(SDLK_RIGHT);
    assert(stream_folha_n()==1);
    tecla(SDLK_DOWN);
    tecla(SDLK_RETURN);
    { int esc=-1; assert(stream_folha_escolheu(&esc)); assert(esc==6); }
    puts("fontes_lista: última aba acessível com faixa de addons cheia");
  }

  // WITH NO DEBRID AT ALL url-less torrents are dropped (they would never play), and the log says
  // how many. The direct ones from the other two addons all stay.
  debrid_esquecer();
  assert(!debrid_ativo());
  stream_definir_lista(l, n);
  stream_folha_abrir();
  assert(stream_n() == N_A + N_C);
  assert(stream_folha_n() == N_A + N_C);
  tecla(SDLK_ESCAPE);
  puts("fontes_lista: sem debrid so saem os torrents sem url");
  return 0;
}
