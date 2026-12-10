/* Neutral stand-ins for modules a unit test deliberately does NOT link.
 *
 * Every definition is weak: when a test links the real module (or its own
 * double), that one wins and these vanish. When a module grows a call into a
 * new module, add the stand-in here instead of patching each test that links
 * it: that is what broke ~20 tests in late 2026 (they stopped linking after
 * catalogo.c/descoberta.c started calling Trakt, addon and file-row code).
 *
 * The values are "feature off / nothing there": Trakt not connected, no
 * addons, no session, no network. A test that needs a real answer links the
 * real module or defines its own double.
 *
 * No SDL here, so any test can link it. UI stand-ins go in stubs_ui.c. */
#include <stddef.h>
#include "catalogo.h"
#include "trakt.h"
#include "trakt_mapa.h"
#include "fileiras.h"
#include "addons.h"
#include "ajustes.h"
#include "sessao.h"
#include "descoberta.h"
#include "rede.h"
#include "dados.h"
#include "restricao.h"
#include "linguas.h"

#define W __attribute__((weak))

/* trakt.c / trakt_mapa.c: not connected. */
W int trakt_ativo(void) { return 0; }
W int trakt_fileira(const char *qual, const char *tipo, CatItem *saida, int max, int *respondeu) {
  (void)qual; (void)tipo; (void)saida; (void)max; if (respondeu) *respondeu = 0; return 0; }
W int trakt_listas_pessoais(TraktListaInfo *v, int max) { (void)v; (void)max; return 0; }
W int trakt_mapa_para_addon(const char *imdb, int s, int e, const char *meta, int *os, int *oe) {
  (void)imdb; (void)meta; if (os) *os = s; if (oe) *oe = e; return 0; }
W int trakt_mapa_para_trakt(const char *imdb, int s, int e, int *os, int *oe) {
  (void)imdb; if (os) *os = s; if (oe) *oe = e; return 0; }

/* fileiras.c: no Trakt rows, no local switches. */
W int fil_eh_trakt(const char *chave) { (void)chave; return 0; }
W int fil_ligada_local(const char *chave) { (void)chave; return 0; }

/* addons.c: no addons installed. */
W int addons_n(void) { return 0; }
W unsigned addons_versao(void) { return 0; }
W int addons_tem_meta(int i) { (void)i; return 0; }
W const char *addons_base(int i) { (void)i; return ""; }
W int addons_montar_url(int i, const char *recurso, char *dst, size_t tam) {
  (void)i; (void)recurso; if (dst && tam) dst[0] = 0; return 0; }

/* ajustes.c: defaults. */
W int ajustes_tmdb_eps(void) { return 0; }

/* sessao.c: logged out. */
W const char *sessao_token(void) { return ""; }

/* descoberta.c / rede.c: no TMDB key, no network. */
W const char *desc_chave_tmdb_reserva(void) { return ""; }
W int desc_continuar_pronto(int perfil, unsigned versaoAddons) { (void)perfil; (void)versaoAddons; return 0; }
W char *rede_baixar(const char *url, int segundos) { (void)url; (void)segundos; return NULL; }

/* dados.c: nothing is persisted. */
W int dados_gravar(const char *nome, const char *conteudo) { (void)nome; (void)conteudo; return 0; }
W void dados_marcar_sujo(int leve) { (void)leve; }

/* restricao.c / linguas.c */
W const char *RESTRICAO_ROTULOS[RESTRICAO_N] = { "", "", "", "", "", "" };
W int ling_favoritos_mascara(void) { return 0; }
