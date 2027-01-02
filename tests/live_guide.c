#include "live_guide.h"
#include "net.h"
#include "data.h"
#include "stalker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>
static const char *dir;
static int bad, n;
#define OK(c) do { n++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
int profiles_active(void) { return 1; }
char *data_path(char *d, unsigned size, const char *name) { snprintf(d, size, "%s/%s", dir, name); return d; }
int data_write(const char *name, const char *t) { char p[300]; FILE *f = fopen(data_path(p, sizeof p, name), "w"); fputs(t, f); fclose(f); return 1; }
char *data_read(const char *name) { char p[300], *b; size_t k; FILE *f = fopen(data_path(p, sizeof p, name), "r"); if (!f) return NULL; b = calloc(1, 1 << 16); k = fread(b, 1, (1 << 16) - 1, f); b[k] = 0; fclose(f); return b; }
void data_fs_lock(void) {} void data_fs_free(void) {} void data_mark_dirty(int l) { (void)l; }
static char body[1 << 20]; static size_t bodyN; static int asked, piece = 5; static char last[300];
int net_stream(const char *url, const char *const *h, long long from, long long to, unsigned long ms, int (*take)(void *, const char *, size_t),
               int (*stop)(void *), void *u, NetStream *r, char *final, unsigned sf) {
  (void)h; (void)from; (void)to; (void)ms; (void)stop; (void)final; (void)sf; asked++; usleep(20000); snprintf(last, sizeof last, "%s", url);
  r->status = 200; if (!strstr(url, "SE1")) { r->status = 404; return 0; }
  for (size_t i = 0; i < bodyN; i += (size_t)piece) if (!take(u, body + i, bodyN - i < (size_t)piece ? bodyN - i : (size_t)piece)) return 0;
  return 1; }
char *net_download_st(const char *u, int s, const char *const *h, int *st) { (void)u; (void)s; (void)h; (void)st; return NULL; }
void stalker_set_portal(const char *p) { (void)p; } void stalker_set_mac(const char *m) { (void)m; } void stalker_forget(void) {}
int stalker_resolve_cmd(const char *c, char *u, unsigned s) { (void)c; (void)u; (void)s; return 0; }
int stalker_all(void (*t)(void *, const char *, const char *, const char *, const char *, const char *), void *u) { (void)t; (void)u; return 0; }

static char *stamp(time_t t, int hours, char *d) {     // the same moment, written in another time zone
  struct tm m; time_t x = t + hours * 3600; gmtime_r(&x, &m); strftime(d, 40, "%Y%m%d%H%M%S", &m); sprintf(d + 14, " %c%02d00", hours < 0 ? '-' : '+', abs(hours)); return d; }
static void prog(char *x, const char *id, time_t a, time_t b, int zone, const char *in) {
  char s[40], e[40]; sprintf(x + strlen(x), "<programme start=\"%s\" stop=\"%s\" channel=\"%s\">%s</programme>\n", stamp(a, zone, s), stamp(b, zone, e), id, in); }
int main(int argc, char **argv) {
  static char x[1 << 18]; char path[300], gz[300], text[700]; time_t now = time(NULL) / 60 * 60;
  LiveSource s; LiveList *l; LiveGuide *g; const LiveProg *p; int k, c, se;
  dir = argc > 1 ? argv[1] : ".";
  data_path(path, sizeof path, "live-list-1.txt");
  { FILE *f = fopen(path, "w");
    fputs("http://h/1\tSVT1 HD\tSweden\tSVT1.se@SD\t\t\t\nhttp://h/2\tSVT Barn/SVT24\tSweden\t\t\t\t\n"
          "https://jmp2.uk/plu-0123456789abcdef01234567.m3u8\tPluto Film\tSweden\t\t\t\t\nhttp://h/4\tTV2\tDenmark\t\t\t\t\nhttp://h/5\tTV2\tNorway\t\t\t\t\nhttp://h/6\tNothing\tSweden\t\t\t\t\n", f); fclose(f); }
  memset(&s, 0, sizeof s); s.id = 1; s.kind = LS_LINK; l = live_build(&s, 1); OK(l && l->n == 6);
  strcpy(x, "<?xml version=\"1.0\"?><tv>\n<channel id=\"[SVT1HD].SVT1.HD.se\"><icon src=\"a\"/><display-name lang=\"en\">[SVT1HD] SVT1 HD</display-name></channel>"
            "<channel id=\"[COMSVHD].x.se\"><display-name>[COMSVHD] SVTB/SVT24 HD</display-name></channel>"
            "<channel id=\"0123456789abcdef01234567\"><display-name>Another name</display-name></channel><channel id=\"[TV2DEN].TV2.se\"><display-name>[TV2DEN] TV2</display-name></channel>"
            "<channel id=\"other\"><display-name>Not ours</display-name></channel>");
  prog(x, "[SVT1HD].SVT1.HD.se", now + 3600, now + 7200, 1, "<title>Next &amp; last</title>");
  prog(x, "[SVT1HD].SVT1.HD.se", now - 1800, now + 3660, 1, "<title lang=\"sv\">V\xc3\xa4" "der &#8211; nu</title><desc lang=\"sv\">It is\n  told &quot;here&quot;.</desc><date>2002</date><category>Movie</category><category>Drama</category>");
  prog(x, "[SVT1HD].SVT1.HD.se", now - 9000, now - 1800, 1, "<title>Over</title>");
  prog(x, "[SVT1HD].SVT1.HD.se", now + 90 * 3600, now + 91 * 3600, 1, "<title>Far away</title>");
  prog(x, "[COMSVHD].x.se", now - 60, now + 60, -5, "<title>News</title><category lang=\"sv\">News</category>");
  prog(x, "0123456789abcdef01234567", now - 60, now + 600, 0, "<title>Show</title><episode-num system=\"onscreen\">S02E11</episode-num><episode-num system=\"xmltv_ns\">1 . 10 . 0/1</episode-num><category>Series</category><category>Drama</category>");
  prog(x, "other", now - 60, now + 600, 0, "<title>Never kept</title>");
  strcat(x, "</tv>");
  data_path(path, sizeof path, "g.xml"); { FILE *f = fopen(path, "w"); fputs(x, f); fclose(f); }
  data_path(gz, sizeof gz, "g.xml.gz"); { gzFile f = gzopen(gz, "wb"); gzputs(f, x); gzclose(f); }
  se = live_country_of_code("SE");
  for (int round = 0; round < 2; round++) {
    const char *file = round ? gz : path;
    g = live_guide_read(l, &file, &se, 1, now); OK(g != NULL); live_guide_use(g, l);
    OK(live_guide_channels() == 3);
    OK(live_progs(0, &p) == 2 && !strcmp(live_prog_title(&p[0]), "V\xc3\xa4" "der \xe2\x80\x93 nu") && p[0].year == 2002 && p[0].kind == LK_FILM);
    OK((time_t)p[0].start == now - 1800 && (time_t)p[0].stop == now + 3600 && !strcmp(live_prog_title(&p[1]), "Next & last"));
    OK(live_prog_at(0, now) == 0 && live_prog_at(0, now + 3600) == 1 && live_prog_at(0, now + 7200) == -1);
    OK(live_prog_text(&p[0], text, sizeof text) && !strcmp(text, "It is told \"here\".")); OK(!live_prog_text(&p[1], text, sizeof text));
    OK(live_progs(1, &p) == 1 && p[0].kind == LK_NEWS && (time_t)p[0].start == now - 60);
    OK(live_progs(2, &p) == 1 && p[0].season == 2 && p[0].episode == 11 && p[0].kind == LK_SERIES);
    for (int i = 0; i < l->n; i++) if (l->group[l->chan[i].group].country != se || !strcmp(LIVE_TEXT(l, l->chan[i].name), "Nothing")) OK(live_progs(i, &p) == 0);
  }
  // Guides that shorten a name, or put their country in it.
  { static const char *const in[][4] = { { "NO", "NRK1", "NRK1.Norway.(NO,nb-NO).no", "NRK1 Norway (NO,nb-NO)" }, { "UK", "BBC One Yorkshire", "BBC.One.Yorks.HD.uk", "BBC One Yorks HD" },
      { "UK", "BBC One", "BBC.One.Lon.HD.uk", "BBC One Lon HD" }, { "UK", "BBC One East", "BBC.One.EastHD.uk", "BBC One EastHD" }, { "UK", "Sky Sports F1", "SkySp.F1.HD.uk", "SkySp F1 HD" },
      { "UK", "BBC One North East & Cumbria", "BBC.One.NE.and.C.HD.uk", "BBC One NE and C HD" }, { "UK", "U&Dave", "U.and.Dave.HD.uk", "U and Dave HD" }, { "NO", "TV2", "TV2.Denmark.(DK,DA).no", "TV2 Denmark (DK,DA)" } };
    for (unsigned i = 0; i < 8; i++) {
      int land = live_country_of_code(in[i][0]); LiveList *m; char y[1200]; FILE *f; const char *file = path;
      char lp[300]; LiveSource t = s; t.id = 2; data_path(lp, sizeof lp, "live-list-2.txt");
      f = fopen(lp, "w"); fprintf(f, "http://h/1\t%s\t%s\t\t\t\t\n", in[i][1], live_country_name(land)); fclose(f);
      m = live_build(&t, 1); OK(m && m->n == 1); if (!m) continue;
      sprintf(y, "<tv><channel id=\"%s\"><display-name>%s</display-name></channel>", in[i][2], in[i][3]); prog(y, in[i][2], now - 60, now + 600, 0, "<title>On</title>"); strcat(y, "</tv>");
      f = fopen(path, "w"); fputs(y, f); fclose(f);
      g = live_guide_read(m, &file, &land, 1, now); live_guide_use(g, m);
      if (live_guide_channels() != (i != 7)) printf("  %s\n", in[i][2]);
      OK(live_guide_channels() == (i != 7)); live_guide_use(NULL, NULL); live_free(m); } }
  // Cut anywhere: no harm.
  for (k = 0; k < (int)strlen(x); k += 41) { const char *f = path; FILE *o = fopen(path, "w"); fwrite(x, 1, (size_t)k, o); fclose(o);
    g = live_guide_read(l, &f, &se, 1, now); OK(g != NULL); live_guide_use(g, l); }
  live_guide_use(NULL, NULL); live_free(l); OK(live_guide_channels() == 0);

  // The way of the app: from the disk at once, from the net when it is old, and kept.
  { FILE *f = fopen(gz, "rb"); bodyN = fread(body, 1, sizeof body, f); fclose(f); }
  data_write("live-sources-p1.txt", "source\t1\t1\thttps://example.com/l.m3u\t\t\t\t\t99999999999\t6\n");
  live_store_start(); live_guide_start();
  { int early = 0;                         // those of the first country are there while the others are read
    for (c = 0; c < 6000 && (!live_guide_channels() || live_guide_busy()); c++) {
      live_store_pump();
      live_guide_pump();
      if (live_guide_busy() && live_guide_channels() && !early) { early = 1; OK(live_progs(0, &p) == 2 && live_prog_text(&p[0], text, sizeof text) && !strcmp(text, "It is told \"here\".")); }
      usleep(1000);
    }
    OK(early); }
  OK(live_guide_channels() == 3 && live_progs(0, &p) == 2);       // Pluto for Sweden, and one a country
  OK(asked == 4); OK(live_prog_text(&p[0], text, sizeof text));
  live_guide_stop(); live_guide_pump(); OK(!live_progs(0, &p));
  asked = 0; live_guide_start();
  for (c = 0; c < 300; c++) { live_store_pump(); live_guide_pump(); usleep(1000); }
  OK(live_guide_channels() == 3 && asked == 0 && live_progs(0, &p) == 2 && !strcmp(live_prog_title(&p[1]), "Next & last"));
  live_guide_stop(); live_store_stop(); live_guide_pump(); live_store_pump();
  if (bad) printf("%d of %d failed\n", bad, n); else printf("live_guide: all %d fine\n", n);
  return bad != 0;
}
