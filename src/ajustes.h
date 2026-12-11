// Ajustes (Settings) screen: a vertical list of options in sections, label on the left and
// value on the right.
//
// The LAYOUT keys are the same as js/data/local/layoutPreferences.js of the web
// app, with the same names, the same factory defaults and — where the port draws
// the screen — the same effect. They are not preferences invented for the port: the owner
// already changes them on the web's Ajustes screen, and his home depends on them.
//
// The values are saved in <dir>/ajustes.txt, one key per line.
#ifndef NV_AJUSTES_H
#define NV_AJUSTES_H
#include <SDL2/SDL.h>

int  ajustes_iniciar(void);

// Folder where the settings are read and saved. Call once, at the start.
void ajustes_dir(const char *dir);
void ajustes_evento(const SDL_Event *e);
void ajustes_atualizar(float dt, Uint32 agora);
void ajustes_desenhar(Uint32 agora);
int  ajustes_modal_aberta(void);
void ajustes_modal_desenhar(Uint32 agora);
int  ajustes_quer_sair(void);
// 1 when the "Addons" row was triggered. Read and zeroed on the call.
int  ajustes_pediu_addons(void);   // 1 when Back should close the screen
int  ajustes_pediu_plugins(void);
int  ajustes_pediu_trocar_perfil(void);
// Copies the active profile's age-rating limit (restricao.c) into the screen.
void ajustes_sincronizar_classificacao(void);
int  ajustes_pediu_diagnostico(void);
// OK on "Teste de velocidade" (Ajustes › Diagnóstico). Read and zeroed by app.c.
int  ajustes_pediu_velocidade(void);
// The next opening of the screen (ajustes_iniciar) lands focus on "Cor de
// destaque" instead of the first row. It is the "Experimentar a cor viva" of the
// 1.4.8 card: call BEFORE switching to TELA_AJUSTES.
void ajustes_abrir_na_cor(void);
// The focused row (AJ_* index; -1 with focus on a group), for tests to
// check where the screen opened.
int  ajustes_opcao_em_foco(void);
// 1 = focus is on the category column, which is where the screen always opens —
// except right after ajustes_abrir_na_cor, which lands on the list.
int  ajustes_foco_no_indice(void);
void ajustes_encerrar(void);

// Read by the rest of the app. "Animacoes reduzidas" is the one that matters most: with
// it on, whoever animates should go straight to the target instead of calling anim_mola —
// it is an accessibility setting, not a taste, and a screen that ignores it is
// no use to whoever turned it on.
int ajustes_animacoes_reduzidas(void);
int ajustes_dolby_vision(void);
int ajustes_dolby_atmos(void);
// pauseOverlayEnabled: the fact-sheet panel that comes up a few seconds after
// pausing the video. See pausao.h.
int ajustes_pausa_overlay(void);
// 1 = on pressing Play, OPEN THE SOURCES SHEET instead of choosing
// by itself. Default 0: whoever never entered Ajustes keeps the usual
// automatic choice.
//
// A tester's request, with the right argument: the sources of one title
// differ in resolution, video codec and audio track, and that choice belongs to
// whoever is watching. The automatic mode still exists because it is also true that
// asking on EVERY playback is tiring — that is why it is an option, and does not change
// behaviour.
//
// DOES NOT APPLY TO A LIVE CHANNEL: there the sheet would come in between one zap and another, and the
// guide's own flow already chooses by the playlist that answers (see tocarCanal).
int ajustes_fonte_manual(void);

// "Fonte automatica" = "Primeira da lista" (issue #130): the automatic mode plays
// the first source in the addon's order and checks ONLY it. 0 = "Melhor fonte", the
// scoring rule of streams.c. See fonteauto.h.
int ajustes_fonte_primeira(void);
// "Outra fonte se falhar": how many OTHER sources the automatic mode tries when the
// chosen one does not open (0..3; 0 = none). Does not apply to a manual choice nor
// to a live channel, which has its own watchdog in app.c.
int ajustes_fonte_repor(void);

int ajustes_idioma_ingles(void);
// SCREENSAVER (protetor.h). Minutes of idle before it starts (0 = off), what
// it shows, seconds per picture, clock style, title name on/off.
#define PROTETOR_MISTURA     0
#define PROTETOR_CONTINUAR   1
#define PROTETOR_LISTA       2
#define PROTETOR_HOME        3
#define PROTETOR_SO_RELOGIO  4
#define PROTETOR_RELOGIO_DATA 0
#define PROTETOR_RELOGIO_SO   1
#define PROTETOR_RELOGIO_NAO  2
int ajustes_protetor_minutos(void);
int ajustes_protetor_fonte(void);
int ajustes_protetor_troca_s(void);
int ajustes_protetor_relogio(void);
int ajustes_protetor_info(void);
// Interface font on this TV: 0 Inter, 1 DM Sans, 2 Open Sans.
int ajustes_fonte_app(void);
// 1.6 DESIGN (Settings > Appearance). ajustes_estilo16: the "1.6" preset is the
// active style. The others are the rows it writes, each switchable on its own:
// condensed (Roboto Condensed) titles instead of the interface font, the soft
// accent glow around the focused card, dimming whatever is not in focus, and
// true-black backgrounds for OLED panels.
int ajustes_estilo16(void);
int ajustes_titulos_condensados(void);
int ajustes_foco_brilho(void);
int ajustes_foco_escurece(void);
int ajustes_fundo_oled(void);
int ajustes_barra_direita(void);
int ajustes_ep_finos(void);
int ajustes_pagina_abas(void);
int ajustes_legenda_hdr_suave(void);   // 1 = dim text subtitles on HDR/DV video
int ajustes_legenda_sobe(void);      // 1 = subtitles rise above the player controls
int ajustes_controles_hdr(void);     // 1 = dim the player controls on HDR/DV video

// FOCUS RING COLOUR, chosen in "Cor de destaque" or inherited from the account
// (selected_theme). A "theme" in this app is only this: see TEMA_ACENTO in
// ajustes.c for why it is not the whole palette. White is the default, which
// is exactly the ring that has always existed.
void ajustes_acento(float *r, float *g, float *b);
// 0 = fixed theme; CORVIVA_IMERSIVA: highlight, gradient and ambient light follow the
// art of the title in scene (corviva.h). The choice is LOCAL: it does not go up to the account
// and the account does not undo it (see
// ajustes_aplicar_blob / ajustes_mesclar_blob).
int  ajustes_cor_viva(void);
// With the dynamic theme, the highlight uses the logo's colour automatically.
int  ajustes_cor_logo(void);
// The SAME colour plus the INK that contrasts with it: returns 0.067 (#111) over a
// light accent and 1.0 (white) over a dark accent, Rec.709 luminance with the
// step at 0.55. It is the FOCUS rule of layout.h (fill in the accent
// colour, no ring) in one call, so every button uses the same calculation.
float ajustes_acento_tinta(float *r, float *g, float *b);
// THE SAME INK IN 0..255, for whoever builds txt_linha: primary (255 or 20)
// and secondary (one step below: 225 or 60). Every surface painted with
// ajustes_acento() writes with these two — never with a hard-coded 20.
int   ajustes_tinta_foco(void);
int   ajustes_tinta_foco2(void);
// "Automática", "4K", "1080p" or "720p" — the displayed label, so that whoever selects
// the video source shows exactly what the user chose.
const char *ajustes_qualidade(void);

// --- LAYOUT: estrutura da home ----------------------------------------------
int   ajustes_rail_recolhida(void);     // collapseSidebar
int   ajustes_rail_moderna(void);       // modernSidebar
int   ajustes_rail_moderna_blur(void);  // modernSidebarBlur
int   ajustes_hero_ligado(void);        // heroSectionEnabled
int   ajustes_hero_cheio(void);         // modernHeroFullScreenBackdropEnabled
int   ajustes_hero_fonte(void);         // local origin of the hero art (ARTEHERO_*)
// 1 = highlight/detail with a different photo from the card's (rule in artehero.h).
int   ajustes_hero_arte_diferente(void);
int   ajustes_ps_fundo_automatico(void); // #90: profile selection background (psfundo.c)
// Memory ceiling for images chosen in Ajustes, in MB; 0 = automatic.
int   ajustes_tex_mb(void);
int   ajustes_posteres_deitados(void);  // modernLandscapePostersEnabled
int   ajustes_gradiente_foco_classico(void); // classicFocusGradientEnabled
// #95: 1 = on reopening, rows start at the first tile (ignores home-pos.txt).
// x where the content starts. The top bar floats and does not change the inset.
float ajustes_conteudo_x(void);
// Compatibility for old screens: the top navigation takes 0 px on the left.
float ajustes_rail_largura_fixa(void);
// Usable area between each screen's own insets.
void  ajustes_area_conteudo(float padEsq, float padDir, float *x, float *w);

// --- LAYOUT: rotulos e metadados --------------------------------------------
int   ajustes_rotulos_poster(void);     // posterLabelsEnabled
int   ajustes_nome_addon(void);         // catalogAddonNameEnabled
int   ajustes_sufixo_tipo(void);        // catalogTypeSuffixEnabled
int   ajustes_ocultar_nao_lancados(void);   // hideUnreleasedContent
void  ajustes_definir_ocultar_nao_lancados(int ligado);
int   ajustes_data_completa(void);      // showFullReleaseDate
// Where the "+" writes. 1 = also on the Trakt watchlist, 0 = only on this TV's
// local list. LOCAL: there is no equivalent field in the account profile, so the
// choice never goes up or down through the blob — but it MUST survive
// closing, and gravar() skips every key starting with "-"; that is why the key in
// ajustes.txt ("salvosDestino") does NOT carry the "-" of the account rows. (The first
// version of this comment said the opposite of the code.) The local list is written
// with BOTH values — see the V_SALVOS note in ajustes.c and the opening of salvos.h.
int   ajustes_salvos_no_trakt(void);
void  ajustes_definir_salvos_no_trakt(int noTrakt);
// 1 = the "+" also publishes to Simkl's Plan to Watch (#110).
int   ajustes_salvos_no_simkl(void);
// The SAVED INDICES of "Onde o + salva" (salvosDestino) and of the
// "Continuar assistindo" source (cwFonteLocal). They are a contract with the ajustes.txt of whoever
// already uses the app: a new value goes at the end, never in the middle. tests/simkl_cw.sh
// checks each one against the label in ajustes.c.
enum { AJ_SALVOS_LOCAL = 0, AJ_SALVOS_TRAKT = 1, AJ_SALVOS_SIMKL = 2 };
enum { AJ_CWF_AMBAS = 0, AJ_CWF_CONTA = 1, AJ_CWF_TRAKT = 2, AJ_CWF_SIMKL = 3 };
// Automatic sending of the log (Sobre). 1 = on.
int   ajustes_envio_auto(void);
// Strength of the title background's vignette, 0..1 (1 = the web's measure).
float ajustes_detalhe_veu(void);
int   ajustes_trailer_auto(void);      // muted trailer in the title page background
int   ajustes_trailer_hero(void);      // muted trailer on the home's highlight
int   ajustes_trailer_qualidade(void); // teto em linhas (1080/720/480); 0 = a maior
int   ajustes_trailer_fonte(void);     // TRF_* de trailerfonte.h; 0 = automatico
float ajustes_trailer_zoom(void);      // ampliacao do trailer (1.0 = quadro inteiro)
void  ajustes_definir_envio_auto(int ligado);
// Highlight source (ARTEHERO_*) and "Destaque com outra arte", saved immediately.
void  ajustes_definir_destaque(int fonte, int diferente);
// homeImdbRatingsVisibility: 0 SHOW_ALL, 1 HIDE_ALL
int   ajustes_notas_home(void);
// discoverLocation: 0 in_search, 1 in_sidebar, 2 off
int   ajustes_local_descobrir(void);
int   ajustes_descobrir_na_busca(void); // searchDiscoverEnabled (derivado)
int   ajustes_menu_descobrir(void);     // Explorar button in the top navigation

// --- LAYOUT: continue watching -----------------------------------------------
// 1 = ask for a 3840x2160 surface at window creation. The TV may ignore it,
// and most do — the `janela=... drawable=...` line of the log says what it
// answered. See the note in main.c.
int   ajustes_4k(void);
int   ajustes_cw_ligado(void);          // continueWatchingEnabled
int   ajustes_cw_ok_toca(void);         // OK no card: 1 = toca direto (cwOkLocal)
int   ajustes_cw_estilo(void);          // 0 card, 1 largo (wide), 2 poster
int   ajustes_cw_thumb_episodio(void);  // useEpisodeThumbnailsInCw
// AJ_CWF_*: 0 = all (account first, Trakt and — when linked — Simkl
// filling in), 1 = only the Nuvio account, 2 = only Trakt, 3 = only Simkl. Local: the
// official app does not have this choice.
int   ajustes_cw_fonte(void);
int   ajustes_cw_desfocar_proximo(void);// blurContinueWatchingNextUp
int   ajustes_cw_do_episodio_mais_alto(void); // nextUpFromFurthestEpisode
int   ajustes_cw_mostrar_nao_exibidos(void);  // showUnairedNextUp
// continueWatchingSortMode: 0 default, 1 streaming_style, 2 split_upcoming
int   ajustes_cw_ordem(void);

// --- LAYOUT: pagina de detalhe (efeito vive em detail.c) ---------------------
int   ajustes_desfocar_nao_assistidos(void); // blurUnwatchedEpisodes
int   ajustes_botao_trailer(void);           // detailPageTrailerButtonEnabled
int   ajustes_meta_externo(void);            // preferExternalMetaAddonDetail

// --- LAYOUT: foco no poster --------------------------------------------------
int   ajustes_expandir_poster(void);         // focusedPosterBackdropExpandEnabled
float ajustes_expandir_poster_atraso(void);  // em segundos
// 1.6: trailer muted inside the expanded poster (needs Expandir pôster ao focar).
int   ajustes_trailer_cartaz(void);
// RED on the Home (Roro, 09/12): turns poster trailers on/off without Settings.
void  ajustes_definir_trailer_cartaz(int ligado);
int   ajustes_disponibilidade(void);  // availability badge on Home cards
int   ajustes_proximo_auto(void);     // next episode starts by itself at the end
int   ajustes_navegacao_horizontal_rapida(void); // fastHorizontalNavigationEnabled
// 1 = draw the coloured ring on the focused poster on the Home. Off, focus
// is still told by the poster's SIZE and by the animation; all that goes is the border.
// LOCAL option: the official app has no equivalent, so it neither comes nor goes in the
// account blob (see the salvosDestino note in CHAVE[]).
int   ajustes_borda_foco(void);

// --- LAYOUT: profundidade dos cartoes ---------------------------------------
int   ajustes_profundidade(void);            // cardDepthEnabled
float ajustes_profundidade_borda(void);      // 0..1 (cardDepthEdgeStrength/100)
float ajustes_profundidade_brilho(void);     // 0..1 (cardDepthSheenStrength/100)
float ajustes_profundidade_cobertura(void);  // 0..1 (cardDepthEdgeCoverage/100)
int   ajustes_profundidade_posters(void);
int   ajustes_profundidade_cw(void);
int   ajustes_profundidade_episodios(void);
int   ajustes_profundidade_elenco(void);
int   ajustes_profundidade_trailers(void);

// --- LAYOUT: item size -------------------------------------------------------
// WARNING, it is the trap that already cost a wrong measurement: in the MODERN layout
// `posterCardWidthDp` does NOT change the poster size. `buildModernHomeSizingStyle`
// generates --home-poster-width: 218px for 120dp, but the modern layout's stylesheet
// redefines the variable as 212px in .home-screen-shell.home-layout-modern
// (components.css:6462) and that is the one that wins — CHECKED in the running app: changing the
// inline variable from 218 to 300 did not move the card by one pixel. What comes out of the
// preference is only the RADIUS.
int   ajustes_largura_poster_dp(void);
int   ajustes_raio_poster_dp(void);
// IMAGE QUALITY: 0 low, 1 default, 2 high.
//
// Applies to art that COMES IN from now on — what is already decoded
// stays as it is until evicted. The consumers are tex_cache (the decoding
// ceiling of each request) and artehero (which version of the url to ask for).
int   ajustes_qualidade_imagem(void);
float ajustes_raio_poster_px(void);   // raio em px (dp x 2)

// --- INTEGRACOES --------------------------------------------------------------
// snake_case keys identical to those of tmdb_settings / mdblist_settings in the
// account blob (the web's profileSettingsSyncService.js) — ajustes_aplicar_blob
// applies them on its own. Each accessor already combines the master: with the integration
// off, ALL the ajustes_tmdb_* / ajustes_mdblist_fonte() return 0.
int         ajustes_tmdb_ligado(void);          // tmdb_enabled
const char *ajustes_tmdb_idioma(void);          // "pt-BR", "en-US"… (TMDB)
int         ajustes_tmdb_arte(void);            // tmdb_use_artwork
int         ajustes_tmdb_basico(void);          // tmdb_use_basic_info
int         ajustes_tmdb_ficha(void);           // tmdb_use_details
int         ajustes_tmdb_datas(void);           // tmdb_use_release_dates
int         ajustes_tmdb_elenco(void);          // tmdb_use_credits
int         ajustes_tmdb_prod(void);            // tmdb_use_productions
int         ajustes_tmdb_redes(void);           // tmdb_use_networks
int         ajustes_tmdb_eps(void);             // tmdb_use_episodes
int         ajustes_tmdb_trailers(void);        // tmdb_use_trailers
int         ajustes_tmdb_mais(void);            // tmdb_use_more_like_this
int         ajustes_tmdb_col(void);             // tmdb_use_collections
int         ajustes_tmdb_cw(void);              // tmdb_enrich_continue_watching

int         ajustes_mdblist_ligado(void);       // mdblist_enabled
// `fonte` is an ExFonte from extras.h (trakt, imdb, tmdb, tomatoes, audience,
// metacritic, letterboxd). 0 = hide that source's rating on the row.
int         ajustes_mdblist_fonte(int fonte);   // mdblist_show_*
// 1 = the title page's episode-rating grid and Quality arc use IMDb (default).
int         ajustes_notas_grafico_imdb(void);
// 1 = the expanded Home card shows the row-movement chip (off by default).
int         ajustes_tendencia_fileira(void);
// 1 = the Home spotlight advances by itself (default); 0 = arrows only.
int         ajustes_hero_rotacao(void);

// --- SETTINGS THAT COME FROM THE ACCOUNT -------------------------------------
// Applies the blob from `sync_pull_profile_settings_blob` (the `settings_json` object,
// as raw JSON text) over the local values. Returns how many options changed.
//
// WHY THIS EXISTS: the ~40 keys of this file (`heroSectionEnabled`,
// `continueWatchingCardStyle`, `cardDepthEnabled`, `posterCardWidthDp`...) are
// the SAME as the web app's, and the defaults here were transcribed by hand from the profile of
// whoever put the package together. Without applying the blob, whoever installs gets someone
// else's layout and not their own — the same defect that art/addons.txt had.
//
// A key absent from the blob does NOT touch the option, and a text value that this app does not
// recognise does not either: swapping for a default would be inventing a choice the
// user never made.
int ajustes_aplicar_blob(const char *json);

// THE RETURN PATH (#85): returns in *saida a copy of the blob `base` (the same
// `settings_json` object that ajustes_aplicar_blob reads) with THIS TV's values
// written over it. Returns how many keys were rewritten; 0 when there was
// nothing to change, and in that case *saida stays NULL. The caller frees with free().
//
// WHAT IT DOES NOT DO, and this is the point: it does not INVENT a key. Only what already exists in the blob
// is rewritten, and only the value. Rebuilding the object here would send back a blob
// with only the keys this app knows — and the server keeps whatever comes,
// so the TV would erase from the account everything that only the web app uses.
//
// The DEVICE settings do not go up (4K surface, image memory ceiling,
// art quality, interface language, reduced animations, log
// sending, row limit/order, focus reset, focus border, manual
// source, saved-items destination): they describe this TV, not the person's taste, and
// the account is only one for the living-room TV and the bedroom one. See somenteDesteAparelho.
int ajustes_mesclar_blob(const char *base, char **saida);

// 1.6 look: the art the home hero last showed, blurred, as the full-screen
// background of Settings and Search. Draw it first; one full-screen layer.
void ajustes_fundo_desfocado(void);

#endif
