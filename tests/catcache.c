// Catalog disk cache: WHERE it is written and WHOSE it is.
//
// The two defects this file covers were invisible on the Mac and fatal on
// Tizen and after a logout, respectively:
//
//   (a) the cache went to the PACKAGE folder (`dirArt`). On Tizen /app/art
//       comes from --preload-file, i.e. MEMFS: RAM wiped on every reload. The
//       write doesn't fail, the file simply doesn't exist on the next launch,
//       and the app paid again for the 14.5 s of network measured on the TV.
//
//   (b) the header validated only the STRUCTURE (magic, version, sizeof,
//       counts). After switching account or profile, the home was born with
//       the PREVIOUS one's catalog — and each CatRow carries `base[600]`,
//       a field that size because Xperience embeds a JWT in the PATH. The
//       file is a credential.
//
// Only src/catalog.c is linked, with doubles for everything else: the cache
// doesn't depend on SDL, network or discovery, and linking the whole app here
// would make the test slow and fragile (same reason as tests/cat_order.sh).
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "../src/catalog.h"
#include "../src/progress.h"

// The cache writes the language in the header (already-built text can't be
// read back in the wrong language). 0 = Portuguese, which is the default.
int settings_lang_english(void) { return 0; }
// cat_load translates the package catalog's type label through here.
// Returning the input is what i18n does in Portuguese, the language of this
// test.
const char *i18n(const char *s) { return s; }

// --- DOUBLES -----------------------------------------------------------------
// The writable folder and the identity are test inputs, not environment: it is
// by changing them that the rule gets exercised.
static char  dirData[512];
static char  userCurrent[64];
static int   profileCurrent = 1;

const char *data_dir(void)     { return dirData; }
const char *session_user(void){ return userCurrent; }
int         profiles_active(void)  { return profileCurrent; }

const char *desc_genre_pt(const char *g) { return g; }
int prog_read(ProgLog *out2, int max) { (void)out2; (void)max; return 0; }
int prog_write_local(const char *imdb, int t, int e, double p, double d) {
  (void)imdb; (void)t; (void)e; (void)p; (void)d; return 0;
}

// --- APOIO -------------------------------------------------------------------
static int exists(const char *dir, const char *name_str) {
  char c[700]; struct stat st;
  snprintf(c, sizeof c, "%s/%s", dir, name_str);
  return stat(c, &st) == 0;
}

// In the IDENTITY blocks it doesn't matter which of the two folders the file
// landed in — what matters is whether it exists. Looking at only one of them
// would make the result depend on the previous block instead of the rule under
// test.
static int cacheEmDisk(const char *a, const char *b) {
  return exists(a, "catalogo-rede.bin") || exists(b, "catalogo-rede.bin");
}

static int failures;
static void check(const char *o_that, int ok) {
  printf("  %-58s %s\n", o_that, ok ? "ok" : "FALHOU");
  if (!ok) failures++;
}

// A minimal but REALISTIC catalog: the row carries a `base` that looks like an
// addon URL with a token in the path, which is the data whose leak test (b)
// prevents.
static void seedCatalog(const char *brand) {
  CatItem *items = calloc(4, sizeof *items);
  CatRow row_i;
  int i;
  assert(items);
  for (i = 0; i < 4; i++) {
    snprintf(items[i].imdb, sizeof items[i].imdb, "tt%d%s", 1000 + i, brand);
    snprintf(items[i].title_text, sizeof items[i].title_text, "Titulo %d de %s", i, brand);
  }
  memset(&row_i, 0, sizeof row_i);
  snprintf(row_i.key2, sizeof row_i.key2, "addon_movie_top");
  snprintf(row_i.title_text, sizeof row_i.title_text, "Top de %s", brand);
  snprintf(row_i.kind, sizeof row_i.kind, "movie");
  snprintf(row_i.base, sizeof row_i.base,
           "https://xperience.invalid/manifest/pid-%s/jwt-do-%s", brand, brand);
  snprintf(row_i.catId, sizeof row_i.catId, "top");
  row_i.ini = 0; row_i.n = 4;
  cat_set_all(items, 4, &row_i, 1);
  free(items);
}

int main(void) {
  char root[512], dirPackage[600];
  const char *tmp = getenv("TMPDIR");
  snprintf(root, sizeof root, "%snuvio-catcache-%d",
           tmp && *tmp ? tmp : "/tmp/", (int)getpid());
  snprintf(dirData, sizeof dirData, "%s/dados", root);
  snprintf(dirPackage, sizeof dirPackage, "%s/pacote", root);
  mkdir(root, 0755); mkdir(dirData, 0755); mkdir(dirPackage, 0755);

  // (a) THE WRITABLE FOLDER BEATS THE PACKAGE FOLDER.
  //
  // The caller keeps passing `dirArt` — home.c and discovery.c didn't change.
  // catalog.c decides, which is why both ends agree on their own.
  printf("==> cache vai para a pasta gravavel, nao para a do pacote\n");
  snprintf(userCurrent, sizeof userCurrent, "uuid-da-alice");
  profileCurrent = 1;
  seedCatalog("alice");
  check("cat_gravar_cache disse que gravou", cat_write_cache(dirPackage));
  check("arquivo na pasta gravavel",    exists(dirData, "catalogo-rede.bin"));
  check("NADA na pasta do pacote",     !exists(dirPackage, "catalogo-rede.bin"));
  check("nenhum .tmp esquecido",       !exists(dirData, "catalogo-rede.bin.tmp"));
  // And the reader must find what the writer left, receiving the SAME dirArt.
  check("cat_ler_cache acha o que foi gravado", cat_read_cache(dirPackage) == 1);
  check("catalogo do cache na memoria", cat_n() == 4 && cat_of_cache());
  {
    CatRow empty = *cat_row(0);
    CatItem stateItems[4];
    unsigned long before, after;
    for (int i = 0; i < 4; i++) stateItems[i] = *cat_item(i);
    empty.n = 0; empty.state = 1;
    cat_set_all(stateItems, 4, &empty, 1);
    check("resposta vazia preserva a chave da fileira",
            cat_n_rows() == 1 && cat_row(0)->state == 1 &&
            cat_row(0)->n == 0);
    before = cat_signature_of(stateItems, 4, &empty, 1);
    stateItems[0].poster[0] = 'p'; stateItems[0].poster[1] = 0;
    after = cat_signature_of(stateItems, 4, &empty, 1);
    check("arte alterada no mesmo ID invalida assinatura", before != after);
  }

  // (a2) WITHOUT A WRITABLE FOLDER, IT GOES BACK TO HOW IT WAS.
  //
  // data_dir() can be "" when no candidate accepted writes (src/data.h).
  // In that case losing the cache would be worse than writing it to the package.
  printf("\n==> sem pasta gravavel, cai para dirArte como antes\n");
  dirData[0] = 0;
  check("gravou mesmo assim",           cat_write_cache(dirPackage));
  check("arquivo na pasta do pacote",   exists(dirPackage, "catalogo-rede.bin"));
  check("leitor acha no mesmo lugar",   cat_read_cache(dirPackage) == 1);
  { char c[700];
    snprintf(c, sizeof c, "%s/catalogo-rede.bin", dirPackage);
    remove(c); }
  snprintf(dirData, sizeof dirData, "%s/dados", root);

  // From here down the subject is IDENTITY, no longer the place: each block
  // writes right before reading, and the file's presence is checked in both
  // folders (cacheEmDisk). That way these assertions fail because of the rule
  // they test, and not table-driven by the previous block's defect.

  // (b) ANOTHER USER'S CACHE IS REFUSED AND DELETED.
  printf("\n==> cache de outro usuario e recusado e apagado\n");
  snprintf(userCurrent, sizeof userCurrent, "uuid-da-alice");
  seedCatalog("alice");
  check("alice gravou",                   cat_write_cache(dirPackage));
  check("arquivo da alice em disco",      cacheEmDisk(dirData, dirPackage));
  snprintf(userCurrent, sizeof userCurrent, "uuid-do-bob");
  check("bob NAO recebe o cache da alice", cat_read_cache(dirPackage) == 0);
  check("e o arquivo dela foi APAGADO",   !cacheEmDisk(dirData, dirPackage));

  // (b2) SWITCHING PROFILE ON THE SAME ACCOUNT COUNTS TOO.
  //
  // This is the case logout doesn't see: sync_forget_user doesn't run on a
  // profile switch, and the watchlist and continue watching are PER PROFILE.
  printf("\n==> trocar de perfil na mesma conta tambem invalida\n");
  seedCatalog("bob-p1");
  check("perfil 1 gravou",                cat_write_cache(dirPackage));
  profileCurrent = 2;
  check("perfil 2 NAO recebe o do 1",     cat_read_cache(dirPackage) == 0);
  check("arquivo apagado",               !cacheEmDisk(dirData, dirPackage));
  profileCurrent = 1;

  // (b4) A publication can finish under Alice and reach persistence only
  // after the active owner changes. The caller must pass its captured identity.
  printf("\n==> gravacao atrasada nao assume a identidade nova\n");
  snprintf(userCurrent, sizeof userCurrent, "uuid-da-alice");
  seedCatalog("alice-atrasada");
  snprintf(userCurrent, sizeof userCurrent, "uuid-do-bob");
  check("gravacao rejeitada para o dono capturado",
          cat_write_cache_if_identity(dirPackage, "uuid-da-alice", 1) == 0);
  check("nenhum cache privado foi criado", !cacheEmDisk(dirData, dirPackage));

  // (b3) THE SAME OWNER KEEPS BEING ACCEPTED — the rule can't become "there is
  // never a cache", which would pass (b) and switch off the whole feature.
  printf("\n==> o proprio dono continua aproveitando o cache\n");
  seedCatalog("bob-de-novo");
  check("gravou",                         cat_write_cache(dirPackage));
  check("e releu",                        cat_read_cache(dirPackage) == 1);
  check("arquivo continua em disco",      cacheEmDisk(dirData, dirPackage));

  // (b5) A VERSION 5 CACHE ONLY COUNTS FOR PROFILE 1. Until then profile 2
  // without its own Trakt used profile 1's link, so the file written "for
  // profile 2" carries profile 1's Trakt watchlist and continue-watching with
  // the right identity in the header. Profile 1's was right and is still
  // accepted. The format is the same: lowering the version number in the file
  // is enough to simulate it.
  printf("\n==> cache da versao 5: perfil 1 aceito, outro perfil recusado\n");
  { char c[700]; FILE *f; unsigned v5 = 5;
    snprintf(c, sizeof c, "%s/catalogo-rede.bin", dirData);
    profileCurrent = 2;
    seedCatalog("p2-com-trakt-do-1");
    check("perfil 2 gravou",                cat_write_cache(dirPackage));
    f = fopen(c, "r+b"); assert(f);
    fseek(f, (long)sizeof(unsigned), SEEK_SET); fwrite(&v5, sizeof v5, 1, f); fclose(f);
    check("v5 do perfil 2 e recusado",      cat_read_cache(dirPackage) == 0);
    check("e apagado",                     !cacheEmDisk(dirData, dirPackage));
    profileCurrent = 1;
    seedCatalog("p1");
    check("perfil 1 gravou",                cat_write_cache(dirPackage));
    f = fopen(c, "r+b"); assert(f);
    fseek(f, (long)sizeof(unsigned), SEEK_SET); fwrite(&v5, sizeof v5, 1, f); fclose(f);
    check("v5 do perfil 1 continua aceito", cat_read_cache(dirPackage) == 1); }

#ifndef NV_CACHE_NO_ERASE
  // cat_erase_cache: the half of logout that lives here. Compile with
  // -DNV_CACHE_SEM_APAGAR to run this test against the version BEFORE the
  // fix, where the function didn't exist yet.
  printf("\n==> cat_apagar_cache tira o arquivo do disco\n");
  check("apagou",                         cat_erase_cache());
  check("nao ha mais arquivo",           !cacheEmDisk(dirData, dirPackage));
  check("apagar de novo diz que nao havia", cat_erase_cache() == 0);
#endif

  printf("\n%s\n", failures ? "catcache: TEM FALHA" : "catcache: tudo ok");
  return failures ? 1 : 0;
}
