#ifndef NV_ASSRENDER_H
#define NV_ASSRENDER_H

#include <stddef.h>

/*
 * ASS subtitles are not text for the UI renderer. They are a small scene:
 * each event may have several layers, drawing, fonts, movement and effects on
 * the clock. This interface lets the player consume only RGBA images and keeps
 * the library choice (libass on ARM/WASM, fallback on the old parser) out of
 * the playback screen.
 */

/* Loads a complete ASS document. The body must remain UTF-8 and may be of any
 * size; the module makes its own copy. */
int  assrender_carregar(const char *corpo, size_t tamanho, unsigned geracao);
/* Same track (same generation), larger document: swaps libass's track WITHOUT
 * erasing the frame on screen. With a different generation or no track, it is a
 * load. */
int  assrender_atualizar(const char *corpo, size_t tamanho, unsigned geracao);
void assrender_limpar(void);
void assrender_limpar_fontes(void);

/* Fonts extracted from Matroska attachments. The name is only informative for
 * libass; the bytes are copied before returning. */
int  assrender_adicionar_fonte(const char *nome, const void *dados, size_t tamanho);

/* Overrides only the glyph color when the person changed the color in the
 * player. Keeps the outline/shadow bitmaps and the karaoke timings produced by
 * libass. enabled=0 preserves all the ASS file's colors. */
void assrender_definir_cor(int enabled, int r, int g, int b);
// Applies typography, color, background and position of the sheet to the ASS
// dialogue. Signs and positioned effects keep the file's composition.
void assrender_definir_estilo(int negrito, int sombra, int corRgb,
                              int fundo, int posicao);

/* Area in which the video appears on screen (x,y,w,h, which may exceed the
 * screen in zoom modes), dimensions of the decoded frame and the scale of the
 * file's fonts (1.0 = as the author made it). Cheap: it only asks the worker
 * when it changes. */
void assrender_definir_layout(float x, float y, float w, float h,
                              int videoW, int videoH, double escalaFonte);

/* Runs on the graphics thread the pending texture cleanup after a track switch
 * or seek, even when the new track is not ASS. */
void assrender_aplicar_invalidacao(void);

/* Generates the quads of the current instant in the player's GL context. Returns
 * the number of libass images drawn, including zero when the track is loaded
 * but there is no live event at that instant. */
int  assrender_desenhar(double posSeg, int atrasoMs, float alpha,
                        float x, float y, float w, float h);

/* 1 when libass accepted the current document. Without the compiled library,
 * the return is 0 and legenda.c remains the fallback for reduced SRT/VTT/ASS. */
int  assrender_ativo(void);
/* Test/diagnostics: renders the instant on the caller's thread, without GL.
 * Returns the number of images, or -1 with no track/no libass. */
int  assrender_quadro_cpu(double posSeg);
const char *assrender_diagnostico(void);

/* Each track switch/seek invalidates old results before the worker publishes
 * the next frame. */
void assrender_geracao(unsigned geracao);

/* Starts libass on a separate thread, if it has not started yet. On C9 the start
 * reads the system fonts folder and costs ~2.1 s; done when the track is chosen,
 * it runs in parallel with the MKV index instead of delaying the first line. */
void assrender_preaquecer(void);

/* TrueType/OpenType/collection font signature in the first bytes. */
int  assrender_bytes_sao_fonte(const void *dados, size_t n);
/* Reads the font files in `dir` (only those with a font signature; the rest are
 * counted in *ignorados) and hands each one to `cb`. Returns how many. */
int  assrender_ler_pasta_fontes(const char *dir,
                                void (*cb)(const char *nome, const void *dados,
                                           size_t tam, void *u),
                                void *u, int *ignorados);

#endif
