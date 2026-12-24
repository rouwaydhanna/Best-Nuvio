// Who gets a name and who does not (src/face_groups.c), and what stays for the next episode
// (src/face_memory.c). The faces are made up: 128 numbers around those of a person, the
// further away the worse the picture.
#include "data.h"
#include "face_groups.h"
#include "face_memory.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(int ok, const char *what) { printf("  %-74s %s\n", what, ok ? "ok" : "FAILED"); if (!ok) bad = 1; }

// Files, in memory.
static struct { char name[40]; char *text; } file[4];
static int writes;
char *data_read(const char *name) { for (int i = 0; i < 4; i++) if (file[i].text && !strcmp(file[i].name, name)) return strdup(file[i].text); return NULL; }
int data_write_light(const char *name, const char *text) {
  int i = 0;
  while (file[i].text && strcmp(file[i].name, name)) i++;
  free(file[i].text); file[i].text = strdup(text); snprintf(file[i].name, sizeof file[i].name, "%s", name); writes++;
  return 1;
}

static unsigned seed = 7;
static float noise(void) { float s = 0; for (int i = 0; i < 6; i++) { seed = seed * 1103515245u + 12345u; s += (float)(seed >> 16 & 32767) / 32767 - .5f; } return s; }
enum { ANN, BEN, CY, STRANGER, TWIN, PEOPLE };
static float person[PEOPLE][FACE_NUMBERS];
// `like`: how much it is like the person, roughly.
static void face(int who, float like, FaceCode out) {
  float v[FACE_NUMBERS], n[FACE_NUMBERS], len = 0;
  for (int i = 0; i < FACE_NUMBERS; i++) { n[i] = noise(); len += n[i] * n[i]; }
  len = sqrtf(len);
  for (int i = 0; i < FACE_NUMBERS; i++) v[i] = person[who][i] * like + n[i] / len * sqrtf(1 - like * like);
  face_code(v, out);
}
static SeenFace seen[FACE_GROUPS_SEEN];
static int nSeen;
static void see(int who, float like, int picture) { face(who, like, seen[nSeen].v); seen[nSeen].picture = (short)picture; seen[nSeen++].tall = 40; }
static FaceKnown known[64];
static int nKnown;
static void photo(int who, float like) { face(who, like, known[nKnown].v); known[nKnown].person = (unsigned char)who; known[nKnown++].kind = FACE_PHOTO; }
static signed char who[FACE_GROUPS_SEEN];
static short group[FACE_GROUPS_SEEN];
static int all(int from, int n, int is) { for (int i = from; i < from + n; i++) if (who[i] != is) return 0; return 1; }

int main(void) {
  for (int p = 0; p < PEOPLE; p++) {
    float len = 0;
    for (int i = 0; i < FACE_NUMBERS; i++) { person[p][i] = noise() + (p == TWIN ? person[BEN][i] * 1.5f : 0); len += person[p][i] * person[p][i]; }
    for (int i = 0; i < FACE_NUMBERS; i++) person[p][i] /= sqrtf(len);
  }
  for (int p = ANN; p <= CY; p++) for (int i = 0; i < 3; i++) photo(p, .8f);

  see(ANN, .9f, 0);
  check(face_groups_name(seen, 1, known, nKnown, 3, who, group) && who[0] == ANN, "one good face is enough");
  nSeen = 0; see(ANN, .5f, 0);
  face_groups_name(seen, 1, known, nKnown, 3, who, NULL);
  check(who[0] == -1, "a poor one alone is nobody");

  nSeen = 0;
  for (int i = 0; i < 12; i++) see(ANN, .72f, i);
  for (int i = 0; i < 12; i++) see(STRANGER, .85f, i);
  see(BEN, .75f, 3); see(BEN, .75f, 4); see(BEN, .75f, 5);
  face_groups_name(seen, nSeen, known, nKnown, 3, who, group);
  check(all(0, 12, ANN), "in many pictures the same faces are somebody");
  check(all(12, 12, -1), "somebody seen all the time who is not in the cast stays without a name");
  check(all(24, 3, BEN), "and the third one is found among them");
  check(group[0] == group[11] && group[12] == group[23] && group[0] != group[12], "they are told apart, named or not");
  face_groups_name(seen, nSeen, known, 0, 0, who, group);
  check(all(0, nSeen, -1) && group[0] == group[11] && group[0] != group[12], "without any photo too");

  { FaceCode look; float them = 0;
    face_groups_name(seen, nSeen, known, nKnown, 3, who, NULL);
    check(face_groups_look(seen, nSeen, who, known, nKnown, 3, ANN, look), "what she looks like is worth remembering");
    { FaceCode v; face(ANN, 1, v); them = face_codes_alike(look, v); }
    check(them > .9f, "  and it is more like her than any of the faces");
    check(!face_groups_look(seen, nSeen, who, known, nKnown, 3, BEN, look), "three faces of him are not enough for that");
    check(!face_groups_look(seen, nSeen, who, known, nKnown, 3, CY, look), "and somebody who was not there leaves nothing"); }

  nSeen = 0;
  for (int i = 0; i < 6; i++) { see(BEN, .8f, i); see(TWIN, .8f, i); }
  face_groups_name(seen, nSeen, known, nKnown, 3, who, group);
  { int twice = 0; for (int i = 0; i < 6; i++) twice |= who[i * 2] == BEN && who[i * 2 + 1] == BEN; check(!twice, "nobody is in one picture twice, however alike two people are"); }

  // An episode where the photos say little, and the look of the one before.
  nSeen = 0; nKnown = 0;
  for (int p = ANN; p <= CY; p++) photo(p, .45f);
  for (int i = 0; i < 3; i++) see(CY, .8f, i);
  face_groups_name(seen, nSeen, known, nKnown, 3, who, NULL);
  check(all(0, 3, -1), "an old photo says too little");
  face(CY, .95f, known[nKnown].v); known[nKnown].person = CY; known[nKnown++].kind = FACE_LOOK;
  face_groups_name(seen, nSeen, known, nKnown, 3, who, NULL);
  check(all(0, 3, CY), "but the episode before knows the face");

  check(face_groups_name(seen, 0, known, nKnown, 3, who, group), "no faces, nothing to do");
  nSeen = 0;
  for (int i = 0; i < FACE_GROUPS_SEEN; i++) see(i % 3, .8f, i / 3);
  face_groups_name(seen, nSeen, known, nKnown, 3, who, group);
  { int wrong = 0; for (int i = 0; i < nSeen; i++) wrong += who[i] >= 0 && who[i] != i % 3; check(!wrong && who[2] == CY, "as many faces as there is room for"); }

  // --- what is remembered ---
  { unsigned a = face_memory_key(77, "Ann"), b = face_memory_key(0, "Ben"), show = 5;
    FaceCard *c = face_memory_card(a);
    FaceCode one, two, three, out[FACE_LOOKS];
    face(ANN, .8f, one); face(ANN, .8f, two); face(ANN, .8f, three);
    check(face_memory_key(77, "Anna") == a && face_memory_key(0, "BEN") == b && a != b, "a person is their TMDB number, or else their name");
    check(!c->n && !c->main, "nothing is known of her yet");
    memcpy(c->photo[0], one, sizeof one); memcpy(c->small[0], two, sizeof two); c->n = 1; c->main = 1;
    face_memory_save();
    check(!writes, "a card is only kept once all of her photos are done");
    c->more = 1; face_memory_card(b)->main = 1;
    face_memory_save(); face_memory_save();
    check(writes == 1, "then once, not every time");
    face_memory_put_look(show, 1, a, one); face_memory_put_look(show, 2, a, two); face_memory_put_look(show, 2, a, three); face_memory_put_look(show + 1, 9, a, one);
    check(face_memory_looks(show, a, out) == 2 && !memcmp(out[0], three, sizeof three) && !memcmp(out[1], one, sizeof one), "two looks, the last episode first, one for each episode");
    face_memory_put_look(show, 3, a, two);
    check(face_memory_looks(show, a, out) == 2 && !memcmp(out[0], two, sizeof two) && !memcmp(out[1], three, sizeof three), "a third episode drops the oldest");
    check(!face_memory_looks(show, b, out) && !face_memory_looks(0, a, out), "nobody else's, and none for a film");
    face_memory_save(); face_memory_forget();
    c = face_memory_card(a);
    check(c->n == 1 && c->main && c->more && !memcmp(c->photo[0], one, sizeof one) && !memcmp(c->small[0], two, sizeof two), "after a start her photos are still there");
    check(face_memory_looks(show, a, out) == 2 && !memcmp(out[0], two, sizeof two) && face_memory_looks(show + 1, a, out) == 1, "and so are the looks");
    check(!face_memory_card(b)->main, "the one without a face in the photo is asked about again");
    for (int i = 0; i < 400; i++) { face_memory_card(1000 + (unsigned)i)->n = 0; face_memory_put_look(100 + (unsigned)i, 1, a, one); }
    check(!face_memory_looks(show, a, out) && face_memory_looks(499, a, out) == 1, "the oldest make room");
    data_write_light("face-photos.txt", "12 1 zz\nrubbish\n\n77 9 00"); data_write_light("face-looks.txt", "1 2 3 abc\n");
    face_memory_forget();
    check(!face_memory_card(12)->n && !face_memory_looks(1, 3, out), "a damaged file is no file"); }
  for (int i = 0; i < 4; i++) free(file[i].text);
  puts(bad ? "FAILED" : "PASS");
  return bad;
}
