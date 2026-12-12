#include <ass/ass.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { int n, minx, maxx, miny, maxy; unsigned long area; } Frame;

static Frame frame_(ASS_Renderer *r, ASS_Track *t, long long ms) {
  ASS_Image *im; int changed = 0; Frame q = {0, 100000, -100000, 100000, -100000, 0};
  im = ass_render_frame(r, t, ms, &changed);
  for (; im; im = im->next) {
    q.n++;
    if (im->dst_x < q.minx) q.minx = im->dst_x;
    if (im->dst_x + im->w > q.maxx) q.maxx = im->dst_x + im->w;
    if (im->dst_y < q.miny) q.miny = im->dst_y;
    if (im->dst_y + im->h > q.maxy) q.maxy = im->dst_y + im->h;
    q.area += (unsigned long)im->w * (unsigned long)im->h;
  }
  return q;
}

int main(int argc, char **argv) {
  ASS_Library *lib; ASS_Renderer *r; ASS_Track *t;
  Frame a, b, c;
  assert(argc == 2);
  lib = ass_library_init(); assert(lib);
  r = ass_renderer_init(lib); assert(r);
  ass_set_frame_size(r, 1280, 720); ass_set_storage_size(r, 1280, 720);
  ass_set_shaper(r, ASS_SHAPING_COMPLEX);
  ass_set_fonts(r, NULL, "Arial", ASS_FONTPROVIDER_AUTODETECT, NULL, 1);
  t = ass_read_file(lib, argv[1], "UTF-8"); assert(t);
  a = frame_(r, t, 500); b = frame_(r, t, 2500); c = frame_(r, t, 4500);
  /* The six overlapping lines become libass images; the vector must not be
   * empty and the moving scene must change box between instants. */
  assert(a.n > 0 && b.n > 0 && c.n > 0);
  assert(a.area > 0 && b.area > 0 && c.area > 0);
  assert(a.minx != b.minx || a.maxx != b.maxx || a.miny != b.miny || a.maxy != b.maxy);
  printf("ass_libass: t0.5=%d t2.5=%d t4.5=%d area=%lu/%lu/%lu\n",
         a.n, b.n, c.n, a.area, b.area, c.area);
  ass_free_track(t); ass_renderer_done(r); ass_library_done(lib); return 0;
}
