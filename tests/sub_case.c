#include "../src/subtitle.h"
#include "../src/sub_case.h"
#include "../src/sub_case_words.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static int bad;
static void same(const char *what, const char *got, const char *want) {
  if (!strcmp(got, want)) return;
  printf("FAIL %s: [%s], expected [%s]\n", what, got, want); bad = 1;
}
static const char ROLES[] = "Phil Dunphy\nJay Pritchett\nWill Byers\nWaitress #2\nThe Old Man\nYoung Gloria\nJoy";
static const struct { const char *in, *out; } LINES[] = {
  { "PHIL, WHERE'S THE CAR?", "Phil, where's the car?" },
  { "I TOLD JAY I'D DO IT.\nHE SAID NO.", "I told Jay I'd do it.\nHe said no." },
  { "- HEY.\n- WHAT?", "- Hey.\n- What?" },
  { "THAT'S CLAIRE'S MOM.", "That's Claire's mom." },
  { "THANKS, MOM.", "Thanks, Mom." },
  { "MY MOM AND DAD", "My mom and dad" },
  { "PHIL: WE'RE LATE.", "Phil: We're late." },
  { "MAN ON TV: GOOD EVENING.", "Man on TV: Good evening." },
  { "[DOOR OPENS] HEY, LUKE.", "[Door opens] Hey, Luke." },
  { "MR. PRITCHETT CALLED DR. O'BRIEN.", "Mr. Pritchett called Dr. O'Brien." },
  { "WE'RE GOING TO NEW YORK\nIN NEW SHOES.", "We're going to New York\nin new shoes." },
  { "THE F.B.I. AND THE U.S. ARMY", "The F.B.I. and the U.S. army" },
  { "B-BUT I-I CAN'T.", "B-but I-I can't." },
  { "AT 5:30 PM ON MONDAY", "At 5:30 PM on Monday" },
  { "WELL... MAYBE.", "Well... maybe." },
  { "OH, MY GOD!", "Oh, my God!" },
  { "YES, I WILL. WILL!", "Yes, I will. Will!" },
  { "HEY WILL, WILL YOU COME?", "Hey Will, will you come?" },
  { "HE LIVES IN ENCINO WITH BAILOWITZ.", "He lives in Encino with Bailowitz." },
  { "UNCLE MITCHELL AND MY UNCLE", "Uncle Mitchell and my uncle" },
  { "THE OLD WAITRESS", "The old waitress" },
  { "\xc3\x89" "CLAIRS AT THE CAF\xc3\x89", "\xc3\x89" "clairs at the caf\xc3\xa9" },
  { "THAT\xe2\x80\x99S PHIL\xe2\x80\x99S", "That\xe2\x80\x99s Phil\xe2\x80\x99s" },
  { "HE SAID, \"GO HOME.\"", "He said, \"Go home.\"" },
  { "\xe2\x99\xaa HAPPY BIRTHDAY \xe2\x99\xaa", "\xe2\x99\xaa Happy birthday \xe2\x99\xaa" },
  { "YOU'RE KIDDIN' ME, MCALLISTER.", "You're kiddin' me, McAllister." },
  { "GO TO WWW.EXAMPLE.COM", "Go to www.example.com" },
  { "Already fine, FBI.", "Already fine, FBI." },
  { "", "" }, { "...", "..." }, { "-", "-" }, { "'", "'" }, { "{", "{" }, { "\xc3", "\xc3" },
};
static char names[512];
static void lines(void) {
  for (size_t i = 0; i < sizeof LINES / sizeof *LINES; i++) {
    /* The exact size, so that one byte too far is seen. */
    char *t = strdup(LINES[i].in);
    SubCaseState st = {0};
    sub_case_fix(&st, t, 0, 1, 2, names);
    same(LINES[i].in, t, LINES[i].out);
    free(t);
  }
}
/* A sentence that runs over two cues, and one that a silence ended. */
static void across(void) {
  char a[] = "I THINK THAT", b[] = "WE SHOULD GO,", c[] = "AND THEN";
  SubCaseState st = {0};
  sub_case_fix(&st, a, 0, 1, 2, names); sub_case_fix(&st, b, 0, 2.1, 3, names); sub_case_fix(&st, c, 0, 30, 31, names);
  same("goes on", b, "we should go,"); same("after a silence", c, "And then");
}
static char *srt(const char *const *t, int n) {
  char *s = calloc(1, 65536); size_t k = 0;
  for (int i = 0; i < n; i++) k += (size_t)sprintf(s + k, "%d\n00:00:%02d,000 --> 00:00:%02d,900\n%s\n\n", i + 1, i, i, t[i]);
  return s;
}
static void shows(const char *what, double at, const char *want) {
  char t[768] = ""; subtitle_text(at, 0, t, sizeof t); same(what, t, want);
}
static const char *const CAPS[] = { "WHAT ARE YOU DOING WITH THAT, PHIL?", "I DON'T KNOW. THIS IS NOT FOR YOU.", "BLAIR HAS THE KEYS TO THE HOUSE, HALEY.", "[ laughs ]" };
static void tracks(void) {
  char *s = srt(CAPS, 4);
  subtitle_names(""); subtitle_set_body(s);
  shows("whole file", .5, "What are you doing with that, Phil?"); shows("second", 1.5, "I don't know. This is not for you.");
  shows("small ones stay", 3.5, "[ laughs ]");
  subtitle_normal_case(0); subtitle_set_body(s); shows("switched off", .5, CAPS[0]); subtitle_normal_case(1);
  free(s);
  /* A cast that arrives after the subtitle. */
  { const char *t[] = { "WHAT IS THIS? WE HAVE JOY AND YOU.", "THAT IS NOT WHAT I HAVE FOR YOU, JOY." }; s = srt(t, 2); }
  subtitle_set_body(s); shows("no cast yet", 1.5, "That is not what I have for you, joy.");
  subtitle_names(ROLES); shows("the cast came", 1.5, "That is not what I have for you, Joy.");
  free(s);
  /* Written as usual, with somebody shouting. */
  { const char *t[] = { "What are you doing with that?", "GET OUT OF THE HOUSE!", "I don't know what you want from me." }; s = srt(t, 3); }
  subtitle_set_body(s); shows("a shout stays", 1.5, "GET OUT OF THE HOUSE!"); free(s);
  /* Another language stays: it has rules of its own. */
  { const char *t[] = { "WAS MACHST DU DA MIT DEM AUTO?", "ICH WEISS ES NICHT, PHIL.", "DAS IST NICHT F\xc3\x9cR DICH, MEIN FREUND." }; s = srt(t, 3); }
  subtitle_set_body(s); shows("German stays", 1.5, "ICH WEISS ES NICHT, PHIL."); free(s);
  /* A built-in track comes in windows: two short lines prove nothing, but they count later. */
  subtitle_set_body("1\n00:00:00,000 --> 00:00:01,000\nX\n");
  { const char *quiet[] = { "[ laughs ]", "HEY, YOU!" }; char *w = srt(quiet, 2), *all = srt(CAPS, 4); unsigned g = subtitle_gen();
    subtitle_install_window(w, g); shows("too little to say", 1.5, "HEY, YOU!");
    subtitle_install_window(all, g); shows("window", .5, "What are you doing with that, Phil?");
    subtitle_install_window(w, g); shows("remembered", 1.5, "Hey, you!"); free(w); free(all); }
}
static void ass(void) {
  static const char BODY[] = "[Script Info]\nPlayResX: 384\n\n[V4+ Styles]\nFormat: Name, Fontname, Alignment, PrimaryColour\nStyle: BIG ONE,ARIAL,2,&H00FFFFFF\n\n"
    "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
    "Dialogue: 0,0:00:01.00,0:00:02.00,BIG ONE,PHIL,0,0,0,,{\\an8\\fnARIAL}WHAT IS THIS, PHIL?\\NIT'S FOR YOU, NOT ME.\n"
    "Dialogue: 0,0:00:03.00,0:00:04.00,BIG ONE,,0,0,0,,{\\i1}YOU{\\i0} HAVE THAT AND I HAVE THIS.\n";
  subtitle_set_body(BODY);
  shows("ass", 1.5, "What is this, Phil?\nIt's for you, not me."); shows("ass 2", 3.5, "You have that and I have this.");
}
int main(void) {
  sub_case_names(ROLES, names, sizeof names);
  same("names", names, " phil dunphy jay pritchett will byers gloria joy ");
  lines(); across(); tracks(); ass();
  /* Both lists are searched by halves: they must be in order. */
  for (size_t i = 1; i < sizeof WORDS / sizeof *WORDS; i++) if (strcasecmp(WORDS[i - 1], WORDS[i]) >= 0) { printf("FAIL order: %s %s\n", WORDS[i - 1], WORDS[i]); bad = 1; }
  for (size_t i = 1; i < sizeof PLAIN / sizeof *PLAIN; i++) if (strcasecmp(PLAIN[i - 1], PLAIN[i]) >= 0) { printf("FAIL order: %s %s\n", PLAIN[i - 1], PLAIN[i]); bad = 1; }
  subtitle_disable();
  return bad;
}
void ass_render_update(){} void ass_render_load(){} void ass_render_gen(){} void ass_render_clear(){} void *net_download_bin_measured_control(){return 0;}
