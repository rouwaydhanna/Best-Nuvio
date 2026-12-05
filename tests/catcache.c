// Catalog disk cache: WHERE it is written and WHOSE it is.
//
// The two defects this file covers were invisible on the Mac and fatal on
// Tizen and after a logout, respectively:
//
//   (a) the cache went to the PACKAGE folder (`dirArte`). On Tizen /app/art
//       comes from --preload-file, i.e. MEMFS: RAM wiped on every reload. The
//       write doesn't fail, the file simply doesn't exist on the next launch,
//       and the app paid again for the 14.5 s of network measured on the TV.
//
//   (b) the header validated only the STRUCTURE (magic, version, sizeof,
//       counts). After switching account or profile, the home was born with
//       the PREVIOUS one's catalog — and each CatFileira carries `base[600]`,
//       a field that size because Xperience embeds a JWT in the PATH. The
//       file is a credential.
//
// Only src/catalogo.c is linked, with doubles for everything else: the cache
// doesn't depend on SDL, network or discovery, and linking the whole app here
// would make the test slow and fragile (same reason as tests/catordem.sh).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "../src/catalogo.h"
#include "../src/progresso.h"

// The cache writes the language in the header (already-built text can't be
// read back in the wrong language). 0 = Portuguese, which is the default.
int ajustes_idioma_ingles(void) { return 0; }
// cat_carregar translates the package catalog's type label through here.
// Returning the input is what i18n does in Portuguese, the language of this
// test.
const char *i18n(const char *s) { return s; }

// --- DOUBLES -----------------------------------------------------------------
// The writable folder and the identity are test inputs, not environment: it is
// by changing them that the rule gets exercised.
static char  dirDados[512];
static char  usuarioAtual[64];
static int   perfilAtual = 1;

const char *dados_dir(void)     { return dirDados; }
const char *sessao_usuario(void){ return usuarioAtual; }
int         perfis_ativo(void)  { return perfilAtual; }

const char *desc_genero_pt(const char *g) { return g; }
int prog_ler(ProgRegistro *saida, int max) { (void)saida; (void)max; return 0; }
int prog_gravar_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

// --- APOIO -------------------------------------------------------------------
static int existe(const char *dir, const char *nome) {
  char c[700]; struct stat st;
  snprintf(c, sizeof c, "%s/%s", dir, nome);
  return stat(c, &st) == 0;
}

// In the IDENTITY blocks it doesn't matter which of the two folders the file
// landed in — what matters is whether it exists. Looking at only one of them
// would make the result depend on the previous block instead of the rule under
// test.
static int cacheEmDisco(const char *a, const char *b) {
  return existe(a, "catalogo-rede.bin") || existe(b, "catalogo-rede.bin");
}

static int falhas;
static void confere(const char *o_que, int ok) {
  printf("  %-58s %s\n", o_que, ok ? "ok" : "FALHOU");
  if (!ok) falhas++;
}

// A minimal but REALISTIC catalog: the row carries a `base` that looks like an
// addon URL with a token in the path, which is the data whose leak test (b)
// prevents.
static void semearCatalogo(const char *marca) {
  CatItem *itens = calloc(4, sizeof *itens);
  CatFileira fil;
  int i;
  assert(itens);
  for (i = 0; i < 4; i++) {
    snprintf(itens[i].imdb, sizeof itens[i].imdb, "tt%d%s", 1000 + i, marca);
    snprintf(itens[i].titulo, sizeof itens[i].titulo, "Titulo %d de %s", i, marca);
  }
  memset(&fil, 0, sizeof fil);
  snprintf(fil.chave, sizeof fil.chave, "addon_movie_top");
  snprintf(fil.titulo, sizeof fil.titulo, "Top de %s", marca);
  snprintf(fil.tipo, sizeof fil.tipo, "movie");
  snprintf(fil.base, sizeof fil.base,
           "https://xperience.invalid/manifest/pid-%s/jwt-do-%s", marca, marca);
  snprintf(fil.catId, sizeof fil.catId, "top");
  fil.ini = 0; fil.n = 4;
  cat_definir_tudo(itens, 4, &fil, 1);
  free(itens);
}

int main(void) {
  char raiz[512], dirPacote[600];
  const char *tmp = getenv("TMPDIR");
  snprintf(raiz, sizeof raiz, "%snuvio-catcache-%d",
           tmp && *tmp ? tmp : "/tmp/", (int)getpid());
  snprintf(dirDados, sizeof dirDados, "%s/dados", raiz);
  snprintf(dirPacote, sizeof dirPacote, "%s/pacote", raiz);
  mkdir(raiz, 0755); mkdir(dirDados, 0755); mkdir(dirPacote, 0755);

  // (a) THE WRITABLE FOLDER BEATS THE PACKAGE FOLDER.
  //
  // The caller keeps passing `dirArte` — home.c and descoberta.c didn't change.
  // catalogo.c decides, which is why both ends agree on their own.
  printf("==> cache vai para a pasta gravavel, nao para a do pacote\n");
  snprintf(usuarioAtual, sizeof usuarioAtual, "uuid-da-alice");
  perfilAtual = 1;
  semearCatalogo("alice");
  confere("cat_gravar_cache disse que gravou", cat_gravar_cache(dirPacote));
  confere("arquivo na pasta gravavel",    existe(dirDados, "catalogo-rede.bin"));
  confere("NADA na pasta do pacote",     !existe(dirPacote, "catalogo-rede.bin"));
  confere("nenhum .tmp esquecido",       !existe(dirDados, "catalogo-rede.bin.tmp"));
  // And the reader must find what the writer left, receiving the SAME dirArte.
  confere("cat_ler_cache acha o que foi gravado", cat_ler_cache(dirPacote) == 1);
  confere("catalogo do cache na memoria", cat_n() == 4 && cat_do_cache());
  {
    CatFileira vazio = *cat_fileira(0);
    CatItem estadoItens[4];
    unsigned long antes, depois;
    for (int i = 0; i < 4; i++) estadoItens[i] = *cat_item(i);
    vazio.n = 0; vazio.estado = 1;
    cat_definir_tudo(estadoItens, 4, &vazio, 1);
    confere("resposta vazia preserva a chave da fileira",
            cat_n_fileiras() == 1 && cat_fileira(0)->estado == 1 &&
            cat_fileira(0)->n == 0);
    antes = cat_assinatura_de(estadoItens, 4, &vazio, 1);
    estadoItens[0].poster[0] = 'p'; estadoItens[0].poster[1] = 0;
    depois = cat_assinatura_de(estadoItens, 4, &vazio, 1);
    confere("arte alterada no mesmo ID invalida assinatura", antes != depois);
  }

  // (a2) WITHOUT A WRITABLE FOLDER, IT GOES BACK TO HOW IT WAS.
  //
  // dados_dir() can be "" when no candidate accepted writes (src/dados.h).
  // In that case losing the cache would be worse than writing it to the package.
  printf("\n==> sem pasta gravavel, cai para dirArte como antes\n");
  dirDados[0] = 0;
  confere("gravou mesmo assim",           cat_gravar_cache(dirPacote));
  confere("arquivo na pasta do pacote",   existe(dirPacote, "catalogo-rede.bin"));
  confere("leitor acha no mesmo lugar",   cat_ler_cache(dirPacote) == 1);
  { char c[700];
    snprintf(c, sizeof c, "%s/catalogo-rede.bin", dirPacote);
    remove(c); }
  snprintf(dirDados, sizeof dirDados, "%s/dados", raiz);

  // From here down the subject is IDENTITY, no longer the place: each block
  // writes right before reading, and the file's presence is checked in both
  // folders (cacheEmDisco). That way these assertions fail because of the rule
  // they test, and not table-driven by the previous block's defect.

  // (b) ANOTHER USER'S CACHE IS REFUSED AND DELETED.
  printf("\n==> cache de outro usuario e recusado e apagado\n");
  snprintf(usuarioAtual, sizeof usuarioAtual, "uuid-da-alice");
  semearCatalogo("alice");
  confere("alice gravou",                   cat_gravar_cache(dirPacote));
  confere("arquivo da alice em disco",      cacheEmDisco(dirDados, dirPacote));
  snprintf(usuarioAtual, sizeof usuarioAtual, "uuid-do-bob");
  confere("bob NAO recebe o cache da alice", cat_ler_cache(dirPacote) == 0);
  confere("e o arquivo dela foi APAGADO",   !cacheEmDisco(dirDados, dirPacote));

  // (b2) SWITCHING PROFILE ON THE SAME ACCOUNT COUNTS TOO.
  //
  // This is the case logout doesn't see: sync_esquecer_usuario doesn't run on a
  // profile switch, and the watchlist and continue watching are PER PROFILE.
  printf("\n==> trocar de perfil na mesma conta tambem invalida\n");
  semearCatalogo("bob-p1");
  confere("perfil 1 gravou",                cat_gravar_cache(dirPacote));
  perfilAtual = 2;
  confere("perfil 2 NAO recebe o do 1",     cat_ler_cache(dirPacote) == 0);
  confere("arquivo apagado",               !cacheEmDisco(dirDados, dirPacote));
  perfilAtual = 1;

  // (b4) A publication can finish under Alice and reach persistence only
  // after the active owner changes. The caller must pass its captured identity.
  printf("\n==> gravacao atrasada nao assume a identidade nova\n");
  snprintf(usuarioAtual, sizeof usuarioAtual, "uuid-da-alice");
  semearCatalogo("alice-atrasada");
  snprintf(usuarioAtual, sizeof usuarioAtual, "uuid-do-bob");
  confere("gravacao rejeitada para o dono capturado",
          cat_gravar_cache_se_identidade(dirPacote, "uuid-da-alice", 1) == 0);
  confere("nenhum cache privado foi criado", !cacheEmDisco(dirDados, dirPacote));

  // (b3) THE SAME OWNER KEEPS BEING ACCEPTED — the rule can't become "there is
  // never a cache", which would pass (b) and switch off the whole feature.
  printf("\n==> o proprio dono continua aproveitando o cache\n");
  semearCatalogo("bob-de-novo");
  confere("gravou",                         cat_gravar_cache(dirPacote));
  confere("e releu",                        cat_ler_cache(dirPacote) == 1);
  confere("arquivo continua em disco",      cacheEmDisco(dirDados, dirPacote));

  // (b5) A VERSION 5 CACHE ONLY COUNTS FOR PROFILE 1. Until then profile 2
  // without its own Trakt used profile 1's link, so the file written "for
  // profile 2" carries profile 1's Trakt watchlist and continue-watching with
  // the right identity in the header. Profile 1's was right and is still
  // accepted. The format is the same: lowering the version number in the file
  // is enough to simulate it.
  printf("\n==> cache da versao 5: perfil 1 aceito, outro perfil recusado\n");
  { char c[700]; FILE *f; unsigned v5 = 5;
    snprintf(c, sizeof c, "%s/catalogo-rede.bin", dirDados);
    perfilAtual = 2;
    semearCatalogo("p2-com-trakt-do-1");
    confere("perfil 2 gravou",                cat_gravar_cache(dirPacote));
    f = fopen(c, "r+b"); assert(f);
    fseek(f, (long)sizeof(unsigned), SEEK_SET); fwrite(&v5, sizeof v5, 1, f); fclose(f);
    confere("v5 do perfil 2 e recusado",      cat_ler_cache(dirPacote) == 0);
    confere("e apagado",                     !cacheEmDisco(dirDados, dirPacote));
    perfilAtual = 1;
    semearCatalogo("p1");
    confere("perfil 1 gravou",                cat_gravar_cache(dirPacote));
    f = fopen(c, "r+b"); assert(f);
    fseek(f, (long)sizeof(unsigned), SEEK_SET); fwrite(&v5, sizeof v5, 1, f); fclose(f);
    confere("v5 do perfil 1 continua aceito", cat_ler_cache(dirPacote) == 1); }

#ifndef NV_CACHE_SEM_APAGAR
  // cat_apagar_cache: the half of logout that lives here. Compile with
  // -DNV_CACHE_SEM_APAGAR to run this test against the version BEFORE the
  // fix, where the function didn't exist yet.
  printf("\n==> cat_apagar_cache tira o arquivo do disco\n");
  confere("apagou",                         cat_apagar_cache());
  confere("nao ha mais arquivo",           !cacheEmDisco(dirDados, dirPacote));
  confere("apagar de novo diz que nao havia", cat_apagar_cache() == 0);
#endif

  printf("\n%s\n", falhas ? "catcache: TEM FALHA" : "catcache: tudo ok");
  return falhas ? 1 : 0;
}
