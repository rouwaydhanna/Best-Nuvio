#ifndef NV_ASS_RENDER_H
#define NV_ASS_RENDER_H

#include <stddef.h>

/*
 * A legenda ASS nao e texto para o renderer de UI. Ela e uma pequena cena:
 * cada evento pode ter varias camadas, desenho, fontes, movimento e efeitos
 * no relogio. Esta interface deixa o player consumir somente imagens RGBA e
 * mantem a escolha da biblioteca (libass no ARM/WASM, fallback no parser
 * de cues) fora da tela de reproducao.
 */

/* Carrega um documento ASS completo. O corpo precisa permanecer em UTF-8 e
 * tem limite de 4 MB; o módulo faz a própria cópia. */
int  ass_render_load(const char *body_text, size_t size2, unsigned gen);
/* Instala uma nova janela completa da mesma seleção antes da apresentação. */
int  ass_render_update(const char *body_text, size_t size2, unsigned gen);
void ass_render_clear(void);
void ass_render_clear_sources(void);

/* Fontes extraidas de attachments Matroska. O nome e apenas informativo para
 * libass; os bytes sao copiados antes do retorno. */
int  ass_render_add_source(const char *name_str, const void *data, size_t size2);

/* Sobrescreve apenas a cor dos glifos quando a pessoa mudou a cor no player.
 * Mantem os bitmaps de contorno/sombra e os tempos de karaoke produzidos pelo
 * libass. enabled=0 preserva todas as cores do arquivo ASS. */
void ass_render_set_color(int enabled, int r, int g, int b);
// Aplica tipografia, cor, fundo e posicao da folha as falas ASS. Placas e
// efeitos posicionados continuam com a composicao do arquivo.
void ass_render_set_style(int bold_on, int shadow, int colorRgb,
                              int bg, int pos2);

/* Area em que o video aparece na tela (x,y,w,h, podendo passar da tela nos
 * modos de zoom), dimensoes do quadro decodificado e escala das fontes do
 * arquivo (1.0 = como o autor fez). Barato: aplica somente quando muda. */
void ass_render_set_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double scaleSource);

/* Executa no thread grafico a limpeza de texturas pendente apos troca de
 * faixa ou seek, mesmo quando a nova faixa nao e ASS. */
void ass_render_apply_invalidation(void);

/* Gera os quads do instante atual no contexto GL do player. Retorna o numero
 * de imagens libass desenhadas, inclusive zero quando a faixa esta carregada
 * mas nao ha evento vivo nesse instante. */
int  ass_render_draw(double posSec, int delayMs, float alpha,
                        float x, float y, float w, float h);

/* 1 quando libass aceitou o documento atual. Sem a biblioteca compilada, o
 * retorno e 0 e subtitle.c continua sendo o fallback SRT/VTT/ASS reduzido. */
int  ass_render_active(void);
/* Teste/diagnostico: renderiza o instante no fio de quem chama, sem GL.
 * Devolve o numero de imagens, ou -1 sem faixa/sem libass. */
int  ass_render_frame_cpu(double posSec);
const char *ass_render_diagnostics(void);

/* Cada troca de faixa/seek invalida resultados antigos antes da próxima apresentação. */
void ass_render_gen(unsigned gen);

/* Inicia o libass num fio a parte, se ainda nao iniciou. Na C9 o inicio le a
 * pasta de fontes do sistema e custa ~2,1 s; feito quando a faixa e escolhida,
 * corre em paralelo com o indice do MKV em vez de atrasar a primeira fala. */
void ass_render_prewarm(void);

/* Assinatura de fonte TrueType/OpenType/colecao nos primeiros bytes. */
int  ass_render_bytes_are_source(const void *data, size_t n);
/* Le os arquivos de fonte de `dir` (so os que tem assinatura de fonte; o
 * resto conta em *ignorados) e entrega cada um a `cb`. Devolve quantos. */
int  ass_render_read_folder_sources(const char *dir,
                                void (*cb)(const char *name_str, const void *data,
                                           size_t size, void *u),
                                void *u, int *ignored);

#endif
