// Automatic fallback regression: a source that hung cannot be chosen again
// while there are still better candidates in the same list.
#include "streams.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fonte(Stream *s, const char *url, int altura, int mp4) {
  memset(s, 0, sizeof *s);
  snprintf(s->url, sizeof s->url, "%s", url);
  snprintf(s->rotulo, sizeof s->rotulo, "Fonte %d", altura);
  s->altura = altura;
  s->mp4 = mp4;
}

int main(void) {
  Stream lista[3];
  fonte(&lista[0], "https://fonte.invalid/4k.mp4", 2160, 1);
  fonte(&lista[1], "https://fonte.invalid/1080.mp4", 1080, 1);
  fonte(&lista[2], "https://fonte.invalid/720.mp4", 720, 1);
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 0);
  assert(stream_automatico_excluir(0) == 1);
  assert(stream_automatico() == 1);
  assert(stream_automatico_excluir(1) == 1);
  assert(stream_automatico() == 2);
  assert(stream_automatico_excluir(2) == 1);
  assert(stream_automatico() == -1);
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 0);
  puts("stream_retry: fonte falha e a proxima candidata assume");

  // NOT CACHED ON THE DEBRID (AIOStreams' "⏳", record 1163): the automatic
  // prefers the cached one, even at a lower resolution, and the non-cached one
  // stays in the queue as the last option.
  fonte(&lista[0], "https://aio.invalid/p/4k", 2160, 1);
  lista[0].foraCache = 1;
  fonte(&lista[1], "https://aio.invalid/p/1080", 1080, 1);
  fonte(&lista[2], "https://aio.invalid/p/720", 720, 1);
  lista[2].foraCache = 1;
  stream_definir_lista(lista, 3);
  assert(stream_automatico() == 1);
  assert(stream_automatico_excluir(1) == 1);
  assert(stream_automatico() == 0);     // only the non-cached one is left: the one with the highest resolution
  puts("stream_retry: automatico prefere a cacheada; fora de cache fica por ultimo");

  // MANUAL CHOICE (stream_resolver_escolhida) without network: a row with a url
  // returns the url at once; a list swapped in the middle returns -1 and records
  // nothing.
  { char url[4096], serv[32]; int pct = 0;
    unsigned g = stream_lista_geracao();
    assert(stream_resolver_escolhida(1, g, url, sizeof url, serv, sizeof serv, &pct) == 1);
    assert(!strcmp(url, "https://aio.invalid/p/1080"));
    stream_definir_lista(lista, 3);
    assert(stream_resolver_escolhida(1, g, url, sizeof url, serv, sizeof serv, &pct) == -1);
    assert(!url[0]);
    assert(stream_resolver_escolhida(7, stream_lista_geracao(), url, sizeof url,
                                     serv, sizeof serv, &pct) == -1);
  }
  puts("stream_retry: escolha manual com url pronta nao vai ao debrid; lista trocada nao grava");
  return 0;
}
