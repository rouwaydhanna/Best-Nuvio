// Choice of Samsung's MEDIA variant (trailer_apple.c, variantMedia), without
// network and without a TV. The master below imitates Apple's in the points that
// matter: three CDN pathways with the same variants, hvc1 wider than avc1, Dolby
// Vision, a relative URI and the I-frames group. Samsung's HLS engine hung with
// the whole master (see variantMedia's comment); here it is proved that the
// <video> receives ONE avc1 media playlist, absolute, at the ceiling.
#define __EMSCRIPTEN__ 1
#define static
#include "../src/trailer_apple.c"
#undef static
#include <assert.h>

char *data_path(char *dst, unsigned size, const char *name_str) { (void)name_str; if (size) dst[0] = 0; return NULL; }
void data_mark_dirty(int light) { (void)light; }
int settings_trailer_quality(void) { return 0; }
char *net_download_with(const char *url, int seconds, const char *const *cab) { (void)url; (void)seconds; (void)cab; return NULL; }

static const char *MASTER =
  "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-INDEPENDENT-SEGMENTS\n"
  "#EXT-X-CONTENT-STEERING:PATHWAY-ID=\"ap\",SERVER-URI=\"data:application/vnd.apple.steering-list;base64,e30=\"\n"
  "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"en\",DEFAULT=YES,URI=\"https://cdn/a.m3u8\"\n"
  "#EXT-X-I-FRAME-STREAM-INF:BANDWIDTH=63951,CODECS=\"avc1.64001f\",RESOLUTION=556x232,URI=\"https://cdn/iframe.m3u8\"\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=422773,CODECS=\"avc1.64001f,mp4a.40.29\",RESOLUTION=554x232,AUDIO=\"a\",PATHWAY-ID=\"ap\"\n"
  "https://vod-ap/avc-554.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=4698088,CODECS=\"avc1.640020,mp4a.40.2\",RESOLUTION=1482x620,AUDIO=\"a\",PATHWAY-ID=\"ap\"\n"
  "https://vod-ap/avc-1482.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=10609037,CODECS=\"avc1.640028,mp4a.40.2\",RESOLUTION=1920x804,AUDIO=\"a\",PATHWAY-ID=\"ap\"\n"
  "https://vod-ap/avc-1920.m3u8\r\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=20000000,CODECS=\"hvc1.2.20000000.L150.B0,mp4a.40.2\",RESOLUTION=3840x1608,AUDIO=\"a\",PATHWAY-ID=\"ap\"\n"
  "https://vod-ap/hvc-3840.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=25000000,CODECS=\"dvh1.05.06,mp4a.40.2\",RESOLUTION=3840x1608,AUDIO=\"a\",PATHWAY-ID=\"ap\"\n"
  "https://vod-ap/dv-3840.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=1000000,CODECS=\"avc1.640028,mp4a.40.2\",RESOLUTION=1280x536,AUDIO=\"a\",PATHWAY-ID=\"fa\"\n"
  "relativa-1280.m3u8\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=10609037,CODECS=\"avc1.640028,mp4a.40.2\",RESOLUTION=1920x804,AUDIO=\"a\",PATHWAY-ID=\"fa\"\n"
  "https://vod-fa/avc-1920.m3u8\n";

static const char *SO_HEVC =
  "#EXTM3U\n"
  "#EXT-X-STREAM-INF:BANDWIDTH=1,CODECS=\"hvc1.2.4.L123.B0\",RESOLUTION=1186x496\n"
  "https://vod/hvc-1186.m3u8\n";

static int failures;
static void check(const char *name_str, int ok) { printf("%s %s\n", ok ? "ok " : "FALHOU", name_str); if (!ok) failures++; }

int main(void) {
  char u[600];
  check("sem teto: avc1 mais largo, primeiro pathway, sem \\r",
          variantMedia(MASTER, 0, u, sizeof u) && !strcmp(u, "https://vod-ap/avc-1920.m3u8"));
  check("avc1 ganha de hvc1 mais largo e Dolby Vision fica fora", !strstr(u, "hvc") && !strstr(u, "dv-"));
  check("teto 720: cabe em 1280 e URI relativa e descartada",
          variantMedia(MASTER, 720, u, sizeof u) && !strcmp(u, "https://vod-ap/avc-554.m3u8"));
  check("teto 1080 cabe em 1920", variantMedia(MASTER, 1080, u, sizeof u) && !strcmp(u, "https://vod-ap/avc-1920.m3u8"));
  check("nunca devolve o master nem playlist de I-frames", !strstr(u, "iframe") && strncmp(u, "https://play-edge", 17));
  check("so hvc1: usa hvc1", variantMedia(SO_HEVC, 0, u, sizeof u) && !strcmp(u, "https://vod/hvc-1186.m3u8"));
  check("master vazio ou nulo: nada", !variantMedia("#EXTM3U\n", 0, u, sizeof u) && !variantMedia(NULL, 0, u, sizeof u));
  puts(failures ? "trailerapple-midia: FALHOU" : "trailerapple-midia: tudo ok");
  return failures ? 1 : 0;
}
