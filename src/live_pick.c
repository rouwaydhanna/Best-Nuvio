// See live_pick.h.
#include "live_pick.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { LiveKey key; short group; unsigned char topic, once; signed char own; } Ch;   // own: 1 in, -1 out, 0 as the rest says
static Ch *ch;
static int nCh, copies, nG, nWant, nOnce, nKind;
static ScanGroup *grp;                   // as the store has them
static int *order;                       // the order on screen
static LiveFilter f;                     // topics and once; the single ones are in `own`
static int ofTopic[LT_N], kinds[LT_N];

static int rule(const Ch *c) { return grp[c->group].on && !(f.topics >> c->topic & 1) && !(f.once && c->once); }
static int wanted(const Ch *c) { return c->own ? c->own > 0 : rule(c); }

static void count(void) {
  int none = !live_pick_groups_on();       // before the first country the kinds tell of the whole list
  nWant = nOnce = 0;
  memset(ofTopic, 0, sizeof ofTopic);
  for (int i = 0; i < nG; i++) grp[i].n = 0;
  for (int i = 0; i < nCh; i++) {
    const Ch *c = &ch[i];
    int on = none || grp[c->group].on, kind = !(f.topics >> c->topic & 1), once = !(f.once && c->once);
    nWant += wanted(c);
    if (kind && once) grp[c->group].n++;
    if (on && once) ofTopic[c->topic]++;
    if (on && kind && c->once) nOnce++;
  }
}

void live_pick_stop(void) {
  free(ch); free(grp); free(order); live_filter_free(&f);
  ch = NULL; grp = NULL; order = NULL; nCh = nG = nKind = nWant = nOnce = copies = 0;
}
static int hasKey(const LiveKey *k, int n, LiveKey key) {
  int a = 0, b = n;
  while (a < b) { int m = (a + b) / 2; if (k[m] < key) a = m + 1; else b = m; }
  return a < n && k[a] == key;
}
int live_pick_start(const char *region, int fresh) {
  const LiveList *l = live_scan_list();
  ScanGroup *g;
  int n = live_scan_groups(&g, NULL, NULL), on = 0, w = 0, home = live_country_of_code(region);
  live_pick_stop();
  if (!l || !n || !l->n) return 0;
  ch = malloc(sizeof *ch * (size_t)l->n); grp = malloc(sizeof *grp * (size_t)n); order = malloc(sizeof *order * (size_t)n);
  if (!ch || !grp || !order) { live_pick_stop(); return 0; }
  nCh = l->n; nG = n; copies = l->nStreams - l->n;
  memcpy(grp, g, sizeof *grp * (size_t)n);
  live_filter_read(live_scan_but(), &f);
  for (int i = 0; i < nCh; i++) {
    const LiveChan *c = &l->chan[i];
    ch[i] = (Ch){ c->key, c->group, c->topic, c->once, 0 };
    ch[i].own = (signed char)(hasKey(f.in, f.nIn, c->key) ? 1 : hasKey(f.out, f.nOut, c->key) ? -1 : 0);
  }
  for (int i = 0; i < n; i++) on += grp[i].on;
  if (fresh) {
    // A list that is mostly one country's was asked for because of that country, wherever the TV is.
    for (int i = 0; i < n; i++) if (grp[i].country >= 0 && grp[i].n * 2 > nCh) home = grp[i].country;
    for (int i = 0; i < n && !on; i++) if (n == 1) grp[i].on = on = 1;
    for (int i = 0; i < n; i++) if (n > 1 && home >= 0 && grp[i].country == home) { grp[i].on = 1; on++; }
    f.once = 1;
    count();
    if (on && !nWant) f.once = 0;        // a list of nothing else: that is what was wanted
  }
  // What is ticked comes first, so that nobody has to look for it among eighty countries.
  for (int i = 0; i < n; i++) if (grp[i].on) order[w++] = i;
  for (int i = 0; i < n; i++) if (!grp[i].on) order[w++] = i;
  { int all[LT_N] = { 0 };
    for (int i = 0; i < nCh; i++) all[ch[i].topic]++;
    for (int t = 1; t < LT_N; t++) if (all[t]) kinds[nKind++] = t;
    if (all[LT_OTHER]) kinds[nKind++] = LT_OTHER; }
  count();
  return 1;
}

int live_pick_n(void) { return nWant; }
int live_pick_all(void) { return nCh; }
int live_pick_copies(void) { return copies; }
int live_pick_groups(void) { return nG; }
const ScanGroup *live_pick_group(int i) { return &grp[order[i]]; }
int live_pick_groups_on(void) { int n = 0; for (int i = 0; i < nG; i++) n += grp[i].on; return n; }
void live_pick_group_turn(int i) { if (i >= 0 && i < nG) { grp[order[i]].on ^= 1; count(); } }
// On the TV single channels are not to be seen: "Choose none" means them too.
void live_pick_groups_all(int on) { for (int i = 0; i < nG; i++) grp[i].on = on; for (int i = 0; i < nCh && !on; i++) if (ch[i].own > 0) ch[i].own = 0; count(); }
int live_pick_kinds(void) { return nKind; }
int live_pick_kind(int i) { return kinds[i]; }
int live_pick_kind_n(int t) { return ofTopic[t]; }
int live_pick_kind_on(int t) { return !(f.topics >> t & 1); }
int live_pick_kinds_on(void) { int n = 0; for (int i = 0; i < nKind; i++) n += live_pick_kind_on(kinds[i]); return n; }
void live_pick_kind_turn(int t) { f.topics ^= 1u << t; count(); }
void live_pick_kinds_all(int on) { f.topics = 0; if (!on) for (int i = 0; i < nKind; i++) f.topics |= 1u << kinds[i]; count(); }
int live_pick_once_n(void) { return nOnce; }
int live_pick_once_out(void) { return f.once; }
void live_pick_once_turn(void) { f.once ^= 1; count(); }

int live_pick_keep(void) {
  ScanGroup *g;
  LiveFilter out = { f.topics, f.once, NULL, NULL, 0, 0 };
  int n = live_scan_groups(&g, NULL, NULL);
  if (!nWant || n != nG || !live_scan_list()) return 0;
  for (int i = 0; i < n; i++) g[i].on = grp[i].on;
  out.in = malloc(sizeof *out.in * (size_t)(nCh + 1)); out.out = malloc(sizeof *out.out * (size_t)(nCh + 1));
  if (!out.in || !out.out) { live_filter_free(&out); return 0; }
  for (int i = 0; i < nCh; i++) {
    if (ch[i].own > 0) out.in[out.nIn++] = ch[i].key;
    if (ch[i].own < 0) out.out[out.nOut++] = ch[i].key;
  }
  live_filter_sort(&out);
  live_scan_keep(&out);
  live_filter_free(&out);
  return nWant;
}

// ------------------------------------------------------------- the phone

typedef struct { char *p; size_t n, room; int bad; } Out;
static void put(Out *o, const char *s, size_t k) {
  if (o->bad) return;
  if (o->n + k + 1 > o->room) {
    size_t r = (o->n + k + 1) * 2;
    char *m = realloc(o->p, r);
    if (!m) { o->bad = 1; return; }
    o->p = m; o->room = r;
  }
  memcpy(o->p + o->n, s, k); o->n += k; o->p[o->n] = 0;
}
static void word(Out *o, const char *s) { put(o, s, strlen(s)); }
static void num(Out *o, int v) { char b[16]; word(o, (snprintf(b, sizeof b, "%d", v), b)); }
static void text(Out *o, const char *s) {       // in quotes, for JSON
  word(o, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { char b[2] = { '\\', *s }; put(o, b, 2); }
    else if (c < ' ') word(o, " ");
    else put(o, s, 1);
  }
  word(o, "\"");
}
char *live_pick_json(const char *host, int id, size_t *n) {
  const LiveList *l = live_scan_list();
  Out o = { 0 };
  if (!l || l->n != nCh) return NULL;
  word(&o, "{\"id\":"); num(&o, id);
  word(&o, ",\"host\":"); text(&o, host);
  word(&o, ",\"once\":"); num(&o, f.once);
  word(&o, ",\"groups\":[");
  for (int i = 0; i < nG; i++) { const ScanGroup *g = &grp[order[i]]; word(&o, i ? ",[" : "["); num(&o, order[i]); word(&o, ","); text(&o, g->name); word(&o, g->on ? ",1," : ",0,"); num(&o, g->country >= 0); word(&o, "]"); }
  word(&o, "],\"kinds\":[");
  for (int i = 0; i < nKind; i++) { word(&o, i ? ",[" : "["); num(&o, kinds[i]); word(&o, ","); text(&o, live_topic_name(kinds[i])); word(&o, live_pick_kind_on(kinds[i]) ? ",1]" : ",0]"); }
  // A channel: name, group, kind, one show all day, and what was said about it alone.
  word(&o, "],\"c\":[");
  for (int i = 0; i < nCh; i++) {
    word(&o, i ? ",[" : "["); text(&o, LIVE_TEXT(l, l->chan[i].name)); word(&o, ","); num(&o, ch[i].group); word(&o, ",");
    num(&o, ch[i].topic); word(&o, ch[i].once ? ",1," : ",0,"); num(&o, ch[i].own); word(&o, "]");
  }
  word(&o, "]}");
  if (o.bad) { free(o.p); return NULL; }
  *n = o.n;
  return o.p;
}
// "in=3,17,20" after the name; the next number, -1 at the end.
static const char *field(const char *b, const char *name) {
  size_t l = strlen(name);
  while (b && !(!strncmp(b, name, l) && b[l] == '=')) { b = strchr(b, '&'); if (b) b++; }
  return b ? b + l + 1 : NULL;
}
static int next(const char **p) {
  char *e;
  long v;
  if (!*p || **p < '0' || **p > '9') return -1;
  v = strtol(*p, &e, 10);
  *p = *e == ',' ? e + 1 : e;
  return v < 0 || v > 1000000 ? 1000000 : (int)v;
}
// The whole of what is ticked there: groups on, kinds away (bits), single channels.
int live_pick_post(const char *b, int id) {
  const char *p = field(b, "id"), *g = field(b, "g"), *t = field(b, "t"), *o = field(b, "o"), *in = field(b, "in"), *out = field(b, "out");
  const char *what = field(b, "do");
  int v;
  if (!p || next(&p) != id || !nCh) return PICK_NOT;
  if (what && !strncmp(what, "here", 4)) return PICK_RESUME;      // as it is ticked on the TV, not there
  if (!g || !t || !o || !in || !out) return PICK_NOT;
  for (int i = 0; i < nG; i++) grp[i].on = 0;
  while ((v = next(&g)) >= 0) if (v < nG) grp[v].on = 1;
  v = next(&t); f.topics = v > 0 ? (unsigned)v & ((1u << LT_N) - 1) : 0;
  f.once = next(&o) == 1;
  for (int i = 0; i < nCh; i++) ch[i].own = 0;
  while ((v = next(&in)) >= 0) if (v < nCh) ch[v].own = 1;
  while ((v = next(&out)) >= 0) if (v < nCh) ch[v].own = -1;
  count();
  return what && !strncmp(what, "keep", 4) ? PICK_DONE : PICK_SET;
}
