#define NV_DATA_TEST 1
#include "../src/data.c"

int main(void) {
  if (dirty || dirtyLight || data_sync_failures || data_sync_successes) return 1;
  data_sync_apply_result(-1, 2);
  if (!dirtyLight || dirty || data_sync_failures != 1) return 2;
  data_sync_apply_result(-1, 1);
  if (!dirtyLight || !dirty || data_sync_failures != 2) return 3;
  data_sync_apply_result(1, 1);
  if (data_sync_successes != 1 || data_sync_failures != 2) return 4;
  puts("PASS syncfs callback failure rearms the in-flight dirty class; success is counted separately");
  return 0;
}
