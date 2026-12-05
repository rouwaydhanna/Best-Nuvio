// Proves, without a TV, that libnvspike.so loads on an ARM soft-float userland
// with an old glibc (container arm32v5/debian:buster, glibc 2.28) and that
// tests 1 and 2 pass. Runs in tools/tizen-tpk-spike.sh. The GL functions come from a
// fake libGLESv2.so.2 generated from the symbols the .so asks for.
#include <dlfcn.h>
#include <stdio.h>

int main(void) {
  void *h = dlopen("./libnvspike.so", RTLD_NOW);
  if (!h) { printf("dlopen FALHOU: %s\n", dlerror()); return 1; }
  int (*ping)(void) = (int (*)(void))dlsym(h, "nv_ping");
  int (*thr)(void) = (int (*)(void))dlsym(h, "nv_thread_test");
  if (!ping || !thr) { printf("simbolo ausente\n"); return 1; }
  int p = ping(), t = thr();
  printf("nv_ping=%d nv_thread_test=%d\n", p, t);
  return (p == 42 && t == 1) ? 0 : 1;
}
