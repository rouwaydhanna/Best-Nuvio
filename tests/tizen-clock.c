#include "milestone.h"
#include <stdio.h>

int main(void) {
  puts("antes de marco_iniciar");
  milestone_start();
  puts("depois de marco_iniciar");
  milestone("relogio e arquivo ok");
  return 0;
}
