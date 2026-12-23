// Linked into every test by tests/bin/cc (Linux, no sanitizer), with
// --wrap=main,exit: the program ends the moment main is over or somebody calls
// exit, without unloading the libraries. The app's network threads are often
// still at work then, and closing OpenSSL under a thread that is starting it is
// a segmentation fault now and then (test "player").
#include <stdio.h>
#include <unistd.h>

int __real_main(int argc, char **argv, char **env);
void __wrap_exit(int status) { fflush(NULL); _exit(status); }
int __wrap_main(int argc, char **argv, char **env) {
  __wrap_exit(__real_main(argc, argv, env));
  return 0;
}
