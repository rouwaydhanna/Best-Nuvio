// All of Roroflix through a pretend Nord: what leaves, which way, and what stays when it is gone.
// See nord_all.sh.
#include "nord.h"
#include "net.h"
#include "live_relay.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
static int bad;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad = 1; }
static char login[200] = "abcdefghijklmnopqrstuvwx\nzyxwvutsrqponmlkjihgfedc\n", list[400];
int data_write(const char *n, const char *t) { snprintf(strcmp(n, "nord.txt") ? list : login, 200, "%s", t); return 1; }
char *data_read(const char *n) { char *t = strcmp(n, "nord.txt") ? list : login; return t[0] ? strdup(t) : NULL; }
int data_erase(const char *n) { if (!strcmp(n, "nord.txt")) login[0] = 0; return 1; }

static char world[60], body[4000000], head[2000];
static const char *at(const char *path) { static char u[4][200]; static int i; i = (i + 1) & 3; snprintf(u[i], sizeof u[i], "%s%s", world, path); return u[i]; }
static void lines(int *in, int *out) {        // what the world has seen so far
  char l[300]; FILE *f = fopen(getenv("WORLD_LOG"), "r");
  *in = *out = 0;
  while (f && fgets(l, sizeof l, f)) if (l[0] == 'I') ++*in; else ++*out;
  if (f) fclose(f);
}
static int wentIn(const char *what, int ok) {  // since the last time: something, and nothing of it straight
  static int in, out; int a, b, r;
  lines(&a, &b); r = a > in && b == out;
  if (what) check(what, ok && r);
  in = a; out = b;
  return r;
}
static int tv(const char *url, const char *more) {       // what LG's player would hear at `url`
  struct sockaddr_in a = { .sin_family = AF_INET };
  int p = atoi(strrchr(url, ':') + 1), fd = socket(AF_INET, SOCK_STREAM, 0), n = 0; ssize_t k; char *b;
  a.sin_port = htons((unsigned short)p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  body[0] = head[0] = 0;
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
  dprintf(fd, "GET %s HTTP/1.1\r\nHost: x\r\n%s\r\n", strchr(url + 7, '/'), more);
  while ((k = recv(fd, body + n, sizeof body - 1 - (size_t)n, 0)) > 0) n += (int)k;
  close(fd); body[n] = 0;
  if (!(b = strstr(body, "\r\n\r\n"))) return -1;
  snprintf(head, sizeof head, "%.*s", (int)(b - body), body);
  n -= (int)(b + 4 - body); memmove(body, b + 4, (size_t)n + 1);
  return n;
}
static const char *beside(const char *way, const char *name) { static char u[300]; snprintf(u, sizeof u, "%.*s/%s", (int)(strrchr(way, '/') - way), way, name); return u; }
static int film(int from, int n) { for (int i = 0; i < n; i++) if ((unsigned char)body[i] != (((i + from) * 7 + (i + from) / 251) & 255)) return 0; return 1; }
static int until(int state, int why, int seconds) {
  for (int i = 0; i < seconds * 20; i++) { int w = 0; if (nord_all_state(&w) == state && (!why || w == why)) return 1; usleep(50000); }
  return 0;
}
static int take(void *u, const char *d, size_t n) { (void)d; *(size_t *)u += n; return 1; }

static void works(void) {
  char way[4400], again[4400], final[300], *t;
  size_t got = 0;
  int st = 0, n, in, out;
  LiveLook l;
  NetStream r;
  t = net_download(at("/hello"), 5); lines(&in, &out);
  check("off: the normal way", t && !strcmp(t, "hello") && out == 1 && !in); free(t); wentIn(NULL, 0);
  live_relay_way(at("/film"), "", way, sizeof way);
  check("off: the TV gets the address itself", !strcmp(way, at("/film")));
  live_relay_ask(way, sizeof way); check("off: the plugins go by themselves", !way[0]);
  nord_all(1);
  t = net_download(at("/hello"), 5); wentIn("on: a request goes through Nord at once", t && !strcmp(t, "hello")); free(t);
  check("it is up", until(NORD_UP, 0, 5));
  t = net_post_st(at("/echo"), 5, (const char *const[]){ "X-Mine: a", NULL }, "{1}", &st); wentIn("what is sent as well", t && st == 200 && !strcmp(t, "POST|a|{1}")); free(t);
  t = net_erase(at("/echo"), 5, NULL, &st); wentIn("and what is deleted", st == 200); free(t);
  st = net_url_final(at("/away"), 5, final, sizeof final); wentIn("where an address leads", st && !strcmp(final, at("/film")));
  net_stream(at("/film"), NULL, 100, 0, 5000, take, NULL, &got, &r, NULL, 0); wentIn("a film in our own player", got == 2999900);
  net_measure_throughput(at("/film"), NULL, 2, 0, 500000, NULL, &st, 1, NULL, NULL, 0); wentIn("the speed test of a source", 1);

  check("a film for the TV's player", live_relay_way(at("/film"), "X-Mine: a\n", way, sizeof way) && !strncmp(way, "http://127.0.0.1:", 17) && !strstr(way, "film"));
  live_relay_way(at("/film"), "X-Mine: a\n", again, sizeof again); check("keeps its address", !strcmp(way, again));
  n = tv(way, ""); wentIn("comes whole", n == 3000000 && film(0, n) && strstr(head, "video/x-matroska") && strstr(head, "Accept-Ranges: bytes"));
  n = tv(way, "Range: bytes=2000000-\r\n"); wentIn("or from the middle", n == 1000000 && film(2000000, n) && strstr(head, "bytes 2000000-2999999/3000000"));
  live_relay_way(at("/cut"), "", way, sizeof way); n = tv(way, ""); wentIn("one that breaks off goes on", n == 3000000 && film(0, n));
  live_relay_way(at("/away"), "", way, sizeof way); n = tv(way, "Range: bytes=0-\r\n"); wentIn("one behind a redirect", n == 3000000 && strstr(head, "206"));
  live_relay_way(at("/sub.srt"), "", way, sizeof way); n = tv(way, ""); wentIn("a subtitle", n > 20 && strstr(way, "p0.srt") && strstr(body, "Hi"));

  for (int k = 0; k < 2; k++) {
    live_relay_way(at(k ? "/hidden" : "/main.m3u8"), "", way, sizeof way); n = tv(way, "");
    wentIn(k ? "one that doesn't say so in its name" : "a playlist", n > 0 && strstr(head, "mpegurl") && strstr(body, "\n2.m3u8\n") && strstr(body, "URI=\"1.m3u8\"") && !strstr(body, "http"));
    n = tv(beside(way, "2.m3u8"), ""); wentIn("its pieces", n > 0 && !strstr(body, "http") && strstr(body, "URI=\"p1.bin\"") && strstr(body, "URI=\"p2.mp4\"") && strstr(body, "\np4.ts\n"));
    n = tv(beside(way, "p4.ts"), ""); wentIn("and one of them", n == 1000);
  }
  live_relay_way(at("/film.mpd"), "", way, sizeof way); n = tv(way, "");
  check("a list we can't rewrite never reaches the TV", n == 0 && strstr(head, "503")); wentIn(NULL, 0);
  check("nor does one on the disk", !live_relay_way("file:///tmp/a.m3u8", "", way, sizeof way) && !way[0]);
  check("nor another kind of address", !live_relay_way("rtmp://a.b/c", "", way, sizeof way));
  check("this machine is left alone", live_relay_way("http://127.0.0.1:2742/x", "", way, sizeof way) && !strcmp(way, "http://127.0.0.1:2742/x"));
  st = live_relay_look(at("/main.m3u8"), "", "/tmp/nord-all-look.m3u8", &l); wentIn("a channel", st && l.relay[0] && !l.file[0]);
  n = tv(l.relay, ""); st = tv(beside(l.relay, "2.m3u8"), ""); wentIn("has its pieces through the app too", n > 0 && st > 0 && !strstr(body, "http"));

  // Closed to everybody but the UK, while everything goes through Sweden.
  st = live_relay_look(at("/uk.m3u8"), "", NULL, &l); wentIn("a channel of the UK turns Sweden away", !st && l.shut && live_relay_was_shut(at("/other")) && !live_relay_was_shut("http://a.b/uk"));
  st = live_relay_abroad(at("/uk.m3u8"), "", "UK", &l); wentIn("and comes through the UK", st && l.relay[0]);
  n = tv(l.relay, ""); st = tv(beside(l.relay, "p0.ts"), ""); wentIn("with its pieces", n > 0 && st == 1000 && body[0] == 'B' && !strstr(body, "http"));
  t = net_download(at("/uk.m3u8"), 5); wentIn("and everything else still goes through Sweden", !t); free(t);

  live_relay_ask(way, sizeof way); setenv("THROUGH", way, 1); setenv("WORLD", world, 1);
  st = system("node tests/nord_all.cjs"); wentIn("the plugin service asks the app", st == 0);
}
static void home(void) {
  check("192.168.1.4 and nas.local are at home", net_is_home("http://192.168.1.4:11470/a") == 1 && net_is_home("http://nas.local/") == 1 && net_is_home("http://nas:80/") == 1 && net_is_home("http://172.20.0.1/") == 1 && net_is_home("http://[fd00::1]/") == 1);
  check("the world is not", !net_is_home("https://api.trakt.tv/") && !net_is_home("http://8.8.8.8/") && !net_is_home("http://172.32.0.1/") && !net_is_home("http://10.evil.example/") && !net_is_home("http://a@1.2.3.4/") && !net_is_home("http://127.0.0.1.evil.example/"));
  check("this machine is", net_is_home("http://127.0.0.1:2742/x") == 2 && net_is_home("http://localhost/") == 2);
}
static pid_t nord(void) {
  pid_t p = fork();
  if (!p) { char *a[] = { "python3", "tests/nord.py", getenv("NORD_DIR"), getenv("NORD_PORT"), getenv("NORD_API"), "", getenv("NORD_SE"), NULL }; execvp(a[0], a); _exit(1); }
  return p;
}
static void gone(void) {
  char way[4400], *t;
  int in, out, in2, out2, n, pipefd = -1;
  pid_t p;
  unsigned ups = nord_all_ups();
  (void)pipefd;
  live_relay_way(at("/film"), "", way, sizeof way);
  lines(&in, &out);
  kill(atoi(getenv("NORD_PID")), SIGTERM); usleep(300000);
  for (int i = 0; i < 12 && nord_all_state(NULL) != NORD_DOWN; i++) { t = net_download(at("/hello"), 3); if (t) check("nothing may come", 0); free(t); usleep(800000); }
  check("without Nord it is down", until(NORD_DOWN, 0, 10));
  t = net_download(at("/hello"), 3); check("and nothing comes", !t); free(t);
  n = tv(way, ""); check("no film either", n <= 0);
  lines(&in2, &out2); check("because nothing was sent, not even straight", in2 == in && out2 == out);
  p = nord();
  check("it comes back by itself", until(NORD_UP, 0, 40) && nord_all_ups() > ups);
  wentIn(NULL, 0); t = net_download(at("/hello"), 5); wentIn("and so does everything", t != NULL); free(t);
  nord_all_pause();
  t = net_download(at("/hello"), 5); lines(&in, &out); check("left out when asked: the normal way", t && out > out2 && nord_all_paused() && !nord_all_on()); free(t);
  nord_all_again(); wentIn(NULL, 0); t = net_download(at("/hello"), 5); wentIn("and back", t && nord_all_on()); free(t);
  nord_login(""); t = net_download(at("/hello"), 3); check("without the login nothing goes", !t && until(NORD_DOWN, NORD_NO_LOGIN, 2)); free(t);
  nord_login("abcdefghijklmnopqrstuvwx zyxwvutsrqponmlkjihgfedc"); check("with it again it does", until(NORD_UP, 0, 10));
  nord_all(0); wentIn(NULL, 0); t = net_download(at("/hello"), 5); check("off is off", t && !nord_all_on() && !wentIn(NULL, 0)); free(t);
  kill(p, SIGTERM);
}
int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  setvbuf(stdout, NULL, _IONBF, 0);
  snprintf(world, sizeof world, "http://127.0.0.1:%s", getenv("NV_WORLD"));
  if (!mode[0]) { home(); works(); gone(); }
  else {
    int in, out, in2, out2; char *t;
    lines(&in, &out);
    nord_all(1); t = net_download(at("/hello"), 5);
    lines(&in2, &out2);
    check(mode[0] == 'r' ? "a login that is refused: down, and nothing is sent" : "somebody else in between: down, and nothing is sent", !t && until(NORD_DOWN, mode[0] == 'r' ? NORD_REFUSED : 0, 15) && in == in2 && out == out2);
  }
  _exit(bad);                     // as net_leave: threads of the network are still at it
}
