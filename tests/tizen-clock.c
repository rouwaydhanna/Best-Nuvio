#include "milestone.h"
#include <stdio.h>

int main(void) {
  puts("before marco_iniciar");
  milestone_start();
  puts("after marco_iniciar");
  milestone("clock and file ok");
  return 0;
}
