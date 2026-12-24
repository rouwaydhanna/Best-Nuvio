#include "../src/subtitle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* What a line of the file says, what must be on screen, and where (0 = bottom). */
static const struct { const char *line, *text; int an; } CASES[] = {
  { "{\\an8}Narrator: <i>hello</i>", "Narrator: hello", 8 },
  { "plain {not a tag}", "plain {not a tag}", 0 },
  /* The same code, spelt the ways files in the wild spell it. */
  { "{/an8}Slash", "Slash", 8 },
  { "{\\\\an8}Two", "Two", 8 },
  { "{an8}Bare", "Bare", 8 },
  { "{ \\an8 }Spaces", "Spaces", 8 },
  { "{\\8an}Turned", "Turned", 8 },
  { "{/8an}Turned", "Turned", 8 },
  { "\\an8}No start", "No start", 8 },
  { "/an8}No start", "No start", 8 },
  { "\\an8 No braces", "No braces", 8 },
  { "{\\an8No end", "No end", 8 },
  { "{\\AN8}Capitals", "Capitals", 8 },
  { "<i>{\\an8}Inside</i>", "Inside", 8 },
  { "{\\an8}Line one\n{\\an8}Line two", "Line one\nLine two", 8 },
  { "Line one\n{\\an8}Line two", "Line one\nLine two", 8 },
  { "{\\fad(200,200)\\an5}Middle", "Middle", 5 },
  { "{\\a6}Older code", "Older code", 8 },
  { "{\\i1}Leaning{\\i0} words", "Leaning words", 0 },
  /* Not codes. */
  { "{8} and {a} and {an} and {an88}", "{8} and {a} and {an} and {an88}", 0 },
  { "{an8 apples}", "{an8 apples}", 0 },
  { "/an example/ and w/an8", "/an example/ and w/an8", 0 },
  { "/an8 is a road", "/an8 is a road", 0 },
  { "{ open", "{ open", 0 },
};
int main(void) {
  int bad = 0;
  for (size_t i = 0; i < sizeof CASES / sizeof *CASES; i++) {
    char body[512];
    SubtitleCue *c = NULL;
    snprintf(body, sizeof body, "1\n00:00:01,000 --> 00:00:02,000\n%s\n\n", CASES[i].line);
    int n = subtitle_extract_srt(body, &c);
    if (n != 1 || strcmp(c[0].text, CASES[i].text) || c[0].an != CASES[i].an) {
      printf("FAIL [%s]: n=%d [%s] an=%d, expected [%s] an=%d\n", CASES[i].line, n,
             n ? c[0].text : "", n ? c[0].an : 0, CASES[i].text, CASES[i].an);
      bad = 1;
    }
    free(c);
  }
  return bad;
}
void ass_render_update(){} void ass_render_load(){} void ass_render_gen(){} void ass_render_clear(){} void *net_download_bin_measured_control(){return 0;}
