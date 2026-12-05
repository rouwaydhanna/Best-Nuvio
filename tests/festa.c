#include "../src/festa.h"
#include <stdio.h>
#include <string.h>

static int falhas;
#define CHECA(c) do { if (!(c)) { printf("FALHOU %s:%d %s\n", __FILE__, __LINE__, #c); falhas++; } } while (0)

int main(void) {
  char c[16];
  FestaPlay p;
  FestaSnap s;
  const char *json =
    "{\"party\":{\"id\":\"9b1f\",\"code\":\"ABC234\",\"host_member_id\":\"m1\","
    "\"host_only\":true,\"max_members\":3,"
    "\"media\":{\"type\":\"episode\",\"meta_id\":\"tt0903747\",\"meta_type\":\"series\","
    "\"video_id\":\"tt0903747:2:3\",\"season\":2,\"episode\":3,\"title\":\"Breaking Bad\","
    "\"source\":{\"addon_id\":\"x\",\"name\":\"y\"}},"
    "\"playback\":{\"seq\":7,\"member_id\":\"m1\",\"paused\":false,\"position_ms\":60000,"
    "\"rate\":1.5,\"at\":1765000000000,\"media_key\":\"series|tt0903747|2|3\",\"waiting\":false}},"
    "\"members\":[{\"id\":\"m1\",\"display_name\":\"A\"},{\"id\":\"m2\",\"display_name\":\"B\"}],"
    "\"member_id\":\"m2\",\"server_time_ms\":1765000001000,\"error\":null,\"ok\":true}";

  CHECA(festa_normalizar("abc-234", c, sizeof c) && !strcmp(c, "ABC234"));
  CHECA(festa_normalizar(" a b c 2 3 4 ", c, sizeof c));
  CHECA(!festa_normalizar("ABC1O0", c, sizeof c));     // 1, O and 0 are not in the alphabet
  CHECA(!festa_normalizar("ABC2345", c, sizeof c));

  memset(&p, 0, sizeof p);
  p.posMs = 10000; p.at = 1000; p.rate = 1.0;
  CHECA(festa_posicao_esperada(&p, 3000, 0) == 12000);
  p.rate = 2.0;
  CHECA(festa_posicao_esperada(&p, 3000, 0) == 14000);
  CHECA(festa_posicao_esperada(&p, 3000, 13000) == 13000);   // clamped to the end
  CHECA(festa_posicao_esperada(&p, 0, 0) == 10000);           // clock behind: no rewind
  p.pausado = 1;
  CHECA(festa_posicao_esperada(&p, 99999, 0) == 10000);

  CHECA(!festa_precisa_buscar(10000, 11400, 0));
  CHECA(festa_precisa_buscar(10000, 11600, 0));
  CHECA(!festa_precisa_buscar(10000, 10400, 1));
  CHECA(festa_precisa_buscar(10000, 10600, 1));

  CHECA(festa_ler_snapshot(json, &s));
  CHECA(!strcmp(s.id, "9b1f"));
  CHECA(!strcmp(s.codigo, "ABC234"));
  CHECA(!strcmp(s.membro, "m2"));
  CHECA(s.membros == 2);
  CHECA(s.temMidia && !strcmp(s.midia.metaId, "tt0903747"));
  CHECA(!strcmp(s.midia.metaTipo, "series"));
  CHECA(s.midia.temporada == 2 && s.midia.episodio == 3);
  CHECA(!strcmp(s.midia.titulo, "Breaking Bad"));
  CHECA(s.play.valido && s.play.seq == 7 && s.play.posMs == 60000);
  CHECA(s.play.at == 1765000000000LL && s.play.rate == 1.5 && !s.play.pausado);
  CHECA(s.servidorMs == 1765000001000LL);
  CHECA(!s.erro[0]);

  CHECA(festa_ler_snapshot("{\"party\":null,\"members\":[],\"error\":\"party_not_found\"}", &s));
  CHECA(!strcmp(s.erro, "party_not_found") && !s.id[0] && !s.temMidia);
  CHECA(!strcmp(festa_erro_texto(s.erro), "Sala não encontrada"));

  CHECA(festa_ler_snapshot("{\"party\":{\"id\":\"x\",\"code\":\"ABC234\",\"media\":{\"meta_id\":\"tt1\","
                           "\"meta_type\":\"movie\",\"type\":\"movie\",\"season\":null},"
                           "\"playback\":{\"seq\":1,\"paused\":false,\"waiting\":true,"
                           "\"position_ms\":5,\"at\":9}}}", &s));
  CHECA(s.play.pausado);          // waiting holds like a pause
  CHECA(s.midia.temporada == 0);

  if (falhas) return 1;
  printf("festa: ok\n");
  return 0;
}
