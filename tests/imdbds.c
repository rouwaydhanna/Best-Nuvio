// imdbds: parses IMDb's ratings TSV, writes the sorted file and answers
// lookups, against a local copy served on 127.0.0.1 (no network).
//   bash tests/imdbds.sh
#include "imdbds.h"
#include "dados.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  unsigned long long v[8];
  const char *tsv = "tconst\taverageRating\tnumVotes\ntt0000001\t5.7\t2100\n"
                    "tt10000000\t8.0\t12\ntt0903747\t9.5\t2300000\nlixo\n";
  assert(imdbds_id("tt0903747") == 903747u);
  assert(imdbds_id("x") == 0);
  assert(imdbds_ler_tsv(tsv, strlen(tsv), v, 8) == 3);
  assert((v[1] >> 8) == 10000000ull && (v[1] & 0xff) == 80);
  dados_iniciar("deploy/app/art");
  assert(imdbds_garantir());
  assert(imdbds_estado() == IMDBDS_PRONTO);
  assert(imdbds_nota("tt0903747") == 95);
  assert(imdbds_nota("tt10000000") == 80);
  assert(imdbds_nota("tt0000001") == 57);
  assert(imdbds_nota("tt0000002") == 0);
  assert(imdbds_nota("tt31234567") == 0);
  printf("imdbds: ok\n");
  return 0;
}
