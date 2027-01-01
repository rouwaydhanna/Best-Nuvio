// The playlists of channels the TV trips over (live_relay.c): addresses made whole, what goes
// and what stays, and the door on this machine the TV comes to. Pretend network.
#include "live_relay.h"
#include "net.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int bad;
static void check(const char *what, int ok) { printf("  %-66s %s\n", what, ok ? "ok" : "FAILED"); bad += !ok; }

static char jwt[2100];
static int asked, sick;
static char sawHeader[200];
static const char MAIN[] =
  "\xEF\xBB\xBF#EXTM3U\r\n#EXT-X-VERSION:5\r\n"
  "#EXT-X-MEDIA:TYPE=SUBTITLES,GROUP-ID=\"subs\",NAME=\"English\",URI=\"sub/a.m3u8?j=%s\"\r\n"
  "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"audio\",NAME=\"Swedish, original\",DEFAULT=YES,URI=\"audio/lang(sv)/a.m3u8?j=%s\"\r\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=1000,CODECS=\"avc1.64001F,mp4a.40.2\",AUDIO=\"audio\",SUBTITLES=\"subs\",PROGRAM-ID=1\r\n"
  "v(1)/low.m3u8?j=%s\r\n"
  "#EXT-X-I-FRAME-STREAM-INF:BANDWIDTH=10,URI=\"i.m3u8\"\r\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=3000,SUBTITLES=\"subs\",CLOSED-CAPTIONS=NONE,AUDIO=\"audio\"\r\n"
  "v(1)/high.m3u8?j=%s\r\n";
static const char PIECES[] =
  "#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXT-X-MEDIA-SEQUENCE:7\n"
  "#EXT-X-KEY:METHOD=AES-128,URI=\"../key.bin\",IV=0x01\n#EXTINF:5,\nseg7.ts\n"
  "#EXT-X-DISCONTINUITY\n#EXT-X-MAP:URI=\"/init.mp4\"\n#EXTINF:5,\nhttps://cdn.example/seg8.ts\n#EXT-X-PART:DURATION=1,URI=\"p.ts\"\n#PLUTO-VERSION:1\n";

char *net_download_page(const char *url, int seconds, const char *const *headers, long max, int *status, char *final, unsigned sizeFinal) {
  char *r = NULL;
  (void)seconds; (void)max;
  asked++; *status = 200;
  snprintf(sawHeader, sizeof sawHeader, "%s", headers[0] ? headers[0] : "");
  snprintf(final, sizeFinal, "%s", url);
  if (strstr(url, "jmp.example")) { snprintf(final, sizeFinal, "https://tv.example/ch/1/master.m3u8?j=%s", jwt); if (asprintf(&r, MAIN, jwt, jwt, jwt, jwt) < 0) r = NULL; }
  else if (strstr(url, "plain.example")) r = strdup("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1\nlow.m3u8\n");
  else if (strstr(url, "gone.example")) { *status = 404; r = strdup("no"); }
  else if (strstr(url, "shut.example")) { *status = 403; r = strdup("no"); }
  else if (strstr(url, "page.example")) { snprintf(final, sizeFinal, "https://other.example/"); r = strdup("<html>"); }
  else if (strstr(url, "down.example")) *status = 0;
  else if (sick) { *status = 500; r = strdup("sick"); }
  else r = strdup(PIECES);
  return r;
}
static char *get(const char *url) {         // what the TV would hear, body only
  static char b[20000];
  struct sockaddr_in a; int p = atoi(strrchr(url, ':') + 1), fd = socket(AF_INET, SOCK_STREAM, 0), n = 0; ssize_t k; char *body;
  memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  b[0] = 0;
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return b; }
  dprintf(fd, "GET %s HTTP/1.1\r\nHost: x\r\n\r\n", strchr(strstr(url, "://") + 3, '/'));
  while ((k = recv(fd, b + n, sizeof b - 1 - (size_t)n, 0)) > 0) n += (int)k;
  close(fd); b[n] = 0;
  body = strstr(b, "\r\n\r\n");
  return strstr(b, "200 OK") && body ? body + 4 : strcpy(b, "");
}
static char *nth(const char *url, int i) { static char u[300]; snprintf(u, sizeof u, "%.*s/%d.m3u8", (int)(strrchr(url, '/') - url), url, i); return u; }

int main(void) {
  char at[4096], first[4096], *b;
  memset(jwt, 'x', sizeof jwt - 1);
  printf("which ones are taken:\n");
  check("a plain channel keeps its own address", live_relay_address("https://plain.example/a.m3u8", "", at, sizeof at) && !strcmp(at, "https://plain.example/a.m3u8"));
  asked = 0; live_relay_address("https://plain.example/b.m3u8", "", at, sizeof at);
  check("its server is not asked again", !asked);
  live_relay_address("http://box.example/user/word/1.ts", "", at, sizeof at);
  check("one that is no playlist is not touched", !asked && !strcmp(at, "http://box.example/user/word/1.ts"));
  check("one that is gone says so", !live_relay_address("https://gone.example/a.m3u8", "", at, sizeof at));
  check("one that refuses us is left to the TV", live_relay_address("https://shut.example/a.m3u8", "", at, sizeof at) && strstr(at, "shut.example"));
  check("so is one that doesn't answer", live_relay_address("https://down.example/a.m3u8", "", at, sizeof at) && strstr(at, "down.example"));
  check("and one that leads to a web page", live_relay_address("https://page.example/a.m3u8", "", at, sizeof at) && strstr(at, "page.example"));
  check("a winding one gets a short address here", live_relay_address("https://jmp.example/1.m3u8", "Referer: https://r.example\n", at, sizeof at) && !strncmp(at, "http://127.0.0.1:", 17) && strlen(at) < 64);
  snprintf(first, sizeof first, "%s", at);

  printf("\nthe main list:\n");
  b = get(at);
  check("it starts as a playlist", !strncmp(b, "#EXTM3U\n", 8));
  check("no long address is left", !strstr(b, "xxxx"));
  check("no subtitles, and no quality that asks for them", !strstr(b, "SUBTITLES") && !strstr(b, "CLOSED") && !strstr(b, "I-FRAME"));
  check("the sound has its list", strstr(b, "NAME=\"Swedish, original\",DEFAULT=YES,URI=\"1.m3u8\"\n") != NULL);
  check("so has each quality", strstr(b, "AUDIO=\"audio\",PROGRAM-ID=1\n2.m3u8\n") && strstr(b, "BANDWIDTH=3000,AUDIO=\"audio\"\n3.m3u8\n"));

  printf("\nthe pieces:\n");
  b = get(nth(first, 2));
  check("the channel's headers go along", !strcmp(sawHeader, "Referer: https://r.example"));
  check("pieces have whole addresses", strstr(b, "\nhttps://tv.example/ch/1/v(1)/seg7.ts\n") && strstr(b, "\nhttps://cdn.example/seg8.ts\n"));
  check("so have the key and the start", strstr(b, "METHOD=AES-128,URI=\"https://tv.example/ch/1/key.bin\",IV=0x01\n") && strstr(b, "MAP:URI=\"https://tv.example/init.mp4\"\n"));
  check("the cut between programs stays, half pieces go", strstr(b, "#EXT-X-DISCONTINUITY\n") && !strstr(b, "PART") && !strstr(b, "PLUTO"));
  sick = 1;
  check("one miss of the server is covered", strstr(get(nth(first, 2)), "seg7.ts") != NULL);
  check("the second one is not", !get(nth(first, 2))[0]);
  sick = 0;

  printf("\nthe door:\n");
  check("a list that isn't there", !get(nth(first, 9))[0]);
  { char u[300]; snprintf(u, sizeof u, "%.*s/aaaaaaaaaaaaaaaa/0.m3u8", (int)(strchr(first + 7, '/') - first), first); check("another word doesn't open it", !get(u)[0]); }
  for (int i = 0; i < 4; i++) live_relay_address("https://jmp.example/1.m3u8", "", at, sizeof at);
  check("four channels later the first is forgotten", !get(first)[0] && get(at)[0]);
  printf("\n%s\n", bad ? "FAILED" : "all ok");
  return bad != 0;
}
