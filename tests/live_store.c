#include "live_store.h"
#include "net.h"
#include "data.h"
#include "stalker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
static const char *dir;
static int bad, n;
#define OK(c) do { n++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// ---- what the store asks of the rest of the app
static const char *page = "", *cats = "";
static int status = 200, piece = 7, refused;
int profiles_active(void) { return 1; }
char *data_path(char *d, unsigned size, const char *name) { snprintf(d, size, "%s/%s", dir, name); return d; }
int data_write(const char *name, const char *t) { char p[300]; FILE *f = fopen(data_path(p, sizeof p, name), "w"); fputs(t, f); fclose(f); return 1; }
char *data_read(const char *name) {
  char p[300]; FILE *f = fopen(data_path(p, sizeof p, name), "r"); char *b; size_t k;
  if (!f) return NULL;
  b = calloc(1, 1 << 20); k = fread(b, 1, (1 << 20) - 1, f); b[k] = 0; fclose(f); return b; }
void data_fs_lock(void) {} void data_fs_free(void) {} void data_mark_dirty(int l) { (void)l; }
int net_stream(const char *url, const char *const *h, long long from, long long to, unsigned long ms,
               int (*take)(void *, const char *, size_t), int (*stop)(void *), void *u, NetStream *r, char *final, unsigned sf) {
  (void)url; (void)h; (void)from; (void)to; (void)ms; (void)stop; (void)final; (void)sf;
  r->status = status;
  if (status != 200) return 0;
  for (size_t i = 0, l = strlen(page); i < l; i += (size_t)piece) if (!take(u, page + i, l - i < (size_t)piece ? l - i : (size_t)piece)) return 0;
  return 1; }
char *net_download_st(const char *url, int s, const char *const *h, int *st) {
  (void)s; (void)h; *st = 200;
  OK(strstr(url, "username=an%20na&password=p%26w"));
  if (refused) return strdup("{\"user_info\":{\"auth\":0}}");
  return strdup(strstr(url, "categories") ? cats : page); }
void stalker_set_portal(const char *p) { (void)p; } void stalker_set_mac(const char *m) { (void)m; } void stalker_forget(void) {}
int stalker_resolve_cmd(const char *c, char *u, unsigned s) { snprintf(u, s, "http://made/%s", c); return 1; }
int stalker_all(void (*take)(void *, const char *, const char *, const char *, const char *, const char *), void *u) {
  take(u, "SE: TV4", "", "Sverige", "ffrt 1", ""); return 1; }

static void wait_(void) { for (int i = 0; i < 2000; i++) { live_store_pump(); if (!live_store_busy() && live_scan_state(NULL) != SCAN_RUNS) return; usleep(2000); } OK(!"it never ends"); }
static int chan(const char *name) { const LiveList *l = live_list(); for (int i = 0; l && i < l->n; i++) if (!strcmp(LIVE_TEXT(l, l->chan[i].name), name)) return i; return -1; }
static ScanGroup *group(const char *key) { ScanGroup *g; int k = live_scan_groups(&g, NULL, NULL); for (int i = 0; i < k; i++) if (!strcmp(g[i].key, key)) return &g[i]; return NULL; }

static const char LIST[] =
  "\xef\xbb\xbf#EXTM3U x-tvg-url=\"https://example.com/guide.xml.gz,https://b\"\r\n"
  "#EXTINF:-1 tvg-id=\"SVT1.se@SD\" tvg-logo=\"https://x/a,b.png\" group-title=\"SE| ALLM\xc3\x84NT\",SE: SVT1 SD\r\nhttp://h/1sd\r\n"
  "#EXTINF:-1 tvg-id=\"\" group-title=\"SE| ALLM\xc3\x84NT\",SE: SVT1 FHD\r\nhttp://h/1fhd\r\n"
  "#EXTINF:-1 group-title=\"SE| ALLM\xc3\x84NT\",SE: SVT 1 HD\r\nhttp://h/1hd|User-Agent=Box&Referer=http://r/\r\n"
  "#EXTINF:-1 group-title=\"SE| ALLM\xc3\x84NT\",##### SPORT #####\r\nhttp://h/rule\r\n"
  "#EXTINF:-1 group-title=\"SE| SPORT\",SE: V Sport Golf HD\r\n#EXTVLCOPT:http-user-agent=Mozilla, yes\r\nhttp://h/golf\r\n"
  "#EXTINF:-1 group-title=\"UK| MOVIES\",UK: Film4\r\nhttp://h/film4\r\n"
  "#EXTINF:-1 group-title=\"VOD\",A film\r\nhttp://h/movie/a/b/1.mkv\r\n"
  "#EXTINF:-1 group-title=\"Radio\",Calm\r\nhttp://h/calm\r\n"
  "#EXTINF:-1 group-title=\"Radio\",Locked\r\n#KODIPROP:inputstream.adaptive.license_key=x\r\nhttp://h/locked\r\n"
  "#EXTINF:-1 group-title=\"DK| ALLE\",DK: DR1\r\nhttp://h/dr1";

int main(int argc, char **argv) {
  LivePaste p;
  const LiveList *l;
  char url[600];
  int ch, co, c, s;
  dir = argc > 1 ? argv[1] : ".";
  live_store_start(); wait_();
  OK(live_store_loaded() && !live_list() && live_sources() == 0);

  for (piece = 1; piece < 400; piece += 57) {          // whatever size the pieces come in
    page = LIST; live_paste_read("https://example.com/all.m3u", &p);
    OK(live_scan(&p)); wait_();
    OK(live_scan_state(NULL) == SCAN_READY);
    OK(live_scan_groups(NULL, &ch, &co) == 4 && ch == 5 && co == 2);
    OK(group("SE") && group("SE")->n == 2 && group("UK")->n == 1 && group("g:Radio")->n == 1 && !group("SE")->on);
    if (piece < 300) live_scan_drop();
  }
  group("SE")->on = group("DK")->on = 1;
  live_scan_keep(NULL); wait_();
  l = live_list();
  OK(l && l->n == 3 && l->nGroups == 2 && live_sources() == 1);
  OK(!strcmp(l->group[0].name, "Sweden") && !strcmp(l->group[1].name, "Denmark"));
  c = chan("SVT1"); OK(c == 0 && l->chan[c].nStreams == 3);
  s = live_stream(l, c, 0); OK(!strcmp(LIVE_TEXT(l, l->stream[s].url), "http://h/1fhd"));
  s = live_stream(l, c, 1); OK(!strcmp(LIVE_TEXT(l, l->stream[s].url), "http://h/1hd") && !strcmp(LIVE_TEXT(l, l->stream[s].agent), "Box") && !strcmp(LIVE_TEXT(l, l->stream[s].referer), "http://r/"));
  s = live_stream(l, c, 2); OK(!strcmp(LIVE_TEXT(l, l->stream[s].url), "http://h/1sd")); OK(live_stream(l, c, 3) < 0);
  OK(!strcmp(LIVE_TEXT(l, l->chan[c].gid), "SVT1.se@SD") && !strcmp(LIVE_TEXT(l, l->chan[c].logo), "https://x/a,b.png"));
  c = chan("V Sport Golf"); OK(c >= 0 && l->chan[c].kind == LK_SPORT && !strcmp(LIVE_TEXT(l, l->stream[l->chan[c].stream].agent), "Mozilla, yes"));
  OK(live_find(l, l->chan[c].key) == c && live_find(l, 12345) == -1);
  OK(!strcmp(live_source(0)->guide, "https://example.com/guide.xml.gz"));
  { LiveKey k = l->chan[0].key;                        // closed and opened again
    live_store_stop(); OK(!live_list()); live_store_start(); wait_();
    l = live_list(); OK(l && l->n == 3 && l->chan[0].key == k && live_sources() == 1); }

  // A day later: half an answer, and then none, take nothing away.
  status = 500; live_store_refresh(1); wait_(); OK(live_list()->n == 3);
  status = 200; page = "<html>closed</html>"; live_store_refresh(1); wait_(); OK(live_list()->n == 3);
  live_paste_read("https://example.com/other.m3u", &p); OK(live_scan(&p)); wait_(); OK(live_scan_state(NULL) == SCAN_EMPTY);
  status = 403; OK(live_scan(&p)); wait_(); OK(live_scan_state(NULL) == SCAN_REFUSED); live_scan_drop(); status = 200;
  // The same link again opens its groups.
  live_paste_read("https://example.com/all.m3u", &p); OK(live_scan(&p)); wait_();
  OK(live_scan_state(NULL) == SCAN_READY && group("SE")->on && !group("UK")->on);
  group("UK")->on = 1; live_scan_keep(NULL); wait_(); OK(live_sources() == 1 && live_list()->n == 4 && live_list()->chan[3].kind == LK_FILM);

  // A login, and its copies fold into the channels of the link.
  page = "[{\"num\":1,\"name\":\"SE: SVT1 4K\",\"stream_id\":77,\"stream_icon\":\"\",\"epg_channel_id\":null,\"category_id\":\"5\"},"
         "{\"name\":\"SE: Kanal 5\",\"stream_id\":\"78\",\"category_id\":\"5\"}]";
  cats = "[{\"category_id\":\"5\",\"category_name\":\"SE| SVERIGE\"}]";
  live_paste_read("http://tv.example.com:80/get.php?username=an%20na&password=p%26w&type=m3u_plus", &p);
  refused = 1; OK(live_scan(&p)); wait_(); OK(live_scan_state(NULL) == SCAN_REFUSED);
  refused = 0; OK(live_scan(&p)); wait_(); OK(live_scan_state(NULL) == SCAN_READY);
  group("SE")->on = 1; live_scan_keep(NULL); wait_(); l = live_list();
  OK(live_sources() == 2 && l->n == 5 && l->chan[chan("SVT1")].nStreams == 4);
  s = live_stream(l, chan("SVT1"), 0);
  OK(live_address(l->stream[s].source, LIVE_TEXT(l, l->stream[s].url), url, sizeof url) && !strcmp(url, "http://tv.example.com:80/live/an%20na/p%26w/77.m3u8"));
  OK(!strcmp(live_source_name(1, url, sizeof url), "tv.example.com"));
  live_paste_read("http://portal.example.com/c 00:1a:79:aa:bb:cc", &p); OK(live_scan(&p)); wait_();
  group("SE")->on = 1; live_scan_keep(NULL); wait_(); l = live_list(); s = live_stream(l, chan("TV4"), 0);
  OK(s >= 0 && live_address(l->stream[s].source, LIVE_TEXT(l, l->stream[s].url), url, sizeof url) && !strcmp(url, "http://made/ffrt 1"));
  live_source_remove(0); wait_(); OK(live_sources() == 2 && live_list()->n == 3 && chan("Film4") < 0);
  live_source_remove(0); live_source_remove(0); wait_(); OK(live_sources() == 0 && live_list()->n == 0);

  // What stays away of a group: a kind, the one-show channels, single ones, and single ones that
  // come although their group does not. The same after a day and after closing.
  page = "#EXTM3U\n#EXTINF:-1 group-title=\"SE| NYHETER\",SE: Ettan\nhttp://h/1\n#EXTINF:-1 group-title=\"SE| KIDS\",SE: Barn\nhttp://h/2\n"
         "#EXTINF:-1 group-title=\"SE| ALLT\",SE: South Park\nhttp://h/3\n#EXTINF:-1 group-title=\"SE| ALLT\",SE: Trean\nhttp://h/4\n"
         "#EXTINF:-1 group-title=\"SE| ALLT\",SE: Fyran\nhttp://h/5\n#EXTINF:-1 group-title=\"UK| KIDS\",UK: Tiny\nhttp://h/6\n#EXTINF:-1 group-title=\"UK| KIDS\",UK: Other\nhttp://h/7\n";
  live_paste_read("https://example.com/filter.m3u", &p); OK(live_scan(&p)); wait_();
  { const LiveList *a = live_scan_list(); LiveKey in, out; LiveFilter f = { 1u << LT_KIDS, 1, &in, &out, 1, 1 }, g; char *t;
    OK(a && a->n == 7 && !live_scan_but());
    for (int i = 0; i < a->n; i++) { const char *m = LIVE_TEXT(a, a->chan[i].name); if (!strcmp(m, "Tiny")) in = a->chan[i].key; if (!strcmp(m, "Fyran")) out = a->chan[i].key; if (!strcmp(m, "South Park")) OK(a->chan[i].once); }
    group("SE")->on = 1; live_scan_keep(&f); wait_(); OK(!live_scan_list());
    #define RIGHT() (live_list() && live_list()->n == 3 && chan("Ettan") >= 0 && chan("Trean") >= 0 && chan("Tiny") >= 0)
    OK(RIGHT());
    live_store_refresh(1); wait_(); OK(RIGHT());
    live_store_stop(); live_store_start(); wait_(); OK(RIGHT() && live_source(0)->but);
    t = live_filter_write(&f); live_filter_read(t, &g); free(t);
    OK(g.topics == f.topics && g.once && g.nIn == 1 && g.nOut == 1 && g.in[0] == in && g.out[0] == out); live_filter_free(&g);
    // Opened again it is as it was; only single channels; and then everything of one country.
    OK(live_scan_source(0)); wait_(); OK(live_scan_but() && group("SE")->on && !group("UK")->on);
    group("SE")->on = 0; f.nOut = 0; live_scan_keep(&f); wait_(); OK(live_list()->n == 1 && chan("Tiny") == 0);
    live_store_stop(); live_store_start(); wait_(); OK(live_list()->n == 1);
    OK(live_scan_source(0)); wait_(); OK(!group("SE")->on && !group("UK")->on);
    group("UK")->on = 1; live_scan_keep(NULL); wait_(); OK(live_list()->n == 2 && !live_source(0)->but); }
  live_source_remove(0); wait_();

  // A page that is a channel by itself.
  page = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-STREAM-INF:BANDWIDTH=1\nlow.m3u8\n"; piece = 50;
  live_paste_read("https://cam.example.com/live.m3u8", &p); OK(live_scan(&p)); wait_();
  OK(live_scan_groups(NULL, &ch, NULL) == 1 && ch == 1); live_scan_drop();

  // Twenty thousand.
  { char *big = malloc(6 << 20), *w = big; clock_t t;
    LiveSource one; char a[300], b[300]; LiveList *m; FILE *f;
    w += sprintf(w, "#EXTM3U\n");
    for (int i = 0; i < 20000; i++) w += sprintf(w, "#EXTINF:-1 tvg-id=\"c%d.%s\" tvg-logo=\"https://example.com/logos/%d.png\" group-title=\"Group %d\",Channel %d %s\nhttp://example.com/live/%d.m3u8\n",
        i / 2, i % 3 ? "us" : "se", i, i % 60, i / 2, i & 1 ? "FHD" : "HD", i);
    data_path(a, sizeof a, "big.m3u"); f = fopen(a, "w"); fwrite(big, 1, (size_t)(w - big), f); fclose(f); free(big);
    data_path(b, sizeof b, "live-list-9.txt");
    t = clock(); OK(live_read_m3u(a, b, NULL, 0) == 20000);
    memset(&one, 0, sizeof one); one.id = 9; one.kind = LS_LINK; m = live_build(&one, 1);
    OK(m && m->nStreams == 20000 && m->n >= 10000);
    printf("20,000 streams, %d channels: %.0f ms with the memory checker on\n", m ? m->n : 0, (double)(clock() - t) * 1000.0 / CLOCKS_PER_SEC);
    live_free(m); }
  live_store_stop(); live_store_pump();
  if (bad) printf("%d of %d failed\n", bad, n); else printf("live_store: all %d fine\n", n);
  return bad != 0;
}
