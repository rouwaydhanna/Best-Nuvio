#include "../src/legenda.h"
#include <stdio.h>
#include <stdlib.h>
int main(void){LegendaCue *c=NULL;int n=legenda_extrair_srt("1\n00:00:01,000 --> 00:00:02,000\n{\\an8}Narrator: <i>hello</i>\n\n2\n00:00:03,000 --> 00:00:04,000\nplain {not a tag}\n\n",&c);
for(int i=0;i<n;i++)printf("[%s] an=%d\n",c[i].texto,c[i].an);return 0;}
void assrender_atualizar(){} void assrender_carregar(){} void assrender_geracao(){} void assrender_limpar(){} void *rede_baixar_bin_medido_controle(){return 0;}
