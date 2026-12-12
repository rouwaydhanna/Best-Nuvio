#include "../src/subtitle.h"
#include <stdio.h>
#include <stdlib.h>
int main(void){SubtitleCue *c=NULL;int n=subtitle_extract_srt("1\n00:00:01,000 --> 00:00:02,000\n{\\an8}Narrator: <i>hello</i>\n\n2\n00:00:03,000 --> 00:00:04,000\nplain {not a tag}\n\n",&c);
for(int i=0;i<n;i++)printf("[%s] an=%d\n",c[i].text,c[i].an);return 0;}
void ass_render_update(){} void ass_render_load(){} void ass_render_gen(){} void ass_render_clear(){} void *net_download_bin_measured_control(){return 0;}
