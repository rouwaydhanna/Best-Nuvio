// spikebin — static ARMv7 executable, replicates the tailscale-tizen pattern:
// Process.Start(spikebin) from the .NET app, writes a file, exits.
// Proves the "subprocess" path (no window/GL, just I/O and exit code) —
// an alternative if DllImport of our own .so gets blocked.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv) {
  const char *destino = (argc > 1) ? argv[1] : "/tmp/nvspike-spikebin.txt";
  FILE *f = fopen(destino, "w");
  if (!f) return 1;
  fprintf(f, "spikebin rodou, pid=%d\n", (int)getpid());
  fclose(f);
  return 0;
}
