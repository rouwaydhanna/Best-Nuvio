// Ajustes (Settings): a vertical list in sections, label on the left and value on the right.
//
// The rule that organises the whole screen: there are THREE kinds of row and they
// MUST look different. A choice row opens a list on OK; a
// NUMERIC row adds a fill bar under the value, because "28%" without a bar does not say where it sits in the
// range; a read-only row gets a dimmed highlight, without arrows. With the same
// drawing on all three, the user presses left and right on the app version
// expecting something to happen — that is why the distinction became a requirement.
//
// The keys and groupings follow the Layout screen of the web app
// (js/ui/screens/settings/settingsScreen.js), including the Portuguese labels
// read from the running screen.
#include "fila.h"
#include "ajustes.h"
#include "protetor.h"
#include "restricao.h"
#include "dados.h"
#include "stalker.h"
#include "xtream.h"
#include "teclado.h"
#include "descoberta.h"
#include "extras.h"
#include "fileiras.h"
#include "listas.h"
#include "idioma.h"
#include "linguas.h"
#include "addons.h"
#include "plugins.h"
#include "seekr.h"
#include "campo.h"
#include <ctype.h>
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "home.h"
#include "catalogo.h"
#include "anim.h"
#include "layout.h"
#include "sessao.h"
#include "sync.h"
#include "perfis.h"
#include "traktauth.h"
#include "trakt.h"
#include "traktvistos.h"
#include "simklauth.h"
#include "simkl.h"
#include "qr.h"
#include "atualizacao.h"
#include "avisos.h"
#include "js.h"
#include "artehero.h"
#include "artereserva.h"
#include "corviva.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// App version: comes from the build (-DNV_VERSAO, which tools/env.sh reads from
// appinfo.json). It used to be a literal here and stayed stuck at 1.0.44 for nine
// releases — the Ajustes screen lied about the version. "dev" only appears in a
// manual build, without env.sh.
#ifndef NV_VERSAO
#define NV_VERSAO "dev"
#endif
#define AJ_VERSAO       NV_VERSAO

// TEXT OVER THE ACCENT COLOUR: WHITE, unless the accent is white (or
// nearly). Owner's rule (21/09/2026): "if the accent is not white, the text
// colour has to be white". Before it was a hard-coded 20, from when the accent
// was always white; with pink the dark text looked dirty. The measure lives in
// ajustes_acento_tinta, which every module uses.
#define AJ_TEXTO_ESCURO  (tintaFoco())
#define AJ_TEXTO_ESCURO2 (tintaFoco() > 128 ? 232 : 50)   // valor, um degrau abaixo
static int tintaFoco(void) { return ajustes_acento_tinta(NULL, NULL, NULL) > 0.5f ? 255 : 20; }
static int focoEscuro(void) { return tintaFoco() < 128; }   // is the focus surface light?
#define AJ_LINHA_H       88.0f
#define AJ_LINHA_GAP      8.0f
// Category header at the top of the list: title + subtitle, the web's
// `settings-content-header`. 38 for the headline + 12 + 22 for the caption, and the
// breathing room up to the first row.
#define AJ_SEC_CABEC    112.0f
// BLOCK label in the middle of the category (ROT in TELA), with no focus.
#define AJ_SUB_CABEC     50.0f
// COLLAPSIBLE GROUP: a two-height row, title and description — the same
// composition as the guide's addon rows (TXT_BODY on top, TXT_CAPTION at 36
// px), because the description is what says what is inside before opening.
#define AJ_GRUPO_H      104.0f
// The options of an open group come in INDENTED: without the indent, the group's first row
// and the next group's first row read as the same list.
#define AJ_RECUO         40.0f
// Not a constant: it follows the rail, like all the rest of the content. With the
// bar collapsed the list also starts at 104 — leaving 248 hard-coded here made
// the Ajustes screen the only one misaligned with the others.
// Horizontal tabs inside a wide panel, as in Enhanced. Scrolling
// guarantees the last ones remain reachable on the remote, even with
// long names in another language.
#define AJ_IDX_X        ajustes_conteudo_x()
#define AJ_IDX_H         72.0f
#define AJ_IDX_ICONE     32.0f    // side of the icon inside the category row
// 1.6 LAYOUT (measured on Roro's TV recording of Better Nuvio 1.6.18): a frosted
// glass column on the left with a large "Settings" title and the categories one
// under the other, the options in a glass card in the middle and the help text in
// a plain column on the right, all over the blurred art of the title the home had
// in focus.
#define AJ_SIDE_X        56.0f
#define AJ_SIDE_Y       150.0f
#define AJ_SIDE_W       430.0f
#define AJ_SIDE_H       890.0f
#define AJ_SIDE_LINHA    72.0f
#define AJ_LISTA_X      640.0f
#define AJ_INFO_X      1480.0f
#define AJ_ABAS_W       (NV_TELA_W - AJ_LISTA_X - NV_CONTENT_PAD)
// Appearance has the colour gallery across the full width. In the other categories,
// the help column keeps the poster, cache and quality previews.
#define AJ_LISTA_W      (secAtual == 1 ? AJ_ABAS_W : 780.0f)
#define AJ_PAD           34.0f    // row border to the text
#define AJ_TOPO          176.0f   // top of the list; includes the section header
#define AJ_BASE         1010.0f
#define AJ_TEMA_H        260.0f
// Row radius as a fraction of the shorter side (the shader's SDF is normalised):
// 12px over 88 of height.
#define AJ_RAIO           0.14f

// Enum order = order in the key file and in the tables. Adding in the MIDDLE
// is safe: the file is per key, not positional (see ajustes_dir). It is NOT the
// order of the SCREEN: where each option appears is decided in TELA[], and the
// group comments below are those of the version in which the enum was the screen.
typedef enum {
  // Reproducao
  AJ_QUALIDADE, AJ_DV, AJ_ATMOS, AJ_LEG_LINGUA, AJ_AUD_LINGUA,
  AJ_PAUSA_OVERLAY, AJ_FONTE_MANUAL, AJ_FONTE_AUTO, AJ_FONTE_REPOR,
  // Layout da Home
  AJ_LANDSCAPE, AJ_HERO_CHEIO, AJ_HERO_FUNDO, AJ_HERO_ARTE_DIF, AJ_HERO_TRAILER,
  // Fileiras da Home
  AJ_FIL_LIMITE, AJ_FIL_ORDEM,
  // Conteudo da Home
  AJ_RAIL, AJ_RAIL_MODERNA, AJ_RAIL_BLUR, AJ_HERO, AJ_HERO_CATALOGOS,
  AJ_PS_FUNDO,
  AJ_DESCOBRIR, AJ_ROTULOS, AJ_NOME_ADDON, AJ_SUFIXO_TIPO,
  AJ_OCULTAR_NLANC, AJ_NOTAS_HOME, AJ_GRAD_CLASSICO,
  // Continuar assistindo
  AJ_CW_LIGADO, AJ_CW_OK, AJ_CW_FONTE, AJ_CW_ESTILO, AJ_CW_THUMB, AJ_CW_BLUR_PROX,
  AJ_CW_FURTHEST, AJ_CW_NAO_EXIBIDOS, AJ_CW_ORDEM,
  // Pagina de detalhe
  AJ_DET_BLUR_NAO_VISTOS, AJ_DET_TRAILER, AJ_DET_META_EXT, AJ_DET_DATA_CHEIA,
  AJ_DET_VEU, AJ_DET_TRAILER_AUTO, AJ_TRAILER_QUAL, AJ_TRAILER_ASPECTO,
  AJ_TRAILER_FONTE,
  // Foco no poster
  AJ_EXPANDIR, AJ_EXPANDIR_ATRASO, AJ_NAV_RAPIDA, AJ_BORDA_FOCO,
  // Profundidade
  AJ_PROF, AJ_PROF_BORDA, AJ_PROF_BRILHO, AJ_PROF_COBERTURA,
  AJ_PROF_POSTERS, AJ_PROF_CW, AJ_PROF_EPS, AJ_PROF_ELENCO, AJ_PROF_TRAILERS,
  // Tamanho do item
  AJ_LARGURA_DP, AJ_RAIO_DP, AJ_QUALIDADE_IMG,
  // Interface
  AJ_IDIOMA, AJ_ANIM, AJ_RESOLUCAO, AJ_TEMA, AJ_COR_LOGO, AJ_FONTE_APP,
  // Conta
  AJ_PERFIL_ATIVO, AJ_SYNC, AJ_ADDONS, AJ_PLUGINS,
  AJ_STALKER_PORTAL, AJ_STALKER_MAC, AJ_STALKER_LIMPAR,
  AJ_XTREAM_SERVIDOR, AJ_XTREAM_USUARIO, AJ_XTREAM_SENHA, AJ_XTREAM_LIMPAR,
  AJ_SALVOS_DEST, AJ_TRAKT, AJ_SIMKL, AJ_SAIR,
  // Sobre
  AJ_VERSAO_I, AJ_ATUALIZAR, AJ_ENVIAR_LOG, AJ_ENVIO_AUTO, AJ_ESPACO, AJ_TEX_MB,
  // Integracoes — TMDB (tmdb_settings of the account blob, see
  // the web's profileSettingsSyncService.js)
  AJ_TMDB_LIGADO, AJ_TMDB_IDIOMA, AJ_TMDB_ARTE, AJ_TMDB_BASICO, AJ_TMDB_FICHA,
  AJ_TMDB_DATAS,
  AJ_TMDB_ELENCO, AJ_TMDB_PROD, AJ_TMDB_REDES, AJ_TMDB_EPS, AJ_TMDB_TRAILERS,
  AJ_TMDB_MAIS, AJ_TMDB_COL, AJ_TMDB_CW,
  // Integracoes — MDBList (mdblist_settings do blob)
  AJ_MDB_LIGADO, AJ_MDB_CHAVE, AJ_MDB_TRAKT, AJ_MDB_IMDB, AJ_MDB_TMDB,
  AJ_MDB_LETTER, AJ_MDB_TOMATES, AJ_MDB_AUDIENCIA, AJ_MDB_META, AJ_MDB_MAL,
  AJ_DIAGNOSTICO,
  // SPEED TEST SHORTCUT, right below the diagnostics (owner,
  // 25/09/2026): the same diagnostics screen, opened already on the test — the
  // "Teste de velocidade" button inside it required going through the goal choice
  // just to get there.
  AJ_VELOCIDADE,
  AJ_LEG_FAVORITOS,
  AJ_SEEKR_CHAVE,
  AJ_MENU_DESCOBRIR,
  // Age-rating limit of the ACTIVE PROFILE. Lives in restricao.c (one file per
  // profile); valor[] only mirrors it for this screen.
  AJ_CLASSIF_MAX,
  // Watch queue of the ACTIVE PROFILE (fila.c): binge mode mirrors fila.c the
  // same way; "clear queue" is an action.
  AJ_MARATONA,
  AJ_LIMPAR_FILA,
  // 1.6: the trailer plays muted inside the expanded focused poster.
  AJ_TRAILER_CARTAZ,
  // Next episode starts by itself at the end of an episode (on by default).
  AJ_PROX_AUTO,
  // Shortcut to the rows sheet, opened on "Not on Home" where the Trakt rows wait.
  AJ_TRAKT_FILEIRAS,
  // Screensaver (protetor.c), local to this TV.
  AJ_PROT_ATRASO, AJ_PROT_FONTE, AJ_PROT_TROCA, AJ_PROT_RELOGIO, AJ_PROT_INFO,
  AJ_PROT_VER,
  // Best resolution / "no sources" badge on Home cards (disponivel.c).
  AJ_DISPONIVEL,
  // Which per-episode rating feeds the title page's charts (1.5.67).
  AJ_NOTAS_GRAFICO,
  // Row-movement chip on the expanded Home card ("Down 1 in this row"). Off by
  // default: Roro asked whether it was needed at all (2026-12-07).
  AJ_TENDENCIA,
  // The Home spotlight moves to the next title by itself (on by default).
  // Off = it only changes with Left/Right (Roro, 2026-12-07).
  AJ_HERO_ROTACAO,
  // 1.6 DESIGN (Roro, 2026-12-09). AJ_ESTILO16 is a PRESET: choosing "1.6" or
  // "Classic" writes the rows below it (and the poster shape / Continue watching
  // style); each row stays adjustable on its own afterwards.
  AJ_ESTILO16, AJ_FONTE_TITULOS, AJ_FOCO_BRILHO, AJ_FOCO_ESCURECE, AJ_FUNDO_OLED,
  // 1.6.1: right-hand top bar cluster, slim episode cards.
  AJ_BARRA_DIREITA, AJ_EP_FINOS,
  // Trakt sync status (traktvistos.c), Settings > Services (Roro, 2026-12-09).
  AJ_TK_ULTIMA, AJ_TK_FILMES, AJ_TK_SERIES, AJ_TK_EPS, AJ_TK_LISTA, AJ_TK_SINC,
  // 1.6.14: title page below the episodes as tabs (Details gathers the rest).
  AJ_PAGINA_ABAS,
  // 1.6.22: subtitles a step dimmer on HDR / Dolby Vision video (Nuvio-KE 1.1),
  // off by default (Roro, 2026-12-10: "maybe if it's a setting").
  AJ_LEG_HDR,
  // 1.6.24 (NuvioTV 1.1.0, Roro's picks 2026-12-11): subtitles slide up above
  // the player controls while they show; player controls a step dimmer on
  // HDR / Dolby Vision video. Both on by default.
  AJ_LEG_SOBE, AJ_CTRL_HDR,
  AJ_N
} OpcaoId;

static const char *V_QUALIDADE[] = { "Automática", "4K", "1080p", "720p" };
static const char *V_LIGA[]      = { "Ligado", "Desligado" };
// "Fonte automatica" (issue #130). The INDEX is the saved one (fonteAutoLocal) and the
// FONTEAUTO_* of fonteauto.h: 0 = the scoring rule, 1 = the first one in the
// addon's list, and only it — Nuvio's "Auto-play first source".
static const char *V_FONTE_AUTO[] = { "Melhor fonte", "Primeira da lista" };
// How many OTHER sources the automatic mode tries when the chosen one does not open. The
// index is the number (fonteReporLocal); up to 1.4.3 it was 7, fixed, and each
// attempt is one more file on the person's debrid account.
static const char *V_FONTE_REPOR[] = { "Desligado", "1 fonte", "2 fontes", "3 fontes" };
// #90: the art background of the profile selection screen (psfundo.c). "Automático"
// is the current behaviour (profile first, catalogue as fallback, with
// rotation); "Desligado" returns the screen to what it was before the issue — psfundo
// draws nothing and only the profile's own `profile_background_url` (if any)
// appears. It does NOT have the sources of fil_hero_fonte() (top of the catalogue / chosen
// row): that preference is per PROFILE, and here, before anyone
// chooses a profile, there is no profile to read the preference from (see the note in
// perfilsel.c).
static const char *V_PS_FUNDO[]  = { "Automático", "Desligado" };
// Per-episode ratings on the title page's grid and Quality arc. IMDb first:
// Roro prefers IMDb (2026-12-07). Rotten Tomatoes has no per-episode scores.
static const char *V_NOTAS_GRAFICO[] = { "IMDb", "Trakt" };
// Memory ceiling for images. The index becomes MB in ajustes_tex_mb; 0 is the
// automatic rule by RAM (tex_cache.c). Chosen per DEVICE: it stays in
// ajustes.txt and never goes to the account — the living-room TV and the bedroom one do not have
// the same RAM. Report #71: the "Memoria usada por imagens" row looked like
// a setting and was not; this one is.
// 400 and 512 only pass the lock on a TV with 3 GB or more (C1/C2/C3); the 2.2
// GB C9 stops at 300, which is the only value above the automatic one measured on a device.
static const char *V_TEX_MB[]    = { "Automático", "96 MB", "160 MB", "240 MB", "300 MB", "400 MB", "512 MB" };
static const int   TEX_MB_DE[]   = { 0, 96, 160, 240, 300, 400, 512 };
// THREE IMAGE PRESETS. The name says what the person gains, not what the cache
// does: "Alta" (High) is more art pixels and more memory; "Baixa" (Low) is art that arrives
// sooner and fits on a TV with little RAM.
static const char *V_QUALIMG[]   = { "Baixa", "Padrão", "Alta" };
static const char *V_QUALTRAIL[] = { "Máxima", "1080p", "720p", "480p" };
static const char *V_ASPTRAIL[]  = { "Zoom cinema", "Zoom leve", "Zoom ultra", "Original" };
// Trailer source (trailerfonte.h). The index is the saved one and the module's
// TRF_*: 0 Automatico, 1 Apple, 2 IMDb, 3 YouTube — do not reorder.
static const char *V_TRAILFONTE[] = { "Automático", "Apple TV", "iTunes", "YouTube" };
static const char *V_IDIOMA[]    = { "Português", "English" };
static const char *V_FONTE_APP[] = { "Inter", "DM Sans", "Open Sans" };
static const char *V_ANIM[]      = { "Completas", "Reduzidas" };
static const char *V_ESTILO16[]  = { "1.6", "Clássico" };
static const char *V_FONTE_TIT[] = { "Igual à interface", "Condensada" };
// Screensaver. The ORDER is what ajustes.txt saves: append, never insert.
static const char *V_PROT_ATRASO[] = { "Desligado", "1 min", "2 min", "5 min", "10 min", "15 min", "30 min" };
static const int   PROT_MIN_DE[]   = { 0, 1, 2, 5, 10, 15, 30 };
static const char *V_PROT_FONTE[]  = { "Mistura", "Continuar assistindo", "Minha lista",
                                       "Fileiras da Home", "Só o relógio" };
static const char *V_PROT_TROCA[]  = { "10 s", "20 s", "30 s", "1 min" };
static const int   PROT_TROCA_DE[] = { 10, 20, 30, 60 };
static const char *V_PROT_RELOGIO[] = { "Hora e data", "Só a hora", "Desligado" };
// THE ORDER MATTERS: index 0 is the default (see the defaults list, which is
// positional), and the default must be 1080p. On a TV that does NOT grant the
// 4K surface the choice does nothing, and on one that does it quadruples the
// fill — not something to switch on by itself on any device.
static const char *V_RESOLUCAO[] = { "1080p", "4K (experimental)" };
// `collapseSidebar`: collapsed = the rail disappears and the content starts at 104.
static const char *V_RAIL[]      = { "Recolhida", "Fixa" };
// `continueWatchingCardStyle`, validado em layoutPreferences.js contra
// exatamente estes tres valores.
static const char *V_CW[]        = { "Card", "Largo", "P\xc3\xb4ster" };
// SOURCE of "Continuar assistindo" (Continue watching). Both already exist and are already merged in
// montarContinuar (descoberta.c); this only chooses which ones come in.
//   Ambas  = account first, Trakt and Simkl filling in what is missing
//   Conta  = only the Nuvio account progress (syncprog.c)
//   Trakt  = only Trakt's /sync/playback
//   Simkl  = only Simkl's /sync/playback and "watching" (simkl.c, #110)
// THE INDEX IS WHAT IS SAVED in ajustes.txt ("cwFonteLocal N"), so the
// order is a contract: "Simkl" came in AT THE END so that those who already had 1 or 2 keep
// reading Conta and Trakt. The numbers have names in ajustes.h (AJ_CWF_*), and
// tests/simkl_cw.sh checks the label per index. "Ambas" keeps the
// old name even though it is now three: it is the label that existing users know, Simkl only
// joins it once linked, and the row's help states the whole rule.
static const char *V_CW_FONTE[]  = { "Ambas", "Conta Nuvio", "Trakt", "Simkl" };
// `continueWatchingSortMode`, normalizado em normalizeContinueWatchingSortMode.
static const char *V_CW_ORDEM[]  = { "Padrão", "Estilo streaming", "Separar futuros" };
// What a short OK press does on a resume card (issue #93): opens the
// episode straight in the player, or opens the title page as it always did.
// Local, like cwFonteLocal — the official app has no such choice.
static const char *V_CW_OK[]     = { "Retomar", "Abrir página" };
// `discoverLocation`, validado contra estes tres.
static const char *V_DESCOBRIR[] = { "Mostrar na Busca", "Na barra lateral", "Desligado" }; // legado oculto
// `homeImdbRatingsVisibility` — normalizeHomeImdbRatingsVisibility only accepts
// SHOW_ALL and HIDE_ALL.
static const char *V_NOTAS[]     = { "Mostrar", "Ocultar" };
// Hero art source. The value 0 keeps the current behaviour, including the
// episode still when the row is Continuar assistindo. The other values
// ask for the art from that source FOR THE TITLE — the one that came with the item or, for TMDB
// and Trakt, the one fetched by IMDb id (virtual url, artereserva.h); never a
// generic background. Applies to the highlight, detail and landscape card (artehero.h).
// The index is saved in heroFundoLocalV2 and follows ARTEHERO_*.
// The old heroFundoLocal is converted when reading ajustes.txt.
static const char *V_HERO_FONTE[] = {
  "Automático", "Catálogo / Cinemeta", "IMDb / Metahub", "TMDB", "Trakt",
  "Apple TV", "Anime (Kitsu / AniList)"
};
// WHERE THE "+" WRITES BESIDES THE LOCAL LIST.
//
// The local list (salvos.c) is ALWAYS written, with both values, and that is not
// an oversight: before it the "+" saved nothing to disk, so anyone without
// Trakt linked lost everything on the first discovery cycle. See the opening note
// of salvos.h. What this choice decides is whether the "+" ALSO publishes
// to the Trakt watchlist.
//
// Default "Watchlist do Trakt" = the behaviour the app already had. Changing the
// default to the local list would make the "+" of Trakt users stop publishing there
// after an update, with nobody having asked for it.
//
// "Plan to Watch do Simkl" (#110) came in AT THE END for the same reason as
// V_CW_FONTE: the index is the saved one ("salvosDestino N"), and 1 has to
// stay Trakt. With it the "+" publishes to Plan to Watch, and Plan to Watch
// starts to come into Salvos (descoberta.c). Names in ajustes.h (AJ_SALVOS_*).
static const char *V_SALVOS[]    = { "Lista do Nuvio", "Watchlist do Trakt",
                                     "Plan to Watch do Simkl" };
// `tmdb_language` in the account blob stores only the BASE language ("pt", "en") —
// normalizeTmdbLanguageForAndroid cuts the region. The list here is short on
// purpose: the web's is generated from the whole AVAILABLE_LANGUAGES, and cycling through
// 40 languages with a control arrow is worse than covering those that make sense on
// this TV. "Da interface" preserves the previous behaviour: pt-BR when the
// interface is in Portuguese, en-US in English.
static const char *V_TMDB_LING[] = {
  "Da interface", "Português (Brasil)", "English", "Español", "Français",
  "Deutsch", "Italiano", "Português (Portugal)", "日本語", "한국어", "中文"
};
// Filled in rotulosDeIdioma(), at startup: the names come from linguas.c
// instead of being a second hand-written list here. LING_MAX_OPC is slack: if
// linguas.c grows, the excess simply does not appear — better than reading
// outside the array.
// 32: linguas.c's list has 30 entries (2 actions + 28 languages). The previous
// value was 24 and silently TRUNCATED — the languages at the end of the list existed
// in linguas.c and did not show on screen.
#define LING_MAX_OPC 32
// THEME: the twelve fixed themes change only the accent colour. The local
// immersive option also follows the art in scene on the background and ambient light.
//
// The web app has twelve themes and each one changes eleven CSS variables, the
// background included. Of the fixed themes ONE comes in: `--focus-color`, the ring that marks where
// focus is. The reason is measured: the greys
// of this interface were calibrated one by one against the #0D0D0D background (see
// NV_COR_FUNDO in layout.h, and the 1.0:1 contrast defect it describes).
// Swapping the background for a fixed theme would invalidate that whole calibration. The immersive
// mode uses a dark base derived from the art that preserves contrast.
//
// The values are the `--focus-color` of the web app's themeColors.js, copied,
// not chosen — and so the TV shows the same colour the person saw there.
static const struct { float r, g, b; } TEMA_ACENTO[] = {
  { 1.000f, 1.000f, 1.000f },   // WHITE        #ffffff
  { 1.000f, 0.322f, 0.322f },   // CRIMSON      #ff5252
  { 0.259f, 0.647f, 0.961f },   // OCEAN        #42a5f5
  { 0.671f, 0.278f, 0.737f },   // VIOLET       #ab47bc
  { 0.400f, 0.733f, 0.416f },   // EMERALD      #66bb6a
  { 1.000f, 0.655f, 0.149f },   // AMBER        #ffa726
  { 0.925f, 0.251f, 0.478f },   // ROSE         #ec407a
  { 1.000f, 0.831f, 0.361f },   // GOLD         #ffd45c
  { 0.482f, 0.941f, 0.553f },   // JADE         #7bf08d
  { 1.000f, 0.702f, 0.478f },   // ROSE_GOLD    #ffb37a
  { 0.302f, 0.890f, 1.000f },   // ARCTIC_BLUE  #4de3ff
  { 0.953f, 0.961f, 0.969f },   // GRAPHITE     #f3f5f7
};
#define AJ_N_TEMAS (int)(sizeof TEMA_ACENTO / sizeof *TEMA_ACENTO)
// Indices 0..11 remain the same as the account's themes. The local dynamic
// option now uses immersive mode; the saved index is still 12.
// The old indices 12..15 are converted when reading ajustes.txt.
#define AJ_TEMA_IMERSIVA    AJ_N_TEMAS
#define AJ_N_TEMAS_OPC      (AJ_N_TEMAS + 1)
// The gallery shows the dynamic one first without renumbering the persisted values
// or the twelve identifiers shared with the account.
static int temaPosicao(int indice) {
  return indice == AJ_TEMA_IMERSIVA ? 0 : indice + 1;
}
static int temaIndice(int posicao) {
  return posicao == 0 ? AJ_TEMA_IMERSIVA : posicao - 1;
}
static const char *V_TEMA[] = {
  "Branco", "Carmesim", "Oceano", "Violeta", "Esmeralda", "Âmbar",
  "Rosa", "Dourado", "Jade", "Ouro rosé", "Azul ártico", "Grafite",
  "Dinâmica imersiva"
};
_Static_assert(sizeof V_TEMA / sizeof *V_TEMA == AJ_N_TEMAS_OPC,
               "V_TEMA: os doze temas da conta e o dinamico imersivo");
// SAME ORDER as TEMA_ACENTO and V_TEMA: it is the index that links the three.
//
// NO LITERAL FOR THE DYNAMIC ONE, on purpose: the web app does not have that theme, and
// this list is what decides what the account accepts and what goes up. A "DYNAMIC" here
// would let a future blob turn on the dynamic one without the person asking on this TV, and on
// upload it would write to the account a value the web does not know how to draw. The rule for
// the two directions is in ajustes_aplicar_blob and ajustes_mesclar_blob
// (temaDinamico).
static const char *W_TEMA[] = {
  "WHITE", "CRIMSON", "OCEAN", "VIOLET", "EMERALD", "AMBER",
  "ROSE", "GOLD", "JADE", "ROSE_GOLD", "ARCTIC_BLUE", "GRAPHITE", NULL
};

static const char *V_LINGUA[LING_MAX_OPC];
static int         nLingua;
static void rotulosDeIdioma(void) {
  int i, n = ling_opcao_n();
  if (n > LING_MAX_OPC) n = LING_MAX_OPC;
  for (i = 0; i < n; i++) {
    const char *c = ling_opcao_codigo(i);
    // "" = follow the account; "*" = show all. The first two are actions, not
    // languages, and so have their own label.
    // NO i18n() HERE ON PURPOSE: rotulosDeIdioma() runs once per opening
    // of the screen (ajustes_iniciar/ajustes_dir), not every frame. If it translated
    // here, switching "Idioma da interface" to English WITHIN the same Ajustes
    // session would leave the language list stuck in the old language until the screen
    // reopened. By keeping the raw name, whoever translates is desenhaLinha->txt_linha_corta
    // every frame (text.c applies i18n() to whatever is drawn, always with the
    // CURRENT language) — the same reason the other labels in this table
    // (V_QUALIDADE etc.) also stay in Portuguese here.
    V_LINGUA[i] = !c[0] ? "Da conta"
                : !strcmp(c, "*") ? "Todas"
                : !strcmp(c, "~") ? "Original do título"
                : ling_nome(c);
  }
  nLingua = n;
}

// Nature of the row.
// OP_ACAO responds to OK, not to left/right. It is NOT read-only: a row
// that does something must have the same emphasis as one that changes a value, otherwise the
// user presses OK expecting nothing to happen.
typedef enum { OP_ESCOLHA, OP_NUMERO, OP_LEITURA, OP_ACAO } OpcaoTipo;

typedef struct {
  const char  *rotulo;
  OpcaoTipo    tipo;
  const char **valores;   // OP_ESCOLHA
  int          n;         // OP_ESCOLHA: quantos valores
  int          min, max, passo;   // OP_NUMERO
  const char  *sufixo;            // OP_NUMERO: "%", "s", "dp"
} Opcao;

#define ESC(rot, vals, qtd) { rot, OP_ESCOLHA, vals, qtd, 0, 0, 0, NULL }
#define NUM(rot, lo, hi, st, suf) { rot, OP_NUMERO, NULL, 0, lo, hi, st, suf }
#define LER(rot)            { rot, OP_LEITURA, NULL, 0, 0, 0, 0, NULL }
#define ACAO(rot)           { rot, OP_ACAO,    NULL, 0, 0, 0, 0, NULL }

// Which portal field is being typed: 0 = none, AJ_STALKER_PORTAL or
// AJ_STALKER_MAC. The modal is a single one; the destination of what comes out of it is this.
static int stCampo;
static Uint32 seekrChaveInvalidaAte;

// Modal alphabets. They differ because the fields differ: an address
// needs a dot, a colon and a hyphen; a MAC only hexadecimal and colon, and
// offering the rest would only give a chance to type an invalid MAC.
static const char *ST_ALFA_PORTAL =
  "abcdefghijklmnopqrstuvwxyz0123456789.:-";
static const char *ST_ALFA_MAC = "0123456789abcdef:";
// An Xtream username and password are whatever the provider generated: letters of both cases,
// digits and a few symbols. No space — no Xtream panel accepts it.
static const char *XT_ALFA_CONTA =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@!#$%&*+=";

static const Opcao OPCOES[AJ_N] = {
  ESC("Qualidade máxima",           V_QUALIDADE, 4),
  ESC("Dolby Vision",               V_LIGA, 2),
  ESC("Dolby Atmos",                V_LIGA, 2),
  // The real `n` is written by rotulosDeIdioma(); 2 here only keeps the table
  // valid before startup.
  ESC("Idioma da legenda",          V_LINGUA, 2),
  ESC("Idioma do áudio",            V_LINGUA, 2),
  // `playback_pause_overlay` (settingsScreen.js:6320). Turns on the panel that
  // comes up five seconds after pausing; see pausao.h.
  ESC("Painel ao pausar",           V_LIGA, 2),   // pauseOverlayEnabled
  ESC("Escolher a fonte ao reproduzir", V_LIGA, 2), // local: ver ajustes_fonte_manual
  ESC("Fonte automática",           V_FONTE_AUTO, 2),  // local: ver fonteauto.h
  ESC("Outra fonte se falhar",      V_FONTE_REPOR, 4), // local: ver ajustes_fonte_repor

  ESC("Pôsteres horizontais",       V_LIGA, 2),   // modernLandscapePostersEnabled
  ESC("Fundo em tela cheia",        V_LIGA, 2),   // modernHeroFullScreenBackdropEnabled
  ESC("Background do hero",         V_HERO_FONTE, 7), // local: real source of the art
  // Card and highlight with different photos (owner, 22/09: "there has to be a toggle
  // for having a different version from what shows on the card in the hero").
  // OFF by default: the same photo on both is the 19/09 request (see
  // artehero_url in artehero.c). The whole rule is in artehero.h.
  ESC("Destaque com outra arte",    V_LIGA, 2),   // local: heroDifferentFromCard
  // Muted trailer on the top highlight, a few seconds after focus stops on
  // it (owner, 20/09/2026: "make it play on the hero too", "in settings the one for
  // playing on the hero separately"). Separate from the title page one.
  ESC("Trailer no destaque",        V_LIGA, 2),

  // The limit has NO value of its own in valor[]: it lives in fileiras.c, which is
  // what writes fileirasui.txt and what discovery and home consult. The row
  // here is a MIRROR, synchronised in ajustes_dir/ajustes_iniciar — two
  // copies of the same number diverge on the first path that forgets one.
  NUM("Limite de fileiras",         FIL_LIMITE_MIN, FIL_LIMITE_MAX, 1, NULL),
  ACAO("Ordenar e ativar fileiras"),
  // LOCAL (#95): the home saves column/scroll in home-pos.txt. On = when
  // reopening, each row starts at the first tile (the issue's request).

  ESC("Barra lateral",              V_RAIL, 2),   // collapseSidebar
  ESC("Barra lateral moderna",      V_LIGA, 2),   // modernSidebar
  ESC("Desfoque da barra moderna",  V_LIGA, 2),   // modernSidebarBlur
  ESC("Mostrar destaque",           V_LIGA, 2),   // heroSectionEnabled
  LER("Catálogos do destaque"),                   // heroCatalogKeys (contagem)
  ESC("Fundo da escolha de perfil", V_PS_FUNDO, 2), // local: ver psfundo.c
  ESC("Local do Descobrir",         V_DESCOBRIR, 3), // discoverLocation
  ESC("Rótulos nos pôsteres",       V_LIGA, 2),   // posterLabelsEnabled
  ESC("Nome do addon no catálogo",  V_LIGA, 2),   // catalogAddonNameEnabled
  ESC("Tipo de conteúdo",           V_LIGA, 2),   // catalogTypeSuffixEnabled
  ESC("Ocultar não lançados",       V_LIGA, 2),   // hideUnreleasedContent
  ESC("Avaliações gerais",          V_NOTAS, 2),  // homeImdbRatingsVisibility
  ESC("Gradiente de foco clássico", V_LIGA, 2),   // classicFocusGradientEnabled

  ESC("Mostrar \"Continuar assistindo\"", V_LIGA, 2), // continueWatchingEnabled
  ESC("OK no card",                     V_CW_OK, 2),  // local, ver V_CW_OK
  ESC("Fonte do \"Continuar assistindo\"", V_CW_FONTE, 4),   // local, ver V_CW_FONTE
  ESC("Estilo do \"Continuar assistindo\"", V_CW, 3), // continueWatchingCardStyle
  ESC("Miniatura do episódio",      V_LIGA, 2),   // useEpisodeThumbnailsInCw
  ESC("Desfocar próximo episódio",  V_LIGA, 2),   // blurContinueWatchingNextUp
  ESC("Próximo do episódio mais alto", V_LIGA, 2),// nextUpFromFurthestEpisode
  ESC("Mostrar episódios não exibidos", V_LIGA, 2),// showUnairedNextUp
  ESC("Ordenação",                  V_CW_ORDEM, 3), // continueWatchingSortMode

  ESC("Desfocar não assistidos",    V_LIGA, 2),   // blurUnwatchedEpisodes
  ESC("Botão de trailer",           V_LIGA, 2),   // detailPageTrailerButtonEnabled
  ESC("Priorizar metadados externos", V_LIGA, 2), // preferExternalMetaAddonDetail
  ESC("Data de lançamento completa", V_LIGA, 2),  // showFullReleaseDate
  // Strength of the dark vignette over the title background (owner, 20/09/2026: "tweak
  // the opacity of that dark layer, until removing it"). 100 = the vignette measured on
  // the web; 0 = clean art. Local, no key in the account blob.
  NUM("Escurecimento do fundo",     0, 100, 10, "%"),
  // Muted trailer in place of the art, after the page settles (owner,
  // 20/09/2026). Samsung: YouTube embed; LG: IMDb MP4 (trailer.h).
  ESC("Trailer automático",         V_LIGA, 2),
  // Definition of the IMDb MP4 (trailerimdb.h): "Máxima" takes the highest IMDb
  // has (1080p today); the others are ceilings.
  ESC("Qualidade do trailer",       V_QUALTRAIL, 4),
  // Same zooms as the player (player.h): the IMDb trailer comes 16:9 with the
  // 2.39:1 bar baked in, and "Zoom cinema" (1,34) is what removes it.
  ESC("Proporção do trailer",       V_ASPTRAIL, 4),
  // Where the trailer comes from (owner, 22/09/2026: "leave the toggle in settings
  // for which source the trailer uses"). Applies to the title page and the highlight;
  // the whole rule, with what each TV plays, is in trailerfonte.h.
  ESC("Fonte do trailer",           V_TRAILFONTE, 4),

  ESC("Expandir pôster ao focar",   V_LIGA, 2),   // focusedPosterBackdropExpandEnabled
  NUM("Atraso da expansão",         0, 10, 1, " s"), // ...ExpandDelaySeconds
  ESC("Navegação horizontal rápida", V_LIGA, 2),  // fastHorizontalNavigationEnabled
  ESC("Borda no cartaz em foco",    V_LIGA, 2),   // local: ver bordaFocoCartaz

  ESC("Efeito de profundidade",     V_LIGA, 2),   // cardDepthEnabled
  NUM("Brilho da borda",            0, 100, 2, "%"), // cardDepthEdgeStrength
  NUM("Reflexo",                    0, 100, 2, "%"), // cardDepthSheenStrength
  NUM("Cobertura da borda",         0, 100, 2, "%"), // cardDepthEdgeCoverage
  ESC("Profundidade nos pôsteres",  V_LIGA, 2),
  ESC("Profundidade no \"Continuar\"", V_LIGA, 2),
  ESC("Profundidade nos episódios", V_LIGA, 2),
  ESC("Profundidade no elenco",     V_LIGA, 2),
  ESC("Profundidade nos trailers",  V_LIGA, 2),

  NUM("Largura do item",            72, 200, 2, " dp"), // posterCardWidthDp
  NUM("Arredondamento",             0, 40, 1, " dp"),   // posterCardCornerRadiusDp
  ESC("Qualidade da imagem",        V_QUALIMG, 3),

  ESC("Idioma",                     V_IDIOMA, 2),
  ESC("Animações",                  V_ANIM, 2),
  ESC("Resolução da interface",     V_RESOLUCAO, 2),
  ESC("Cor de destaque",            V_TEMA, AJ_N_TEMAS_OPC),  // selected_theme (+1 local)
  // Only applies with a dynamic theme: the highlight comes from the title's LOGO instead of the
  // background art (owner, 25/09/2026: "matching color from the logo too as a
  // toggle"). ON by default: the logo is the colour the studio chose for the
  // title, and it was the lack of it that produced the skin-orange button on "Prenda-me".
  ESC("Cor da logo",                V_LIGA, 2),   // legado oculto: valor antigo preservado
  ESC("Fonte do app",               V_FONTE_APP, 3),

  ACAO("Gerenciar perfis"),
  LER("Sincronização"),
  ACAO("Addons"),
  ACAO("Plugins"),
  ACAO("Portal Stalker (MAC)"),
  ACAO("MAC do portal"),
  ACAO("Remover o portal Stalker"),
  ACAO("Servidor Xtream"),
  ACAO("Usuário Xtream"),
  ACAO("Senha Xtream"),
  ACAO("Remover o Xtream"),
  ESC("Onde o + salva",             V_SALVOS, 3),
  ACAO("Trakt"),
  ACAO("Simkl"),
  ACAO("Sair da conta"),
  LER("Versão"),
  // The way out for anyone who dismissed the card. It appears ONCE per
  // version (the mark in atualizacao-vista.txt), and without this row "Depois"
  // meant "never again in this version".
  ACAO("Atualizar o aplicativo"),
  // Sends THIS session's log to the recommendations service (owner, 20/09/2026):
  // until now only the crash card sent, and only the previous session's.
  ACAO("Enviar log"),
  // AUTOMATIC SENDING (owner, 20/09/2026: "we have to get all the logs to
  // fix Samsung"). Off by default; the first-time card on
  // Tizen asks (telemetria.c) and saves here. When on, avisos.c sends the
  // previous session's record at startup and this one every minute.
  ESC("Enviar logs sozinho",   V_LIGA, 2),
  LER("Memória usada por imagens"),
  ESC("Memória para imagens",       V_TEX_MB, 7),

  // Integracoes — TMDB. The labels follow the web's integration:tmdb page
  // (settingsScreen.js): a master + one toggle per feature that the enrichment
  // touches. ON by default for everything: unlike the web, where TMDB is opt-in, the
  // native app has always enriched through it — starting off would erase cast with
  // photos, the fact sheet and trailers for those who already use the app without ever having seen the setting.
  ESC("TMDB",                       V_LIGA, 2),   // tmdb_enabled
  ESC("Idioma dos metadados",       V_TMDB_LING, 11), // tmdb_language
  ESC("Arte localizada",            V_LIGA, 2),   // tmdb_use_artwork
  ESC("Título e sinopse",           V_LIGA, 2),   // tmdb_use_basic_info
  ESC("Ficha técnica",              V_LIGA, 2),   // tmdb_use_details
  ESC("Datas de lançamento",        V_LIGA, 2),   // tmdb_use_release_dates
  ESC("Elenco e equipe",            V_LIGA, 2),   // tmdb_use_credits
  ESC("Produtoras",                 V_LIGA, 2),   // tmdb_use_productions
  ESC("Redes e estúdios",           V_LIGA, 2),   // tmdb_use_networks
  ESC("Episódios",                  V_LIGA, 2),   // tmdb_use_episodes
  ESC("Trailers",                   V_LIGA, 2),   // tmdb_use_trailers
  ESC("\"Mais como este\"",         V_LIGA, 2),   // tmdb_use_more_like_this
  ESC("Coleções e sagas",           V_LIGA, 2),   // tmdb_use_collections
  ESC("Enriquecer \"Continuar assistindo\"", V_LIGA, 2), // tmdb_enrich_continue_watching

  // Integracoes — MDBList. The master turns the lookup on/off; the others
  // choose which rating sources become a card on the title page.
  ESC("MDBList",                    V_LIGA, 2),   // mdblist_enabled
  LER("Chave da API"),                            // mdblist_api_key (status)
  ESC("Notas do Trakt",             V_LIGA, 2),   // mdblist_show_trakt
  ESC("Notas do IMDb",              V_LIGA, 2),   // mdblist_show_imdb
  ESC("Notas do TMDB",              V_LIGA, 2),   // mdblist_show_tmdb
  ESC("Notas do Letterboxd",        V_LIGA, 2),   // mdblist_show_letterboxd
  ESC("Notas do Rotten Tomatoes",   V_LIGA, 2),   // mdblist_show_tomatoes
  ESC("Nota da audiência",          V_LIGA, 2),   // mdblist_show_audience
  ESC("Notas do Metacritic",        V_LIGA, 2),   // mdblist_show_metacritic
  ESC("Notas do MyAnimeList",       V_LIGA, 2),   // mdblist_show_mal
  ACAO("Diagnóstico e otimização"),
  ACAO("Teste de velocidade"),
  ACAO("Idiomas favoritos das legendas"),
  ACAO("Miniaturas na barra (Seekr)"),
  ESC("Descobrir no menu", V_LIGA, 2),
  ESC("Classificação máxima", RESTRICAO_ROTULOS, RESTRICAO_N),
  ESC("Modo maratona", V_LIGA, 2),
  ACAO("Limpar fila"),
  ESC("Trailer no cartaz expandido", V_LIGA, 2),
  ESC("Próximo episódio automático", V_LIGA, 2),
  ACAO("Fileiras do Trakt na Home"),
  ESC("Protetor de tela",           V_PROT_ATRASO, 7),
  ESC("O que mostrar",              V_PROT_FONTE, 5),
  ESC("Trocar a imagem a cada",     V_PROT_TROCA, 4),
  ESC("Relógio",                    V_PROT_RELOGIO, 3),
  ESC("Nome do título",             V_LIGA, 2),
  ACAO("Ver o protetor agora"),
  ESC("Disponibilidade no cartaz", V_LIGA, 2),
  ESC("Notas dos gráficos",         V_NOTAS_GRAFICO, 2), // local: ver ajustes_notas_grafico_imdb
  ESC("Movimento na fileira",       V_LIGA, 2),
  ESC("Troca automática do destaque", V_LIGA, 2),
  ESC("Estilo da interface",        V_ESTILO16, 2),
  ESC("Fonte dos títulos",          V_FONTE_TIT, 2),
  ESC("Brilho no foco",             V_LIGA, 2),
  ESC("Escurecer o que não está em foco", V_LIGA, 2),
  ESC("Fundo preto (OLED)",         V_LIGA, 2),
  ESC("Esconder o perfil da barra superior", V_LIGA, 2),
  ESC("Cartões de episódio limpos", V_LIGA, 2),
  LER("Última sincronização"),
  LER("Filmes vistos"),
  LER("Séries vistas"),
  LER("Episódios vistos"),
  LER("Watchlist do Trakt"),
  ACAO("Sincronizar o Trakt agora"),
  ESC("Página do título em abas", V_LIGA, 2),
  ESC("Legendas mais suaves em HDR", V_LIGA, 2),
  ESC("Legendas acima dos controles", V_LIGA, 2),
  ESC("Controles mais suaves em HDR", V_LIGA, 2),
};

// Name of each option in the file. The format used to be POSITIONAL — one line per
// option, in enum order — and so adding an option in the middle made the
// file of anyone who already had the app apply the wrong values, silently. With a
// key per line, a new option is born at its default and the old ones stay where
// they were. The names follow the web app's where there is a counterpart.
static const char *CHAVE[] = {
  "qualidade", "dolbyVision", "dolbyAtmos",
  "legendaIdioma", "audioIdioma", "pauseOverlayEnabled",
  // Without "-": saved to ajustes.txt like any other. It has no equivalent on the
  // account (the web app does not expose this choice), so the blob simply does not
  // carry the key and the local value stands.
  "escolherFonteManual",
  // LOCAL (#130), same reason: the web app does not have these choices.
  "fonteAutoLocal", "fonteReporLocal",
  "modernLandscapePostersEnabled", "modernHeroFullScreenBackdropEnabled", "heroFundoLocalV2",
  // LOCAL, and in English as requested: the web app does not have this choice (grep in
  // NuvioWeb 0.3.38 for hero/backdrop: only buildHeroBackdropSources, with no
  // preference), so there is no key of its own to reuse.
  "heroDifferentFromCard", "trailerHero",
  // "-": local, does not come from the account and does not go to ajustes.txt. Both live in
  // fileirasui.txt (fileiras.c) and the account has no equivalent key — the
  // web's ceiling for this runtime is a CONSTANT (HOME_MAX_ROWS_LEGACY_TV), not a
  // preference, and the account's order must never be WRITTEN by the TV.
  "-limiteFileiras", "-ordenarFileiras",
  // LOCAL (#95): there is no key in the account blob — the web app does not expose this.
  "collapseSidebar", "modernSidebar", "modernSidebarBlur",
  "heroSectionEnabled", "-heroCatalogKeys",
  // LOCAL, and not from the web: the official app has no profile selection screen with an
  // art background, so there is no equivalent field in the account blob.
  "perfilFundoLocal",
  "discoverLocation", "posterLabelsEnabled", "catalogAddonNameEnabled",
  "catalogTypeSuffixEnabled", "hideUnreleasedContent",
  "homeImdbRatingsVisibility", "classicFocusGradientEnabled",
  "continueWatchingEnabled",
  // LOCAL, and not from the web: the official app does not have this choice, so there is no
  // field for it in the account blob. Own key so as not to collide with a name
  // that the server may create later.
  "cwOkLocal",
  // LOCAL, and not from the web: the official app does not have this choice, so there is no
  // field for it in the account blob. Own key so as not to collide with a name
  // that the server may create later.
  "cwFonteLocal",
  "continueWatchingCardStyle",
  "useEpisodeThumbnailsInCw", "blurContinueWatchingNextUp",
  "nextUpFromFurthestEpisode", "showUnairedNextUp", "continueWatchingSortMode",
  "blurUnwatchedEpisodes", "detailPageTrailerButtonEnabled",
  "preferExternalMetaAddonDetail", "showFullReleaseDate", "detalheVeu", "trailerAuto", "trailerQualidade", "trailerAspecto",
  // LOCAL: the web app does not have this choice (NuvioWeb 0.3.38: trailerSource is
  // internal state of the detail screen, no key in settings/), so the
  // name is our own and somenteDesteAparelho holds it here.
  "trailerFonteLocal",
  "focusedPosterBackdropExpandEnabled", "focusedPosterBackdropExpandDelaySeconds",
  "fastHorizontalNavigationEnabled",
  "bordaFocoCartaz",
  "cardDepthEnabled", "cardDepthEdgeStrength", "cardDepthSheenStrength",
  "cardDepthEdgeCoverage", "cardDepthPostersEnabled",
  "cardDepthContinueWatchingEnabled", "cardDepthEpisodeCardsEnabled",
  "cardDepthCastEnabled", "cardDepthTrailersEnabled",
  "posterCardWidthDp", "posterCardCornerRadiusDp", "qualidadeImagem",
  "idioma", "animacoes", "resolucao_ui",
  // The account WAS ALREADY SENDING this key and the app was throwing it away: it comes inside
  // theme_settings in the settings blob (profileSettingsSyncService.js), and the
  // loop in ajustes_aplicar_blob only looks for the keys that are in this list.
  // Whoever chooses JADE in the web app gets the jade ring on the TV without configuring
  // again — and the reverse also holds.
  "selected_theme",
  // LOCAL, without the "-" so it survives closing: the web does not have this choice.
  "corDaLogoLocal",
  "fonteAppLocal",
  // Account: these are local rows, they neither come from nor go to the cloud profile.
  // "salvosDestino" is LOCAL like cwFonteLocal, and therefore WITHOUT the "-": the
  // official app does not have this choice, so there is no field for it in the account blob —
  // but it has to survive closing, and gravar() skips every key
  // starting with "-".
  "-perfil", "-sync", "-addons", "-plugins",
  // IPTV portal: the VALUES live in stalker-p<N>.txt, per profile, because one
  // of them is a credential (see stalker.h). Here they are only screen rows, and so
  // carry "-": none of them enters ajustes.txt or the account blob.
  "-stalkerPortal", "-stalkerMac", "-stalkerLimpar",
  "-xtreamServidor", "-xtreamUsuario", "-xtreamSenha", "-xtreamLimpar",
  "salvosDestino", "-trakt", "-simkl", "-sair",
  "-versao", "-atualizar", "-registro", "envioAuto", "-espaco", "texturasMB",
  // Integrations: the names are exactly those that profileSettingsSyncService.js
  // exports inside tmdb_settings / mdblist_settings — the account applies and the
  // TV respects the choice made in the web app, and vice versa.
  "tmdb_enabled", "tmdb_language", "tmdb_use_artwork", "tmdb_use_basic_info",
  "tmdb_use_details",
  "tmdb_use_release_dates", "tmdb_use_credits", "tmdb_use_productions",
  "tmdb_use_networks", "tmdb_use_episodes", "tmdb_use_trailers",
  "tmdb_use_more_like_this", "tmdb_use_collections",
  "tmdb_enrich_continue_watching",
  // The mdblist key arrives through the account CREDENTIALS (sync.c), not through the
  // settings blob; the row here only shows the state, hence the "-".
  "mdblist_enabled", "-mdblistChave",
  "mdblist_show_trakt", "mdblist_show_imdb", "mdblist_show_tmdb",
  "mdblist_show_letterboxd", "mdblist_show_tomatoes", "mdblist_show_audience",
  "mdblist_show_metacritic", "mdblist_show_mal",
  "-diagnostico",
  "-velocidade",
  "-legendaFavoritos",
  "-seekrChave",
  "menuDescobrirLocal",
  "-classificacaoMaxima",
  "-modoMaratona", "-limparFila",
  // LOCAL, the name 1.6 uses: the web app has no such choice.
  "trailerCartazLocal",
  "proximoEpisodioAutoLocal",
  "-traktFileiras",
  // LOCAL: the screensaver belongs to this TV.
  "protetorAtrasoLocal", "protetorFonteLocal", "protetorTrocaLocal",
  "protetorRelogioLocal", "protetorInfoLocal", "-protetorVer",
  "disponibilidadeCartazLocal",
  "notasGraficoLocal",
  "tendenciaFileiraLocal",
  "destaqueRotacaoLocal",
  // LOCAL: the 1.6 look belongs to this TV.
  "estilo16Local", "fonteTitulosLocal", "focoBrilhoLocal", "focoEscureceLocal",
  "fundoOledLocal",
  "barraDireitaLocal", "epFinosLocal",
  "-traktUltima", "-traktFilmes", "-traktSeries", "-traktEpisodios", "-traktLista", "-traktSincronizar",
  "paginaAbasLocal",
  "legendaHdrLocal",
  "legendaSobeLocal", "controlesHdrLocal",
};
// FOUR PARALLEL ARRAYS indexed by the same AJ_* enum: OPCOES, CHAVE,
// valor and the sections. OPCOES is already declared [AJ_N], and `valor` silently accepts partial
// initialisation — CHAVE has no protection at all. Inserting an option in the
// middle of the enum and forgetting ONE of the lists shifts all the following ones: one setting's key
// starts saving another's value, and the file of anyone who already used the app
// comes back swapped. Cheap to check, expensive to discover.
_Static_assert(sizeof CHAVE / sizeof *CHAVE == AJ_N,
               "CHAVE fora de sincronia com o enum AJ_*");


// The compiler CHECKS that there is one key per option. Without this, adding an
// option to the enum and forgetting the key leaves the last entries NULL and
// MISALIGNS all the keys after the insertion point — and the defect does not
// show up right away: only when ajustes.txt starts to exist, strcmp(NULL,...)
// brings the app down at the next startup. That is exactly what happened, and the
// only symptom on the TV was the app opening and closing.
typedef char conferi_uma_chave_por_opcao[
  (sizeof CHAVE / sizeof *CHAVE == AJ_N) ? 1 : -1];

// THE SCREEN, IN READING ORDER — separate from the enum on purpose.
//
// Up to 1.4.4 the screen was the enum itself sliced into contiguous bands (SECOES):
// an option could only appear where it had been declared. That is what left
// "Interface e conta" with 24 rows mixing language, IPTV portal, Trakt,
// version and image memory — moving a row to another category required touching the
// enum, and the enum is the INDEX of the positional defaults vector (`valor[]`) and of
// CHAVE[]. Owner's report (25/09/2026): "the settings interface is confusing —
// take it as it is on the official web and transpose it".
//
// Now the enum stays as it was (no key, no default, no
// saved index changes) and this table says only WHERE each option appears. The
// architecture is the web app's (SECTION_META of settingsScreen.js, in the same
// order, without the sections this app does not have): Conta, Aparencia, Layout,
// Conteudo, Integracoes, Reproducao, Trakt e Simkl, Avancado, Sobre. Inside
// Layout and Integracoes the blocks are COLLAPSIBLE GROUPS, like the web's
// `settings-group` (createDefaultExpandedState: all closed) — the Layout
// section has 51 rows, and shown whole it goes back to being "too much list".
//
// Four kinds of item:
//   SEC  category header: name in the left column, title + subtitle
//        at the top of the list (the web's `settings-content-header`);
//   GRP  collapsible group: row with focus, title + description, OK opens/closes;
//   ROT  fixed block label, with no focus — for short categories, where closing
//        the rows behind one more OK would only hide what is used;
//   OPC  one option of the enum.
// Every visible option appears here once. The hidden legacy options
// remain in the enum to preserve the preferences files.
typedef enum { IT_SEC, IT_GRP, IT_ROT, IT_OPC } ItemTipo;
typedef struct {
  ItemTipo    tipo;
  int         op;               // IT_OPC
  const char *titulo, *sub;     // SEC/GRP/ROT; `sub` is the subtitle (SEC, GRP)
  const char *icone;            // SEC, GRP: basename em art/icones (aj_* do Lucide)
} Item;
#define SEC(t, s, ic) { IT_SEC, -1, t, s, ic }
#define GRP(t, s, ic) { IT_GRP, -1, t, s, ic }
#define ROT(t)        { IT_ROT, -1, t, NULL, NULL }
#define OPC(o)        { IT_OPC, o, NULL, NULL, NULL }

// The titles and subtitles are the web's in pt-BR (res/i18n/pt-br.json:
// settings_*_subtitle, layout_section_*), adjusted where the content here
// is different — "Aparencia" has no app font, "Conteudo" has the IPTV portals.
//
// ICONS ONLY ON THE CATEGORIES AND THE GROUPS, all Lucide (aj_*, ISC, rasterised
// by tools/icones-lucide.sh — never a hand-drawn shape, see gfx_icone).
// The rows have NO icon: with one drawing per row the list of 51 Layout options
// became a column of little stickers that the eye had to skip to read
// the label (the web architecture does not have them either). The drawing stays where it helps
// to FIND: the category column and the header of each collapsible block. None
// repeats across categories.
static const Item TELA[] = {
  // 1.6 REGROUP (Roro, 2026-12-09: "the settings are a bit all over the place").
  // Ten categories, each answering ONE question: who am I (Account), how does
  // the app look (Appearance), what is on the Home (Home), what does a title
  // page show (Title page), how does it play (Playback), which ratings
  // (Ratings), which outside services (Services: Trakt, Simkl, TMDB, MDBList,
  // which used to be split over two categories), addons, this TV (Advanced),
  // and About. The old "Layout" mixed the Home with the title page.
  SEC("Conta", "Perfil, sincronização e saída", "aj_user-round"),
    OPC(AJ_PERFIL_ATIVO), OPC(AJ_CLASSIF_MAX), OPC(AJ_MARATONA), OPC(AJ_LIMPAR_FILA),
    OPC(AJ_SYNC), OPC(AJ_SAIR),

  SEC("Aparência", "Estilo, cor de destaque, fonte, idioma e protetor de tela", "aj_palette"),
    OPC(AJ_ESTILO16), OPC(AJ_FONTE_TITULOS), OPC(AJ_FOCO_BRILHO),
    OPC(AJ_FOCO_ESCURECE), OPC(AJ_FUNDO_OLED), OPC(AJ_BARRA_DIREITA),
    OPC(AJ_TEMA), OPC(AJ_FONTE_APP), OPC(AJ_IDIOMA), OPC(AJ_ANIM),
    ROT("Protetor de tela"),
      OPC(AJ_PROT_ATRASO), OPC(AJ_PROT_FONTE), OPC(AJ_PROT_TROCA),
      OPC(AJ_PROT_RELOGIO), OPC(AJ_PROT_INFO), OPC(AJ_PROT_VER),

  SEC("Home", "Destaque, fileiras, Continuar assistindo e cartões", "aj_house"),
    GRP("Destaque", "O título grande no topo da Home.", "aj_panel-top"),
      OPC(AJ_HERO), OPC(AJ_HERO_CATALOGOS), OPC(AJ_HERO_CHEIO), OPC(AJ_HERO_FUNDO),
      OPC(AJ_HERO_ARTE_DIF), OPC(AJ_HERO_TRAILER), OPC(AJ_HERO_ROTACAO),
    GRP("Fileiras", "Quais fileiras aparecem, em que ordem e com que rótulos.", "aj_rows-3"),
      // The rows sheet (1.5.44): where the Trakt rows are switched on.
      OPC(AJ_FIL_ORDEM), OPC(AJ_FIL_LIMITE), OPC(AJ_MENU_DESCOBRIR),
      OPC(AJ_ROTULOS), OPC(AJ_NOME_ADDON), OPC(AJ_SUFIXO_TIPO),
      OPC(AJ_OCULTAR_NLANC), OPC(AJ_NOTAS_HOME), OPC(AJ_PS_FUNDO),
    GRP("Continuar assistindo", "Configure os próximos episódios e a ordem.", "aj_rotate-ccw-clock"),
      OPC(AJ_CW_LIGADO), OPC(AJ_CW_OK), OPC(AJ_CW_FONTE), OPC(AJ_CW_ESTILO),
      OPC(AJ_CW_THUMB), OPC(AJ_CW_BLUR_PROX), OPC(AJ_CW_FURTHEST),
      OPC(AJ_CW_NAO_EXIBIDOS), OPC(AJ_CW_ORDEM),
    GRP("Pôsteres e foco", "Formato, foco e o que aparece sobre o pôster.", "aj_scan"),
      OPC(AJ_LANDSCAPE), OPC(AJ_EXPANDIR), OPC(AJ_EXPANDIR_ATRASO), OPC(AJ_TRAILER_CARTAZ),
      OPC(AJ_BORDA_FOCO), OPC(AJ_GRAD_CLASSICO), OPC(AJ_DISPONIVEL), OPC(AJ_TENDENCIA),
    GRP("Estilo dos cartões", "Largura, arredondamento e efeito de profundidade.", "aj_gallery-vertical-end"),
      OPC(AJ_LARGURA_DP), OPC(AJ_RAIO_DP),
      OPC(AJ_PROF), OPC(AJ_PROF_BORDA), OPC(AJ_PROF_BRILHO),
      OPC(AJ_PROF_COBERTURA), OPC(AJ_PROF_POSTERS), OPC(AJ_PROF_CW),
      OPC(AJ_PROF_EPS), OPC(AJ_PROF_ELENCO), OPC(AJ_PROF_TRAILERS),

  SEC("Página do título", "Episódios, fundo e trailers da página de um título", "aj_file-text"),
    OPC(AJ_EP_FINOS), OPC(AJ_PAGINA_ABAS), OPC(AJ_DET_BLUR_NAO_VISTOS), OPC(AJ_DET_META_EXT), OPC(AJ_DET_DATA_CHEIA),
    OPC(AJ_DET_VEU),
    ROT("Trailers"),
      OPC(AJ_DET_TRAILER), OPC(AJ_DET_TRAILER_AUTO),
      OPC(AJ_TRAILER_QUAL), OPC(AJ_TRAILER_ASPECTO), OPC(AJ_TRAILER_FONTE),

  // The web's blocks (playback_section_*) as LABELS and not groups: the most
  // used rows (quality, languages) cannot be left behind one more OK.
  SEC("Reprodução", "Player, fontes, áudio e legendas", "aj_circle-play"),
    OPC(AJ_PAUSA_OVERLAY), OPC(AJ_PROX_AUTO),
    ROT("Player e seleção de fontes"),
      OPC(AJ_FONTE_MANUAL), OPC(AJ_FONTE_AUTO), OPC(AJ_FONTE_REPOR),
      OPC(AJ_SEEKR_CHAVE),
    ROT("Áudio e vídeo"),
      OPC(AJ_QUALIDADE), OPC(AJ_DV), OPC(AJ_ATMOS),
    ROT("Idiomas"),
      OPC(AJ_AUD_LINGUA), OPC(AJ_LEG_LINGUA), OPC(AJ_LEG_FAVORITOS), OPC(AJ_LEG_HDR),
      OPC(AJ_LEG_SOBE), OPC(AJ_CTRL_HDR),

  // Its own category since 1.5.51: the mdblist_show_* toggles rule every
  // rating badge in the app (badges.c, detail.c, home.c, pausao.c).
  SEC("Avaliações", "Quais fontes de nota aparecem no app", "aj_star"),
    OPC(AJ_NOTAS_GRAFICO),
    OPC(AJ_MDB_IMDB), OPC(AJ_MDB_TRAKT), OPC(AJ_MDB_TMDB),
    OPC(AJ_MDB_TOMATES), OPC(AJ_MDB_META), OPC(AJ_MDB_AUDIENCIA),
    OPC(AJ_MDB_LETTER), OPC(AJ_MDB_MAL),

  // Trakt, Simkl and the metadata services in one place. "Onde o + salva"
  // comes along because it only makes sense with Trakt or Simkl linked.
  SEC("Serviços", "Trakt, Simkl, TMDB e MDBList", "aj_plug"),
    OPC(AJ_TRAKT), OPC(AJ_TRAKT_FILEIRAS), OPC(AJ_SIMKL), OPC(AJ_SALVOS_DEST),
    ROT("Sincronização do Trakt"),
      OPC(AJ_TK_ULTIMA), OPC(AJ_TK_FILMES), OPC(AJ_TK_SERIES), OPC(AJ_TK_EPS),
      OPC(AJ_TK_LISTA), OPC(AJ_TK_SINC),
    GRP("TMDB", "Metadados, arte, elenco e trailers vindos do TMDB.", "aj_database"),
      OPC(AJ_TMDB_LIGADO), OPC(AJ_TMDB_IDIOMA), OPC(AJ_TMDB_ARTE),
      OPC(AJ_TMDB_BASICO), OPC(AJ_TMDB_FICHA), OPC(AJ_TMDB_DATAS),
      OPC(AJ_TMDB_ELENCO), OPC(AJ_TMDB_PROD), OPC(AJ_TMDB_REDES),
      OPC(AJ_TMDB_EPS), OPC(AJ_TMDB_TRAILERS), OPC(AJ_TMDB_MAIS),
      OPC(AJ_TMDB_COL), OPC(AJ_TMDB_CW),
    GRP("MDBList", "Notas extras (Rotten Tomatoes, Metacritic…) na página do título.", "aj_folders"),
      OPC(AJ_MDB_LIGADO), OPC(AJ_MDB_CHAVE),

  SEC("Addons", "Gerencie addons e plugins", "aj_puzzle"),
    OPC(AJ_ADDONS),
#ifndef __EMSCRIPTEN__
    OPC(AJ_PLUGINS),
#endif

  // The web's "Advanced": performance, navigation, cache and diagnostics. All of
  // it describes THIS TV, not the person's taste.
  SEC("Avançado", "Desempenho, navegação, cache e diagnósticos", "aj_monitor-cog"),
    OPC(AJ_NAV_RAPIDA), OPC(AJ_RESOLUCAO), OPC(AJ_QUALIDADE_IMG),
    OPC(AJ_TEX_MB), OPC(AJ_ESPACO),
    ROT("Diagnóstico"),
      OPC(AJ_DIAGNOSTICO), OPC(AJ_VELOCIDADE),

  SEC("Sobre", "Versão, atualizações e logs", "aj_info"),
    OPC(AJ_VERSAO_I), OPC(AJ_ATUALIZAR), OPC(AJ_ENVIAR_LOG), OPC(AJ_ENVIO_AUTO),
};
#define AJ_N_TELA (int)(sizeof TELA / sizeof *TELA)
#define AJ_MAX_SECOES 16

// WHAT THE CATEGORY CONTAINS, in one sentence, in the right-hand panel when focus
// is on the category column. Same order as the SEC()s of TELA; conferirTela()
// checks the count.
static const char *SECAO_AJUDA[] = {
  "O perfil em uso, o estado da sincronização com a sua conta e a saída.",
  "O estilo da interface, a cor de destaque, a fonte, o idioma, as animações e o protetor de tela.",
  "Tudo o que a tela inicial mostra: o destaque, as fileiras, o Continuar assistindo e a aparência dos pôsteres.",
  "O que a página de um título mostra: episódios, data, fundo e trailers.",
  "Como o player escolhe a fonte, qualidade e formatos de áudio, e os idiomas preferidos de áudio e legenda.",
  "Escolha de quais fontes as notas aparecem: Home, Continuar assistindo, página do título, episódios e tela de pausa. Pode ligar várias ou nenhuma.",
  "Vincular o Trakt e o Simkl, onde o + guarda o que você salva, e os serviços de metadados TMDB e MDBList.",
  "Gerencie os addons instalados nesta conta.",
  "Ajustes desta TV: navegação, resolução, memória para imagens, o diagnóstico e o teste de velocidade.",
  "A versão instalada, a atualização e o envio de logs para quem mantém o app.",
};

// Derived from TELA once, at startup (montarTela). They are only indices: nothing
// here is user state.
static int nSecoes;
static int secIni[AJ_MAX_SECOES];      // index in TELA of each category's SEC
static int secDoItem[AJ_N_TELA];       // category of each item
static int grupoDoItem[AJ_N_TELA];     // GRP that contains the item (-1 = none)
static int telaMontada;
// Open group in each category (index in TELA, -1 = all closed). ONE per
// category, accordion style: the web lets several open, but on the sofa two open groups
// are already a thirty-row list — the problem groups exist
// to solve. Lasts for the app session, so that returning to a category finds the
// block where it was.
static int grupoAberto[AJ_MAX_SECOES];

static void montarTela(void) {
  int i, s = -1, g = -1;
  if (telaMontada) return;
  for (i = 0; i < AJ_N_TELA; i++) {
    const Item *it = &TELA[i];
    if (it->tipo == IT_SEC) {
      if (s + 1 < AJ_MAX_SECOES) secIni[++s] = i;
      g = -1;
    } else if (it->tipo == IT_GRP) g = i;
    else if (it->tipo == IT_ROT) g = -1;   // rotulo fecha o grupo anterior
    secDoItem[i] = s < 0 ? 0 : s;
    grupoDoItem[i] = it->tipo == IT_OPC ? g : -1;
  }
  nSecoes = s + 1;
  for (i = 0; i < AJ_MAX_SECOES; i++) grupoAberto[i] = -1;
  telaMontada = 1;
}
static int secFim(int s) { return s + 1 < nSecoes ? secIni[s + 1] : AJ_N_TELA; }

// Value of each option. For OP_ESCOLHA it is the index; for OP_NUMERO it is the number
// itself. The defaults are the DEFAULTS of layoutPreferences.js, with ONE exception
// annotated line by line: the four on which the owner's profile diverges from the factory
// are born as he left them, because that is what he sees today. All are changeable
// here, which was the point.
// Defined further below, next to the row drawing; declared here because
// reading the file and key handling come earlier in the file.
static int  nValores(int op);
// Defined next to the file reading, well below; declared here because
// the "where the + saves" setter writes immediately and comes before it.
static void gravar(void);
static void aplicarIdioma(int op);
// Seconds remaining before the subtitle search is redone. Declared here, and
// not next to aplicarIdioma, because ajustes_atualizar reads it and comes BEFORE it in the
// file. See the comment in aplicarIdioma.
static float legendaEspera;

static int valor[AJ_N] = {
  0, 0, 0,          /* qualidade, DV, Atmos */
  0,                /* subtitle language: 0 = follow the account */
  // AUDIO IN THE ORIGINAL BY DEFAULT (LING_OPC_ORIGINAL, the LAST item of
  // OPCOES_COD in linguas.c — it sits at the end because this file saves the
  // option INDEX, and inserting in the middle reinterprets an already saved ajustes.txt).
  // Owner's request: "what I want as default is to play the audio in the
  // original language". Before it was 0 = "Da conta", and an account with "Portugues"
  // saved made the app jump to the dub with nobody having asked for it on that
  // film.
  //
  // ONLY APPLIES TO A NEW INSTALL: those who already have ajustes.txt keep what
  // is saved there, because the file beats the default — on purpose, otherwise
  // every update would undo a user's choice.
  LING_OPC_ORIGINAL, /* audio language: title's Original */
  0,                /* pause panel: on (the web's default) */
  1,                /* choose the source when playing: OFF (V_LIGA: 1 = Desligado) */
  0,                /* automatic source: best source (the usual rule) */
  2,                /* other source if it fails: up to 2 (it was 7 fixed until 1.4.3) */

  0,                /* landscape posters: ON (owner's profile; factory: off) */
  0,                /* full-screen background: ON (profile; factory: off) */
  0,                /* hero background: automatic selection */
  1,                /* highlight with different art: OFF (same photo as the card, 19/09) */
  0,                /* trailer on the highlight: on */

  FIL_LIMITE_PADRAO,/* row limit: 7, the owner's request (mirror of fileiras.c) */
  0,                /* ordenar fileiras: acao */
  // HERE THERE WAS `1, /* resetar foco ao iniciar */`, AN OPTION THAT DOES NOT EXIST
  // in the enum (it got in at 876742e only in this vector). This list is POSITIONAL: each
  // default from AJ_RAIL to AJ_RESOLUCAO fell on the NEXT option, and only lined up
  // again because the one for AJ_TEMA further down was missing. Anyone installing from scratch
  // was born with a fixed bar, modern bar on, reduced animations
  // and the card with width 0 and ROUNDING 126 dp — the "pill" the owner saw
  // in the tests/heroarte_shot.sh window (22/09), which runs without ajustes.txt.
  // Those who already have ajustes.txt do not change: the file beats the default.
  // tests/ajustes_padroes.sh checks the defaults in this range one by one.

  0,                /* barra lateral: recolhida (perfil; fabrica: fixa) */
  1,                /* barra lateral moderna: desligada */
  0,                /* modern bar blur: on (profile) */
  0,                /* mostrar destaque: ligado */
  0,                /* catalogos do destaque: leitura */
  0,                /* profile selection background: automatic (factory default, #90) */
  0,                /* discover location: in search */
  // OFF by default: the poster already carries the title printed in the art, and repeating
  // the name right below is the same information twice taking up row
  // height. It remains a setting — whoever wants the label turns it on in Ajustes.
  1,                /* labels on posters: off */
  0,                /* addon name: on */
  0,                /* content type: on */
  1,                /* hide unreleased: off */
  0,                /* avaliacoes gerais: mostrar (SHOW_ALL) */
  1,                /* classic focus gradient: off */

  0,                /* continuar assistindo: ligado */
  0,                /* OK no card: retomar (cwOkLocal; 1 = abrir pagina) */
  0,                /* continue source: both (the usual behaviour) */
  0,                /* estilo: card */
  0,                /* miniatura do episodio: ligada */
  1,                /* desfocar proximo: desligado */
  0,                /* next of the highest episode: on */
  0,                /* show unwatched: on */
  0,                /* ordenacao: padrao */

  1,                /* blur unwatched: off */
  0,                /* trailer button: on */
  0,                /* metadados externos: ligado */
  0,                /* data completa: ligada */
  100,              /* title background dimming: full vignette */
  0,                /* automatic trailer on the title page: on */
  0,                /* qualidade do trailer: maxima */
  0,                /* proporcao do trailer: zoom cinema */
  0,                /* trailer source: automatic (Apple -> IMDb -> YouTube) */

  0,                /* expand poster on focus: on (the web's DEFAULT) */
  3,                /* atraso: 3s */
  1,                /* navegacao horizontal rapida: desligada (fabrica) */
  0,                /* border on the focused poster: on (the usual focus) */

  1,                /* depth effect: off (factory) */
  28,               /* brilho da borda */
  10,               /* reflexo */
  0,                /* cobertura da borda */
  0, 0, 0, 0, 0,    /* profundidade em posters, cw, episodios, elenco, trailers */

  126,              /* item width, dp (factory; the owner's profile uses 120) */
  12,               /* arredondamento, dp */
  1,                /* image quality: Padrão (0 Baixa, 1 Padrão, 2 Alta) */

  // Language 1 = English. The default is NOT the package owner's: whoever installs
  // comes from the public release, and reading an interface in Portuguese without having chosen it is
  // worse than reading it in English without having chosen it. Whoever prefers Portuguese switches
  // in Ajustes -> Interface, and the choice is saved.
  1, 0, 0,          /* idioma, animacoes, resolucao (0 = 1080p) */
  0,                /* theme (accent colour): the first one, as always */
  0,                /* logo colour (only with a dynamic theme): on */
  0,                /* app font: Inter */
  // THE OLD COMMENT HERE WAS WRONG, and the error only did not hurt by luck.
  // It said `0, 0, /* versao, espaco */` right after the language, but this
  // list is POSITIONAL: between AJ_ANIM and AJ_VERSAO_I there are SEVEN account
  // options (profile, sync, addons, where the + saves, trakt, simkl, sign out). Those
  // two zeros fell on AJ_PERFIL_ATIVO and AJ_SYNC, not on version and space — and
  // version and space got the zero of partial initialisation, which by chance
  // is the right value for a read-only row. The first option with a default
  // DIFFERENT from zero in this range (the current one) would have landed in the wrong place.
  // Spelled out one by one, and not counted in one's head.
  0, 0, 0, 0,       /* perfil, sincronizacao, addons, plugins: acoes */
  1,                /* where the + saves: Trakt watchlist (see V_SALVOS) */
  0, 0, 0,          /* trakt, simkl, sair: acoes */
  0, 0, 0, 1,       /* versao, atualizar, registro, envio sozinho: DESLIGADO */
  0,                /* espaco */
  0,                /* memoria para imagens: automatico */

  // Integracoes — TMDB. Everything ON from the factory in this app: enrichment through
  // TMDB has always been unconditional here, and being born off would remove from the screen
  // data the user already sees (cast with photos, fact sheet, trailers). The
  // account's choice still rules when the key arrives in the blob — this is only the
  // starting point for whoever never opened the setting anywhere.
  0,                /* tmdb ligado */
  0,                /* idioma: da interface */
  0, 0, 0, 0, 0, 0, 0, /* arte, basico, ficha, datas, elenco, produtoras, redes */
  0, 0, 0, 0,       /* episodios, trailers, mais como este, colecoes */
  0,                /* enriquecer continuar assistindo */
  // MDBList: same — the account brings the key, and the lookup has always run.
  0,                /* mdblist ligado */
  0,                /* chave: leitura */
  0, 0, 0, 0, 0, 0, 0, 0, /* trakt, imdb, tmdb, letterboxd, tomatoes,
                           audiencia, metacritic, mal */
  0,                /* diagnostico */
  0,                /* teste de velocidade: acao */
  0,                /* idiomas favoritos: mascara separada, nao valor[] */
  0,                /* chave Seekr: acao */
  0,                /* Explore in the menu: on */
  // BY NAME, not by position: the screensaver's defaults cannot depend on
  // every row above lining up. Zero-default options need no entry.
  [AJ_PROT_ATRASO] = 3,   /* screensaver: after 5 min */
  [AJ_PROT_TROCA]  = 1,   /* change picture every 20 s */
  [AJ_TENDENCIA]   = 1,   /* row-movement chip: off */
  [AJ_LEG_HDR]     = 1,   /* dimmer subtitles on HDR: off */
};

// Request to open the addon list, read and zeroed by app.c. The screen is not
// opened from here because it is app.c that switches screens — ajustes.c does not know the
// other screens, and gaining that dependency now would be the start of a knot.
static int pediuAddons;
int ajustes_pediu_addons(void) { int v = pediuAddons; pediuAddons = 0; return v; }
static int pediuPlugins;
int ajustes_pediu_plugins(void) { int v = pediuPlugins; pediuPlugins = 0; return v; }
static int pediuTrocarPerfil;
int ajustes_pediu_trocar_perfil(void) {
  int v = pediuTrocarPerfil; pediuTrocarPerfil = 0; return v;
}
static int pediuDiagnostico;
int ajustes_pediu_diagnostico(void) { int v = pediuDiagnostico; pediuDiagnostico = 0; return v; }
static int pediuVelocidade;
int ajustes_pediu_velocidade(void) { int v = pediuVelocidade; pediuVelocidade = 0; return v; }

// FOCUS IS A TELA[] ITEM, not an option: a collapsible group also
// receives focus. `focoOp` is the derived value the rest of the file reads (help, effect,
// preview, actions): the focused option, or -1 with focus on a group. Only focar()
// writes them, and so the two never disagree.
static int focoItem = 0;
static int focoOp = -1;
// Request from the news card ("Experimentar a cor viva"): the next
// opening lands on the colour row, inside Aparencia (see ajustes_iniciar).
static int abrirNaCor;
void ajustes_abrir_na_cor(void) { abrirNaCor = 1; }
int  ajustes_opcao_em_foco(void) { return focoOp; }
// Category shown in the list. With focus on the index it is the category focused
// there; with focus on the list, the item's.
static int secAtual = 0;
// 1 = focus is on the category tabs above the content.
static int focoIndice = 1;
int ajustes_foco_no_indice(void) { return focoIndice; }
// ACTIONS THAT ERASE require OK TWICE: the first arms, any other
// key disarms. "Sair da conta" erases the session, addons and progress of this TV (one
// wrong OK cost a new QR login); removing the Stalker portal or
// Xtream erases a credential that was typed letter by letter on the D-pad.
// `sairArmado` stores WHICH row is armed (0 = none; none of the three
// is option 0 of the enum).
static int sairArmado;
static int pedeConfirmacao(int op) {
  return op == AJ_SAIR || op == AJ_STALKER_LIMPAR || op == AJ_XTREAM_LIMPAR;
}

// --- "Ordenar e ativar fileiras" (Order and enable rows) sheet --------------------------
// A modal inside this screen, and not a new screen: it is app.c that switches screens and
// ajustes.c does not know the other screens (the same reason recorded in
// ajustes_pediu_addons). A sheet here asks nothing of app.c.
#define AJ_FIL_CAMPOS 4          // nome/mover, estado, card, tamanho
static int filAberta;
static int filFoco;
static int filCampo;
// 0 = nothing in hand, 1 = row in hand, 2 = addon BLOCK in hand.
// The block is the set of contiguous rows of the same addon — moving the whole
// block is the "move all at once" the person asks for when there are 60 rows from 5
// addons and they want to raise "o Xperience" without raising each of its catalogues.
static int filPegou;
static int filPegouDe;           // where it came from, so Back can cancel
// Numbers and the colour gallery keep arrow adjustment after the OK.
// Other choices open a modal list; switches toggle on OK.
static int emEdicao;
static int escolhaAberta, escolhaOp, escolhaFoco, escolhaTopo;
static int favoritosAberto, favoritosFoco, favoritosTopo, favoritosTemp;
// SETTINGS SEARCH (1.6.22, Nuvio Legacy 2.0's "Settings search", Roro 10/12).
// A magnifier at the top of the categories column; OK opens the TV's own
// keyboard (campo.c, so LG voice typing works too) and the results sheet
// lists every option whose name, help sentence or category has all the typed
// words, in Portuguese or English. OK on a result jumps to that row.
static int focoBusca, campoBusca, buscaAberta, buscaFoco, buscaTopo, buscaN;
static int buscaOps[512];
static char buscaTxt[CAMPO_MAX + 1];
static int filTopo;              // primeira linha desenhada (rolagem)
// A ONE-column list does not need focus.h: the column memory it exists to
// solve has nothing to remember here, and the raw index makes
// "skip the section header" a sum instead of a map of rows.
static float animItem[AJ_N_TELA];
static float scrollY = 0.0f;
// Speed of the scroll's 2nd-order spring (anim_mola2): soft start and
// exponential tail, the SAME curve the home measures. The 1st-order one that was
// here started at maximum speed and the first frame already jumped 12%.
static float velY = 0.0f;
static float paginaA = 1.0f;   // category page entrance (0..1)
// WHOLE PAGES, NOT ROWS FILLING IN (Roro, 1.5.35: "you can tell by how the rows
// get generated instead of being there"). Text is rasterized at most a few
// lines per frame (text.c), so a new category, or the info column for a newly
// focused option, used to fill in line by line. Now a new page or info block
// is drawn INVISIBLY (group opacity 0, with a raster boost) until a frame in
// which none of its lines was refused, and only then fades in. If the text was
// already cached it is ready on the first frame and nothing waits.
static int paginaPronta = 1;
static Uint32 paginaDesde;
static int infoChave = -999999, infoPronto = 1, infoPrimeiro;
static Uint32 infoDesde, infoProntoEm;
#define AJ_AQUECE_MAX_MS 300u
static int sair = 0;

// How many catalogues the highlight uses. 0 = all, which is what the web writes as
// "Todos" when heroCatalogKeys is empty — and is the owner's profile case.
static int heroCatalogos = 0;

static int lig(int op)  { return valor[op] == 0; }

int ajustes_animacoes_reduzidas(void) { return valor[AJ_ANIM] == 1; }
// Read ONCE, at window creation, before any drawing: changing this
// with the app open does not resize the surface. See main.c.
int ajustes_4k(void)                  { return valor[AJ_RESOLUCAO] == 1; }
int ajustes_dolby_vision(void)        { return lig(AJ_DV); }
int ajustes_dolby_atmos(void)         { return lig(AJ_ATMOS); }
int ajustes_pausa_overlay(void)       { return lig(AJ_PAUSA_OVERLAY); }
int ajustes_fonte_manual(void)        { return lig(AJ_FONTE_MANUAL); }
int ajustes_fonte_primeira(void)      { return valor[AJ_FONTE_AUTO] == 1; }
int ajustes_fonte_repor(void) {
  int v = valor[AJ_FONTE_REPOR];
  return v < 0 ? 0 : v > 3 ? 3 : v;     // hand-edited file: inside the table
}
int ajustes_idioma_ingles(void)       { return valor[AJ_IDIOMA] == 1; }
int ajustes_fonte_app(void)           { return valor[AJ_FONTE_APP]; }
// 1.6 design rows. V_LIGA: 0 = Ligado. V_ESTILO16: 0 = "1.6".
int ajustes_estilo16(void)          { return valor[AJ_ESTILO16] == 0; }
int ajustes_titulos_condensados(void) { return valor[AJ_FONTE_TITULOS] == 1; }
int ajustes_foco_brilho(void)       { return valor[AJ_FOCO_BRILHO] == 0; }
int ajustes_foco_escurece(void)     { return valor[AJ_FOCO_ESCURECE] == 0; }
int ajustes_fundo_oled(void)        { return valor[AJ_FUNDO_OLED] == 0; }
int ajustes_barra_direita(void)     { return valor[AJ_BARRA_DIREITA] == 0; }
int ajustes_ep_finos(void)          { return valor[AJ_EP_FINOS] == 0; }
int ajustes_pagina_abas(void)       { return valor[AJ_PAGINA_ABAS] == 0; }
int ajustes_legenda_hdr_suave(void) { return valor[AJ_LEG_HDR] == 0; }
int ajustes_legenda_sobe(void)      { return valor[AJ_LEG_SOBE] == 0; }
int ajustes_controles_hdr(void)     { return valor[AJ_CTRL_HDR] == 0; }

// THE PRESET behind "Estilo da interface". It writes the rows that make the
// 1.6 look (or bring back the old one) in one go; every row stays editable
// afterwards. Poster shape and the Continue watching card are part of it
// because they are most of what the Home "looks like".
static void aplicarPreset16(int classico) {
  valor[AJ_ESTILO16]      = classico ? 1 : 0;
  valor[AJ_FONTE_TITULOS] = classico ? 1 : 0;
  valor[AJ_FOCO_BRILHO]   = classico ? 1 : 0;
  valor[AJ_FOCO_ESCURECE] = classico ? 1 : 0;
  valor[AJ_FUNDO_OLED]    = classico ? 1 : 0;
  valor[AJ_BARRA_DIREITA] = classico ? 1 : 0;
  valor[AJ_EP_FINOS]      = classico ? 1 : 0;
  valor[AJ_PAGINA_ABAS]   = classico ? 1 : 0;
  valor[AJ_LANDSCAPE]     = classico ? 0 : 1;   /* 0 = landscape posters */
  valor[AJ_CW_ESTILO]     = classico ? 0 : 1;   /* 1 = wide card */
  txt_definir_editorial(classico);
  corviva_fundo_oled(!classico);
}

// 1 = the chosen theme is the immersive dynamic one, which only exists on this TV.
static int temaDinamico(void) {
  return valor[AJ_TEMA] == AJ_TEMA_IMERSIVA;
}
int ajustes_cor_viva(void) {
  return temaDinamico() ? CORVIVA_IMERSIVA : CORVIVA_DESLIGADA;
}
int ajustes_cor_logo(void) { return temaDinamico(); }

// FOCUS RING colour. See TEMA_ACENTO: a theme here is only this.
//
// With the dynamic theme, the colour is the one corviva_quadro already computed for THIS
// frame (the main loop animates once; here it is only copied). ~43 files
// call this function, several times per frame: no computation lives here.
void ajustes_acento(float *r, float *g, float *b) {
  int i = valor[AJ_TEMA];
  if (temaDinamico()) { corviva_acento(r, g, b); return; }
  if (i < 0 || i >= AJ_N_TEMAS) i = 0;   // arquivo de outra versao: branco
  if (r) *r = TEMA_ACENTO[i].r;
  if (g) *g = TEMA_ACENTO[i].g;
  if (b) *b = TEMA_ACENTO[i].b;
}

float ajustes_acento_tinta(float *r, float *g, float *b) {
  float cr, cg, cb, lum;
  ajustes_acento(&cr, &cg, &cb);
  if (r) *r = cr;
  if (g) *g = cg;
  if (b) *b = cb;
  lum = 0.2126f * cr + 0.7152f * cg + 0.0722f * cb;
  // Only a WHITE (or nearly) accent takes dark ink; any colour takes
  // white. Owner's rule (21/09/2026), in place of the 0.55 cutoff that put
  // dark text over pink and yellow.
  return lum > 0.88f ? 0.067f : 1.0f;
}
int ajustes_tinta_foco(void)  { return ajustes_acento_tinta(NULL, NULL, NULL) > 0.5f ? 255 : 20; }
// Secondary over a coloured accent: 238, not 225 — at 3 m, over pink, 225
// already read as grey (owner, 21/09/2026).
int ajustes_tinta_foco2(void) { return ajustes_acento_tinta(NULL, NULL, NULL) > 0.5f ? 238 : 60; }

// `collapseSidebar: modernSidebar ? false : Boolean(collapseSidebar)` — the modern
// bar TURNS OFF collapsing, and not the other way round. Copied from
// normalizeLayoutPreferences so as not to invent precedence.
int ajustes_rail_moderna(void)        { return lig(AJ_RAIL_MODERNA); }
int ajustes_rail_recolhida(void)      { return ajustes_rail_moderna() ? 0 : lig(AJ_RAIL); }
int ajustes_rail_moderna_blur(void)   { return lig(AJ_RAIL_BLUR); }
int ajustes_hero_ligado(void)         { return lig(AJ_HERO); }
int ajustes_hero_cheio(void)          { return lig(AJ_HERO_CHEIO); }
int ajustes_hero_arte_diferente(void) { return lig(AJ_HERO_ARTE_DIF); }
int ajustes_hero_fonte(void) {
  int v = valor[AJ_HERO_FUNDO];
  return v >= 0 && v < (int)(sizeof V_HERO_FONTE / sizeof *V_HERO_FONTE) ? v : 0;
}
// #90: "Automático" (index 0, factory default) = psfundo.c keeps
// choosing catalogue art as a fallback; "Desligado" (index 1) = the profile
// screen goes back to drawing nothing beyond what the profile itself brings.
int ajustes_ps_fundo_automatico(void) { return lig(AJ_PS_FUNDO); }
int ajustes_tex_mb(void) {
  int i = valor[AJ_TEX_MB];
  return (i >= 0 && i < 7) ? TEX_MB_DE[i] : 0;
}
int ajustes_posteres_deitados(void)   { return lig(AJ_LANDSCAPE); }
int ajustes_gradiente_foco_classico(void) { return lig(AJ_GRAD_CLASSICO); }


int ajustes_rotulos_poster(void)      { return lig(AJ_ROTULOS); }
int ajustes_nome_addon(void)          { return lig(AJ_NOME_ADDON); }
int ajustes_sufixo_tipo(void)         { return lig(AJ_SUFIXO_TIPO); }
int ajustes_ocultar_nao_lancados(void){ return lig(AJ_OCULTAR_NLANC); }
// The catalogue order blob (platform home_catalog_shared) carries this same
// option, separate from the profile's settings blob. Own setter because it only applies
// when the key EXISTS there: absent is not `false`, it is "keep what is on the TV".
void ajustes_definir_ocultar_nao_lancados(int ligado) {
  valor[AJ_OCULTAR_NLANC] = ligado ? 0 : 1;
}
// 1 = the "+" also publishes to the Trakt watchlist. The LOCAL list is written in
// both cases; see the note of V_SALVOS and the opening note of salvos.h.
int ajustes_salvos_no_trakt(void)     { return valor[AJ_SALVOS_DEST] == AJ_SALVOS_TRAKT; }
int ajustes_salvos_no_simkl(void)     { return valor[AJ_SALVOS_DEST] == AJ_SALVOS_SIMKL; }
// Setter for the first-time explainer (salvosintro.c), which asks this
// question before the person reaches Ajustes. Saves immediately: whoever answered and
// turned off the TV must not be asked again.
void ajustes_definir_salvos_no_trakt(int noTrakt) {
  valor[AJ_SALVOS_DEST] = noTrakt ? 1 : 0;
  gravar();
}
int ajustes_data_completa(void)       { return lig(AJ_DET_DATA_CHEIA); }
float ajustes_detalhe_veu(void)       { int v = valor[AJ_DET_VEU]; return (v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f; }
int   ajustes_trailer_auto(void)      { return lig(AJ_DET_TRAILER_AUTO); }
int   ajustes_trailer_hero(void)      { return lig(AJ_HERO_TRAILER); }
float ajustes_trailer_zoom(void)      { static const float z[] = { 1.34f, 1.15f, 1.55f, 1.0f }; int v = valor[AJ_TRAILER_ASPECTO]; return (v >= 0 && v < 4) ? z[v] : 1.34f; }
// Trailer definition ceiling: 0 = the highest available.
int   ajustes_trailer_qualidade(void) { static const int t[] = { 0, 1080, 720, 480 }; int v = valor[AJ_TRAILER_QUAL]; return (v >= 0 && v < 4) ? t[v] : 0; }
// Trailer source: the TRF_* of trailerfonte.h. Outside the list it reads Automatico.
int   ajustes_trailer_fonte(void)     { int v = valor[AJ_TRAILER_FONTE]; return (v >= 0 && v < 4) ? v : 0; }
int  ajustes_envio_auto(void)         { return lig(AJ_ENVIO_AUTO); }
void ajustes_sincronizar_classificacao(void) {
  valor[AJ_CLASSIF_MAX] = restricao_limite();
  valor[AJ_MARATONA] = fila_maratona() ? 0 : 1;
}
void ajustes_definir_envio_auto(int ligado) { valor[AJ_ENVIO_AUTO] = ligado ? 0 : 1; gravar(); }
// HIGHLIGHT ART CHOSEN BY THE DIAGNOSTICS, and only after the person sees the
// proposal on screen and presses OK on the button (diagnostico.c): never on its own. Both
// settings are local (see somenteDesteAparelho), so there is no account blob to
// notify. `fonte` is the ARTEHERO_* index of V_HERO_FONTE; out of range it stays.
void ajustes_definir_destaque(int fonte, int diferente) {
  if (fonte >= 0 && fonte < (int)(sizeof V_HERO_FONTE / sizeof *V_HERO_FONTE))
    valor[AJ_HERO_FUNDO] = fonte;
  valor[AJ_HERO_ARTE_DIF] = diferente ? 0 : 1;
  gravar();
}
int ajustes_notas_home(void)          { return valor[AJ_NOTAS_HOME] == 0; }
int ajustes_local_descobrir(void)     { return valor[AJ_DESCOBRIR]; }
int ajustes_descobrir_na_busca(void)  { return valor[AJ_DESCOBRIR] == 0; }
int ajustes_menu_descobrir(void)      { return lig(AJ_MENU_DESCOBRIR); }

int ajustes_cw_ligado(void)           { return lig(AJ_CW_LIGADO); }
int ajustes_cw_ok_toca(void)          { return valor[AJ_CW_OK] == 0; }
int ajustes_cw_estilo(void)           { return valor[AJ_CW_ESTILO]; }
int ajustes_cw_fonte(void)            { return valor[AJ_CW_FONTE]; }
int ajustes_cw_thumb_episodio(void)   { return lig(AJ_CW_THUMB); }
int ajustes_cw_desfocar_proximo(void) { return lig(AJ_CW_BLUR_PROX); }
int ajustes_cw_do_episodio_mais_alto(void) { return lig(AJ_CW_FURTHEST); }
int ajustes_cw_mostrar_nao_exibidos(void)  { return lig(AJ_CW_NAO_EXIBIDOS); }
int ajustes_cw_ordem(void)            { return valor[AJ_CW_ORDEM]; }

int ajustes_desfocar_nao_assistidos(void) { return lig(AJ_DET_BLUR_NAO_VISTOS); }
int ajustes_botao_trailer(void)       { return lig(AJ_DET_TRAILER); }
int ajustes_meta_externo(void)        { return lig(AJ_DET_META_EXT); }

int   ajustes_expandir_poster(void)   { return lig(AJ_EXPANDIR); }
float ajustes_expandir_poster_atraso(void) { return (float)valor[AJ_EXPANDIR_ATRASO]; }
int   ajustes_trailer_cartaz(void)    { return lig(AJ_TRAILER_CARTAZ) && lig(AJ_EXPANDIR); }
void  ajustes_definir_trailer_cartaz(int ligado) { valor[AJ_TRAILER_CARTAZ] = ligado ? 0 : 1; gravar(); }
int   ajustes_proximo_auto(void)      { return lig(AJ_PROX_AUTO); }
int   ajustes_protetor_minutos(void) {
  int v = valor[AJ_PROT_ATRASO];
  return v >= 0 && v < 7 ? PROT_MIN_DE[v] : 5;
}
int   ajustes_protetor_fonte(void)    { return valor[AJ_PROT_FONTE]; }
int   ajustes_protetor_troca_s(void) {
  int v = valor[AJ_PROT_TROCA];
  return v >= 0 && v < 4 ? PROT_TROCA_DE[v] : 20;
}
int   ajustes_protetor_relogio(void)  { return valor[AJ_PROT_RELOGIO]; }
int   ajustes_protetor_info(void)     { return lig(AJ_PROT_INFO); }
int   ajustes_disponibilidade(void)   { return lig(AJ_DISPONIVEL); }
int   ajustes_notas_grafico_imdb(void) { return valor[AJ_NOTAS_GRAFICO] == 0; }
int   ajustes_tendencia_fileira(void) { return lig(AJ_TENDENCIA); }
int   ajustes_hero_rotacao(void) { return lig(AJ_HERO_ROTACAO); }
int   ajustes_navegacao_horizontal_rapida(void) { return lig(AJ_NAV_RAPIDA); }
int   ajustes_borda_foco(void) { return lig(AJ_BORDA_FOCO); }

int   ajustes_profundidade(void)      { return lig(AJ_PROF); }
float ajustes_profundidade_borda(void)     { return valor[AJ_PROF_BORDA] / 100.0f; }
float ajustes_profundidade_brilho(void)    { return valor[AJ_PROF_BRILHO] / 100.0f; }
float ajustes_profundidade_cobertura(void) { return valor[AJ_PROF_COBERTURA] / 100.0f; }
int   ajustes_profundidade_posters(void)   { return lig(AJ_PROF_POSTERS); }
int   ajustes_profundidade_cw(void)        { return lig(AJ_PROF_CW); }
int   ajustes_profundidade_episodios(void) { return lig(AJ_PROF_EPS); }
int   ajustes_profundidade_elenco(void)    { return lig(AJ_PROF_ELENCO); }
int   ajustes_profundidade_trailers(void)  { return lig(AJ_PROF_TRAILERS); }

int   ajustes_largura_poster_dp(void) { return valor[AJ_LARGURA_DP]; }
int   ajustes_raio_poster_dp(void)    { return valor[AJ_RAIO_DP]; }
// 0 low, 1 default, 2 high. The consumers are tex_cache (decoding ceiling)
// and artehero (which url to ask for the full-screen art).
int   ajustes_qualidade_imagem(void)  { return valor[AJ_QUALIDADE_IMG]; }
// dpToPx = 2 in buildModernHomeSizingStyle. 12dp -> 24px, which is the measured radius.
float ajustes_raio_poster_px(void)    { return (float)valor[AJ_RAIO_DP] * 2.0f; }

// The content keeps a 104 px inset; the top navigation floats over it.
float ajustes_conteudo_x(void) {
  return ajustes_rail_largura_fixa() + NV_CONTENT_PAD;
}
float ajustes_rail_largura_fixa(void) {
  return 0.0f;
}
void ajustes_area_conteudo(float padEsq, float padDir, float *x, float *w) {
  float x0 = ajustes_rail_largura_fixa() + padEsq;
  if (x) *x = x0;
  if (w) *w = NV_TELA_W - padDir - x0;
}
const char *ajustes_qualidade(void)   { return V_QUALIDADE[valor[AJ_QUALIDADE]]; }

// --- Integracoes ------------------------------------------------------------
//
// TMDB: each sub-toggle holds on its own, but the CONSUMER should only read
// `ajustes_tmdb_*` AFTER the gate — `desc_chave_tmdb()` returns "" when
// ajustes_tmdb_ligado() is 0, and without a key no request to TMDB goes out. Even
// so the accessors already return 0 with the master off, so whoever uses them
// does not have to remember the second question.
int ajustes_tmdb_ligado(void)         { return lig(AJ_TMDB_LIGADO); }
// Code in the TMDB API format ("pt-BR", "en-US"). "Da interface" (0)
// follows the app's language, which is the behaviour desc_tmdb_idioma() has
// always had.
const char *ajustes_tmdb_idioma(void) {
  static const char *L[] = {
    NULL, "pt-BR", "en-US", "es-ES", "fr-FR", "de-DE", "it-IT", "pt-PT",
    "ja-JP", "ko-KR", "zh-CN"
  };
  int v = valor[AJ_TMDB_IDIOMA];
  if (v < 0 || v >= (int)(sizeof L / sizeof *L)) v = 0;
  // "Da interface" resolves HERE, at query time, and not at save time:
  // switching the app's language must be reflected without touching this setting.
  if (!L[v]) return ajustes_idioma_ingles() ? "en-US" : "pt-BR";
  return L[v];
}
#define TMDB_USA(op) (lig(AJ_TMDB_LIGADO) && lig(op))
int ajustes_tmdb_arte(void)           { return TMDB_USA(AJ_TMDB_ARTE); }
int ajustes_tmdb_basico(void)         { return TMDB_USA(AJ_TMDB_BASICO); }
int ajustes_tmdb_ficha(void)          { return TMDB_USA(AJ_TMDB_FICHA); }
int ajustes_tmdb_datas(void)          { return TMDB_USA(AJ_TMDB_DATAS); }
int ajustes_tmdb_elenco(void)         { return TMDB_USA(AJ_TMDB_ELENCO); }
int ajustes_tmdb_prod(void)           { return TMDB_USA(AJ_TMDB_PROD); }
int ajustes_tmdb_redes(void)          { return TMDB_USA(AJ_TMDB_REDES); }
int ajustes_tmdb_eps(void)            { return TMDB_USA(AJ_TMDB_EPS); }
int ajustes_tmdb_trailers(void)       { return TMDB_USA(AJ_TMDB_TRAILERS); }
int ajustes_tmdb_mais(void)           { return TMDB_USA(AJ_TMDB_MAIS); }
int ajustes_tmdb_col(void)            { return TMDB_USA(AJ_TMDB_COL); }
int ajustes_tmdb_cw(void)             { return TMDB_USA(AJ_TMDB_CW); }

int ajustes_mdblist_ligado(void)      { return lig(AJ_MDB_LIGADO); }
// `fonte` is an ExFonte from extras.h (its order, not the order of the rows here).
// It does NOT combine with the master on purpose: the master cuts the QUERY to mdbList,
// and the Trakt/IMDb ratings the app has of its own accord (with no key at all)
// are not mdbList data — hiding them along with it would punish the user for what
// another service does. Each show_* still holds over its own source. MAL has no
// source in today's extras — the setting stays saved waiting for it.
int ajustes_mdblist_fonte(int fonte) {
  static const int OP[] = {
    AJ_MDB_TRAKT, AJ_MDB_IMDB, AJ_MDB_TMDB, AJ_MDB_TOMATES,
    AJ_MDB_AUDIENCIA, AJ_MDB_META, AJ_MDB_LETTER
  };
  if (fonte < 0 || fonte >= (int)(sizeof OP / sizeof *OP)) return 0;
  return lig(OP[fonte]);
}

// Where the settings live. Up to the previous version nothing was saved: changing an
// option only held while the app was open, and coming back later showed everything
// at default — which makes the whole screen look decorative.
static char dirAjustes[512];


// LITERAL values that the web app writes in the options that are not boolean. The
// order matches, one by one, that of the corresponding labels vector — and that
// correspondence is the contract: touching one vector without the other silently swaps
// the person's setting. All checked in the web app's code.
static const char *W_DESCOBRIR[] = { "in_search", "in_sidebar", "off", NULL };
static const char *W_NOTAS[]     = { "SHOW_ALL", "HIDE_ALL", NULL };
static const char *W_CW[]        = { "card", "wide", "poster", NULL };
static const char *W_CW_ORDEM[]  = { "default", "streaming_style", "split_upcoming", NULL };
// `tmdb_language` arrives from the account already cut to the BASE ("pt", "en" — see
// normalizeTmdbLanguageForAndroid on the web). Positional with V_TMDB_LING: "pt"
// becomes Portugues (Brasil), and pt-PT is unreachable through the blob — it stays as a
// local choice only. Index 0 is a sentinel: the account always sends a
// real language, and a language the list does not have (say "nl") keeps the current
// value instead of inventing one.
static const char *W_TMDB_LING[] = {
  "interface", "pt", "en", "es", "fr", "de", "it", "pt-pt", "ja", "ko", "zh",
  NULL
};

// `heroSectionEnabled` -> `hero_section_enabled`. A sequence of capitals
// counts as a single word (`homeImdbRatingsVisibility` ->
// `home_imdb_ratings_visibility`, and not `home_i_m_d_b_...`).
static void camelParaSnake(const char *src, char *dst, size_t tam) {
  size_t w = 0;
  int i;
  for (i = 0; src[i] && w + 2 < tam; i++) {
    int alto = src[i] >= 'A' && src[i] <= 'Z';
    if (alto && w > 0) {
      int anteriorBaixo = src[i - 1] >= 'a' && src[i - 1] <= 'z';
      int anteriorDigito = src[i - 1] >= '0' && src[i - 1] <= '9';
      int proximoBaixo = src[i + 1] >= 'a' && src[i + 1] <= 'z';
      if (anteriorBaixo || anteriorDigito || proximoBaixo) dst[w++] = '_';
    }
    dst[w++] = alto ? (char)(src[i] - 'A' + 'a') : src[i];
  }
  dst[w] = 0;
}

static int igualSemCaixa(const char *a, const char *b) {
  for (; *a && *b; a++, b++) {
    char x = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
    char y = (*b >= 'A' && *b <= 'Z') ? (char)(*b - 'A' + 'a') : *b;
    if (x != y) return 1;
  }
  return *a || *b;   // 0 quando iguais, como strcmp
}

static const char *const *literaisDe(int op) {
  switch (op) {
    case AJ_DESCOBRIR:  return W_DESCOBRIR;
    case AJ_NOTAS_HOME: return W_NOTAS;
    // AJ_CW_FONTE HAS NO WEB LITERALS, and used to return W_CW ("card", "wide",
    // "poster") — a copy of the line below. It did not bite because the key is local
    // (cwFonteLocal is never in the blob) and somenteDesteAparelho blocks it on
    // upload; but with "Simkl" at index 3 a blob with "cw_fonte_local":
    // "poster" would become Simkl. With no literals, unknown text is "kept".
    case AJ_CW_ESTILO:  return W_CW;
    case AJ_CW_ORDEM:   return W_CW_ORDEM;
    case AJ_TMDB_IDIOMA: return W_TMDB_LING;
    case AJ_TEMA:       return W_TEMA;
    default:            return NULL;
  }
}

static int limita(int op, int v) {
  const Opcao *o = &OPCOES[op];
  if (o->tipo == OP_ESCOLHA) return (v >= 0 && v < nValores(op)) ? v : valor[op];
  if (o->tipo == OP_NUMERO)  return v < o->min ? o->min : (v > o->max ? o->max : v);
  return valor[op];
}

void ajustes_dir(const char *dir) {
  FILE *f;
  char caminho[600], linha[96];
  if (!dir || !*dir) return;
  snprintf(dirAjustes, sizeof dirAjustes, "%s", dir);
  // BEFORE THE LOOP, and not only at the end (#129): limita() checks the two language
  // rows against nValores() -> nLingua, and what fills nLingua is this
  // call. At startup it had not run yet: the list had "1 value",
  // "legendaIdioma 3" was refused as out of range and the subtitle went back to
  // "Da conta". What saved it was main.c's SECOND read — and the Tizen
  // migration right below writes in the middle of the first, taking the default to disk.
  rotulosDeIdioma();
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dirAjustes);
  ling_favoritos_definir(-1);
  f = fopen(caminho, "r");
  // FIRST START ON 1.6: a fresh install, or an ajustes.txt written before 1.6
  // (no "estilo16Local"), gets the 1.6 preset once. After that the file rules.
  if (!f) { aplicarPreset16(0); return; }
  int viuEstilo16 = 0, viu161 = 0, viuAbas = 0;
  while (fgets(linha, sizeof linha, f)) {
    char chave[64]; int v, i;
    if (sscanf(linha, "%63s %d", chave, &v) != 2) continue;
    if (!strcmp(chave, "estilo16Local")) viuEstilo16 = 1;
    if (!strcmp(chave, "barraDireitaLocal")) viu161 = 1;
    if (!strcmp(chave, "paginaAbasLocal")) viuAbas = 1;
    if (!strcmp(chave, "legendaFavoritos")) {
      ling_favoritos_definir(v);
      continue;
    }
    // Migracao da lista antiga: 6 era fanart.tv, 7 era Anime.
    // A chave nova evita reconverter Anime nas leituras seguintes.
    if (!strcmp(chave, "heroFundoLocal")) {
      valor[AJ_HERO_FUNDO] = v == 7 ? ARTEHERO_ANIME :
                              v == 6 ? ARTEHERO_AUTO : limita(AJ_HERO_FUNDO, v);
      continue;
    }
    for (i = 0; i < AJ_N; i++) {
      if (!CHAVE[i] || strcmp(CHAVE[i], chave)) continue;
      if (OPCOES[i].tipo == OP_LEITURA || OPCOES[i].tipo == OP_ACAO) continue;
      // A value out of range (file from another version, or hand-edited) falls to the
      // default instead of indexing outside the vector.
      // Earlier versions had four dynamic options (12..15). All
      // move to the single current dynamic option, without falling to White.
      if (i == AJ_TEMA && v >= AJ_N_TEMAS && v <= AJ_N_TEMAS + 3)
        v = AJ_TEMA_IMERSIVA;
      valor[i] = limita(i, v);
      break;
    }
  }
  fclose(f);
  if (!viuEstilo16) {
    aplicarPreset16(0);
    gravar();
    sync_proteger_ajustes_locais();
  } else {
    // 1.6.1 rows follow the style the TV already uses (Classic stays Classic).
    if (!viu161) {
      valor[AJ_BARRA_DIREITA] = valor[AJ_EP_FINOS] = valor[AJ_ESTILO16] ? 1 : 0;
      gravar();
    }
    if (!viuAbas) { valor[AJ_PAGINA_ABAS] = valor[AJ_ESTILO16] ? 1 : 0; gravar(); }
    txt_definir_editorial(valor[AJ_FONTE_TITULOS] == 1);
    corviva_fundo_oled(valor[AJ_FUNDO_OLED] == 0);
  }
#if defined(__EMSCRIPTEN__) && !defined(NV_TRAILER_AUTO_TIZEN)
  // ONE-TIME MIGRATION (1.3.10): the 1.3.9 .wgt came out of a build with
  // NV_TRAILER_AUTO_TIZEN (the one with the rating photos), so on Samsung the
  // trailer autoplay was born ON — and any settings save
  // in that version wrote "trailerAuto 0" to the file, which the new default
  // above does not reach. Once, marked on disk, both go back to
  // off; whoever wants it turns it on again and the choice sticks.
  { char *m = dados_ler("trailer-1310.txt");
    if (m) free(m);
    else {
      // V_LIGA is { Ligado, Desligado }: 1 is OFF (see lig()).
      valor[AJ_DET_TRAILER_AUTO] = 1;
      valor[AJ_HERO_TRAILER] = 1;
      dados_gravar("trailer-1310.txt", "1\n");
      gravar();
    } }
#endif
  // The limit lives in fileiras.c; this row is only its mirror. Reading from there
  // instead of saving avoids divergence: the settings file does not store the
  // number, so there is no way for the two to disagree.
  valor[AJ_FIL_LIMITE] = fil_limite();
  // The choice read from disk only really exists when it reaches linguas.c.
  rotulosDeIdioma();
  aplicarIdioma(AJ_LEG_LINGUA);
  aplicarIdioma(AJ_AUD_LINGUA);
  // The chosen image ceiling applies from startup, not only when the Ajustes
  // screen is opened. tex_iniciar has already run (main.c); this only corrects it.
  if (valor[AJ_TEX_MB] > 0) tex_definir_orcamento_mb(ajustes_tex_mb());
}

static void gravar(void) {
  char caminho[600], tmp[600];
  FILE *f;
  int i;
  if (!dirAjustes[0]) return;
  snprintf(caminho, sizeof caminho, "%s/ajustes.txt", dirAjustes);
  snprintf(tmp, sizeof tmp, "%s/ajustes.tmp", dirAjustes);
  f = fopen(tmp, "w");
  if (!f) return;
  for (i = 0; i < AJ_N; i++) {
    // "-" marks a local row (version, space, account): it has no value to
    // store. Neither does an action. And an absent key NEVER goes to the file — it was
    // a "(null) 0" saved this way that brought the app down on the next read.
    if (!CHAVE[i] || CHAVE[i][0] == '-') continue;
    if (OPCOES[i].tipo == OP_LEITURA || OPCOES[i].tipo == OP_ACAO) continue;
    fprintf(f, "%s %d\n", CHAVE[i], valor[i]);
  }
  fprintf(f, "legendaFavoritos %d\n", ling_favoritos_mascara());
  fclose(f);
  rename(tmp, caminho);
  // SAMSUNG (#85, 21/09/2026): the file lives in IDBFS, and IDBFS only goes to
  // IndexedDB when someone marks the filesystem as dirty. This
  // writer writes outside dados_gravar and never marked it: any
  // local setting (poster border, poster size, depth, accent
  // colour, source when playing) survived only until the next flush that
  // ANOTHER module asked for — and in an app that only browsed, until the next startup,
  // where it went back to default. On LG the disk is real and none of this happened.
  dados_marcar_sujo(0);
}


// Audio and subtitle languages of the blob. They do NOT go through the options loop below
// because their value is not an enum index, it is an ISO code ("en", "pt") —
// and because the web's sentinels ("DEVICE", "none", "off") need to become
// "no filter" instead of becoming an invented language. See linguas.h.
//
// MEASURED in the web app (profileSettingsSyncService.js:1066): the four keys
// live under `player_settings`, already in snake_case, like the rest of the blob.
static void idiomasDoBlob(const char *json, const char *fim) {
  static const struct { const char *chave; void (*aplica)(const char *); } M[] = {
    { "subtitle_preferred_language",         ling_conta_legenda  },
    { "subtitle_secondary_language",         ling_conta_legenda2 },
    { "preferred_audio_language",            ling_conta_audio    },
  };
  size_t k;
  for (k = 0; k < sizeof M / sizeof *M; k++) {
    char bruto[80], texto[80];
    size_t n;
    if (!js_bruto(json, fim, M[k].chave, bruto, sizeof bruto)) continue;
    if (bruto[0] == '{' &&
        !js_bruto(bruto, bruto + strlen(bruto), "value", texto, sizeof texto))
      continue;
    if (bruto[0] != '{') snprintf(texto, sizeof texto, "%s", bruto);
    n = strlen(texto);
    if (n >= 2 && texto[0] == '"') { memmove(texto, texto + 1, n - 2); texto[n - 2] = 0; }
    else if (!strcmp(texto, "null")) texto[0] = 0;
    M[k].aplica(texto);
  }
  printf("[ajustes] idiomas da conta: legenda=\"%s\" audio=\"%s\"\n",
         ling_legenda(), ling_audio());
  fflush(stdout);
}

int ajustes_aplicar_blob(const char *json) {
  const char *fim;
  int i, mudou = 0, reconhecidas = 0;
  if (!json || !*json) return 0;
  fim = json + strlen(json);
  idiomasDoBlob(json, fim);

  for (i = 0; i < AJ_N; i++) {
    char snake[80], embrulho[400], bruto[160];
    int novo;
    // A read/action row has no value; a key with "-" is a local marker
    // (heroCatalogKeys, version, space) and does not come from the blob.
    if (OPCOES[i].tipo == OP_LEITURA || OPCOES[i].tipo == OP_ACAO) continue;
    if (!CHAVE[i] || CHAVE[i][0] == '-') continue;
    // MEASURED on the TV, with a real account: the blob is NOT a flat map of
    // camelCase. It is
    //   {"version":1,"features":{"layout_settings":{
    //      "hero_section_enabled":{"type":"boolean","value":true}, ...}}}
    // — key in snake_case, nested by "feature", and the value WRAPPED in an
    // object with a type. Searching for `heroSectionEnabled` the app found zero
    // keys in 12 KB of settings and applied nothing, with no error at all.
    //
    // The search by name ignores the nesting on purpose: js_bruto scans the
    // whole text, and the names of these keys are unique in the document.
    camelParaSnake(CHAVE[i], snake, sizeof snake);
    if (!js_bruto(json, fim, snake, embrulho, sizeof embrulho) &&
        !js_bruto(json, fim, CHAVE[i], embrulho, sizeof embrulho)) continue;
    if (embrulho[0] == '{') {
      // Unwraps {"type":...,"value":X}. The `type` comes before the `value` in the
      // web's encoder, so the first "value" key is the right one.
      if (!js_bruto(embrulho, embrulho + strlen(embrulho), "value",
                    bruto, sizeof bruto)) continue;
    } else {
      snprintf(bruto, sizeof bruto, "%s", embrulho);
    }

    if (!strcmp(bruto, "true") || !strcmp(bruto, "false")) {
      // The first label of V_LIGA is "Ligado" and that of V_RAIL is "Recolhida" —
      // in both, index 0 is the web's `true`. A useful coincidence, but a
      // coincidence: if a new vector starts with the off state, it
      // needs its own literals in literaisDe().
      novo = !strcmp(bruto, "true") ? 0 : 1;
    } else if (bruto[0] == '"') {
      const char *const *lit = literaisDe(i);
      char texto[128];
      size_t n = strlen(bruto);
      if (n < 2) continue;
      if (n - 2 >= sizeof texto) continue;
      memcpy(texto, bruto + 1, n - 2);
      texto[n - 2] = 0;
      novo = -1;
      // CASE-INSENSITIVE comparison. MEASURED on the TV: the server stores these enums in
      // UPPER CASE ("IN_SEARCH", "CARD", "DEFAULT") while the web app's JS code writes them in
      // lower case. Reading only the web code led to rejecting
      // the real value — and the rejection was CORRECT (better to keep than
      // invent), but the effect was that the setting never arrived.
      if (lit) { int k; for (k = 0; lit[k]; k++) if (!igualSemCaixa(lit[k], texto)) { novo = k; break; } }
      if (novo < 0) {
        // A value this app does not know (new web version, new option).
        // Keeping what is there is the right answer: choosing a default here
        // would invent a preference the person never set.
        printf("[ajustes] %s=\"%s\" nao reconhecido; mantido\n", CHAVE[i], texto);
        continue;
      }
    } else if ((bruto[0] >= '0' && bruto[0] <= '9') || bruto[0] == '-' || bruto[0] == '.') {
      novo = (int)(atof(bruto) + 0.5);
    } else {
      continue;   // null, object, array: nothing to apply
    }

    reconhecidas++;
    // DYNAMIC THEME BELONGS TO THIS TV, and the account does not undo it. The blob only knows the
    // twelve web themes (W_TEMA), so what comes from it is always one of those — and
    // applying it over "Dinâmica imersiva" would swap the choice
    // the person made here for the one they made on their phone. With a FIXED theme here, the
    // account keeps ruling as it always did.
    if (i == AJ_TEMA && temaDinamico()) {
      printf("[ajustes] selected_theme da conta mantido na conta: tema dinamico e local\n");
      continue;
    }
    novo = limita(i, novo);
    if (novo != valor[i]) { valor[i] = novo; mudou++; }
  }

  if (mudou) gravar();   // what came from the account must survive startup
  // ALWAYS log, even zero. "No line in the log" has two opposite
  // readings — the blob was not applied, or it was applied and everything was already the same —
  // and without the number there is no way to tell which. It was exactly the doubt left
  // over from the first check on the TV.
  printf("[ajustes] blob da conta: %d chave(s) reconhecida(s), %d mudou(aram)\n",
         reconhecidas, mudou);
  return mudou;
}

// ---------------------------------------------------------------- upload (#85)
//
// THE RETURN PATH of the blob: what the person changed on THIS TV goes into the account's
// `settings_json` object and sync.c pushes it. Before this the TV only READ the blob,
// and the only defence against the next startup undoing the local change was
// to stop applying the account (ajustes-locais.txt) — that is, to diverge silently.
//
// THE STITCHING IS TEXTUAL, and not an object rebuilt field by field. Two reasons,
// both measured in this project:
//   - the real blob has MANY more keys than this app knows (that is what
//     blew the 4096-byte vector of the reader's first version). Rebuilding the
//     object here would send back a blob with only the ~40 keys from here, and the
//     server keeps whatever comes: the TV would ERASE the preferences that only the web
//     app has. It is the same defect as "an empty list erases everything" in section 1.6.
//   - the key is nested by feature ("layout_settings", "player_settings",
//     "theme_settings"...) and this app does not know which feature each key lives in.
//     Rewriting in place, it does not need to know.
//
// That is why the rule is strict: ONLY A KEY THAT ALREADY EXISTS IN THE BLOB is rewritten, and
// only its value. A key the account does not have is not invented — inventing it
// would require guessing the feature and the `type`, and a blob with the wrong shape is worse
// than one key fewer.
static int somenteDesteAparelho(int op) {
  switch (op) {
    // LAYOUT/DEVICE: they do not go up even if the blob has the key.
    // The rule that separates: if the value describes THIS TV (RAM, panel, network,
    // logging consent) or a choice that only this port has, it stays.
    // The living-room TV and the bedroom one do not have the same memory or the same screen, and the
    // account is only one.
    case AJ_RESOLUCAO:      /* pedir superficie 4K: depende do painel */
    case AJ_TEX_MB:         /* image memory ceiling: depends on RAM */
    case AJ_QUALIDADE_IMG:  /* resolucao da arte decodificada: idem */
    case AJ_ENVIO_AUTO:     /* consent to send logs from this device */
    case AJ_ANIM:           /* animacoes reduzidas: acessibilidade nesta TV */
    case AJ_IDIOMA:         /* idioma da interface deste aparelho */
    case AJ_FONTE_APP:      /* fonte visual desta TV */
    case AJ_FIL_LIMITE:     /* fileiras da home: por aparelho (fileirasui-p<N>.txt) */
    case AJ_FIL_ORDEM:
    case AJ_TRAKT_FILEIRAS:
    case AJ_CW_FONTE:
    case AJ_BORDA_FOCO:
    case AJ_TRAILER_CARTAZ:
    case AJ_PROX_AUTO:
    case AJ_PROT_ATRASO: case AJ_PROT_FONTE: case AJ_PROT_TROCA:
    case AJ_PROT_RELOGIO: case AJ_PROT_INFO:
    case AJ_DISPONIVEL:
    case AJ_TENDENCIA:
    case AJ_HERO_ROTACAO:
    case AJ_ESTILO16: case AJ_FONTE_TITULOS: case AJ_FOCO_BRILHO:
    case AJ_FOCO_ESCURECE: case AJ_FUNDO_OLED:
    case AJ_BARRA_DIREITA: case AJ_EP_FINOS: case AJ_PAGINA_ABAS:
    case AJ_LEG_HDR: case AJ_LEG_SOBE: case AJ_CTRL_HDR:
    case AJ_FONTE_MANUAL:
    case AJ_FONTE_AUTO:
    case AJ_FONTE_REPOR:
    case AJ_SALVOS_DEST:
    // Highlight art: the web does not have the keys (heroFundoLocalV2,
    // heroDifferentFromCard); they stay on this device even if a future blob
    // brings something with the same name.
    case AJ_HERO_FUNDO:
    case AJ_HERO_ARTE_DIF:
    // Trailer source: what plays depends on the TV (YouTube only on Samsung; the
    // Samsung IMDb depends on the recommendations service), so the choice is
    // this device's.
    case AJ_TRAILER_FONTE:
    case AJ_MENU_DESCOBRIR:
    case AJ_COR_LOGO:       /* only exists with the dynamic themes, which are local */
      return 1;
    default:
      return 0;
  }
}

// Where the value of `chave` is inside [ini,fim): *vi points to the first
// character of the value and *vf to the one after the last. 1 when found.
//
// It looks for the key BETWEEN QUOTES and requires the colon: without that, "value" would match
// part of "values" and any text that contained the word.
static int acharValor(const char *ini, const char *fim, const char *chave,
                      const char **vi, const char **vf) {
  char alvo[96];
  const char *p;
  size_t n;
  n = (size_t)snprintf(alvo, sizeof alvo, "\"%s\"", chave);
  if (n >= sizeof alvo) return 0;
  for (p = ini; p && (p = strstr(p, alvo)) != NULL && p < fim; p += n) {
    const char *v = p + n;
    while (v < fim && (unsigned char)*v <= ' ') v++;
    if (v >= fim || *v != ':') continue;
    v++;
    while (v < fim && (unsigned char)*v <= ' ') v++;
    if (v >= fim) return 0;
    if (*v == '{' || *v == '[') { *vf = js_fim(v); }
    else if (*v == '"') {
      const char *q = v + 1;
      while (q < fim && *q != '"') q += (*q == '\\' && q + 1 < fim) ? 2 : 1;
      *vf = (q < fim) ? q + 1 : fim;
    } else {
      const char *q = v;
      while (q < fim && *q != ',' && *q != '}' && *q != ']' &&
             (unsigned char)*q > ' ') q++;
      *vf = q;
    }
    if (!*vf || *vf > fim) return 0;
    *vi = v;
    return 1;
  }
  return 0;
}

// The local value of `op` in the SAME format as what is already in the blob. 0 when it
// cannot be written faithfully — and then the key is not touched, which is always the
// right answer: sending a type different from what the server stores would make the web
// app read the wrong preference, or none.
static int textoDoValor(int op, const char *vi, const char *vf,
                        char *dst, size_t tam) {
  size_t n = (size_t)(vf - vi);
  if (n >= 4 && !strncmp(vi, "true", 4))  { snprintf(dst, tam, "%s", valor[op] == 0 ? "true" : "false"); return 1; }
  if (n >= 5 && !strncmp(vi, "false", 5)) { snprintf(dst, tam, "%s", valor[op] == 0 ? "true" : "false"); return 1; }
  if (*vi == '"') {
    const char *const *lit = literaisDe(op);
    int k, maiuscula = 0, temBaixa = 0;
    size_t i;
    if (!lit) return 0;
    for (k = 0; k <= valor[op]; k++) if (!lit[k]) return 0;   // fora da lista
    // THE SERVER'S CASE, and not the JS code's. MEASURED on the TV: the account stores
    // these enums in UPPER CASE ("IN_SEARCH", "CARD") while the web writes them
    // in lower case, and the read here is case-insensitive precisely for that. On
    // writing there is no such slack — returning the case the server already used is the
    // only way not to change the value's form for everyone.
    for (i = 1; i + 1 < n; i++) {
      if (vi[i] >= 'a' && vi[i] <= 'z') temBaixa = 1;
      if (vi[i] >= 'A' && vi[i] <= 'Z') maiuscula = 1;
    }
    maiuscula = maiuscula && !temBaixa;
    snprintf(dst, tam, "\"%s\"", lit[valor[op]]);
    if (maiuscula) for (i = 0; dst[i]; i++)
      if (dst[i] >= 'a' && dst[i] <= 'z') dst[i] = (char)(dst[i] - 'a' + 'A');
    return 1;
  }
  if ((*vi >= '0' && *vi <= '9') || *vi == '-' || *vi == '.') {
    snprintf(dst, tam, "%d", valor[op]);
    return 1;
  }
  return 0;   // null, object, array: nothing to write
}

typedef struct { const char *vi, *vf; char texto[160]; } Troca;

int ajustes_mesclar_blob(const char *base, char **saida) {
  Troca troca[AJ_N];
  int n = 0, i, j;
  const char *fim, *p;
  char *out;
  size_t cap, w = 0;

  if (saida) *saida = NULL;
  if (!base || !*base || !saida) return 0;
  fim = base + strlen(base);

  for (i = 0; i < AJ_N; i++) {
    char snake[80];
    const char *vi, *vf, *ei, *ef;
    if (OPCOES[i].tipo == OP_LEITURA || OPCOES[i].tipo == OP_ACAO) continue;
    if (!CHAVE[i] || CHAVE[i][0] == '-') continue;
    if (somenteDesteAparelho(i)) continue;
    // DYNAMIC THEME DOES NOT GO UP. The web does not have that theme: writing "DYNAMIC" to the
    // account would leave the web without a theme it knows how to draw, and writing the default
    // ("WHITE") in its place would ERASE the theme the person chose there — the phone's
    // JADE would turn white because they turned on dynamic on the TV. The account's value
    // stays exactly as it is (the stitching does not touch the key), which is the right
    // "default": the last fixed theme the account knows.
    if (i == AJ_TEMA && temaDinamico()) continue;
    camelParaSnake(CHAVE[i], snake, sizeof snake);
    if (!acharValor(base, fim, snake, &vi, &vf) &&
        !acharValor(base, fim, CHAVE[i], &vi, &vf)) continue;
    // Value wrapped in {"type":...,"value":X}: what is rewritten is the X.
    if (*vi == '{' && acharValor(vi, vf, "value", &ei, &ef)) { vi = ei; vf = ef; }
    if (!textoDoValor(i, vi, vf, troca[n].texto, sizeof troca[n].texto)) {
      printf("[ajustes] %s nao tem forma para subir; mantido como esta na conta\n",
             CHAVE[i]);
      continue;
    }
    // Already equal: it does not enter the stitching. It also serves as a brake — a cycle in which
    // nothing really changed does not generate a push.
    if ((size_t)(vf - vi) == strlen(troca[n].texto) &&
        !strncmp(vi, troca[n].texto, strlen(troca[n].texto))) continue;
    troca[n].vi = vi; troca[n].vf = vf;
    n++;
  }
  if (!n) return 0;

  // By position, so the stitching is a single pass. n is small (dozens) and the
  // simple insertion is shorter to check than the alternative.
  for (i = 1; i < n; i++) {
    for (j = i; j > 0 && troca[j - 1].vi > troca[j].vi; j--) {
      Troca t = troca[j - 1];
      troca[j - 1] = troca[j]; troca[j] = t;
    }
  }

  cap = strlen(base) + 1;
  for (i = 0; i < n; i++) cap += strlen(troca[i].texto);
  out = (char *)malloc(cap);
  if (!out) return 0;
  p = base;
  for (i = 0; i < n; i++) {
    size_t pre = (size_t)(troca[i].vi - p), t = strlen(troca[i].texto);
    memcpy(out + w, p, pre); w += pre;
    memcpy(out + w, troca[i].texto, t); w += t;
    p = troca[i].vf;
  }
  memcpy(out + w, p, (size_t)(fim - p)); w += (size_t)(fim - p);
  out[w] = 0;
  *saida = out;
  printf("[ajustes] %d ajuste(s) desta TV entram no blob da conta\n", n);
  return n;
}

// Every active option appears on screen once. The hidden legacy options remain
// in the file and in the blob for compatibility, with no visual control.
// This cannot be demanded of the
// compiler (TELA is a list of items, not a vector indexed by the enum),
// so the check is at startup and it SHOUTS in the log; tests/ajustes_secoes.sh
// does the same count by reading the code, in the suite.
//
// What the error would cost without it: an option outside TELA is neither drawn nor
// reached — the setting vanishes from the TV without warning, which was the defect of
// "Arredondamento do cartaz" when the SECOES bands got out of step with the enum.
static void focarSecao(int s);
static void focarOpcao(int op);
static void conferirTela(void) {
  int i, vezes[AJ_N] = { 0 };
  for (i = 0; i < AJ_N_TELA; i++)
    if (TELA[i].tipo == IT_OPC && TELA[i].op >= 0 && TELA[i].op < AJ_N)
      vezes[TELA[i].op]++;
  for (i = 0; i < AJ_N; i++)
    if (i != AJ_RAIL && i != AJ_RAIL_MODERNA && i != AJ_RAIL_BLUR &&
        i != AJ_COR_LOGO && i != AJ_DESCOBRIR &&
        i != AJ_STALKER_PORTAL && i != AJ_STALKER_MAC && i != AJ_STALKER_LIMPAR &&
        i != AJ_XTREAM_SERVIDOR && i != AJ_XTREAM_USUARIO &&
        i != AJ_XTREAM_SENHA && i != AJ_XTREAM_LIMPAR && vezes[i] != 1)
      printf("[ajustes] opcao %d (\"%s\") aparece %d vez(es) em TELA\n",
             i, OPCOES[i].rotulo, vezes[i]);
  if (TELA[0].tipo != IT_SEC)
    printf("[ajustes] TELA nao comeca por uma categoria\n");
  if (nSecoes != (int)(sizeof SECAO_AJUDA / sizeof *SECAO_AJUDA))
    printf("[ajustes] %d categorias e %d frases de ajuda\n", nSecoes,
           (int)(sizeof SECAO_AJUDA / sizeof *SECAO_AJUDA));
  fflush(stdout);
}

// EVERY DEFAULT FITS IN ITS LIST. `valor[]` is positional and hand-written, and
// an option inserted in the middle of the enum without the matching initialiser shifts
// all the following defaults — that is how the row limit's 7 ended up
// in a two-item list and the screen broke when drawing the value.
//
// Checking costs 91 comparisons once per startup, and what it finds is
// FIXED on the spot: a default outside the list becomes the first item. The line in the
// log says which option, so the real fix (the missing initialiser)
// happens in the right place.
static int nValores(int op);
// THE LIMIT IS nValores's, and not the table's `n` (#129). The two language
// rows have n=2 in the const table and the real list (nLingua) — checking against 2
// zeroed every language chosen beyond "Da conta" on each opening of this screen,
// and the next save took the zero to disk: "English does not stay saved".
// Seen in the field logs from 1.4.1 to 1.4.3: "padrao fora da lista em 4
// (\"Idioma do áudio\"): 30 de 2 valores".
static void conferirPadroes(void) {
  int i;
  for (i = 0; i < AJ_N; i++) {
    const Opcao *o = &OPCOES[i];
    int n = nValores(i);
    if (o->tipo == OP_ESCOLHA && n > 0 && (valor[i] < 0 || valor[i] >= n)) {
      printf("[ajustes] padrao fora da lista em %d (\"%s\"): %d de %d valores"
             " — vetor `valor[]` desalinhado; usando o primeiro\n",
             i, o->rotulo, valor[i], n);
      valor[i] = 0;
    }
  }
  fflush(stdout);
}

// BACKGROUND: the art of the title the home had in focus, blurred, as on 1.6.
// One full-screen layer (the clear colour underneath is already the dark
// base), generated once per opening. Without art it stays the plain dark
// background, which is what this screen always had.
static char fundoGerado[512];
static int  fundoFalhas;
void ajustes_fundo_desfocado(void) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // 1.6 + OLED (Roro, 2026-12-09: "it isn't very visible when the background
  // shows a blurred version of the last poster"): true black, with only a
  // faint glow of the accent colour in the top-left corner so the screen is
  // not a flat void. One soft quad instead of a full-screen blurred layer.
  if (ajustes_fundo_oled()) {
    float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
    GfxRect luz = { -520.0f, -560.0f, 1700.0f, 1300.0f };
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.10f);
    (void)tela;
    return;
  }
  const char *arte = home_arte_hero();
  if (arte && arte[0] && strcmp(arte, fundoGerado) && fundoFalhas < 120) {
    GLuint tex = tex_obter_hero(arte);
    if (tex && gfx_borrao_disponivel(1)) {
      gfx_borrao_gerar(1, tex, tex_aspecto(arte));
      snprintf(fundoGerado, sizeof fundoGerado, "%s", arte);
      fundoFalhas = 0;
    } else fundoFalhas++;   // art still decoding; give up after ~2 s
  }
  if (fundoGerado[0]) gfx_borrao_desenhar(1, tela, 0.75f);
}

int ajustes_iniciar(void) {
  montarTela();
  conferirTela();
  // BEFORE checking: it is rotulosDeIdioma that fills nLingua.
  rotulosDeIdioma();
  conferirPadroes();
  // Outside the positional vector on purpose: that vector already has fewer
  // entries than the enum (the last ones stay at 0), and a 1 in the wrong place
  // would turn on something else. The file, read afterwards, overwrites it.
  valor[AJ_ENVIO_AUTO] = 1;
  // BUG (#82/#86, 1.3.9 and 1.3.10): there was a Samsung block here writing
  // AJ_DET_TRAILER_AUTO = AJ_HERO_TRAILER = 1 (off) as the "factory
  // default". But ajustes_iniciar() runs EVERY TIME the Ajustes screen
  // opens (app.c, TELA_AJUSTES), after ajustes_dir() has already read the
  // file — and nothing re-reads it. Whoever turned the trailer on, left and came back
  // found both off again, and the next save took the
  // off state to disk: it is rawldon's "the settings aren't retained". The
  // factory default is the positional valor[] (1 = off on both
  // rows), and whoever came from 1.3.9 with autoplay born on gets the
  // one-time reset in ajustes_dir() (mark trailer-1310.txt).
  scrollY = 0.0f; velY = 0.0f; sair = 0; sairArmado = 0;
  fundoFalhas = 0;
  // Reopens on the category it was on, with focus on the index (see focoIndice).
  if (secAtual < 0 || secAtual >= nSecoes) secAtual = 0;
  focoIndice = 1;
  focoBusca = 0; buscaAberta = 0; campoBusca = 0;
  focarSecao(secAtual);
  // "Experimentar a cor viva" (news card): opens on Aparencia with
  // focus ALREADY on the colour row, and not on the index — whoever pressed the button wants to
  // change the colour, not find where it lives.
  if (abrirNaCor) { abrirNaCor = 0; focarOpcao(AJ_TEMA); }
  filAberta = 0; filFoco = 0; filCampo = 0; filPegou = 0; filTopo = 0;
  emEdicao = 0; escolhaAberta = 0; favoritosAberto = 0;
  valor[AJ_FIL_LIMITE] = fil_limite();
  // Here too, and not only in ajustes_dir: without a settings file that path
  // returns early and the labels would be empty on the screen's first opening.
  rotulosDeIdioma();
  return 1;
}
void ajustes_encerrar(void) { }
int ajustes_quer_sair(void) { int v = sair; sair = 0; return v; }

// Value of the read-only rows. The disk space is NOT an invented number:
// it comes from the texture cache, which is exactly what "imagens" consumes on the
// device — a fixed number here would be a lie and would never change.
// TRAKT SYNC STATUS (traktvistos.c). Everything here goes to the screen, so
// every piece goes through i18n().
static const char *textoTrakt(int op) {
  static char tk[160];
  TvEstado e;
  if (traktauth_estado() != TRA_LIGADO && !trakt_ativo())
    return op == AJ_TK_SINC ? "" : i18n("Trakt não conectado");
  traktvistos_estado(&e);
  if (op == AJ_TK_SINC)
    return e.estado == TV_RODANDO ? i18n("sincronizando…") : "";
  if (op == AJ_TK_ULTIMA) {
    char quando[48] = "";
    if (e.quando) {
      long seg = (long)(time(NULL) - e.quando);
      if (seg < 60) snprintf(quando, sizeof quando, "%s", i18n("agora mesmo"));
      else if (seg < 3600) snprintf(quando, sizeof quando, i18n("há %d min"), (int)(seg / 60));
      else if (seg < 86400) snprintf(quando, sizeof quando, i18n("há %d h"), (int)(seg / 3600));
      else snprintf(quando, sizeof quando, i18n("há %d dias"), (int)(seg / 86400));
    }
    if (e.estado == TV_RODANDO) return i18n("sincronizando…");
    if (e.estado == TV_ERRO) {
      // Short: the value column fits about 28 characters.
      if (e.erroHttp == 401 || e.erroHttp == 403)
        return i18n("falhou: reconecte o Trakt");
      if (e.erroHttp == 0) return i18n("falhou: sem resposta");
      if (e.erroHttp < 0) return i18n("falhou: lista incompleta");
      snprintf(tk, sizeof tk, i18n("falhou: HTTP %d"), e.erroHttp);
      return tk;
    }
    if (!quando[0]) return i18n("aguardando");
    snprintf(tk, sizeof tk, "%s", quando);   // `quando` dies with this call
    return tk;
  }
  if (!e.quando && !e.filmes && !e.series && !e.lista) return "—";
  if (op == AJ_TK_FILMES) { snprintf(tk, sizeof tk, "%d", e.filmes); return tk; }
  if (op == AJ_TK_EPS)    { snprintf(tk, sizeof tk, "%d", e.episodios); return tk; }
  if (op == AJ_TK_SERIES) {
    snprintf(tk, sizeof tk, i18n("%d · %d em dia"), e.series, e.concluidas);
    return tk;
  }
  if (op == AJ_TK_LISTA) {
    snprintf(tk, sizeof tk, i18n("%d títulos"), e.lista);
    return tk;
  }
  return "";
}

static const char *textoLeitura(int op) {
  static char buf[64];
  if (op >= AJ_TK_ULTIMA && op <= AJ_TK_SINC)
    return textoTrakt(op);
  if (op == AJ_SEEKR_CHAVE) {
    if (seekrChaveInvalidaAte && SDL_GetTicks() < seekrChaveInvalidaAte)
      return "Chave inválida";
    if (!seekr_chave_configurada()) return "Configurar chave";
    if (seekr_chave_pessoal_configurada()) {
      switch (seekr_estado()) {
        case SEEKR_EST_OK:         return "Funcionando";
        case SEEKR_EST_RECUSADA:   return "Chave recusada pelo Seekr";
        case SEEKR_EST_LIMITE:     return "Limite diário atingido";
        case SEEKR_EST_SEM_PREVIA: return "Chave salva · último título sem miniaturas";
        case SEEKR_EST_REDE:       return "Seekr fora do ar";
        default:                   return "Chave salva";
      }
    }
    snprintf(buf, sizeof buf, i18n("Chave do app · %d/40 hoje"), seekr_usadas_hoje());
    return buf;
  }
  if (op == AJ_LEG_FAVORITOS) {
    int mask = ling_favoritos_mascara(), n = 0;
    if (mask < 0) return i18n("Todos");
    for (int i = 0; i < ling_favorito_n(); i++) if (mask & (1 << i)) n++;
    snprintf(buf, sizeof buf, i18n("%d idioma(s)"), n);
    return buf;
  }
  // MASKED, always. This screen gets photographed and pasted into issues — that is how
  // the Tracking panel report arrived. The portal comes out without the scheme and the MAC
  // with only the last two octets: enough for the person to recognise WHICH
  // registration is there, not enough for anyone to use their access.
  if (op == AJ_STALKER_PORTAL)
    return stalker_configurado() ? stalker_portal_curto() : i18n("Não configurado");
  if (op == AJ_STALKER_MAC)
    return stalker_configurado() ? stalker_mac_mascarado() : i18n("Não configurado");
  if (op == AJ_XTREAM_SERVIDOR)
    return strcmp(xtream_servidor_curto(), "-") ? xtream_servidor_curto() : i18n("Não configurado");
  if (op == AJ_XTREAM_USUARIO)
    return strcmp(xtream_usuario(), "-") ? xtream_usuario() : i18n("Não configurado");
  if (op == AJ_XTREAM_SENHA)
    return strcmp(xtream_senha_mascarada(), "-") ? xtream_senha_mascarada() : i18n("Não configurado");
  if (op == AJ_ENVIAR_LOG) {
    switch (avisos_envio_estado()) {
      case 1:  return i18n("enviando…");
      case 2:
        // The link alone (Roro, 09/12: the row showed just "sent"): "sent:
        // dpaste.com/..." was wider than the value column, and the cut by
        // word dropped the whole link. It is also big in the info column.
        if (avisos_envio_link()[0]) return avisos_envio_link();
        return i18n("enviado. Obrigado.");
      case 3:  return i18n("não foi possível enviar");
      default: return "";
    }
  }
  if (op == AJ_VERSAO_I) {
    // With a newer release on GitHub, the row says both.
    if (atualizacao_nova()[0]) {
      snprintf(buf, sizeof buf, i18n("%s · nova: %s"), AJ_VERSAO, atualizacao_nova());
      return buf;
    }
    return AJ_VERSAO;
  }
  if (op == AJ_PERFIL_ATIVO) {
    static char bufp[80];
    int i;
    for (i = 0; i < perfis_n(); i++)
      if (perfis_item(i)->indice == perfis_ativo()) return perfis_item(i)->nome;
    // Without a profile list, saying "Perfil 1" is more honest than leaving it empty: it is
    // literally what the app is using in p_profile_id.
    snprintf(bufp, sizeof bufp, i18n("Perfil %d"), perfis_ativo());
    return bufp;
  }
  // EVERY VALUE FROM HERE GOES TO THE SCREEN, SO EVERY VALUE GOES THROUGH i18n().
  //
  // These came back RAW and the scan did not see them: it looks at the literal handed
  // to a DRAWING function, and here the literal is returned by a `return` — whoever
  // draws receives a `const char *` and has no way of knowing where it came from. Twelve
  // literals went through this way, and the reporter of #23 read them on the TV in English:
  // "conectado" and "conectar" on the Trakt and Simkl rows.
  //
  // Rule for whoever edits this function: if the text appears in the Ajustes list,
  // it is interface. There is no value "too technical to translate" here.
  if (op == AJ_SYNC) {
    switch (sync_estado()) {
      case SYNC_RODANDO: return i18n("sincronizando…");
      case SYNC_FALHOU:  return i18n("falhou");
      case SYNC_PRONTO:  return sync_resumo();
      default:           return sessao_logada() ? i18n("aguardando") : i18n("sem conta");
    }
  }
  if (op == AJ_TRAKT) {
    switch (traktauth_estado()) {
      case TRA_LIGADO:     return i18n("conectado");
      case TRA_PEDINDO:    return i18n("preparando…");
      case TRA_AGUARDANDO: return i18n("aguardando");
      case TRA_ERRO:       return i18n("falhou");
      case TRA_INVALIDO:   return i18n("expirou — reconectar");
      default:             return i18n("conectar");
    }
  }
  if (op == AJ_SIMKL) {
    switch (simklauth_estado()) {
      case SMK_LIGADO:     return i18n("conectado");
      case SMK_PEDINDO:    return i18n("preparando…");
      case SMK_AGUARDANDO: return i18n("aguardando");
      case SMK_ERRO:       return i18n("falhou");
      default:             return i18n("conectar");
    }
  }
  if (op == AJ_ADDONS) {
    int i, lig = 0, n = addons_n();
    for (i = 0; i < n; i++) if (addons_ativo(i)) lig++;
    snprintf(buf, sizeof buf, i18n("%d de %d"), lig, n);
    return buf;
  }
  if (op == AJ_PLUGINS) {
    snprintf(buf, sizeof buf, i18n("%d de %d"), plugins_ativos(), plugins_n());
    return buf;
  }
  // Armed by the first OK, the row says what the second does. At rest it says
  // nothing: the chevron already means "OK does something here".
  if (op == AJ_SAIR) return sairArmado == op ? i18n("OK de novo para sair") : "";
  if (op == AJ_STALKER_LIMPAR || op == AJ_XTREAM_LIMPAR)
    return sairArmado == op ? i18n("OK de novo para remover") : "";
  if (op == AJ_MDB_CHAVE) {
    // The key arrives through the ACCOUNT (sync.c -> extras_definir_chave) or through the
    // file art/mdblist.txt. It shows only the state, never the characters — the
    // row is read-only precisely because there is no keyboard on this screen.
    return extras_mdblist_tem_chave() ? i18n("definida") : i18n("ausente");
  }
  if (op == AJ_HERO_CATALOGOS) {
    // "Todos" with an empty list is what the web writes (common_all), and is the state
    // of the owner's profile. A "0" there would read as "none", the opposite of what it is.
    if (heroCatalogos <= 0) return i18n("Todos");
    snprintf(buf, sizeof buf, "%d", heroCatalogos);
    return buf;
  }
  if (op == AJ_ESPACO) {
    // SHORT ENOUGH TO FIT IN THE COLUMN: "201.0 MB em 209 imagens" was
    // cut to "209..." on the TV, and the number that was left was the least useful. The
    // detail (budget, chart, what is on screen) goes in the right-hand
    // panel, which has room — see desenhaPainelImagens.
    int itens = 0; long bytes = 0;
    tex_estatisticas(&itens, NULL, &bytes, NULL, NULL);
    snprintf(buf, sizeof buf, i18n("%.1f MB · %d imagens"), bytes / 1048576.0, itens);
    return buf;
  }
  // ACTION WITH NO VALUE OF ITS OWN. This `return` was the image memory's, and every
  // action that had no branch above fell into it: "Ordenar e ativar fileiras"
  // showed "100.1 MB em 119..." in the value column (owner's photo, 16/09).
  // Not even "Abrir": the row's "›" chevron already says that OK leads somewhere, and
  // the word repeated on every action only pushed the label into the cut.
  if (OPCOES[op].tipo == OP_ACAO) return "";
  return "";
}

// An option can be INACTIVE because of another — the web hides the row
// (`model.layout.modernSidebar ? "" : renderToggleRow(...)`), but hiding on a
// D-pad changes the count of rows under the user's finger at every tap. Here
// it stays in place, dimmed and without arrows: the dependency stays visible instead of
// the row vanishing.
static int inativa(int op) {
  switch (op) {
    case AJ_RAIL:         return ajustes_rail_moderna();
    case AJ_RAIL_BLUR:    return !ajustes_rail_moderna();
    case AJ_HERO_CATALOGOS: return !ajustes_hero_ligado();
    case AJ_CW_OK: case AJ_CW_FONTE:
    case AJ_CW_ESTILO: case AJ_CW_THUMB: case AJ_CW_FURTHEST:
    case AJ_CW_NAO_EXIBIDOS: case AJ_CW_ORDEM:
      return !ajustes_cw_ligado();
    case AJ_CW_BLUR_PROX: return !ajustes_cw_ligado() || !ajustes_cw_thumb_episodio();
    case AJ_EXPANDIR_ATRASO: return !ajustes_expandir_poster();
    case AJ_TRAILER_CARTAZ: return !ajustes_expandir_poster();
    case AJ_PROT_TROCA: case AJ_PROT_INFO:
      return ajustes_protetor_fonte() == PROTETOR_SO_RELOGIO;
    // Without a new version on GitHub there is nothing to update: the row stays
    // visible and DIMMED, instead of vanishing — vanishing would change the row count
    // under the finger, which is the rule already written for the Layout screen.
    case AJ_ATUALIZAR:    return !atualizacao_nova()[0];
    case AJ_PROF_BORDA: case AJ_PROF_BRILHO: case AJ_PROF_COBERTURA:
    case AJ_PROF_POSTERS: case AJ_PROF_CW: case AJ_PROF_EPS:
    case AJ_PROF_ELENCO: case AJ_PROF_TRAILERS:
      return !ajustes_profundidade();
    // Integrations: each feature depends on its integration's master, like the
    // web rows' `disabled: !enabled`.
    case AJ_TMDB_IDIOMA: case AJ_TMDB_ARTE: case AJ_TMDB_FICHA:
    case AJ_TMDB_DATAS: case AJ_TMDB_ELENCO: case AJ_TMDB_PROD:
    case AJ_TMDB_REDES: case AJ_TMDB_EPS: case AJ_TMDB_TRAILERS:
    case AJ_TMDB_MAIS: case AJ_TMDB_COL: case AJ_TMDB_CW:
      return !ajustes_tmdb_ligado();
    case AJ_MDB_CHAVE:
      return !ajustes_mdblist_ligado();
    default: return 0;
  }
}

// An action is NOT read-only (it has the active-row highlight), but it is also NOT
// mutable (left/right do nothing on it). The two answers are different on
// purpose, and that is why there are two functions.
static int soLeitura(int op) { return OPCOES[op].tipo == OP_LEITURA; }
static int mutavel(int op)   { return OPCOES[op].tipo != OP_LEITURA &&
                                      OPCOES[op].tipo != OP_ACAO && !inativa(op); }

// --- NAVIGATION OVER TELA[] ---------------------------------------------------
// Item drawn now? An option in a closed group is not — neither drawn nor
// reached by up/down.
static int visivel(int i) {
  int g = grupoDoItem[i];
  return g < 0 || grupoAberto[secDoItem[i]] == g;
}
static int focavel(int i) {
  return (TELA[i].tipo == IT_GRP || TELA[i].tipo == IT_OPC) && visivel(i);
}
static void focar(int i) {
  if (i < 0 || i >= AJ_N_TELA) return;
  focoItem = i;
  focoOp = TELA[i].tipo == IT_OPC ? TELA[i].op : -1;
  secAtual = secDoItem[i];
  emEdicao = 0;
  sairArmado = 0;
}
// First focusable item of the category. A category with none does not exist (the
// startup check would catch it), but landing on the SEC itself is better than -1.
static int primeiroDaSecao(int s) {
  int i;
  for (i = secIni[s] + 1; i < secFim(s); i++) if (focavel(i)) return i;
  return secIni[s];
}
static void focarSecao(int s) {
  if (s < 0 || s >= nSecoes) return;
  focar(primeiroDaSecao(s));
}
static void abrirGrupo(int g) {
  int s = secDoItem[g];
  grupoAberto[s] = (grupoAberto[s] == g) ? -1 : g;
}
// Direct focus on an option, from outside the navigation (ajustes_abrir_na_cor): opens
// the group that contains it (if any) and puts focus on the LIST, on its row.
static void focarOpcao(int op) {
  int i;
  for (i = 0; i < AJ_N_TELA; i++) {
    if (TELA[i].tipo != IT_OPC || TELA[i].op != op) continue;
    if (grupoDoItem[i] >= 0) grupoAberto[secDoItem[i]] = grupoDoItem[i];
    focar(i);
    focoIndice = 0;
    return;
  }
}

// ONE SENTENCE PER OPTION, no exception.
//
// The report was "there is little information". It was not an impression: of the 58 rows,
// fifteen had a sentence of their own and the OTHER FORTY-THREE fell into a
// generic text ("Use as setas laterais para escolher") that does not say what the option
// does — that is, the help area took up a third of the screen to inform
// nothing on three of every four rows. The `default` still exists as a
// safety net for a new option, but no option today falls into it.
//
// The sentence answers "what is this". What CHANGES in practice goes in efeitoOpcao,
// separate on purpose: the two questions are different and together they become
// a paragraph nobody reads from the sofa.
static const char *ajudaOpcao(int op) {
  if (inativa(op)) {
    if (op == AJ_RAIL) return "Desative a barra lateral moderna para escolher entre recolhida e fixa.";
    if (op == AJ_RAIL_BLUR) return "Ative a barra lateral moderna para usar o desfoque.";
    if (op == AJ_HERO_CATALOGOS) return "Ative Mostrar destaque para exibir os catálogos no topo da Home.";
    if (op >= AJ_CW_OK && op <= AJ_CW_ORDEM)
      return op == AJ_CW_BLUR_PROX && ajustes_cw_ligado()
        ? "Ative Miniatura do episódio para desfocar a imagem do próximo episódio."
        : "Ative Continuar assistindo para ajustar os cards de retomada.";
    if (op == AJ_EXPANDIR_ATRASO) return "Ative Expandir pôster ao focar para ajustar o tempo de espera.";
    if (op == AJ_TRAILER_CARTAZ) return "Ative Expandir pôster ao focar para o trailer tocar no cartaz.";
    if (op == AJ_PROT_TROCA || op == AJ_PROT_INFO) return "Escolha imagens em O que mostrar para usar este ajuste.";
    if (op > AJ_TMDB_LIGADO && op <= AJ_TMDB_CW)
      return "Ative TMDB para ajustar o que ele enriquece.";
    if (op > AJ_MDB_LIGADO && op <= AJ_MDB_MAL)
      return "Ative MDBList para escolher as fontes de nota.";
    return "Ative Efeito de profundidade para personalizar este detalhe.";
  }
  switch (op) {
    // --- Reproducao
    case AJ_QUALIDADE: return "Define a preferência de resolução. A disponibilidade depende das fontes do addon.";
    case AJ_DV: case AJ_ATMOS: return "Preferência para fontes compatíveis. O formato disponível também depende do arquivo e da TV.";
    case AJ_LEG_LINGUA: return "Idioma procurado primeiro nas legendas de cada título, e ligado sozinho quando o vídeo começa. \"Da conta\" segue o que está no seu perfil.";
    case AJ_LEG_FAVORITOS: return "Escolha quais idiomas aparecem nas opções de legenda. Português (Brasil) e Português (Portugal) podem ser marcados separadamente. Vale só nesta TV.";
    case AJ_SEEKR_CHAVE: return "Miniaturas na barra ao avançar ou voltar no vídeo. Precisa da sua chave pessoal do Seekr (seekr.tv), digitada uma vez aqui; um teclado USB pode colar com Ctrl+V. Ela fica apenas neste aparelho e vale a partir do próximo título.";
    case AJ_AUD_LINGUA: return "Faixa de áudio escolhida quando o arquivo tem mais de uma. Se o idioma não existir no arquivo, o player usa a primeira.";
    case AJ_PAUSA_OVERLAY: return "Ao pausar, sobe uma ficha com a sinopse e os dados do que você está vendo.";
    case AJ_STALKER_PORTAL: return "Os canais do portal entram no Guia de TV, junto com os dos addons. Endereço sem http:// e sem barra no fim: meu-portal.exemplo.tv:8080";
    case AJ_STALKER_MAC: return "O MAC que o provedor cadastrou para você. É credencial: vale como senha, e só aparece nesta tela mascarado.";
    case AJ_STALKER_LIMPAR: return "Apaga o portal e o MAC deste perfil, e os canais dele somem do Guia. Sair da conta também apaga.";
    case AJ_XTREAM_SERVIDOR: return "Endereço e porta que o provedor mandou, sem http:// e sem barra no fim: meu-servidor.tv:8080. Os canais entram no Guia de TV com usuário e senha preenchidos.";
    case AJ_XTREAM_USUARIO: {
      // #88: the list row cuts at ~360 px; the full value lives here in the help
      // panel, where there is plenty of width to read/check it.
      static char buf[220];
      const char *u = xtream_usuario();
      if (strcmp(u, "-")) {
        snprintf(buf, sizeof buf, i18n("O usuário da sua assinatura Xtream.\n\nAgora: %s"), u);
        return buf;
      }
      return "O usuário da sua assinatura Xtream.";
    }
    case AJ_XTREAM_SENHA: return "A senha da assinatura. É credencial: vai dentro de cada URL de canal e nunca aparece nesta tela em claro.";
    case AJ_XTREAM_LIMPAR: return "Apaga servidor, usuário e senha deste perfil, e os canais somem do Guia. Sair da conta também apaga.";
    case AJ_FONTE_MANUAL: return "Ao mandar reproduzir, abre a lista de fontes em vez de escolher sozinho. Canal ao vivo não pergunta.";
    case AJ_FONTE_AUTO: return "Melhor fonte: prefere 4K, Dolby Vision e MP4 e confere uma fonte por vez. Primeira da lista: toca a primeira que o addon mandou e não confere nenhuma outra — para quem já filtra e ordena no AIOStreams.";
    case AJ_FONTE_REPOR: return "Quantas outras fontes o automático tenta quando a escolhida não abre. Cada tentativa pode adicionar um arquivo na sua conta de debrid.";

    // --- Home
    case AJ_LANDSCAPE: return "Usa a arte deitada (16:9) no lugar do cartaz em pé nas fileiras que têm as duas.";
    case AJ_HERO_CHEIO: return "O destaque do topo ocupa a tela inteira atrás das fileiras, em vez de ficar num bloco.";
    case AJ_HERO_FUNDO: return "De onde vem a arte de fundo do destaque, da página do título e dos cards deitados: catálogo/Cinemeta, IMDb/Metahub, TMDB, Trakt, Apple TV ou Anime (Kitsu/AniList). Automático usa a do catálogo. MDBList fornece notas, não imagens.";
    case AJ_HERO_ARTE_DIF: return "Desligado: card, destaque e página do título mostram a mesma imagem. Ligado: o card fica com a arte do catálogo e o destaque usa outra foto — TMDB vira outro fundo do TMDB; em Automático, ou se a escolhida repetir o card, usa Apple TV, outro fundo do TMDB ou anime.";
    case AJ_HERO_TRAILER: return "Com o foco parado no destaque do topo, o trailer do título toca sem som no lugar da arte. Mover o foco volta para a arte.";
    case AJ_FIL_LIMITE: return "Quantas fileiras a Home monta. Menos fileiras também significam menos catálogos pedidos pela rede, e não fileiras invisíveis.";
    case AJ_TRAKT_FILEIRAS: return "Sua lista, recomendados, coleção e listas pessoais do Trakt como fileiras da Home, sem addon. Abre a lista de fileiras em \"Fora da Home\": OK põe a fileira na Home.";
    case AJ_FIL_ORDEM: return "Abre a lista de fileiras para reordenar, ligar, desligar e escolher o card de cada uma. É lá que dá para ver de onde cada fileira vem.";
    case AJ_RAIL: return "A barra de navegação da esquerda fica sempre aberta, ou recolhida até você ir até ela.";
    case AJ_RAIL_MODERNA: return "Troca a barra lateral pela versão nova, com ícones maiores. Ela ignora a escolha entre recolhida e fixa.";
    case AJ_RAIL_BLUR: return "Desfoca a arte atrás da barra lateral moderna em vez de usar um fundo sólido.";
    case AJ_HERO: return "O bloco grande no topo da Home, com a arte e o nome de um título em destaque.";
    case AJ_HERO_CATALOGOS: return "Quantidade de catálogos incluídos no destaque. Esta linha é apenas informativa.";
    case AJ_PS_FUNDO: return "A tela \"Quem está assistindo?\" mostra arte do catálogo atrás dos perfis. Desligado volta à tela lisa de antes.";
    case AJ_DESCOBRIR: return "Onde fica a tela Descobrir: junto da Busca, como item próprio na barra lateral, ou em lugar nenhum.";
    case AJ_MARATONA: return "Ligado: quando um filme termina, o próximo título da sua fila começa sozinho. Desligado: abre a página dele. Vale só para este perfil, nesta TV.";
    case AJ_LIMPAR_FILA: return "Tira todos os títulos da fila deste perfil. Para pôr ou tirar um título, segure OK sobre ele.";
    case AJ_CLASSIF_MAX: return "Títulos com classificação acima deste limite não tocam neste perfil. Vale só para este perfil, nesta TV. Títulos sem classificação conhecida não são bloqueados.";
    case AJ_MENU_DESCOBRIR: return "Mostra Descobrir na barra superior, entre Busca e Biblioteca. Ao desligar, as sugestões continuam disponíveis na Busca.";
    case AJ_ROTULOS: return "Escreve o nome do título abaixo do cartaz. A maior parte da arte já traz o nome impresso.";
    case AJ_NOME_ADDON: return "Acrescenta o nome do addon ao título da fileira, para separar dois catálogos com o mesmo nome.";
    case AJ_SUFIXO_TIPO: return "Acrescenta \"Filme\" ou \"Série\" ao título da fileira, para separar as duas versões do mesmo catálogo.";
    case AJ_OCULTAR_NLANC: return "Esconde das fileiras o que ainda não estreou. Título sem fonte nenhuma ocupa lugar e não abre.";
    case AJ_NOTAS_HOME: return "Mostra a nota do IMDb no canto dos cartazes da Home.";
    case AJ_GRAD_CLASSICO: return "Volta ao degradê antigo sob o cartaz em foco, no lugar do realce atual.";

    // --- Continuar assistindo
    case AJ_CW_LIGADO: return "A fileira de retomada, com o que você deixou pela metade e o próximo episódio das séries que acompanha.";
    case AJ_CW_OK: return "O que o OK faz no card da retomada: toca de onde parou, ou abre a página do título. Segurar OK abre o menu nos dois casos.";
    case AJ_CW_FONTE: return "De onde vem a fileira de retomada. \"Ambas\" usa a conta Nuvio e completa com o Trakt e, se estiver vinculado, com o Simkl.";
    case AJ_CW_ESTILO: return "A forma do card da retomada: quadrado com a arte, deitado largo, ou o cartaz em pé.";
    case AJ_CW_THUMB: return "Usa a imagem do próprio episódio no card, em vez da arte da série.";
    case AJ_CW_BLUR_PROX: case AJ_DET_BLUR_NAO_VISTOS: return "Oculta detalhes da miniatura para evitar spoilers de episódios ainda não assistidos.";
    case AJ_CW_FURTHEST: return "Escolhe o próximo episódio a partir do mais avançado marcado como assistido.";
    case AJ_CW_NAO_EXIBIDOS: return "A retomada mostra o próximo episódio antes de ir ao ar.";
    case AJ_CW_ORDEM: return "Como a retomada se ordena: pelo mais recente, no estilo dos streamings, ou com os episódios futuros num bloco separado.";

    // --- Pagina de detalhe
    case AJ_DET_TRAILER:
#ifdef __EMSCRIPTEN__
      // Samsung: full screen is muted (trailerfonte_com_som) — the help says so, instead
      // of the button promising a sound that does not come.
      return "Mostra o botão de trailer na tela do título, quando existe um trailer conhecido. Nesta TV o trailer toca sem som.";
#else
      return "Mostra o botão de trailer na tela do título, quando existe um trailer conhecido.";
#endif
    case AJ_DET_META_EXT: return "Prefere a ficha do addon de metadados à do Cinemeta. Útil quando o seu addon tem sinopse e elenco melhores.";
    case AJ_DET_DATA_CHEIA: return "Escreve a data de estreia por extenso em vez de só o ano.";
    case AJ_DET_VEU: return "Quanto a vinheta escura cobre a arte na tela do título. Cem por cento é o padrão; zero mostra a arte limpa — o texto pode ficar difícil de ler sobre cenas claras.";
    case AJ_DET_TRAILER_AUTO: return "Alguns segundos depois de abrir um título, o trailer toca sem som no lugar da arte de fundo. Rolar a página ou sair dela volta para a arte.";
    case AJ_TRAILER_QUAL: return "Definição do vídeo do trailer. Máxima usa a maior que existir para o título; as outras são um teto, para conexões mais lentas.";
    case AJ_TRAILER_ASPECTO: return "Quanto o trailer é ampliado para encher a tela. Zoom cinema tira a tarja preta de um trailer de cinema; Original mostra o quadro inteiro, com tarja.";
    case AJ_TRAILER_FONTE:
      // What each TV plays (trailerfonte.c, exists): the help names the source that
      // is missing HERE, otherwise choosing IMDb on Samsung and getting no trailer looks like
      // a defect.
#ifdef __EMSCRIPTEN__
      return "De onde vem o trailer da tela do título e do destaque. Automático tenta a Apple TV, depois o IMDb e, sem os dois, o YouTube (só na tela do título); uma fonte escolhida é a única tentada. Nesta TV o trailer toca sempre sem som.";
#else
      return "De onde vem o trailer da tela do título e do destaque. Automático tenta a Apple TV e, sem ela, o IMDb; uma fonte escolhida é a única tentada. O YouTube não toca nesta TV.";
#endif

    // --- Posteres e cards
    case AJ_EXPANDIR: return "O cartaz em foco cresce e abre a arte deitada atrás dele depois de um instante parado.";
    case AJ_EXPANDIR_ATRASO: return "Quanto tempo o foco precisa ficar parado antes de o cartaz expandir.";
    case AJ_PROT_ATRASO: return "Depois de quanto tempo sem apertar nada o protetor de tela aparece. Nunca durante um vídeo. Qualquer tecla volta; OK abre o título da imagem.";
    case AJ_PROT_FONTE: return "Mistura começa pelo que você está vendo e pela sua lista, depois as fileiras da Home. Só o relógio deixa a tela preta com a hora mudando de lugar.";
    case AJ_PROT_TROCA: return "Quanto tempo cada imagem fica na tela. Ela se aproxima e desliza devagar enquanto isso.";
    case AJ_PROT_RELOGIO: return "Hora no formato 24 h e data por extenso, no canto da tela.";
    case AJ_PROT_INFO: return "O logo ou o nome do título, com o ano e o gênero, no canto da tela.";
    case AJ_PROT_VER: return "Mostra o protetor de tela agora, com os ajustes acima. Aperte qualquer tecla para voltar.";
    case AJ_HERO_ROTACAO: return "O destaque do topo da Home passa sozinho para o próximo título a cada poucos segundos. Desligado, ele só muda com as setas esquerda e direita.";
    case AJ_TENDENCIA: return "No cartão que se abre na Home, mostra se o título subiu ou caiu na fileira desde a sua última visita.";
    case AJ_NOTAS_GRAFICO: return "Qual nota por episódio alimenta a grade de notas e o Arco de qualidade da página do título. Sem nota do IMDb para um episódio, usa a do Trakt.";
    case AJ_DISPONIVEL: return "Ao parar num cartaz da Home, pergunta aos seus add-ons se já há fonte e mostra a melhor resolução (4K, 1080p...), ou Sem fontes. Uma consulta por cartaz, guardada por algumas horas.";
    case AJ_PROX_AUTO: return "No fim de um episódio, o próximo começa sozinho depois de uma contagem de 5 s. Desligado, o player fecha e volta para a página do título.";
    case AJ_TRAILER_CARTAZ: return "Depois que o cartaz expande, o trailer toca mudo dentro dele. O tempo até expandir é o ajuste acima. Usa mais memória e rede.";
    case AJ_NAV_RAPIDA: return "Andar de lado numa fileira não espera a animação terminar. Serve para controle que repete rápido.";
    case AJ_BORDA_FOCO: return "O anel colorido que marca o cartaz em foco na Home. Desligado, o foco fica só pelo tamanho do cartaz.";
    case AJ_PROF: return "Dá relevo aos cartazes: borda iluminada e um reflexo que acompanha o foco.";
    case AJ_PROF_BORDA: return "Quanto a borda do cartaz em foco acende.";
    case AJ_PROF_BRILHO: return "Quanto o reflexo passa por cima da arte do cartaz em foco.";
    case AJ_PROF_COBERTURA: return "Que parte da volta do cartaz a borda iluminada percorre.";
    case AJ_PROF_POSTERS: case AJ_PROF_CW: case AJ_PROF_EPS:
    case AJ_PROF_ELENCO: case AJ_PROF_TRAILERS:
      return "Onde o relevo é aplicado. Desligar em alguns lugares alivia o desenho sem perder o efeito onde ele importa.";
    case AJ_LARGURA_DP: return "Ajusta a largura dos pôsteres nas fileiras que usam o tamanho personalizável.";
    case AJ_RAIO_DP: return "Controla o arredondamento dos cantos dos pôsteres.";
    case AJ_QUALIDADE_IMG: return "Quanto de pixel a arte carrega. Alta pede a versão grande de cada imagem e gasta mais memória; Baixa pede a menor, carrega antes e cabe em TV com pouca RAM.";

    // --- Interface e conta
    case AJ_IDIOMA: return "Idioma de toda a interface. Não muda o idioma das legendas nem do áudio.";
    case AJ_FONTE_APP: return "Escolha a letra dos menus, títulos e demais textos da interface.";
    case AJ_ESTILO16: return "O visual da versão 1.6: pôsteres em pé, uma só fonte, foco com brilho e fundo preto. Clássico volta ao visual anterior. Cada item abaixo pode ser ajustado depois.";
    case AJ_FONTE_TITULOS: return "Títulos e cartões na mesma fonte da interface, ou na fonte condensada do visual clássico.";
    case AJ_FOCO_BRILHO: return "Um brilho suave na cor de destaque em volta do cartão em foco.";
    case AJ_FOCO_ESCURECE: return "Os cartões fora do foco ficam um pouco mais escuros, para o foco se destacar de longe.";
    case AJ_BARRA_DIREITA: return "Tira o avatar do perfil da barra superior. Para trocar de perfil, use Conta > Gerenciar perfis. Desligado, o avatar volta ao canto esquerdo.";
    case AJ_LEG_SOBE: return "Ligado, as legendas sobem para cima da barra e dos botões enquanto os controles do player estão na tela, e descem de novo quando eles somem.";
    case AJ_CTRL_HDR: return "Em vídeo HDR ou Dolby Vision os controles brancos do player brilham muito numa TV OLED. Ligado, eles ficam um pouco mais escuros só nesses vídeos.";
    case AJ_LEG_HDR: return "Em vídeo HDR ou Dolby Vision o branco da legenda brilha muito numa TV OLED. Ligado, as legendas de texto ficam um pouco mais escuras só nesses vídeos.";
    case AJ_PAGINA_ABAS: return "Abaixo dos episódios, uma barra de abas: Elenco, Avaliações, Recomendações e Detalhes (trailers, comentários, estúdios e frases). Em vez de uma página longa, só aparece a aba escolhida.";
    case AJ_EP_FINOS: return "Episódios com a imagem limpa e o nome, a duração e a nota embaixo. A sinopse aparece no cartão em foco. Desligado, volta o cartão com o texto sobre a imagem.";
    case AJ_FUNDO_OLED: return "Preto de verdade atrás do conteúdo e nos Ajustes. Fica melhor em TVs OLED.";
    case AJ_TEMA: return "Na Dinâmica imersiva, o destaque, os botões e a luz ambiente acompanham a arte do título em cena. O logo fornece a cor de destaque quando tiver uma cor utilizável.";
    case AJ_COR_LOGO: return "Com um tema dinâmico, a cor sai do logo do título em vez da arte de fundo. Logo branco ou preto usa a arte.";
    case AJ_ANIM: return "Use Reduzidas para movimentos mais discretos ao navegar pela interface.";
    case AJ_RESOLUCAO: return "Desenha a interface em 4K nas TVs que permitem. Muitas ignoram o pedido e continuam em 1080p — o log diz qual é o caso. Vale reiniciar o app depois de mudar. O vídeo já é 4K nos dois casos.";
    case AJ_PERFIL_ATIVO: return "Edite os perfis da conta, crie outro ou configure o PIN.";
    case AJ_SYNC: return "Estado da última troca de dados com a sua conta: addons, progresso, coleções e preferências.";
    case AJ_ADDONS: return "Escaneie o QR para instalar, remover ou reorganizar addons no celular. Atualize a TV depois.";
    case AJ_PLUGINS: return "Repositórios JavaScript da conta. Suas fontes aparecem junto às dos addons na reprodução.";
    case AJ_TRAKT: return "Conecta a sua conta do Trakt para marcar o que assistiu e usar a sua lista.";
    case AJ_TK_ULTIMA: return "Quando o app leu pela última vez o que você assistiu no Trakt. Ele confere sozinho a cada 5 minutos e só baixa as listas quando algo mudou.";
    case AJ_TK_FILMES: return "Filmes que o seu Trakt tem como vistos. É isso que põe a marca de visto nos pôsteres de filmes.";
    case AJ_TK_SERIES: return "Séries com algum episódio visto no Trakt. Em dia = todos os episódios já exibidos vistos; essas ganham a marca de visto no pôster.";
    case AJ_TK_EPS: return "Episódios vistos no Trakt, marcados na lista de episódios de cada série.";
    case AJ_TK_LISTA: return "Quantos títulos há na sua watchlist do Trakt.";
    case AJ_TK_SINC: return "Baixa de novo tudo o que você assistiu e a watchlist do Trakt, agora, sem esperar a próxima conferência.";
    case AJ_SIMKL: return "Conecta a sua conta do Simkl, uma alternativa ao Trakt para acompanhar séries.";
    case AJ_SAIR: return "Sai da conta nesta TV e apaga daqui a sessão, os addons e o progresso guardados.";
    case AJ_ESPACO: return "Uso atual de memória pelo cache de imagens, não espaço ocupado no armazenamento da TV.";
    case AJ_TEX_MB: return "Quanta memória o cache de imagens pode usar. Automático escolhe pela RAM da TV. Um valor acima do que esta TV suporta é reduzido ao máximo dela — o painel ao lado mostra o teto em vigor.";
    case AJ_VERSAO_I: return "Versão do aplicativo. Esta informação não pode ser alterada.";
    case AJ_ATUALIZAR: return "Abre o cartão da versão nova, com o que mudou e o botão de instalar. Fica apagado quando não há versão nova.";
    case AJ_ENVIAR_LOG: return "Envia o log desta sessão e o da anterior (sem senhas, chaves nem e-mails) para uma página temporária no dpaste.com, apagada em 1 dia, e mostra o link aqui. Mande o link para quem está ajudando.";
    case AJ_ENVIO_AUTO: return "Ligado, o app manda o log sozinho: o da sessão anterior ao abrir e o desta a cada minuto. Sem senhas nem chaves; serve para achar o que trava a Samsung. Desligue quando quiser.";
    case AJ_DIAGNOSTICO: return "Testa manifestos, fontes e artes dos addons, mede os tempos e aplica um perfil seguro de Qualidade ou Desempenho. O teste não marca títulos como assistidos.";
    case AJ_VELOCIDADE: return "Mede a velocidade dos seus addons e das fontes nesta TV e diz até quantos GB por filme e por episódio tocam sem travar. Não muda nenhum ajuste.";

    // --- Integracoes
    case AJ_TMDB_LIGADO: return "O TMDB enriquece títulos com sinopse, elenco com foto, ficha técnica e trailers. Desligar corta tudo isso de uma vez.";
    case AJ_TMDB_IDIOMA: return "Idioma dos textos que o TMDB traz (sinopse, títulos). \"Da interface\" segue o idioma do app.";
    case AJ_TMDB_ARTE: return "Prefere pôster e fundo traduzidos pelo TMDB quando o título tem arte no seu idioma.";
    case AJ_TMDB_BASICO: return "Usa título e sinopse do TMDB no lugar dos que vieram no catálogo do addon.";
    case AJ_TMDB_FICHA: return "Preenche a ficha técnica da página do título (status, duração, países).";
    case AJ_TMDB_DATAS: return "Datas de estreia e classificação etária do seu país, pelo TMDB.";
    case AJ_TMDB_ELENCO: return "Fotos do elenco e nomes dos papéis, vindos do TMDB.";
    case AJ_TMDB_PROD: return "Lista as produtoras na página do título; tocar num logo abre os títulos dela.";
    case AJ_TMDB_REDES: return "Lista as redes (HBO, Netflix…) na página da série; tocar num logo abre os títulos dela.";
    case AJ_TMDB_EPS: return "Busca dados de episódios no TMDB para complementar os que vêm do addon.";
    case AJ_TMDB_TRAILERS: return "A fileira de trailers da página do título. Desligue para esconder os cards.";
    case AJ_TMDB_MAIS: return "A aba \"Mais como este\" passa a usar as recomendações do TMDB.";
    case AJ_TMDB_COL: return "A aba de coleção/saga (as outras partes da franquia) na página do filme.";
    case AJ_TMDB_CW: return "Usa o TMDB para preencher os cartazes da fileira de retomada.";
    case AJ_MDB_LIGADO: return "O MDBList junta notas de várias fontes na página do título. Desligar esconde a fileira inteira.";
    case AJ_MDB_CHAVE: return "A chave vem da sua conta Nuvio ou do arquivo do pacote. Não dá para digitar nesta TV.";
    case AJ_MDB_TRAKT: case AJ_MDB_IMDB: case AJ_MDB_TMDB:
    case AJ_MDB_LETTER: case AJ_MDB_TOMATES: case AJ_MDB_AUDIENCIA:
    case AJ_MDB_META: case AJ_MDB_MAL:
      return "Mostra ou esconde as notas desta fonte em todo o app: Home, página do título, episódios e tela de pausa.";
    default: return "Use as setas laterais para escolher. A preferência é aplicada ao alterar o valor.";
  }
}

// WHAT CHANGES IN PRACTICE when this option changes. NULL when there is nothing
// honest to say — inventing a consequence for every row would fill the screen
// with text and teach the person not to read any of it.
//
// Only the consequences the person does NOT guess by looking at the row come in: network
// cost, scope (this TV x the account), and dependency between options.
static const char *efeitoOpcao(int op) {
  if (inativa(op)) return NULL;
  switch (op) {
    case AJ_FIL_LIMITE:
      return "Vale só nesta TV. Cada fileira a mais é um pedido a mais pela rede quando a Home monta.";
    case AJ_FIL_ORDEM:
      return "Vale só nesta TV: não altera a Home dos seus outros aparelhos.";
    case AJ_CW_OK:
      return "Vale só nesta TV: não altera a Home dos seus outros aparelhos.";
    case AJ_CW_FONTE:
      // WITHOUT A LINK, "Simkl" is an empty row. Saying so here, on the row
      // where the choice is made, is what stops Home from just losing the row
      // with no explanation. Same sentence as simkl.h, which the other screens use.
      if (valor[op] == AJ_CWF_SIMKL && !simklauth_token()[0])
        return "Vincule o Simkl em Ajustes: sem o vínculo, a fileira fica vazia.";
      // Same for Trakt. The official Nuvio apps keep the Trakt link on the
      // device (it is not in the account's provider credentials) and, with
      // Trakt linked, stop sending progress to the Nuvio account. So on a fresh
      // install both sources are empty until Trakt is linked HERE.
      if (valor[op] == AJ_CWF_TRAKT && !trakt_ativo())
        return "Vincule o Trakt em Ajustes > Conta: sem o vínculo, a fileira fica vazia.";
      if (valor[op] == AJ_CWF_AMBAS && !trakt_ativo())
        return "O Trakt não está vinculado nesta TV. Se você usa o Trakt nos outros aparelhos, vincule-o em Ajustes > Conta para ver o que está assistindo.";
      return "Vale só nesta TV. Ao mudar, a fileira é remontada na hora.";
    case AJ_IDIOMA:
      return "Ao mudar, as fileiras são remontadas para os títulos saírem no idioma novo.";
    case AJ_LEG_LINGUA:
      return "Se um título já estiver aberto, a busca de legendas é refeita um instante depois.";
    case AJ_PROF:
      return "É o ajuste mais caro desta tela para a TV desenhar. Desligue se a rolagem engasgar.";
    case AJ_STALKER_LIMPAR: case AJ_XTREAM_LIMPAR:
      return "Pede o OK duas vezes. Para voltar a usar é preciso digitar tudo de novo.";
    case AJ_SAIR:
      return "Pede o OK duas vezes. Para voltar é preciso entrar de novo pelo QR.";
    case AJ_SALVOS_DEST:
      if (valor[op] == AJ_SALVOS_SIMKL && !simklauth_token()[0])
        return "Vincule o Simkl em Ajustes: sem o vínculo, o + guarda só na lista desta TV.";
      return "A lista desta TV recebe o título em todos os casos. Isto decide se ele também vai para o Trakt ou para o Simkl.";
    case AJ_ADDONS: case AJ_PLUGINS: case AJ_TRAKT: case AJ_SIMKL:
      return "OK abre. As setas laterais não fazem nada nesta linha.";
    default: return NULL;
  }
}

// Vertical offset from the top of the list to the `op` row, counting the
// headers of the sections AND of the subsections that came before. It has to match
// exactly the drawing loop in ajustes_desenhar: two calculations of the same
// layout are two chances to disagree, and when they disagree the scroll stops on the
// wrong row.
// ONE CATEGORY PER PAGE (owner, 20/09/2026: "separate by categories instead of
// showing everything at once"). The list draws only the category of the focused
// option, so an option's y is measured from the top of its OWN category — and
// switching category zeroes the scroll (ajustes_atualizar).
// HEIGHT OF EACH ITEM IN THE LIST, and the position of each measured from the top of the
// category. It has to match exactly the drawing loop in
// ajustes_desenhar: two calculations of the same layout are two chances to disagree,
// and when they disagree the scroll stops on the wrong row. ONE CATEGORY PER PAGE
// (owner, 20/09/2026), so switching category zeroes the scroll.
static float alturaItem(int i) {
  if (!visivel(i)) return 0.0f;
  switch (TELA[i].tipo) {
    case IT_SEC: return AJ_SEC_CABEC;
    case IT_ROT: return AJ_SUB_CABEC;
    case IT_GRP: return AJ_GRUPO_H + AJ_LINHA_GAP;
    default:     return TELA[i].op == AJ_TEMA ? AJ_TEMA_H + AJ_LINHA_GAP
                                             : AJ_LINHA_H + AJ_LINHA_GAP;
  }
}
static float yDoItem(int item) {
  int s = secDoItem[item], i;
  float y = 0.0f;
  for (i = secIni[s]; i < item && i < secFim(s); i++) y += alturaItem(i);
  return y;
}
static float alturaFoco(int i) {
  return TELA[i].tipo == IT_GRP ? AJ_GRUPO_H
       : TELA[i].op == AJ_TEMA ? AJ_TEMA_H : AJ_LINHA_H;
}

// Key inside the rows sheet.
//
// THE GESTURE. "OK to pick up, up/down to move, OK to drop" is the standard for
// reordering on TV and is what the sheet uses — but only in the FIRST column, the name one.
// If OK picked up in any column, no key would be left to turn on,
// turn off and swap the card: the remote's coloured keys do not reach both targets
// (on webOS only blue has a known scancode, and on Tizen red is already the
// shell's diagnostics panel), and left/right are the navigation between
// columns. So: left/right choose THE COLUMN, OK acts ON THE COLUMN, and the
// name column is the move handle. The sheet writes this on the screen.
// REACTING TO A CHANGE IN THE SHEET. Changing the order/on-off only saved
// the preference — the home kept the old arrangement and the "Fora do limite" label
// stayed stuck, because naHome is only re-marked when the home remounts. Two
// reactions, from cheap to expensive:
//
// 1. desc_remontar_fileiras(): no network, reapplies order/limit over what was already
//    downloaded. It solves at once everything that already has data on the device.
// 2. desc_repetir(): a row promoted into the limit that was never
//    fetched (seen in the declaration, never naHome) has no saved
//    item — there is nothing for the remount to draw. Only a network cycle brings it. It sweeps only
//    the first `limite` positions: outside it, it would stay cut anyway,
//    and the cycle would be paid for with no effect.
static void fileirasReagir(void) {
  int i, teto = fil_limite(), n = fil_n();
  desc_remontar_fileiras();
  for (i = 0; i < n && i < teto; i++)
    if (!fil_linha_oculta(i) && fil_linha_vista(i) && !fil_linha_na_home(i)) {
      printf("[ajustes] %d dentro do limite sem dados: ciclo de rede\n", i);
      fflush(stdout);
      desc_repetir();
      return;
    }
}

// TWO TABS: "Na Home" and "Fora da Home". The owner's drawing.
//
// The previous single list mixed everything — 192 rows with enabled ones in the middle,
// disabled ones, an addon that vanished, search catalogues — and the person could not find the
// 16 that matter (report from @rawldon: "the active ones should be grouped at
// the top"). Now:
//
//   NA HOME      the enabled ones, in the order the home builds them. Up to `limite` of them
//                are on the home; those past the limit are IN THE QUEUE, below
//                a separator, and come in on their own when someone leaves. Here you
//                reorder, remove and choose card and size.
//
//   FORA DA HOME everything that is off, grouped by addon and in alphabetical
//                order, with a jump by letter when holding up/down. OK
//                adds: it goes on the home if it fits, otherwise it goes into the queue — and the
//                screen SAYS "Home cheia".
//
// The queue is not a new structure: it is the usual order read another way (see
// fil_estado in fileiras.h). Everything stays in the same file, now per profile.
static int filAba;                    // 0 = Na Home, 1 = Fora da Home
static int filNaBarra;                // focus on the tab bar
// FIL_MAX + 1: the "Na Home" tab writes the HIGHLIGHT before the rows, and with the
// table full (320) the list would have 321 entries. One more here costs 4 bytes and
// removes an overflow that would only show up on the TV of someone with too many addons.
static int filLista[FIL_MAX + 1];     // fil_* indices of the current tab, in screen order
static int filListaN;
static int filSep;                    // position in the list where the queue starts (-1 = none)
static char   filAviso[120];          // "Home cheia..." por alguns segundos
static Uint32 filAvisoAte;
// Jump by letter: up/down HELD. The firmware repeats the KEYDOWN; three
// consecutive repeats within FIL_RAJADA_MS become a jump to the next letter.
static Uint32 filUltTecla; static int filRajada; static SDL_Keycode filRajadaTecla;
#define FIL_RAJADA_MS   260
#define FIL_RAJADA_MIN    3

static void filAvisar(const char *txt) {
  snprintf(filAviso, sizeof filAviso, "%s", txt);
  filAvisoAte = SDL_GetTicks() + 2600;
}

// Order of the "Fora" tab: origin (app, collection, catalogue), then addon, then
// title — all three case-insensitive. Stable: a tie stays in list order.
static int filForaAgrupada = 1;   // aba "Fora": por addon (1) ou alfabetica unica (0)
static int filCmpFora(const void *pa, const void *pb) {
  int a = *(const int *)pa, b = *(const int *)pb, c;
  if (filForaAgrupada) {
    // Addon first; a collection group goes into its addon when it has one
    // (col_grupo_addon), otherwise it stays in the "Colecao" block with those without an addon.
    c = strcasecmp(fil_linha_addon(a), fil_linha_addon(b));
    if (c) return c;
    c = fil_linha_origem(a) - fil_linha_origem(b);
    if (c) return c;
  }
  c = strcasecmp(fil_titulo(a), fil_titulo(b));
  if (c) return c;
  return a - b;
}

// THE HIGHLIGHT IS A ROW OF THE LIST, with its own index.
//
// It is not a row (it has no catalogue, does not enter the queue, does not move), but
// the person looks for it where they look for the rows — that was the request: "in reorder
// there has to be the hero so I can replace it and put whatever I want there". Coming in as a
// SENTINEL inside filLista, instead of shifting everyone else's positions,
// keeps navigation, scrolling, the letter jump and dragging exactly
// as they were: all of that already goes through filIdx, and every path that acts on a
// row already had the `if (idx < 0) return` that the footer button required.
#define AJ_FIL_DESTAQUE (-2)

static void filMontarLista(void) {
  int i, n = fil_n();
  filListaN = 0; filSep = -1;
  if (filAba == 0) {
    filLista[filListaN++] = AJ_FIL_DESTAQUE;
    for (i = 0; i < n; i++) {
      int e = fil_estado(i);
      if (e == FIL_FORA) continue;
      if (e == FIL_NA_FILA && filSep < 0) filSep = filListaN;
      filLista[filListaN++] = i;
    }
  } else {
    for (i = 0; i < n; i++) if (fil_estado(i) == FIL_FORA) filLista[filListaN++] = i;
    qsort(filLista, (size_t)filListaN, sizeof *filLista, filCmpFora);
  }
  { int max = filListaN + (filAba == 1 ? 1 : 0);
    if (filFoco > max) filFoco = max; }
  if (filFoco < 0) filFoco = 0;
}

// Screen row -> index in fil_*. -1 on the button (tab 0, position filListaN).
static int filIdx(int pos) {
  return (pos >= 0 && pos < filListaN) ? filLista[pos] : -1;
}

// First "sorting" letter of the title, in upper case; digit and symbol become '#'.
static char filLetra(int i) {
  const char *t = fil_titulo(i);
  unsigned char c = (unsigned char)(t && t[0] ? t[0] : '#');
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 'A' && c <= 'Z') return (char)c;
  return '#';
}

// Label of the highlight's source, for the value column.
static const char *heroFonteRotulo(void) {
  const char *f = fil_hero_fonte();
  int i, n;
  if (!f[0]) return i18n("Automático");
  if (f[0] == '*' && !f[1]) return i18n("Aleatório do catálogo");
  n = fil_n();
  for (i = 0; i < n; i++)
    if (!strcmp(fil_chave(i), f)) return fil_titulo(i);
  // The row left (addon removed). The choice is NOT erased here — see
  // fileiras.h —, so the label has to say what is happening instead of
  // showing "Automático" and pretending nobody chose anything.
  return i18n("Fileira indisponível");
}

// Walks the possible sources: automatic, random draw, and each row that is on the
// home, in the order it appears. Rows OFF the home do not come in: the
// highlight would show titles from a row the person turned off.
static void heroFonteCiclar(int dir) {
  char ops[FIL_MAX + 2][FIL_CHAVE];
  int n = 0, i, atual = 0, total = fil_n();
  snprintf(ops[n++], FIL_CHAVE, "%s", "");
  snprintf(ops[n++], FIL_CHAVE, "%s", "*");
  for (i = 0; i < total && n < (int)(sizeof ops / sizeof *ops); i++)
    if (fil_estado(i) == FIL_NA_HOME)
      snprintf(ops[n++], FIL_CHAVE, "%s", fil_chave(i));
  { const char *f = fil_hero_fonte();
    for (i = 0; i < n; i++) if (!strcmp(ops[i], f)) { atual = i; break; } }
  atual += dir;
  if (atual < 0) atual = n - 1;
  if (atual >= n) atual = 0;
  fil_definir_hero_fonte(ops[atual]);
}

static void eventoFileiras(SDL_Keycode k) {
  int n;
  filMontarLista();
  n = filListaN;
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) {
    if (filPegou) {
      // Back with the item in hand UNDOES the move. Dropping and cancelling must be
      // different keys: without cancelling, a wrong move on a TV
      // remote can only be fixed by counting the steps back.
      //
      // The `passos` is not paranoia: if the list shrinks while the item is in
      // hand (logout, or an addon that vanished), fil_mover returns the SAME index
      // and a `while` with no ceiling gets stuck — it freezes the app with the remote in the
      // person's hand. With the ceiling, the worst case is the item staying where it is.
      int passos = FIL_MAX + 1;
      int idx = filIdx(filFoco);
      while (idx >= 0 && idx != filPegouDe && passos-- > 0) {
        int antes = idx;
        idx = (filPegou == 2) ? fil_mover_grupo(idx, filPegouDe > idx ? 1 : -1)
                              : fil_mover(idx, filPegouDe > idx ? 1 : -1);
        if (idx == antes) break;
      }
      filPegou = 0;
      filMontarLista();
      { int p; for (p = 0; p < filListaN; p++) if (filLista[p] == idx) filFoco = p; }
    } else {
      filAberta = 0;
    }
    return;
  }

  // TAB BAR: ← → switch the tab, ↓ returns to the list.
  if (filNaBarra) {
    if (k == SDLK_LEFT || k == SDLK_RIGHT) {
      filAba = !filAba; filFoco = 0; filTopo = 0; filCampo = 0; filPegou = 0;
      filMontarLista();
    } else if (k == SDLK_DOWN || k == SDLK_RETURN || k == SDLK_KP_ENTER) {
      filNaBarra = 0;
    }
    return;
  }

  if (k == SDLK_DOWN || k == SDLK_UP) {
    int dir = (k == SDLK_DOWN) ? 1 : -1;
    Uint32 agora = SDL_GetTicks();
    // Burst: the same key repeated with no gap.
    if (k == filRajadaTecla && agora - filUltTecla < FIL_RAJADA_MS) filRajada++;
    else filRajada = 0;
    filRajadaTecla = k; filUltTecla = agora;

    if (filPegou == 2) { int idx = fil_mover_grupo(filIdx(filFoco), dir); filMontarLista();
                         { int p; for (p = 0; p < filListaN; p++) if (filLista[p] == idx) filFoco = p; } return; }
    if (filPegou)      { int idx = fil_mover(filIdx(filFoco), dir); filMontarLista();
                         { int p; for (p = 0; p < filListaN; p++) if (filLista[p] == idx) filFoco = p; } return; }
    if (k == SDLK_UP && filFoco == 0) { filNaBarra = 1; return; }
    // JUMP BY LETTER on the "Fora" tab: when held, it jumps to the next letter
    // instead of walking row by row — with 200 rows it is the only way to get
    // to the end without holding the finger down for a minute.
    if (filAba == 1 && filRajada >= FIL_RAJADA_MIN && n > 0 && filFoco < n) {
      int p = filFoco, letra = filLetra(filIdx(filFoco));
      while (p + dir >= 0 && p + dir < n && filLetra(filIdx(p + dir)) == letra) p += dir;
      if (p + dir >= 0 && p + dir < n) p += dir;
      // With no next letter the jump does not move — and then the normal step applies, otherwise the
      // held key never reached the "Atualizar tudo" button at the end of the list.
      if (p != filFoco) { filFoco = p; return; }
    }
    // Botoes no fim: aba 0 tem "Atualizar tudo" em n; aba 1 tem "Agrupar por
    // addon" em n e "Atualizar tudo" em n+1.
    { int max = (filAba == 0) ? n : n + 1;
      if (filFoco + dir >= 0 && filFoco + dir <= max) filFoco += dir; }
    return;
  }
  filRajada = 0;

  if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    if (filPegou) {
      // With the item in hand, left/right switches between moving the ROW and
      // moving the addon's whole BLOCK. The sheet's text says which mode it is.
      filPegou = (filPegou == 1) ? 2 : 1;
      return;
    }
    if (filIdx(filFoco) == AJ_FIL_DESTAQUE) {
      // The highlight row has no columns: it has a value, and the arrows
      // change it — the same grammar as the choice rows of the main list.
      heroFonteCiclar(k == SDLK_RIGHT ? 1 : -1);
      return;
    }
    if (filAba == 1 || filFoco >= n) return;   // just one column; the buttons have no columns
    filCampo += (k == SDLK_RIGHT) ? 1 : -1;
    if (filCampo < 0) filCampo = 0;
    if (filCampo > AJ_FIL_CAMPOS - 1) filCampo = AJ_FIL_CAMPOS - 1;
    return;
  }

  if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    int idx = filIdx(filFoco);
    // UPDATE EVERYTHING: an account sync (addons, collections, settings) and a full
    // discovery pass. It is the button for "I installed/removed an addon on my
    // phone and want to see it here now", without leaving the account or waiting for the cycle.
    // The pruning of ghosts runs inside the pass.
    if ((filAba == 0 && filFoco == n) || (filAba == 1 && filFoco == n + 1)) {
      sync_iniciar();
      desc_repetir();
      filAvisar(i18n("Atualizando: addons, coleções e fileiras — a Home se refaz uma vez, no fim"));
      return;
    }
    if (filIdx(filFoco) == AJ_FIL_DESTAQUE) { heroFonteCiclar(1); return; }
    if (n < 1) return;
    if (filAba == 1 && filFoco == n) {
      // GROUP BY ADDON is a toggle of this tab: grouped (default) or
      // a single alphabetical list. On the "Na Home" tab it does not exist — there the order is
      // the home's, and the person is the one who arranges it.
      filForaAgrupada = !filForaAgrupada;
      filFoco = 0; filTopo = 0;
      filMontarLista();
      return;
    }
    if (filAba == 1) {
      // ADD. Fits: it goes on the home. Does not fit: it goes into the queue, and the screen says so.
      int est = -1;
      if (idx < 0) return;
      fil_adicionar(idx, &est);
      if (est == FIL_NA_FILA) {
        char b[120];
        snprintf(b, sizeof b, i18n("Home cheia (%d de %d) · entrou na fila e sobe quando abrir vaga"),
                 fil_limite(), fil_limite());
        filAvisar(b);
      } else filAvisar(i18n("Adicionada à Home"));
      fileirasReagir();
      filMontarLista();
      if (filFoco >= filListaN) filFoco = filListaN - 1;
      if (filFoco < 0) filFoco = 0;
      return;
    }
    if (idx < 0) return;
    switch (filCampo) {
      case 0: if (!filPegou) { filPegou = 1; filPegouDe = idx; }
              else { filPegou = 0;
                     // Dropped in a different place: the home does not know yet.
                     if (idx != filPegouDe) fileirasReagir(); }
              break;
      case 1: // REMOVE: goes to "Fora da Home"; whoever was in the queue moves up.
              fil_remover(idx);
              filAvisar(i18n("Removida da Home"));
              fileirasReagir(); filMontarLista();
              if (filFoco >= filListaN) filFoco = filListaN > 0 ? filListaN - 1 : 0;
              break;
      case 2: if (fil_aceita_tipo(idx)) { fil_ciclar_tipo(idx); fileirasReagir(); } break;
      default: fil_ciclar_tam(idx); break;
    }
  }
}

// ONE STEP IN THE VALUE OF OPTION `op` (dir = +1 or -1), with everything the change
// has to trigger, and the saving. One place for the edit-mode arrows and
// for the switch's OK: two paths to the same value were two lists
// of side effects to keep equal.
static void aplicarEscolha(int op, int novo) {
  int anterior = valor[op];
  if (novo == anterior || novo < 0 || novo >= nValores(op)) return;
  valor[op] = novo;
  // The language choice only applies when it reaches linguas.c.
  if (op == AJ_LEG_LINGUA || op == AJ_AUD_LINGUA) aplicarIdioma(op);
  if (op == AJ_IDIOMA) desc_repetir();
  if (op == AJ_FONTE_APP && !txt_definir_fonte_app(valor[op]))
    valor[op] = anterior;
  if (op == AJ_ESTILO16) aplicarPreset16(novo == 1);
  if (op == AJ_FONTE_TITULOS) txt_definir_editorial(novo == 1);
  if (op == AJ_FUNDO_OLED) corviva_fundo_oled(novo == 0);
  if (op == AJ_CW_FONTE) desc_repetir();
  if (op == AJ_CW_ORDEM || op == AJ_CW_NAO_EXIBIDOS) desc_refazer_continuar();
  if (op == AJ_SALVOS_DEST) desc_repetir();
  if (op == AJ_CLASSIF_MAX) restricao_definir(novo);
  if (op == AJ_MARATONA) fila_definir_maratona(novo == 0);
  gravar();
  sync_proteger_ajustes_locais();
}

static void mudarValor(int op, int dir) {
  const Opcao *o = &OPCOES[op];
  if (o->tipo == OP_NUMERO) {
    // A number does NOT wrap around: going from 100% to 0% with one extra tap is a
    // jump nobody asks for, and on the TV remote the arrow repeats on its own.
    int v = valor[op] + dir * o->passo;
    valor[op] = limita(op, v);
    // The row limit does not live in valor[]: fileiras.c is what saves and queries it.
    // Without this line the number would change on screen and the home would not.
    if (op == AJ_FIL_LIMITE) {
      fil_definir_limite(valor[op]);
      valor[op] = fil_limite();
    }
    // The image ceiling applies immediately.
    if (op == AJ_TEX_MB) tex_definir_orcamento_mb(ajustes_tex_mb());
  } else {
    int n = nValores(op);
    if (n <= 0) return;
    if (op == AJ_TEMA) {
      int pos = temaPosicao(valor[op]);
      if (pos < 0 || pos >= n) pos = 0;
      aplicarEscolha(op, temaIndice((pos + (dir > 0 ? 1 : n - 1)) % n));
    } else aplicarEscolha(op, (valor[op] + (dir > 0 ? 1 : n - 1)) % n);
    return;
  }
  gravar();   // saves on every change: there is no "save" button on this screen
  // #85 (rest): the TV reads the account's layout blob but does not write it. Without
  // this, the next startup reapplied the old blob and undid width,
  // rounding, depth and accent colour changed only on the TV.
  // It does NOT go inside gravar(): the account blob also calls gravar() and
  // must not mark the TV as the "source of truth" for having received the account.
  sync_proteger_ajustes_locais();
}

// Only the Ligado/Desligado choices are switches. All the other
// choices open the full list on OK.
static int ehInterruptor(int op) {
  return op >= 0 && OPCOES[op].tipo == OP_ESCOLHA && OPCOES[op].valores == V_LIGA;
}

#define AJ_ESCOLHA_VISIVEIS 7
static void abrirEscolha(int op) {
  int n = nValores(op);
  escolhaOp = op;
  escolhaFoco = valor[op];
  if (escolhaFoco < 0 || escolhaFoco >= n) escolhaFoco = 0;
  escolhaTopo = escolhaFoco > AJ_ESCOLHA_VISIVEIS - 1
              ? escolhaFoco - (AJ_ESCOLHA_VISIVEIS - 1) : 0;
  escolhaAberta = 1;
}

static void eventoEscolha(SDL_Keycode k) {
  int n = nValores(escolhaOp);
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE ||
      k == SDLK_DELETE) { escolhaAberta = 0; return; }
  if (k == SDLK_UP && escolhaFoco > 0) escolhaFoco--;
  else if (k == SDLK_DOWN && escolhaFoco < n - 1) escolhaFoco++;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    escolhaAberta = 0;
    aplicarEscolha(escolhaOp, escolhaFoco);
    return;
  }
  if (escolhaFoco < escolhaTopo) escolhaTopo = escolhaFoco;
  if (escolhaFoco >= escolhaTopo + AJ_ESCOLHA_VISIVEIS)
    escolhaTopo = escolhaFoco - AJ_ESCOLHA_VISIVEIS + 1;
}

static void eventoFavoritos(SDL_Keycode k) {
  int n = ling_favorito_n() + 2; // Todos, idiomas e Concluir
  // BACK KEEPS THE TICKS (Roro, 05/12/2026: "I choose only English, go back,
  // it still says All"). Back used to cancel, and the only way to save was
  // a "Done" row below thirty languages. Back and Done now both save.
  int salvar = k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE;
  if (!salvar && k == SDLK_UP && favoritosFoco > 0) favoritosFoco--;
  else if (!salvar && k == SDLK_DOWN && favoritosFoco < n - 1) favoritosFoco++;
  else if (salvar || k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
    if (!salvar && favoritosFoco == 0) favoritosTemp = -1;
    else if (salvar || favoritosFoco == n - 1) {
      ling_favoritos_definir(favoritosTemp);
      gravar();
      legendaEspera = 0.7f;
      sync_proteger_ajustes_locais();
      favoritosAberto = 0;
      return;
    } else {
      int bit = 1 << (favoritosFoco - 1);
      favoritosTemp = favoritosTemp < 0 ? bit : (favoritosTemp ^ bit);
      if (!favoritosTemp) favoritosTemp = -1;
    }
  }
  if (favoritosFoco < favoritosTopo) favoritosTopo = favoritosFoco;
  if (favoritosFoco >= favoritosTopo + AJ_ESCOLHA_VISIVEIS)
    favoritosTopo = favoritosFoco - AJ_ESCOLHA_VISIVEIS + 1;
}

static const char *textoValor(int op);
// --- SETTINGS SEARCH ---------------------------------------------------------
// Lowercase and accent-free copy, so "legenda" finds "Legendas" and "audio"
// finds "Áudio". Only the Latin-1 letters Portuguese uses are folded; any
// other byte is kept, which still matches itself.
static void dobrar(const char *src, char *dst, size_t cap) {
  static const char *de = "àáâãäçèéêëìíîïñòóôõöùúûüýÀÁÂÃÄÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝ";
  static const char *para = "aaaaaceeeeiiiinooooouuuuyaaaaaceeeeiiiinooooouuuuy";
  size_t w = 0;
  while (src && *src && w + 1 < cap) {
    unsigned char c = (unsigned char)*src;
    if (c == 0xC3 && src[1]) {
      const char *p; int k = 0;
      for (p = de; *p; p += 2, k++)
        if (p[0] == src[0] && p[1] == src[1]) break;
      dst[w++] = *p ? para[k] : '?';
      src += 2;
      continue;
    }
    dst[w++] = (char)tolower(c);
    src++;
  }
  dst[w] = 0;
}
// Every word of the query (split on spaces) must be in `alvo`.
static int casaPalavras(const char *alvo, const char *consulta) {
  char palavra[64];
  const char *p = consulta;
  while (*p) {
    size_t n = 0;
    while (*p == ' ') p++;
    while (*p && *p != ' ' && n + 1 < sizeof palavra) palavra[n++] = *p++;
    palavra[n] = 0;
    if (n && !strstr(alvo, palavra)) return 0;
    while (*p && *p != ' ') p++;
  }
  return 1;
}
static int itemDaOpcao(int op) {
  int i;
  for (i = 0; i < AJ_N_TELA; i++) if (TELA[i].tipo == IT_OPC && TELA[i].op == op) return i;
  return -1;
}
static void buscar(void) {
  char q[CAMPO_MAX + 1], alvo[2048];
  int i;
  dobrar(buscaTxt, q, sizeof q);
  buscaN = 0;
  { const char *p = q; while (*p == ' ') p++; if (!*p) return; }
  for (i = 0; i < AJ_N_TELA && buscaN < (int)(sizeof buscaOps / sizeof *buscaOps); i++) {
    char junto[2048];
    int op, s, g;
    if (TELA[i].tipo != IT_OPC) continue;
    op = TELA[i].op;
    s = secDoItem[i]; g = grupoDoItem[i];
    // Both languages: the person may think of the Portuguese name the app
    // shipped with or the English one on screen.
    snprintf(junto, sizeof junto, "%s %s %s %s %s %s %s",
             OPCOES[op].rotulo, i18n(OPCOES[op].rotulo),
             ajudaOpcao(op), i18n(ajudaOpcao(op)),
             TELA[secIni[s]].titulo ? i18n(TELA[secIni[s]].titulo) : "",
             g >= 0 && TELA[g].titulo ? TELA[g].titulo : "",
             g >= 0 && TELA[g].titulo ? i18n(TELA[g].titulo) : "");
    dobrar(junto, alvo, sizeof alvo);
    if (casaPalavras(alvo, q)) buscaOps[buscaN++] = op;
  }
  // Names that match go before rows that only match in their help sentence.
  { int a, b, nomeA, nomeB, t;
    char n1[256];
    for (a = 1; a < buscaN; a++)
      for (b = a; b > 0; b--) {
        char j2[512];
        snprintf(j2, sizeof j2, "%s %s", OPCOES[buscaOps[b]].rotulo, i18n(OPCOES[buscaOps[b]].rotulo));
        dobrar(j2, n1, sizeof n1); nomeB = casaPalavras(n1, q);
        snprintf(j2, sizeof j2, "%s %s", OPCOES[buscaOps[b - 1]].rotulo, i18n(OPCOES[buscaOps[b - 1]].rotulo));
        dobrar(j2, n1, sizeof n1); nomeA = casaPalavras(n1, q);
        if (!(nomeB && !nomeA)) break;
        t = buscaOps[b]; buscaOps[b] = buscaOps[b - 1]; buscaOps[b - 1] = t;
      }
  }
}
static void abrirCampoBusca(void) {
  campoBusca = 1;
  campo_abrir("Buscar nos ajustes",
              "Digite ou fale uma palavra, como legendas, trailer ou cor.",
              60, 0);
}
#define AJ_BUSCA_VIS 7
static void eventoBusca(SDL_Keycode k) {
  if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) { buscaAberta = 0; return; }
  if (k == SDLK_UP && buscaFoco > 0) buscaFoco--;
  else if (k == SDLK_DOWN && buscaFoco < buscaN) buscaFoco++;
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // Row 0 is "Search again"; the results follow it.
    if (buscaFoco == 0) { buscaAberta = 0; abrirCampoBusca(); return; }
    buscaAberta = 0;
    focoBusca = 0;
    focarOpcao(buscaOps[buscaFoco - 1]);
    return;
  }
  if (buscaFoco < buscaTopo) buscaTopo = buscaFoco;
  if (buscaFoco >= buscaTopo + AJ_BUSCA_VIS) buscaTopo = buscaFoco - AJ_BUSCA_VIS + 1;
}
static void desenhaBusca(void) {
  int n = buscaN + 1, vis = n < AJ_BUSCA_VIS ? n : AJ_BUSCA_VIS, i;
  float linhaH = 96.0f, w = 1180.0f;
  float altura = 150.0f + vis * (linhaH + 10.0f) + (buscaN ? 150.0f : 70.0f);
  GfxRect tela = {0, 0, NV_TELA_W, NV_TELA_H};
  GfxRect cartao = {(NV_TELA_W - w) * 0.5f, (NV_TELA_H - altura) * 0.5f, w, altura};
  float ar, ag, ab;
  char t[CAMPO_MAX + 64];
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(tela, 0, 0, 0, 0, 0.72f);
  gfx_cor(cartao, 28.0f / altura, 0.075f, 0.078f, 0.088f, 1.0f);
  gfx_rect(cartao, 0, GFX_ANEL, 0, 0.002f, 0, 28.0f / altura, 1.0f, 1.0f, 1.0f, 0.10f);
  gfx_icone((GfxRect){cartao.x + 46.0f, cartao.y + 44.0f, 40.0f, 40.0f}, "menu_search", 1, 1, 1, 1);
  snprintf(t, sizeof t, "“%s”", buscaTxt);
  { TxtLinha l = txt_linha_corta(TXT_TITULO2, t, 250, 250, 252, 255, w - 360.0f);
    txt_desenhar(l, cartao.x + 104.0f, cartao.y + 42.0f); }
  snprintf(t, sizeof t, buscaN == 1 ? i18n("%d resultado") : i18n("%d resultados"), buscaN);
  { TxtLinha l = txt_linha(TXT_CAPTION, t, 160, 164, 172, 255);
    txt_desenhar(l, cartao.x + w - 48.0f - l.w, cartao.y + 56.0f); }
  for (i = 0; i < vis; i++) {
    int pos = buscaTopo + i, foco = pos == buscaFoco;
    GfxRect r = {cartao.x + 34.0f, cartao.y + 130.0f + i * (linhaH + 10.0f), w - 68.0f, linhaH};
    int c = foco ? AJ_TEXTO_ESCURO : 240, c2 = foco ? AJ_TEXTO_ESCURO2 : 160;
    if (foco) gfx_cor(r, 22.0f / linhaH, ar, ag, ab, 1.0f);
    else gfx_cor(r, 22.0f / linhaH, 0.115f, 0.12f, 0.135f, 1.0f);
    if (pos == 0) {
      TxtLinha l = txt_linha(TXT_CALLOUT, i18n("Buscar de novo"), c, c, c, 255);
      txt_desenhar(l, r.x + 34.0f, r.y + (r.h - l.h) * 0.5f);
      continue;
    }
    { int op = buscaOps[pos - 1], it = itemDaOpcao(op);
      int s = it >= 0 ? secDoItem[it] : 0, g = it >= 0 ? grupoDoItem[it] : -1;
      const char *val = OPCOES[op].tipo == OP_ACAO ? "" : textoValor(op);
      char onde[256];
      TxtLinha v = txt_linha_corta(TXT_CALLOUT, val ? val : "", c2, c2, c2, 255, 300.0f);
      TxtLinha nome = txt_linha_corta(TXT_CALLOUT, OPCOES[op].rotulo, c, c, c, 255, r.w - 110.0f - v.w);
      if (g >= 0 && TELA[g].titulo)
        snprintf(onde, sizeof onde, "%s  ›  %s", i18n(TELA[secIni[s]].titulo), i18n(TELA[g].titulo));
      else snprintf(onde, sizeof onde, "%s", i18n(TELA[secIni[s]].titulo));
      txt_desenhar(nome, r.x + 34.0f, r.y + 14.0f);
      { TxtLinha l = txt_linha_corta(TXT_CAPTION, onde, c2, c2, c2, 255, r.w - 110.0f - v.w);
        txt_desenhar(l, r.x + 34.0f, r.y + 54.0f); }
      if (v.w) txt_desenhar(v, r.x + r.w - 34.0f - v.w, r.y + (r.h - v.h) * 0.5f);
      if (inativa(op)) {
        TxtLinha l = txt_linha(TXT_CAPTION, i18n("Indisponível agora"), c2, c2, c2, 255);
        txt_desenhar(l, r.x + r.w - 34.0f - (v.w ? v.w + 24.0f : 0.0f) - l.w, r.y + 58.0f);
      }
    }
  }
  { float y = cartao.y + 130.0f + vis * (linhaH + 10.0f) + 14.0f;
    if (!buscaN) {
      TxtLinha l = txt_linha(TXT_CALLOUT, i18n("Nada encontrado. Tente outra palavra."), 200, 203, 210, 255);
      txt_desenhar(l, cartao.x + 48.0f, y);
    } else if (buscaFoco > 0) {
      // What the focused option does: the same sentence the list shows.
      txt_bloco(TXT_CAPTION, ajudaOpcao(buscaOps[buscaFoco - 1]), 200, 203, 210,
                cartao.x + 48.0f, y, w - 96.0f, 30, 1.0f, 3);
    } else {
      TxtLinha l = txt_linha(TXT_CAPTION, i18n("↑ ↓ escolher · OK ir até o ajuste · Voltar fechar"), 160, 164, 172, 255);
      txt_desenhar(l, cartao.x + 48.0f, y);
    }
  }
}

void ajustes_evento(const SDL_Event *e) {
  // THE TYPING MODAL COMES BEFORE EVERYTHING, as in biblioteca.c and recenviar.c:
  // while it is up, no key belongs to the options list behind it.
  // Without this line, the D-pad would move the list's focus underneath the modal.
  if (campo_aberto()) { campo_evento(e); return; }
  if (teclado_aberto()) { teclado_evento(e); return; }
  if (e->type != SDL_KEYDOWN) return;
  SDL_Keycode k = e->key.keysym.sym;
  montarTela();   // cheap after the first time; see ajustes_iniciar

  // A link in progress is a question: while it is up, nothing else on the
  // screen answers to the remote.
  { TraEstado ta = traktauth_estado();
    SmkEstado sa = simklauth_estado();
    int traAtivo = (ta == TRA_PEDINDO || ta == TRA_AGUARDANDO || ta == TRA_ERRO);
    int smkAtivo = (sa == SMK_PEDINDO || sa == SMK_AGUARDANDO || sa == SMK_ERRO);
    if (traAtivo || smkAtivo) {
      if (k == SDLK_ESCAPE || k == SDLK_AC_BACK || k == SDLK_BACKSPACE) {
        if (traAtivo) traktauth_cancelar(); else simklauth_cancelar();
      } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        // OK only redoes the request when there was an error; with the code on screen it
        // does nothing on purpose, so as not to swap the code the person just
        // typed on their phone.
        if (traAtivo && ta == TRA_ERRO) traktauth_comecar();
        else if (smkAtivo && sa == SMK_ERRO) simklauth_comecar();
      }
      return;
    } }
  // The rows sheet is modal, like the link one above.
  if (filAberta) { eventoFileiras(k); return; }
  if (favoritosAberto) { eventoFavoritos(k); return; }
  if (escolhaAberta) { eventoEscolha(k); return; }
  if (buscaAberta) { eventoBusca(k); return; }

  { int voltar = (k == SDLK_ESCAPE || k == SDLK_AC_BACK ||
                  k == SDLK_BACKSPACE || k == SDLK_DELETE);
    // NAVIGATING BETWEEN CATEGORIES WITH THE KEY THE REMOTE HAS.
    //
    // The sections shortcut was PgUp/PgDn, and on a TV remote those two keys
    // DO NOT EXIST. The coloured ones will not do — on webOS only blue has a known
    // scancode and on Tizen red is the shell's diagnostics panel.
    // Back and Left take you from the list to the tabs. On them, left/right
    // change category, down/OK enter and up reaches the global navigation.
    if (focoIndice) {
      if (voltar) { sair = 1; return; }
      // The categories are a COLUMN now (1.6 layout): up/down walk it, up
      // from the first one reaches the global navigation, right/OK enter.
      // The search magnifier sits above the first category: up from the
      // first one reaches it, up again reaches the global navigation.
      if (focoBusca) {
        if (k == SDLK_UP) { focoBusca = 0; sair = 1; return; }
        if (k == SDLK_DOWN || k == SDLK_RIGHT) { focoBusca = 0; return; }
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { abrirCampoBusca(); return; }
        return;
      }
      if (k == SDLK_UP) { if (secAtual > 0) focarSecao(secAtual - 1); else focoBusca = 1; return; }
      if (k == SDLK_DOWN) { if (secAtual < nSecoes - 1) focarSecao(secAtual + 1); return; }
      if (k == SDLK_LEFT) return;
      if (k == SDLK_RIGHT || k == SDLK_RETURN || k == SDLK_KP_ENTER) {
        focoIndice = 0; return;
      }
      return;
    }
    // BACK GOES UP ONE LEVEL AT A TIME: it releases editing; from an option inside a
    // group, it closes the group and returns focus to its header; from the list, it goes
    // to the index. Each tap undoes exactly the last "enter".
    if (voltar) {
      if (emEdicao) { emEdicao = 0; return; }
      if (focoOp >= 0 && grupoDoItem[focoItem] >= 0) {
        int g = grupoDoItem[focoItem];
        grupoAberto[secAtual] = -1;
        focar(g);
        return;
      }
      focoIndice = 1; sairArmado = 0;
      return;
    } }

  if (k == SDLK_DOWN || k == SDLK_UP) {
    if (k == SDLK_UP && focoItem == primeiroDaSecao(secAtual) &&
        !emEdicao) { focoIndice = 1; return; }
    // Navigating CONFIRMS the edit (the value was already saved on every tap) — like
    // OK, and not like a cancel, which the list does not have. focar() releases.
    // It moves only within the category: moving to the next is in the index, and the
    // list shows one category at a time.
    int dir = (k == SDLK_DOWN) ? 1 : -1, i;
    for (i = focoItem + dir; i > secIni[secAtual] && i < secFim(secAtual); i += dir)
      if (focavel(i)) { focar(i); break; }
    emEdicao = 0;
  }
  else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
    // OK ON A GROUP opens or closes it (accordion: opening one closes the other). Focus
    // stays on the header; down enters the options.
    if (focoOp < 0) { if (TELA[focoItem].tipo == IT_GRP) abrirGrupo(focoItem); return; }
    // A switch toggles on OK; a choice opens a menu; a number enters editing.
    if (OPCOES[focoOp].tipo != OP_ACAO) {
      if (!mutavel(focoOp)) return;
      if (ehInterruptor(focoOp)) { mudarValor(focoOp, 1); return; }
      if (focoOp == AJ_TEMA) { emEdicao = !emEdicao; return; }
      if (OPCOES[focoOp].tipo == OP_ESCOLHA) { abrirEscolha(focoOp); return; }
      if (OPCOES[focoOp].tipo == OP_NUMERO) emEdicao = !emEdicao;
      return;
    }
    if (focoOp == AJ_FIL_ORDEM || focoOp == AJ_TRAKT_FILEIRAS) {
      filAberta = 1; filFoco = 0; filCampo = 0; filPegou = 0; filTopo = 0;
      filAba = focoOp == AJ_TRAKT_FILEIRAS ? 1 : 0; filNaBarra = 0; filAviso[0] = 0;
      // What went past the limit without being asked goes to "Fora da Home"
      // before the list appears — see fil_normalizar.
      fil_normalizar();
      emEdicao = 0;
      // From the Trakt shortcut: land on the first Trakt row of the tab.
      if (filAba == 1) {
        int q;
        filMontarLista();
        for (q = 0; q < filListaN; q++)
          if (filLista[q] >= 0 && fil_eh_trakt(fil_chave(filLista[q]))) { filFoco = q; break; }
      }
      return;
    }
    if (focoOp == AJ_LEG_FAVORITOS) {
      favoritosAberto = 1; favoritosFoco = favoritosTopo = 0;
      favoritosTemp = ling_favoritos_mascara();
      return;
    }
    if (focoOp == AJ_SEEKR_CHAVE) {
      // One plain field typed with LG's own keyboard (campo.c). The D-pad
      // grid popped LG's keyboard up on every press and never got its text.
      campo_abrir("Chave pessoal Seekr",
                  "Digite ou cole a chave inteira (sk_live_...) com o teclado da TV. Salvar sem nada remove a chave.",
                  CAMPO_MAX, 1);
      return;
    }
    if (focoOp == AJ_ATUALIZAR) { atualizacao_abrir(); return; }
    if (focoOp == AJ_ENVIAR_LOG) { avisos_enviar_registro_atual(); return; }
    if (focoOp == AJ_PERFIL_ATIVO) { pediuTrocarPerfil = 1; return; }
    if (focoOp == AJ_ADDONS) { pediuAddons = 1; return; }
    if (focoOp == AJ_PLUGINS) { pediuPlugins = 1; return; }
    if (focoOp == AJ_DIAGNOSTICO) { pediuDiagnostico = 1; return; }
    if (focoOp == AJ_VELOCIDADE) { pediuVelocidade = 1; return; }
    if (focoOp == AJ_LIMPAR_FILA) { fila_limpar(); return; }
    if (focoOp == AJ_PROT_VER) { protetor_mostrar(); return; }
    if (focoOp == AJ_STALKER_PORTAL || focoOp == AJ_STALKER_MAC) {
      int mac = focoOp == AJ_STALKER_MAC;
      stCampo = focoOp;
      // The current value goes back into the field: changing a portal's port must not
      // force retyping the whole address on the D-pad. The MAC is the exception —
      // it is never returned in clear, not even to the owner, because the modal
      // stays on screen and the screen becomes a photo.
      teclado_abrir_com(mac ? "MAC do portal" : "Portal Stalker (MAC)",
                        mac ? "Formato 00:1a:79:xx:xx:xx"
                            : "Endereço e porta, sem http://",
                        mac ? 17 : 48,
                        mac ? ST_ALFA_MAC : ST_ALFA_PORTAL,
                        (!mac && stalker_configurado()) ? stalker_portal_curto() : NULL);
      return;
    }
    // The first OK only arms (see pedeConfirmacao); the second acts.
    if (pedeConfirmacao(focoOp) && sairArmado != focoOp) { sairArmado = focoOp; return; }
    sairArmado = 0;
    if (focoOp == AJ_STALKER_LIMPAR) { stalker_esquecer(); return; }
    if (focoOp == AJ_XTREAM_SERVIDOR || focoOp == AJ_XTREAM_USUARIO || focoOp == AJ_XTREAM_SENHA) {
      int srv = focoOp == AJ_XTREAM_SERVIDOR, sen = focoOp == AJ_XTREAM_SENHA;
      stCampo = focoOp;
      // Server and user go back into the field (fixing one letter must not
      // force retyping everything on the D-pad); the password does not — the modal stays on
      // screen and the screen becomes a photo.
      teclado_abrir_com(srv ? "Servidor Xtream" : sen ? "Senha Xtream" : "Usuário Xtream",
                        srv ? "Endereço e porta, sem http://" : sen ? "Como o provedor mandou" : "Como o provedor mandou",
                        srv ? 64 : 48,
                        srv ? ST_ALFA_PORTAL : XT_ALFA_CONTA,
                        srv ? (strcmp(xtream_servidor_curto(), "-") ? xtream_servidor_curto() : NULL)
                            : (!sen && strcmp(xtream_usuario(), "-")) ? xtream_usuario() : NULL);
      return;
    }
    if (focoOp == AJ_XTREAM_LIMPAR) { xtream_esquecer(); return; }
    if (focoOp == AJ_TRAKT) { traktauth_comecar(); return; }
    if (focoOp == AJ_TK_SINC) { if (trakt_ativo()) traktvistos_sincronizar_agora(); return; }
    if (focoOp == AJ_SIMKL) { simklauth_comecar(); return; }
    if (focoOp == AJ_SAIR) {
      // Signing out erases the session from disk. It only gets here on the SECOND OK (see
      // pedeConfirmacao, above): the first arms and the row says what the
      // next does; any movement disarms (focar).
      sessao_sair();
      traktauth_esquecer();
      simklauth_esquecer();
      simkl_esquecer();
      // The order and the on/off of the rows belong to the home of WHOEVER LEFT, like the
      // order that comes from the account (see catordem_esquecer). Without this, the next
      // person inherits the home built by the previous one.
      fil_esquecer();
      // The PINNED lists also belong to the account that left: a Trakt list
      // pinned in the Library would stay there, with the name of whoever went away, and
      // its row on the home would try to fetch items with the new token.
      lst_esquecer_conta();
      // The session alone is not enough: addons, Trakt, profile and progress would be left
      // for the next person. See the header of sync_esquecer_usuario.
      sync_esquecer_usuario();
      sair = 1;   // goes back to the home, which falls to login on the next frame
    }
  }
  else if (k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) {
    int s = secAtual + (k == SDLK_PAGEDOWN ? 1 : -1);
    if (s >= 0 && s < nSecoes) focarSecao(s);
  }
  else if (k == SDLK_LEFT || k == SDLK_RIGHT) {
    // Outside edit mode the arrows touch no value — OK is the entrance
    // door (see the note on emEdicao). LEFT, outside editing, returns
    // to the category index, which is on the left of the screen.
    if (!emEdicao) { if (k == SDLK_LEFT) { focoIndice = 1; sairArmado = 0; } return; }
    if (!mutavel(focoOp)) return;
    mudarValor(focoOp, (k == SDLK_RIGHT) ? 1 : -1);
  }
}

void ajustes_atualizar(float dt, Uint32 agora) {
  (void)agora;
  montarTela();
  if (teclado_aberto()) teclado_atualizar(dt, agora);
  campo_atualizar(dt);
  { int r = campo_resultado();
    if (r != CAMPO_NADA && campoBusca) {
      campoBusca = 0;
      if (r == CAMPO_PRONTO) {
        snprintf(buscaTxt, sizeof buscaTxt, "%s", campo_texto());
        buscar();
        buscaAberta = 1; buscaFoco = buscaTopo = 0;
      }
    } else if (r == CAMPO_PRONTO) {
      if (!seekr_definir_chave(campo_texto())) seekrChaveInvalidaAte = SDL_GetTicks() + 5000;
      else seekrChaveInvalidaAte = 0;
    } }
  // The result is CONSUMED ON READING (see teclado.h): reading twice would give
  // TECLADO_NADA the second time, and that is why the saving happens here, once.
  { int r = teclado_resultado();
    if (r == TECLADO_PRONTO && stCampo) {
      if (stCampo == AJ_STALKER_MAC) stalker_definir_mac(teclado_texto());
      else if (stCampo == AJ_XTREAM_SERVIDOR) xtream_definir_servidor(teclado_texto());
      else if (stCampo == AJ_XTREAM_USUARIO)  xtream_definir_usuario(teclado_texto());
      else if (stCampo == AJ_XTREAM_SENHA)    xtream_definir_senha(teclado_texto());
      else if (stCampo == AJ_SEEKR_CHAVE) {
        if (!seekr_definir_chave(teclado_texto()))
          seekrChaveInvalidaAte=SDL_GetTicks()+5000;
        else seekrChaveInvalidaAte=0;
      }
      else                           stalker_definir_portal(teclado_texto());
      stCampo = 0;
    } else if (r == TECLADO_CANCELOU) {
      stCampo = 0;
    } }
  // Rest of the subtitle language choice: see aplicarIdioma.
  if (legendaEspera > 0.0f) {
    legendaEspera -= dt;
    if (legendaEspera <= 0.0f) { legendaEspera = 0.0f; addons_legendas_reiniciar(); }
  }
  for (int i = 0; i < AJ_N_TELA; i++) {
    // With focus on the category column the row RESTS: the highlight fill
    // is the focus's, and the focus is on the category — two light
    // surfaces at the same time would say "you are in two places".
    float alvo = (i == focoItem && !focoIndice) ? 1.0f : 0.0f;
    animItem[i] = ajustes_animacoes_reduzidas() ? alvo : anim_mola(animItem[i], alvo, dt,
                            alvo > animItem[i] ? NV_MOLA_FOCO : NV_MOLA_DESFOCO);
  }
  // Scrolls the minimum for the focused item to fit, and brings along what labels it: the
  // category header when it is the first focusable one in it (without that,
  // entering a category shows the row without saying where one is) and the block
  // label right above it — a block that starts off screen becomes a list
  // with no title.
  float topo = yDoItem(focoItem);
  if (focoItem == primeiroDaSecao(secAtual)) topo = 0.0f;
  else if (focoItem > 0 && TELA[focoItem - 1].tipo == IT_ROT) topo -= AJ_SUB_CABEC;
  float base = yDoItem(focoItem) + alturaFoco(focoItem);
  // AN OPEN GROUP WANTS TO BE SEEN WHOLE, or as much as fits: with focus on the
  // header, the scroll stretches the bottom to its last option. Without this OK
  // opened the group below the edge and seemed to have done nothing.
  if (TELA[focoItem].tipo == IT_GRP && grupoAberto[secAtual] == focoItem) {
    int i = focoItem + 1;
    while (i < secFim(secAtual) && grupoDoItem[i] == focoItem) i++;
    { float fim = yDoItem(i - 1) + AJ_LINHA_H;
      if (fim - topo > AJ_BASE - AJ_TOPO) fim = topo + (AJ_BASE - AJ_TOPO);
      if (fim > base) base = fim; }
  }
  float alvo = scrollY;
  // NEW PAGE: the list becomes another category. The scroll does not animate from
  // one list to the other — it restarts from the top, and the page comes in through
  // `paginaA` (a short slide on the list, not on the index).
  { static int secVista = -1;
    int secAgora = secAtual;
    if (secAgora != secVista) {
      if (secVista >= 0) { paginaA = 0.0f; paginaPronta = 0; paginaDesde = SDL_GetTicks(); }
      secVista = secAgora; scrollY = 0.0f; velY = 0.0f; alvo = 0.0f;
    } }
  if (paginaPronta)
    paginaA = ajustes_animacoes_reduzidas() ? 1.0f : anim_rampa(paginaA, 1.0f, dt, 220.0f);
  if (base - alvo > AJ_BASE - AJ_TOPO) alvo = base - (AJ_BASE - AJ_TOPO);
  if (topo - alvo < 0.0f)              alvo = topo;
  if (alvo < 0.0f) alvo = 0.0f;
  // WHOLE HEADER OR NONE. A category that exceeds the height by a little
  // (Avancado, with the speed test and the "Diagnóstico" label) scrolled only
  // about 40 px, and the list's clip cut the category title in half —
  // it looked like a drawing defect. When scrolling, scroll until the header is gone; only if the
  // focused item stays whole on screen (top >= h0).
  { float h0 = yDoItem(primeiroDaSecao(secAtual));
    if (alvo > 0.0f && alvo < h0 && topo >= h0) alvo = h0; }
  scrollY = anim_mola2_reduzida(&velY, scrollY, alvo, dt, NV_MOLA2_SCROLL,
                                ajustes_animacoes_reduzidas());
}

// Takes the row's choice to linguas.c. "Da conta" (index 0) sends an empty
// string, which is how linguas.c represents "no local choice, follow the account".
static void aplicarIdioma(int op) {
  const char *c = ling_opcao_codigo(valor[op]);
  if (op == AJ_LEG_LINGUA) {
    ling_local_legenda(c);
    // The subtitle list of the loaded title was built with the PREVIOUS language
    // and does not redo itself (see addons_legendas_reiniciar). But do NOT redo it
    // here, only after the person STOPS fiddling: this function runs on every
    // left/right tap, the list has thirty languages, and on the TV
    // remote the arrow repeats on its own — going through the list would fire dozens of
    // searches, each one querying all the subtitle addons.
    legendaEspera = 0.7f;
  } else {
    // Audio needs nothing equivalent: the audio tracks come from the
    // file being played and the preference only chooses among those that already
    // exist (video.c), without querying the network.
    ling_local_audio(c);
  }
}

// How many values a choice row has. The two language rows are the
// only dynamic ones: the list comes from linguas.c and not from the OPCOES table, which is
// const and was written before linguas.c existed.
static int nValores(int op) {
  if (op == AJ_LEG_LINGUA || op == AJ_AUD_LINGUA) return nLingua > 0 ? nLingua : 1;
  return OPCOES[op].n;
}

// Text of a row's value. Static buffer because only one row is drawn
// at a time inside desenhaLinha.
static const char *textoValor(int op) {
  static char buf[48];
  const Opcao *o = &OPCOES[op];
  if (o->tipo == OP_LEITURA || o->tipo == OP_ACAO) return textoLeitura(op);
  if (o->tipo == OP_NUMERO) {
    snprintf(buf, sizeof buf, "%d%s", valor[op], o->sufixo ? o->sufixo : "");
    return buf;
  }
  if (op == AJ_LEG_LINGUA || op == AJ_AUD_LINGUA) {
    int v = valor[op];
    return (v >= 0 && v < nLingua && V_LINGUA[v]) ? V_LINGUA[v] : "Da conta";
  }
  // OUT OF RANGE DOES NOT READ OUTSIDE THE VECTOR.
  //
  // This line was `return o->valores[valor[op]]`, checking nothing, and it was the
  // segfault that the Ajustes harness caught: `valor[]` is a POSITIONAL vector
  // initialised by hand, and a new option inserted in the middle of the enum shifts all
  // the following defaults — the row limit's 7 ended up in a list of
  // two items, and `valores[7]` is garbage that becomes a string pointer.
  //
  // The shift is a separate defect and is fixed right below; THIS
  // guard stays anyway, because `valor[]` also comes from DISK: an
  // ajustes.txt from another version, or hand-edited, brings the app down the first
  // time the row appears on screen. An invalid value has to read as "the
  // first", never as an arbitrary memory address.
  if (!o->valores || o->n <= 0) return "";
  { int v = valor[op];
    if (v < 0 || v >= o->n) v = 0;
    return o->valores[v] ? o->valores[v] : ""; }
}

// NO ICON PER ROW. There was one (owner, 20/09/2026), chosen by the option's
// FAMILY — and therefore repeated: the nine Continuar assistindo rows carried
// the same symbol, and so did the fourteen TMDB ones. An icon equal on every row does not
// help find any, and ate 60 px of label. The family is now told
// by the GROUP (the row with title and description above the block), as on the web,
// where the settings rows have no icon. The icon stays where it distinguishes: in the
// category column, in the groups' header and in the right-hand panel — the
// Lucide aj_* of TELA[]. The per-option map (iconeOpcao, 99 cases, merge of
// 1.5) left with it: with no row to draw it, it only held PNGs in the package.

// THE SAME SURFACE FOR ROW AND GROUP: card-rest at rest; on focus, the
// fill in the accent with the soft halo behind (DESIGN.md: "Foco = linha
// preenchida com a cor de realce, sem anel" — focus = row filled with the accent colour, no ring). `f` is the focus spring (0..1).
static void desenhaSuperficie(GfxRect r, float raio, float f, float a) {
  float ar, ag, ab; ajustes_acento(&ar, &ag, &ab);
  // Rows sit inside the glass card (1.6 layout): no surface of their own
  // until focused.
  (void)raio;
  // Diffuse glow behind the focused row (0.9x the height of slack above
  // and below, alpha 0.35 x spring): the same light as the side menu's pill
  // (21/09/2026). NO side slack: the list is clipped 4 px from the row
  // (ajustes_desenhar), and a light that leaked sideways would be cut straight.
  if (f > 0.01f) {
    GfxRect luz = { r.x, r.y - r.h * 0.9f, r.w, r.h * 2.8f };
    gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f * f * a);
    gfx_cor(r, raio, ar, ag, ab, f * a);
  }
}

// Two-position switch, as in the official app. The larger knob preserves the reading
// of the state from a distance; on focus, the track contrasts with the row's colour.
#define AJ_SWITCH_W 88.0f
#define AJ_SWITCH_H 44.0f
static void desenhaInterruptor(float xDir, float y, float h, int ligado,
                               int emFoco, float a) {
  GfxRect trilho = { xDir - AJ_SWITCH_W, y + (h - AJ_SWITCH_H) * 0.5f,
                     AJ_SWITCH_W, AJ_SWITCH_H };
  GfxRect knob = { trilho.x + (ligado ? AJ_SWITCH_W - 39.0f : 5.0f),
                   trilho.y + 5.0f, 34.0f, 34.0f };
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  if (ligado && !emFoco) gfx_cor(trilho, 0.5f, ar, ag, ab, a);
  else {
    float c = ligado && emFoco && !focoEscuro() ? 0.88f : 0.14f;
    gfx_cor(trilho, 0.5f, c, c, c, a);
  }
  gfx_rect(trilho, 0, GFX_ANEL, 0, 0.035f, 0, 0.5f,
           emFoco ? 1.0f : 0.52f, emFoco ? 1.0f : 0.52f,
           emFoco ? 1.0f : 0.52f, 0.32f * a);
  { float c = ligado && emFoco && !focoEscuro() ? 0.12f :
              ligado ? 0.98f : 0.58f;
    // 1.6: an ON switch on the accent track gets the accent's INK for its
    // knob (dark on a white accent), so the knob never vanishes into the track.
    if (ajustes_estilo16() && ligado && !emFoco)
      c = ajustes_acento_tinta(NULL, NULL, NULL) > 0.5f ? 1.0f : 0.07f;
    gfx_cor(knob, 0.5f, c, c, c, a); }
}

// The colour choice takes a panel of its own: the swatches show the result
// before OK, without creating thirteen new focus targets on the remote. Colour is
// the requested exception: it still changes sideways in the panel itself.
static void desenhaTema(float y, float f, float dx, float a) {
  GfxRect painel = { AJ_LISTA_X + dx, y, AJ_LISTA_W, AJ_TEMA_H };
  float ar, ag, ab;
  int escolhido = temaPosicao(valor[AJ_TEMA]), inicio, j;
  const int visiveis = 8;
  const float margem = 28.0f, intervalo = 12.0f;
  float largura = (painel.w - 2.0f * margem - 7.0f * intervalo) / 8.0f;
  TxtLinha titulo, sub, dica;
  ajustes_acento(&ar, &ag, &ab);
  if (escolhido < 0 || escolhido >= AJ_N_TEMAS_OPC) escolhido = 0;
  gfx_cor(painel, 22.0f / painel.h, 0.16f, 0.15f, 0.13f, a);
  if (f > 0.01f)
    gfx_rect(painel, 0, GFX_ANEL, 0, 0.025f, 0,
             22.0f / painel.h, ar, ag, ab, f * a);
  titulo = txt_linha(TXT_CALLOUT, OPCOES[AJ_TEMA].rotulo, 245, 244, 241, 255);
  sub = txt_linha(TXT_CAPTION, i18n("Escolha uma cor fixa ou a Dinâmica imersiva"),
                  165, 163, 160, 255);
  dica = txt_linha(TXT_CAPTION, emEdicao ? i18n("← →   Alterar o valor")
                                           : i18n("OK   Alterar o valor"),
                  174, 170, 162, 255);
  txt_desenhar_alpha(titulo, painel.x + margem, y + 17.0f, a);
  txt_desenhar_alpha(sub, painel.x + margem, y + 59.0f, a);
  txt_desenhar_alpha(dica, painel.x + painel.w - margem - dica.w,
                     y + 22.0f, a);

  inicio = escolhido > visiveis - 1 ? escolhido - (visiveis - 1) : 0;
  for (j = 0; j < visiveis && inicio + j < AJ_N_TEMAS_OPC; j++) {
    int indice = temaIndice(inicio + j), ativo = inicio + j == escolhido;
    float cr = indice == AJ_TEMA_IMERSIVA ? ar : TEMA_ACENTO[indice].r;
    float cg = indice == AJ_TEMA_IMERSIVA ? ag : TEMA_ACENTO[indice].g;
    float cb = indice == AJ_TEMA_IMERSIVA ? ab : TEMA_ACENTO[indice].b;
    GfxRect card = { painel.x + margem + j * (largura + intervalo),
                     y + 105.0f, largura, 137.0f };
    GfxRect bolinha = { card.x + (card.w - 64.0f) * 0.5f,
                        card.y + 18.0f, 64.0f, 64.0f };
    TxtLinha nome;
    gfx_cor(card, 18.0f / card.h, 0.055f, 0.052f, 0.047f, a);
    if (ativo)
      gfx_rect(card, 0, GFX_ANEL, 0, 0.035f, 0,
               18.0f / card.h, ar, ag, ab, a);
    if (indice == AJ_TEMA_IMERSIVA) {
      const char *icone = extras_caminho_marca_nome("cor_dinamica");
      GLuint tex = tex_obter_larg(icone, 64.0f);
      if (tex) gfx_rect(bolinha, tex, GFX_TEXTO, 0, 0, 0, 0, 1, 1, 1, a);
      else gfx_cor(bolinha, 0.5f, cr, cg, cb, a);
    } else gfx_cor(bolinha, 0.5f, cr, cg, cb, a);
    if (ativo) {
      int tinta = ajustes_tinta_foco();
      if (indice == AJ_TEMA_IMERSIVA)
        gfx_cor((GfxRect){bolinha.x+18,bolinha.y+18,28,28},0.5f,
                0.08f,0.08f,0.09f,0.70f*a);
      TxtLinha check = txt_linha(TXT_CALLOUT, "✓", tinta, tinta, tinta, 255);
      if (indice == AJ_TEMA_IMERSIVA)
        check = txt_linha(TXT_CALLOUT, "✓", 255,255,255,255);
      txt_desenhar_alpha(check, bolinha.x + (bolinha.w - check.w) * 0.5f,
                         bolinha.y + (bolinha.h - check.h) * 0.5f, a);
    }
    nome = txt_linha_corta(TXT_CAPTION,
                           indice == AJ_TEMA_IMERSIVA ? i18n("Imersiva") : V_TEMA[indice],
                           ativo ? 243 : 183,
                           ativo ? 242 : 182, ativo ? 239 : 179, 255,
                           card.w - 14.0f);
    txt_desenhar_alpha(nome, card.x + (card.w - nome.w) * 0.5f,
                       card.y + 98.0f, a);
  }
  if (inicio > 0) {
    TxtLinha seta = txt_linha(TXT_HEADLINE, "‹", 235, 231, 222, 255);
    txt_desenhar_alpha(seta, painel.x + 5.0f, y + 155.0f, a);
  }
  if (inicio + visiveis < AJ_N_TEMAS_OPC) {
    TxtLinha seta = txt_linha(TXT_HEADLINE, "›", 235, 231, 222, 255);
    txt_desenhar_alpha(seta, painel.x + painel.w - 19.0f, y + 155.0f, a);
  }
}

// THREE KINDS OF ROW, THREE TAILS (the rule at the top of the file, now in the
// web's vocabulary): switch = little toggle; list of values,
// number and action = value + chevron "›"; read-only = just the value, no chevron.
static void desenhaLinha(int item, float y, float f, float dx, float aPag) {
  int op = TELA[item].op;
  float altura = op == AJ_TEMA ? AJ_TEMA_H : AJ_LINHA_H;
  if (y + altura < AJ_TOPO - 40.0f || y > AJ_BASE + 40.0f) return;
  // Disappears before crossing the screen title, like the sections of the detail page:
  // text passing under text reads as a blur.
  float a = anim_clamp((y - (AJ_TOPO - 70.0f)) / 60.0f, 0.0f, 1.0f) * aPag;
  if (a <= 0.005f) return;
  if (op == AJ_TEMA) { desenhaTema(y, f, dx, a); return; }

  int desligada = inativa(op);
  int podeMudar = mutavel(op);
  int acao = OPCOES[op].tipo == OP_ACAO;
  float recuo = grupoDoItem[item] >= 0 ? AJ_RECUO : 0.0f;
  GfxRect linha = { AJ_LISTA_X + dx + recuo, y, AJ_LISTA_W - recuo, AJ_LINHA_H };
  desenhaSuperficie(linha, AJ_RAIO, f, a);
  // Text already rasterised does not change colour, and asking for a rasterisation per spring
  // step would fill the line cache: the colour switches halfway.
  int emFoco = (f > 0.5f);

  // An inactive row is visibly more dimmed THAN the read-only one: read-only is
  // information, inactive is "this exists but depends on something else".
  float aTexto = a * (desligada ? 0.65f : 1.0f);
  int cr = emFoco ? AJ_TEXTO_ESCURO : ((podeMudar || acao) ? 240 : 192);
  float xDir = linha.x + linha.w - AJ_PAD;
  float cauda;   // width taken by the tail, so the label cuts before it

  if (ehInterruptor(op)) {
    desenhaInterruptor(xDir, y, AJ_LINHA_H, lig(op), emFoco, aTexto);
    cauda = AJ_SWITCH_W;
  } else {
    const char *v = textoValor(op);
    int cv = emFoco ? AJ_TEXTO_ESCURO2 : (podeMudar ? 220 : 176);
    // The "›" only where OK leads somewhere: choice, number and action. On an
    // inactive row it goes away, because there OK does nothing.
    int chevron = op != AJ_ENVIAR_LOG && !desligada && (podeMudar || acao);
    TxtLinha chv = txt_linha(TXT_HEADLINE, "\xe2\x80\xba", cv, cv, cv, 255);
    float valorDir = chevron ? xDir - chv.w - 16.0f : xDir;
    TxtLinha val = txt_linha_corta(TXT_CALLOUT, v, cv, cv, cv, 255, op == AJ_ENVIAR_LOG ? 640.0f : 340.0f);
    float vy = y + (AJ_LINHA_H - val.h) * 0.5f;
    cauda = xDir - (valorDir - val.w);

    // Fill bar of the numeric row. Without it, "28%" says nothing
    // about where 28 sits in the range — and the web shows a slider for that.
    if (OPCOES[op].tipo == OP_NUMERO) {
      const Opcao *o = &OPCOES[op];
      float t = (o->max > o->min)
              ? (float)(valor[op] - o->min) / (float)(o->max - o->min) : 0.0f;
      float bw = 200.0f, bh = 4.0f;
      float bx = valorDir - bw;
      // The value and the chevron stay at the centre of the row, at the label's height; the
      // bar goes down into the lower breathing room instead of pushing the value
      // up (it rose 8 px and fell outside the label's reading line).
      float by = y + AJ_LINHA_H - 12.0f;
      GfxRect trilho = { bx, by, bw, bh };
      GfxRect cheio  = { bx, by, bw * anim_clamp(t, 0.0f, 1.0f), bh };
      // Over the light focus fill the bar has to be dark.
      float cb = (emFoco && focoEscuro()) ? 0.08f : 0.94f;
      gfx_cor(trilho, 0.5f, cb, cb, cb + 0.02f, 0.22f * aTexto);
      if (cheio.w > 0.5f)
        gfx_cor(cheio, 0.5f, cb, cb, cb + 0.02f, 0.92f * aTexto);
      if (bw > val.w) cauda = xDir - bx;
    }

    // EDIT MODE: the arrows swap places with the chevron. "◀ value ▶" is
    // the sign that left and right now change the value, and it only exists
    // after OK.
    if (podeMudar && OPCOES[op].tipo == OP_NUMERO && emEdicao && f > 0.02f) {
      TxtLinha dir = txt_linha(TXT_CAPTION2, "\xe2\x96\xb6", cv, cv, cv, 255);
      TxtLinha esq = txt_linha(TXT_CAPTION2, "\xe2\x97\x80", cv, cv, cv, 255);
      float vd = xDir - dir.w - 16.0f;
      GfxRect pill = { vd - val.w - esq.w - 30.0f, y + (AJ_LINHA_H - 40.0f) * 0.5f,
                       val.w + esq.w + dir.w + 60.0f, 40.0f };
      gfx_cor(pill, 0.5f, 0.0f, 0.0f, 0.0f, 0.14f * a);
      txt_desenhar_alpha(dir, xDir - dir.w, y + (AJ_LINHA_H - dir.h) * 0.5f, aTexto * f);
      txt_desenhar_alpha(esq, vd - val.w - 14.0f - esq.w,
                         y + (AJ_LINHA_H - esq.h) * 0.5f, aTexto * f);
      txt_desenhar_alpha(val, vd - val.w, vy, aTexto);
    } else {
      if (chevron)
        txt_desenhar_alpha(chv, xDir - chv.w,
                           vy + (val.h - chv.h) * 0.5f - 2.0f, aTexto);
      txt_desenhar_alpha(val, valorDir - val.w, vy, aTexto);
    }
  }

  TxtLinha rot = txt_linha_corta(TXT_CALLOUT, OPCOES[op].rotulo, cr, cr, cr, 255,
                                 linha.w - AJ_PAD * 2.0f - cauda - 28.0f);
  txt_desenhar_alpha(rot, linha.x + AJ_PAD, y + (AJ_LINHA_H - rot.h) * 0.5f, aTexto);
}

// COLLAPSIBLE GROUP: title and description on the left, chevron on the right.
// The icon changes direction with the state and is independent of the chosen font.
static void desenhaGrupo(int item, float y, float f, float dx, float aPag) {
  if (y + AJ_GRUPO_H < AJ_TOPO - 40.0f || y > AJ_BASE + 40.0f) return;
  float a = anim_clamp((y - (AJ_TOPO - 70.0f)) / 60.0f, 0.0f, 1.0f) * aPag;
  if (a <= 0.005f) return;
  GfxRect linha = { AJ_LISTA_X + dx, y, AJ_LISTA_W, AJ_GRUPO_H };
  int aberto = grupoAberto[secDoItem[item]] == item;
  int emFoco = (f > 0.5f);
  desenhaSuperficie(linha, 12.0f / AJ_GRUPO_H, f, a);
  { int c1 = emFoco ? AJ_TEXTO_ESCURO : 240;
    int c2 = emFoco ? AJ_TEXTO_ESCURO2 : 168;
    float xDir = linha.x + linha.w - AJ_PAD;
    float larg;
    gfx_icone((GfxRect){ xDir - 28.0f, y + (AJ_GRUPO_H - 28.0f) * 0.5f,
                          28.0f, 28.0f },
              aberto ? "aj_chevron-down" : "aj_chevron-right",
              c1 / 255.0f, c1 / 255.0f, c1 / 255.0f, a);
    // THE BLOCK'S ICON (Lucide, TELA[]): it, and not the row, says the
    // family of the options inside. Same side as the category column's (32)
    // and the same ink as the title, to read together with it over the light focus.
    float tx = linha.x + AJ_PAD;
    if (TELA[item].icone) {
      float ci = emFoco ? (focoEscuro() ? 0.10f : 1.0f) : 0.86f;
      gfx_icone((GfxRect){ tx, y + (AJ_GRUPO_H - AJ_IDX_ICONE) * 0.5f,
                           AJ_IDX_ICONE, AJ_IDX_ICONE },
                TELA[item].icone, ci, ci, ci, a);
      tx += AJ_IDX_ICONE + 20.0f;
    }
    larg = xDir - 28.0f - 28.0f - tx;
    { TxtLinha t = txt_linha_corta(TXT_CALLOUT, TELA[item].titulo, c1, c1, c1, 255, larg);
      txt_desenhar_alpha(t, tx, y + 16.0f, a); }
    { TxtLinha t = txt_linha_corta(TXT_CAPTION, TELA[item].sub, c2, c2, c2, 255, larg);
      txt_desenhar_alpha(t, tx, y + 58.0f, a); } }
}

// The link's QR opens the activation page on the phone. The address and the code
// also stay legible for those who prefer to type them. As on the login screen,
// the QR uses NEAREST and a light background with a quiet zone.
static GLuint texQrVin;
static char   qrVinDe[256];

static void qrVinTex(const char *texto) {
  Qr q; int lado, x, y; unsigned char *px;
  if (!texto || !texto[0]) return;
  if (!strcmp(qrVinDe, texto) && texQrVin) return;
  if (!qr_gerar(&q, texto)) return;
  lado = q.lado + 8;                    // 4 modulos de silencio por lado
  px = (unsigned char *)malloc((size_t)lado * lado * 3);
  if (!px) return;
  memset(px, 255, (size_t)lado * lado * 3);
  for (y = 0; y < q.lado; y++)
    for (x = 0; x < q.lado; x++)
      if (qr_modulo(&q, x, y)) {
        size_t i = ((size_t)(y + 4) * lado + (x + 4)) * 3;
        px[i] = px[i + 1] = px[i + 2] = 0;
      }
  if (!texQrVin) glGenTextures(1, &texQrVin);
  glBindTexture(GL_TEXTURE_2D, texQrVin);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, lado, lado, 0, GL_RGB,
               GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  free(px);
  snprintf(qrVinDe, sizeof qrVinDe, "%s", texto);
}

static void desenhaVinculo(const char *servico, const char *codigo,
                           const char *endereco, const char *falha, int esperando) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  int comCodigo = !(falha && falha[0]) && codigo && codigo[0];
  float altura = comCodigo ? 570.0f : 310.0f;
  GfxRect cartao = { (NV_TELA_W - 1080.0f) * 0.5f,
                     (NV_TELA_H - altura) * 0.5f, 1080.0f, altura };
  TxtLinha l;
  char t[80];
  float y = cartao.y + 46.0f;
  // The background now already comes blurred; the veil separates the layers and the solid card
  // guarantees clean reading for the code the person transcribes on their phone.
  gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, 0.68f);
  gfx_cor(cartao, 0.045f, NV_COR_FUNDO_R, NV_COR_FUNDO_G, NV_COR_FUNDO_B, 1.0f);

  snprintf(t, sizeof t, i18n("Conectar %s"), i18n(servico));
  l = txt_linha(TXT_TITULO2, t, 255, 255, 255, 255);
  txt_desenhar(l, cartao.x + (cartao.w - l.w) * 0.5f, y);
  y += 102.0f;

  if (falha && falha[0]) {
    l = txt_linha_corta(TXT_BODY, falha, 236, 108, 108, 255,
                        cartao.w - 100.0f);
    txt_desenhar(l, cartao.x + (cartao.w - l.w) * 0.5f, y);
    y += 68.0f;
    l = txt_linha(TXT_CAPTION, "OK para tentar de novo · Voltar para fechar",
                  150, 152, 160, 255);
    txt_desenhar(l, cartao.x + (cartao.w - l.w) * 0.5f, y);
    return;
  }
  if (!codigo || !codigo[0]) {
    l = txt_linha(TXT_HEADLINE, "Preparando o código…", 210, 212, 220, 255);
    txt_desenhar(l, cartao.x + (cartao.w - l.w) * 0.5f, y);
    return;
  }

  // QR on the LEFT, instructions on the RIGHT. Pointing the camera opens the
  // activation page; the code stays large alongside because the page asks for it
  // next — without it visible the QR would be of no use.
  { float qLado = 280.0f;
    float qx = cartao.x + 72.0f, qy = cartao.y + 142.0f;
    float tx = cartao.x + 420.0f, ty = qy + 3.0f;
    float textoW = cartao.x + cartao.w - 56.0f - tx;
    char enderecoVisivel[200];
    const char *enderecoCurto = endereco && endereco[0] ? endereco : "-";
    if (!strncmp(enderecoCurto, "https://", 8)) enderecoCurto += 8;
    else if (!strncmp(enderecoCurto, "http://", 7)) enderecoCurto += 7;
    snprintf(enderecoVisivel, sizeof enderecoVisivel, "%s", enderecoCurto);
    // For Simkl the QR receives the full URL, which already fills in the code. Alongside
    // appears only the address that the person can type manually.
    { char *consulta = strchr(enderecoVisivel, '?');
      if (consulta) *consulta = 0; }
    qrVinTex(endereco);
    if (texQrVin) {
      GfxRect moldura = { qx - 16.0f, qy - 16.0f, qLado + 32.0f, qLado + 32.0f };
      GfxRect rq = { qx, qy, qLado, qLado };
      gfx_cor(moldura, 0.06f, 1.0f, 1.0f, 1.0f, 1.0f);
      gfx_tex_aspect_atual = 0.0f;   // 1:1, sem recorte
      gfx_rect(rq, texQrVin, GFX_SNAP, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0, 1.0f);
    }
    l = txt_linha(TXT_BODY, "No celular, abra:", 176, 178, 186, 255);
    txt_desenhar(l, tx, ty);
    ty += 45.0f;
    l = txt_linha_corta(TXT_HEADLINE, enderecoVisivel,
                        255, 255, 255, 255, textoW);
    txt_desenhar(l, tx, ty);
    ty += 86.0f;
    l = txt_linha(TXT_BODY, "e informe o código:", 176, 178, 186, 255);
    txt_desenhar(l, tx, ty);
    ty += 50.0f;
    // Letter spacing: a short code without tracking reads as a word,
    // and the person transcribes it wrongly.
    txt_tracking(TXT_TITULO3, codigo, 255, 255, 255, tx, ty, 1.0f, 8.0f); }

  if (esperando) {
    l = txt_linha(TXT_CAPTION, "Aguardando a autorização…", 150, 152, 160, 255);
    txt_desenhar(l, (NV_TELA_W - l.w) * 0.5f, cartao.y + cartao.h - 60.0f);
  }
}


// List of a row's choices. The selection is only applied on OK: Back leaves
// without changing the setting, including in selectors with many languages.
static void desenhaEscolha(void) {
  int n = nValores(escolhaOp);
  int vis = n < AJ_ESCOLHA_VISIVEIS ? n : AJ_ESCOLHA_VISIVEIS;
  float altura = 146.0f + vis * 74.0f + 64.0f;
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  GfxRect cartao = { (NV_TELA_W - 760.0f) * 0.5f,
                     (NV_TELA_H - altura) * 0.5f, 760.0f, altura };
  char titulo[192];
  int i;
  gfx_cor(tela, 0, 0, 0, 0, 0.68f);
  gfx_cor(cartao, 28.0f / altura, 0.105f, 0.105f, 0.11f, 1.0f);
  gfx_rect(cartao, 0, GFX_ANEL, 0, 0.002f, 0,
           28.0f / altura, 0.44f, 0.44f, 0.46f, 0.52f);
  snprintf(titulo, sizeof titulo, i18n("Escolha %s"), i18n(OPCOES[escolhaOp].rotulo));
  { TxtLinha t = txt_linha_corta(TXT_TITULO2, titulo, 250, 250, 250, 255,
                                 cartao.w - 96.0f);
    txt_desenhar(t, cartao.x + 48.0f, cartao.y + 45.0f); }
  for (i = 0; i < vis; i++) {
    int pos = escolhaTopo + i;
    int selecionado = valor[escolhaOp] == pos;
    int foco = escolhaFoco == pos;
    const char *nome = escolhaOp == AJ_LEG_LINGUA || escolhaOp == AJ_AUD_LINGUA
                     ? V_LINGUA[pos] : OPCOES[escolhaOp].valores[pos];
    GfxRect linha = { cartao.x + 34.0f, cartao.y + 133.0f + i * 74.0f,
                      cartao.w - 68.0f, 64.0f };
    float tx = linha.x + 34.0f;
    int cor = foco ? 22 : 238;
    gfx_cor(linha, 0.5f, foco ? 0.97f : selecionado ? 0.23f : 0.15f,
            foco ? 0.97f : selecionado ? 0.23f : 0.15f,
            foco ? 0.97f : selecionado ? 0.23f : 0.15f, 1.0f);
    { TxtLinha t = txt_linha_corta(TXT_CALLOUT, nome ? nome : "", cor, cor, cor, 255,
                                   linha.w - (tx - linha.x) - 72.0f);
      txt_desenhar(t, tx, linha.y + (linha.h - t.h) * 0.5f); }
    if (selecionado) {
      TxtLinha check = txt_linha(TXT_CALLOUT, "✓", foco ? 24 : 214,
                                 foco ? 24 : 214, foco ? 24 : 214, 255);
      txt_desenhar(check, linha.x + linha.w - 48.0f,
                   linha.y + (linha.h - check.h) * 0.5f);
    }
  }
  { TxtLinha dica = txt_linha(TXT_CAPTION,
                               "↑ ↓ Navegar   OK Selecionar   Voltar Fechar",
                               156, 157, 162, 255);
    txt_desenhar(dica, cartao.x + (cartao.w - dica.w) * 0.5f,
                 cartao.y + altura - 43.0f); }
  if (n > AJ_ESCOLHA_VISIVEIS) {
    char conta[48];
    snprintf(conta, sizeof conta, i18n("%d de %d"), escolhaFoco + 1, n);
    TxtLinha t = txt_linha(TXT_CAPTION, conta, 156, 157, 162, 255);
    txt_desenhar(t, cartao.x + cartao.w - 46.0f - t.w,
                 cartao.y + 97.0f);
  }
}

static void desenhaFavoritos(void) {
  int n = ling_favorito_n() + 2;
  int vis = n < AJ_ESCOLHA_VISIVEIS ? n : AJ_ESCOLHA_VISIVEIS;
  float altura = 146.0f + vis * 74.0f + 64.0f;
  GfxRect tela = {0, 0, NV_TELA_W, NV_TELA_H};
  GfxRect cartao = {(NV_TELA_W - 800.0f) * 0.5f,
                    (NV_TELA_H - altura) * 0.5f, 800.0f, altura};
  gfx_cor(tela, 0, 0, 0, 0, 0.68f);
  gfx_cor(cartao, 28.0f / altura, 0.105f, 0.105f, 0.11f, 1.0f);
  gfx_rect(cartao, 0, GFX_ANEL, 0, 0.002f, 0,
           28.0f / altura, 0.44f, 0.44f, 0.46f, 0.52f);
  TxtLinha titulo = txt_linha(TXT_TITULO2, i18n("Idiomas favoritos das legendas"),
                              250, 250, 250, 255);
  txt_desenhar(titulo, cartao.x + 48.0f, cartao.y + 45.0f);
  for (int i = 0; i < vis; i++) {
    int pos = favoritosTopo + i;
    int foco = pos == favoritosFoco;
    int selecionado = pos == 0 ? favoritosTemp < 0 :
                      pos == n - 1 ? 0 :
                      favoritosTemp >= 0 && (favoritosTemp & (1 << (pos - 1)));
    const char *nome = pos == 0 ? i18n("Todos os idiomas") :
                       pos == n - 1 ? i18n("Concluir") :
                       i18n(ling_nome(ling_favorito_codigo(pos - 1)));
    GfxRect linha = {cartao.x + 34.0f, cartao.y + 133.0f + i * 74.0f,
                     cartao.w - 68.0f, 64.0f};
    int cor = foco ? 22 : 238;
    gfx_cor(linha, 0.5f, foco ? 0.97f : selecionado ? 0.23f : 0.15f,
            foco ? 0.97f : selecionado ? 0.23f : 0.15f,
            foco ? 0.97f : selecionado ? 0.23f : 0.15f, 1.0f);
    TxtLinha t = txt_linha_corta(TXT_CALLOUT, nome, cor, cor, cor, 255,
                                 linha.w - 120.0f);
    txt_desenhar(t, linha.x + 34.0f, linha.y + (linha.h - t.h) * 0.5f);
    if (selecionado) {
      TxtLinha check = txt_linha(TXT_CALLOUT, "✓", foco ? 24 : 214,
                                 foco ? 24 : 214, foco ? 24 : 214, 255);
      txt_desenhar(check, linha.x + linha.w - 48.0f,
                   linha.y + (linha.h - check.h) * 0.5f);
    }
  }
  char conta[48];
  snprintf(conta, sizeof conta, i18n("%d de %d"), favoritosFoco + 1, n);
  TxtLinha c = txt_linha(TXT_CAPTION, conta, 156, 157, 162, 255);
  txt_desenhar(c, cartao.x + cartao.w - 46.0f - c.w, cartao.y + 97.0f);
  TxtLinha dica = txt_linha(TXT_CAPTION,
                             i18n("OK marcar · Concluir salvar · Voltar cancelar"),
                             156, 157, 162, 255);
  txt_desenhar(dica, cartao.x + (cartao.w - dica.w) * 0.5f,
               cartao.y + altura - 43.0f);
}

// --- SECTION TABS -----------------------------------------------------------
// Always visible and scrolled to the active category. The TV remote has no
// PgUp/PgDn; left/right run through the tabs without losing the current category.
static void desenhaIndice(void) {
  static float deslocamento;
  GfxRect lado = { AJ_SIDE_X, AJ_SIDE_Y, AJ_SIDE_W, AJ_SIDE_H };
  const float topo = AJ_SIDE_Y + (ajustes_estilo16() ? 120.0f : 150.0f),
              base = AJ_SIDE_Y + AJ_SIDE_H - 70.0f;
  const float linhaIdx = ajustes_estilo16() ? 68.0f : AJ_SIDE_LINHA;
  float ar, ag, ab;
  int s;
  ajustes_acento(&ar, &ag, &ab);
  if (ajustes_fundo_oled()) {
    // OLED: solid dark column, same surface as the options card.
    gfx_cor(lado, 34.0f / lado.w, 0.075f, 0.078f, 0.086f, 1.0f);
    gfx_rect(lado, 0, GFX_ANEL, 0, 0.0025f, 0, 34.0f / lado.w, 1.0f, 1.0f, 1.0f, 0.08f);
  } else {
    // Frosted glass: a light veil over the blurred background plus a thin rim.
    gfx_cor(lado, 34.0f / lado.w, 0.78f, 0.80f, 0.84f, 0.20f);
    gfx_rect(lado, 0, GFX_ANEL, 0, 0.0025f, 0, 34.0f / lado.w, 1.0f, 1.0f, 1.0f, 0.22f);
  }
  // 1.6: a smaller "Settings" title so all ten categories fit without scrolling.
  { TxtLinha t = txt_linha_corta(ajustes_estilo16() ? TXT_TITULO2 : TXT_TITULO1,
                                 i18n("Ajustes"), 250, 250, 252, 255, AJ_SIDE_W - 60.0f);
    txt_desenhar(t, AJ_SIDE_X + 30.0f, AJ_SIDE_Y + (ajustes_estilo16() ? 34.0f : 36.0f)); }
  { float yAtual = secAtual * linhaIdx;
    if (yAtual - deslocamento < 0.0f) deslocamento = yAtual;
    if (yAtual + linhaIdx - deslocamento > base - topo)
      deslocamento = yAtual + linhaIdx - (base - topo); }
  gfx_recorte(AJ_SIDE_X, topo - 4.0f, AJ_SIDE_W, base - topo + 8.0f);
  for (s = 0; s < nSecoes; s++) {
    const Item *sec = &TELA[secIni[s]];
    GfxRect r = { AJ_SIDE_X + 14.0f, topo + s * linhaIdx - deslocamento,
                  AJ_SIDE_W - 28.0f, linhaIdx - 8.0f };
    int atual = (s == secAtual);
    int emFoco = (atual && focoIndice && !focoBusca);
    int c = emFoco ? AJ_TEXTO_ESCURO : 244;
    float ci = emFoco ? (focoEscuro() ? 0.08f : 1.0f) : 0.96f;
    GfxRect ic = { r.x + 22.0f, r.y + (r.h - AJ_IDX_ICONE) * 0.5f,
                   AJ_IDX_ICONE, AJ_IDX_ICONE };
    float tx = ic.x + AJ_IDX_ICONE + 20.0f;
    TxtLinha t;
    if (r.y + r.h < topo || r.y > base) continue;
    if (emFoco) gfx_cor(r, 0.5f, ar, ag, ab, 1.0f);
    else if (atual) gfx_cor(r, 0.5f, 1.0f, 1.0f, 1.0f, 0.16f);
    gfx_icone(ic, sec->icone, ci, ci, ci, 1.0f);
    t = txt_linha_corta(TXT_CALLOUT, sec->titulo, c, c, c, 255, r.x + r.w - 18.0f - tx);
    txt_desenhar(t, tx, r.y + (r.h - t.h) * 0.5f);
  }
  gfx_sem_recorte();
  // SEARCH: a round magnifier at the top right of the column, focused from
  // the first category with up.
  { GfxRect b = { AJ_SIDE_X + AJ_SIDE_W - 92.0f, AJ_SIDE_Y + 26.0f, 64.0f, 64.0f };
    int f = focoIndice && focoBusca;
    float ci = f ? (focoEscuro() ? 0.08f : 1.0f) : 0.96f;
    if (f) gfx_cor(b, 0.5f, ar, ag, ab, 1.0f);
    else gfx_cor(b, 0.5f, 1.0f, 1.0f, 1.0f, 0.10f);
    gfx_icone((GfxRect){ b.x + 16.0f, b.y + 16.0f, 32.0f, 32.0f }, "menu_search", ci, ci, ci, 1.0f); }
  { const char *controle = focoIndice && focoBusca ? i18n("OK   Buscar nos ajustes · ↓   Categorias")
                        : focoIndice ? i18n("↑ ↓   Escolher categoria · →   Entrar")
                        : emEdicao ? i18n("← →   Alterar o valor · OK   Confirmar")
                        : i18n("↑ ↓   Navegar · ←   Categorias");
    TxtLinha dica = txt_linha_corta(TXT_CAPTION, controle, 226, 228, 234, 255,
                                    AJ_SIDE_W - 60.0f);
    txt_desenhar(dica, AJ_SIDE_X + 30.0f, AJ_SIDE_Y + AJ_SIDE_H - 50.0f); }
}

// --- FOLHA "ORDENAR E ATIVAR FILEIRAS" --------------------------------------
#define AJ_FIL_W      1480.0f
#define AJ_FIL_H       920.0f
#define AJ_FIL_Y        80.0f
#define AJ_FIL_LINHA    76.0f
#define AJ_FIL_LGAP      6.0f
// SIX, and not seven. The row grew to 76 to fit the addon name under the
// title — seven rows of 76 would end at y+578 and the card starts at y+684.
#define AJ_FIL_VIS       6      // linhas desenhadas por vez

// The four columns, in x relative to the card. The first is the MOVE HANDLE: it is
// on it that OK picks up and drops the row.
static const struct { float x, w; const char *cabec; } AJ_FIL_COL[AJ_FIL_CAMPOS] = {
  {   40.0f, 600.0f, "Fileira"  },
  {  670.0f, 190.0f, "Estado"   },
  {  880.0f, 250.0f, "Card"     },
  { 1150.0f, 250.0f, "Tamanho"  },
};

// WHY THIS ROW DOES NOT CHOOSE THE CARD SHAPE. Saying "Fixo" and leaving the
// person pressing OK with no effect is the same defect as the inactive rows of the main
// list: the dependency has to stay visible.
static const char *motivoFormaFixa(const char *chave) {
  if (!strcmp(chave, "continue_watching"))
    return "A forma desta fileira vem de Estilo do \"Continuar assistindo\".";
  if (!strcmp(chave, "social_activity"))
    return "O feed dos amigos usa o card com o nome de quem assistiu.";
  if (!strncmp(chave, "collection_", 11))
    return "Um grupo de coleções mostra atalhos para catálogos, não títulos.";
  return "A forma desta fileira não é escolhida aqui.";
}

// PREVIEW OF THE CARD SHAPES, drawn with the REAL MEASUREMENTS.
//
// The "Card" column offers seven names and the "Tamanho" one three names, and nothing said
// what each does to the row — "Coleção" and "Serviço" are both landscape
// art, and the difference between them is only size. The owner's request: "put more
// information, images and svg on each card type in the row that has no
// info, and on the size too".
//
// The numbers below are the SAME as home.c's (larguraDe/alturaDe), scaled down by
// a single factor — and so the preview shows the proportion AND the size
// difference between the shapes, which is exactly what the name does not say. If home.c
// changes a measurement, this preview starts to lie; the table cites the source so that
// whoever touches it there knows there is a second place.
static const struct { float w, h; } AJ_FIL_FORMA[FIL_TIPO_N] = {
  { 212.0f, 322.0f },   // AUTO     — desenhado como fantasma, ver abaixo
  { 212.0f, 322.0f },   // CARTAZ   — NV_CARD_W x NV_CARD_H
  { NV_DESTAQUE_EDITORIAL_W, NV_DESTAQUE_EDITORIAL_H }, // DESTAQUE — 16:9
  { 480.0f, 270.0f },   // COLECAO
  { 360.0f, 203.0f },   // SERVICO
  { 212.0f, 320.0f },   // TOP10
  { NV_DESTAQUE_QUADRADO_W, NV_DESTAQUE_QUADRADO_H }, // DESTAQUE 4:3
};

// One sentence per shape. It says what the shape IS and what it is for, not what it is called.
static const char *aj_fil_forma_ajuda(int t) {
  switch (t) {
    case FIL_TIPO_CARTAZ:   return i18n("Cartaz em pé 2:3, o mesmo das fileiras de catálogo.");
    case FIL_TIPO_DESTAQUE: return i18n("Arte deitada panorâmica 16:9, como a faixa Destaques.");
    case FIL_TIPO_COLECAO:  return i18n("Arte deitada média: cabe mais que a grande e ainda mostra o cenário.");
    case FIL_TIPO_SERVICO:  return i18n("Arte deitada compacta: a que cabe mais títulos por fileira.");
    case FIL_TIPO_TOP10:    return i18n("Cartaz com o número do ranking ao lado, como no Top 10.");
    case FIL_TIPO_DESTAQUE_QUADRADO:
      return i18n("Arte maior em 4:3: recorta a capa para preencher todo o card.");
    default:                return i18n("O app escolhe pela fileira: retomada e coleções já têm forma própria.");
  }
}

// The drawing of ONE shape, at the given scale. `foco` lights it up; `fantasma` (ghost) is the
// AUTOMATICO, which has no shape of its own — two overlapping silhouettes say
// "it depends" better than any old rectangle with a label.
static void desenhaForma(float x, float yBase, int tipo, float esc, int aceso,
                         float ar, float ag, float ab) {
  float w = AJ_FIL_FORMA[tipo].w * esc, h = AJ_FIL_FORMA[tipo].h * esc;
  float raio = 10.0f * esc;
  GfxRect r = { x, yBase - h, w, h };
  if (tipo == FIL_TIPO_AUTO) {
    GfxRect deitado = { x, yBase - AJ_FIL_FORMA[FIL_TIPO_SERVICO].h * esc,
                        AJ_FIL_FORMA[FIL_TIPO_SERVICO].w * esc,
                        AJ_FIL_FORMA[FIL_TIPO_SERVICO].h * esc };
    gfx_cor(deitado, raio / deitado.h, 0.62f, 0.65f, 0.72f, aceso ? 0.45f : 0.22f);
    r.w = AJ_FIL_FORMA[FIL_TIPO_CARTAZ].w * esc * 0.7f;
    gfx_cor(r, raio / r.h, aceso ? ar : 0.72f, aceso ? ag : 0.74f,
            aceso ? ab : 0.80f, aceso ? 0.9f : 0.5f);
    return;
  }
  gfx_cor(r, raio / h, aceso ? ar : 0.55f, aceso ? ag : 0.57f, aceso ? ab : 0.63f,
          aceso ? 1.0f : 0.55f);
  if (tipo == FIL_TIPO_TOP10) {
    // The numeral IS the shape: the Top 10 draws the poster offset with the number
    // behind. Without it the Top 10 preview is the same as the poster's.
    TxtLinha num = txt_linha(TXT_TITULO1, "1", aceso ? 250 : 170,
                             aceso ? 250 : 172, aceso ? 252 : 180, 255);
    txt_desenhar_alpha(num, x - num.w * 0.42f, yBase - h * 0.58f,
                       aceso ? 0.95f : 0.5f);
  }
}

static void desenhaFileiras(void) {
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  GfxRect cartao = { (NV_TELA_W - AJ_FIL_W) * 0.5f, AJ_FIL_Y, AJ_FIL_W, AJ_FIL_H };
  int n, lim = fil_limite();
  int i, vis;
  float cx = cartao.x, y, filCabecY;
  TxtLinha l;
  char buf[160];
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);

  filMontarLista();
  n = filListaN;

  // The background already comes blurred, the top bar included. Darkening without erasing it
  // keeps the screen's context; the card protects the four text columns.
  gfx_cor(tela, 0.0f, 0.0f, 0.0f, 0.0f, 0.68f);
  // FLOATING CARD in the "new look" (menu.c, 21/09/2026): 28 px corners
  // by the shorter side (the height), translucent background — the 0.92 veil behind already
  // erases the list — and ONE diffuse light in the accent colour from the top-left
  // corner, pinned to the card's corners (GFX_LUZ).
  gfx_cor(cartao, 28.0f / AJ_FIL_H, 0.055f, 0.058f, 0.068f, 0.94f);
  gfx_luz_canto(cartao, 28.0f / AJ_FIL_H, AJ_FIL_H * 0.1f, -AJ_FIL_H * 0.1f, AJ_FIL_H * 0.65f, ar, ag, ab, 0.22f);

  // STACKED BY MEASURED HEIGHT, and not by fixed offsets: the height of
  // a row depends on the style, the scale and the language, and only txt_linha knows.
  { float hy = cartao.y + 30.0f;
    l = txt_linha(TXT_TITULO2, "Fileiras da Home", 255, 255, 255, 255);
    txt_desenhar(l, cx + 40.0f, hy);
    hy += l.h + 8.0f;
    l = txt_linha(TXT_MINI, "Vale só nesta TV e neste perfil · não altera a Home dos outros aparelhos",
                  150, 153, 162, 255);
    txt_desenhar(l, cx + 40.0f, hy);
    hy += l.h + 14.0f;

    // TAB BAR. Two pills with the count: "Na Home 14 de 16" says at
    // once what is in use and the limit; "Fora da Home 178" says the size
    // of the rest. The active one is light; the other, dimmed; the ring only when the bar
    // has focus.
    { float bx = cx + 40.0f, bh = 44.0f;
      int t;
      for (t = 0; t < 2; t++) {
        int ativa = (filAba == t);
        if (t == 0) snprintf(buf, sizeof buf, i18n("Na Home  %d de %d"), fil_n_na_home(), lim);
        else        snprintf(buf, sizeof buf, i18n("Fora da Home  %d"), fil_n() - fil_n_na_home() - fil_n_fila());
        { int emFoco = (filNaBarra && ativa);
          int ct = emFoco ? AJ_TEXTO_ESCURO : (ativa ? 255 : 170);
          l = txt_linha(TXT_CALLOUT, buf, ct, emFoco || ativa ? ct : 173,
                        emFoco || ativa ? ct : 182, 255);
          GfxRect pil = { bx, hy, l.w + 44.0f, bh };
          // Focus = pill in the accent colour with dark text; active without focus =
          // light surface; the other, dimmed. No ring (see desenhaLinha).
          if (emFoco) {
            GfxRect luz = { pil.x - bh * 0.9f, pil.y - bh * 0.9f, pil.w + bh * 1.8f, bh * 2.8f };
            gfx_rect(luz, 0, GFX_SOMBRA, 1.0f, 0, 0, 0.5f, ar, ag, ab, 0.35f);
            gfx_cor(pil, NV_RAIO_PILL, ar, ag, ab, 1.0f);
          }
          else gfx_cor(pil, NV_RAIO_PILL, NV_COR_FOCO_R, NV_COR_FOCO_G, NV_COR_FOCO_B,
                       ativa ? 0.95f : 0.30f);
          txt_desenhar(l, pil.x + 22.0f, pil.y + (bh - l.h) * 0.5f);
          bx += pil.w + 14.0f; }
      }
      // Queue, when there is one: a number beside the tabs, so it is not a surprise.
      if (fil_n_fila() > 0) {
        snprintf(buf, sizeof buf, fil_n_fila() == 1 ? i18n("%d na fila") : i18n("%d na fila"), fil_n_fila());
        l = txt_linha(TXT_CAPTION, buf, 226, 186, 108, 255);
        txt_desenhar(l, bx + 8.0f, hy + (bh - l.h) * 0.5f);
      }
      hy += bh + 12.0f; }
    filCabecY = hy; }

  if (n < 1 && filAba == 0) {
    l = txt_linha(TXT_HEADLINE, "Nenhuma fileira ligada", 222, 224, 232, 255);
    txt_desenhar(l, cx + 40.0f, filCabecY + 40.0f);
    txt_bloco(TXT_CAPTION,
              "Vá para a aba \"Fora da Home\" (↑ e depois →) e aperte OK numa fileira para adicioná-la.",
              183, 186, 194, cx + 40.0f, filCabecY + 88.0f, AJ_FIL_W - 80.0f, 34, 1, 3);
  } else if (n < 1) {
    l = txt_linha(TXT_HEADLINE, "Tudo o que o app conhece já está na Home", 222, 224, 232, 255);
    txt_desenhar(l, cx + 40.0f, filCabecY + 40.0f);
    txt_bloco(TXT_CAPTION,
              "As fileiras aparecem aqui depois que o app lê os catálogos dos seus addons. "
              "Abra a Home, espere o catálogo carregar e volte a esta tela.",
              183, 186, 194, cx + 40.0f, filCabecY + 88.0f, AJ_FIL_W - 80.0f, 34, 1, 3);
  }

  // HOW MANY ROWS FIT, measured in the space left between the column
  // header and the footer card — and not a hard-coded number. The tab bar
  // pushed the list ~60 px down, and with the fixed 6 the sixth row fell
  // on top of the card and the button (seen in the review capture).
  { float topoLista = filCabecY + 34.0f;
    float fimLista  = cartao.y + AJ_FIL_H - 232.0f - 8.0f - (52.0f + 8.0f);
    vis = (int)((fimLista - topoLista) / (AJ_FIL_LINHA + AJ_FIL_LGAP));
    if (vis < 3) vis = 3; }

  { int max = n + (filAba == 1 ? 1 : 0);
    if (filFoco > max) filFoco = max; }
  if (filFoco < 0) filFoco = 0;
  if (filFoco < filTopo) filTopo = filFoco;
  if (filFoco >= filTopo + vis) filTopo = filFoco - vis + 1;
  if (filTopo > n - vis) filTopo = n - vis;
  if (filTopo < 0) filTopo = 0;

  // Column header. On the "Fora" tab there is only the row column and the action.
  if (n > 0) {
    if (filAba == 0)
      for (i = 0; i < AJ_FIL_CAMPOS; i++) {
        l = txt_linha(TXT_MINI, AJ_FIL_COL[i].cabec, 148, 151, 160, 255);
        txt_desenhar(l, cx + AJ_FIL_COL[i].x, filCabecY);
      }
    else {
      l = txt_linha(TXT_MINI, "Fileira", 148, 151, 160, 255);
      txt_desenhar(l, cx + AJ_FIL_COL[0].x, filCabecY);
      l = txt_linha(TXT_MINI, "Addon", 148, 151, 160, 255);
      txt_desenhar(l, cx + AJ_FIL_COL[1].x, filCabecY);
    }
  }

  y = filCabecY + 34.0f;
  for (i = filTopo; i < n && i < filTopo + vis; i++) {
    int idx = filLista[i];
    GfxRect linha = { cx + 24.0f, y, AJ_FIL_W - 48.0f, AJ_FIL_LINHA };
    float raio = 12.0f / AJ_FIL_LINHA;
    int foco = (i == filFoco && !filNaBarra);
    int naFila = (filAba == 0 && filSep >= 0 && i >= filSep);
    float aTexto = naFila ? 0.80f : 1.0f;
    int c = 234;
    gfx_cor(linha, raio, NV_COR_FOCO_R, NV_COR_FOCO_G, NV_COR_FOCO_B,
            filPegou && foco ? 1.0f : (foco ? 0.72f : 0.30f));

    // QUEUE SEPARATOR: from here on the rows wait for a slot.
    if (filAba == 0 && filSep >= 0 && i == filSep) {
      GfxRect corte = { cx + 24.0f, y - AJ_FIL_LGAP * 0.5f - 1.0f, AJ_FIL_W - 48.0f, 2.0f };
      gfx_cor(corte, 0.0f, 0.90f, 0.72f, 0.42f, 0.65f);
    }

    if (foco) {
      // THE RING MARKS THE COLUMN, not the row: it is the column that says what OK will
      // do. On the "Fora" tab there is only one action, and the ring takes the whole row — and
      // on the HIGHLIGHT too, which has no columns but a value.
      GfxRect cel = (filAba == 0 && idx != AJ_FIL_DESTAQUE)
        ? (GfxRect){ cx + AJ_FIL_COL[filCampo].x - 12.0f, y, AJ_FIL_COL[filCampo].w + 24.0f, AJ_FIL_LINHA }
        : linha;
      gfx_rect(cel, 0, GFX_ANEL, 0, NV_ANEL_FOCO / AJ_FIL_LINHA, 0, raio, ar, ag, ab, 1.0f);
    }

    // THE HIGHLIGHT ROW. Name on the left, source on the right, and the arrows hint
    // only when it is focused — the grammar of the main list's choice rows,
    // which is where the person learned that ← → change a value.
    if (idx == AJ_FIL_DESTAQUE) {
      { GfxRect ic = { cx + AJ_FIL_COL[0].x, y + (AJ_FIL_LINHA - 26.0f) * 0.5f, 26.0f, 26.0f };
        gfx_icone(ic, "aj_panel-top", 0.78f, 0.80f, 0.85f, 0.9f); }   // the one from "Mostrar destaque"
      l = txt_linha_corta(TXT_CALLOUT, i18n("Destaque do topo"), 234, 234, 234, 255,
                          AJ_FIL_COL[0].w - 38.0f);
      txt_desenhar(l, cx + AJ_FIL_COL[0].x + 38.0f, y + 8.0f);
      { TxtLinha sub = txt_linha_corta(TXT_MINI,
            i18n("O que aparece no destaque da Home"), 148, 151, 160, 255,
            AJ_FIL_COL[0].w - 38.0f);
        txt_desenhar_alpha(sub, cx + AJ_FIL_COL[0].x + 38.0f, y + 8.0f + l.h + 4.0f, 0.85f); }
      { float vw = AJ_FIL_COL[2].w + AJ_FIL_COL[3].w;
        l = txt_linha_corta(TXT_CALLOUT, heroFonteRotulo(), 220, 220, 220, 255, vw);
        txt_desenhar(l, cx + AJ_FIL_COL[2].x, y + (AJ_FIL_LINHA - l.h) * 0.5f); }
      if (foco) {
        l = txt_linha(TXT_MINI, i18n("← →  trocar"), 150, 214, 158, 255);
        txt_desenhar(l, cx + AJ_FIL_COL[1].x, y + (AJ_FIL_LINHA - l.h) * 0.5f);
      }
      y += AJ_FIL_LINHA + AJ_FIL_LGAP;
      continue;
    }

    { float tx = cx + AJ_FIL_COL[0].x;
      float tw = AJ_FIL_COL[0].w;
      // ORIGIN BADGE BEFORE THE NAME: an icon, because at 3 m two greys are
      // the same and the shape survives the language.
      { int orig = fil_linha_origem(idx);
        GfxRect ic = { tx, y + (AJ_FIL_LINHA - 26.0f) * 0.5f, 26.0f, 26.0f };
        gfx_icone(ic, fil_origem_icone(orig), 0.78f, 0.80f, 0.85f, aTexto * 0.9f);
        tx += 38.0f; tw -= 38.0f; }
      if (filPegou && foco) {
        TxtLinha m = txt_linha(TXT_CALLOUT, "\xe2\x87\x95", 250, 250, 252, 255);
        txt_desenhar(m, tx, y + (AJ_FIL_LINHA - m.h) * 0.5f);
        tx += m.w + 12.0f; tw -= m.w + 12.0f;
      }
      { const char *addon = fil_linha_addon(idx);
        l = txt_linha_corta(TXT_CALLOUT, fil_titulo(idx), c, c, c, 255, tw);
        txt_desenhar_alpha(l, tx, y + 8.0f, aTexto);
        // On tab 0 the addon goes under the title; on tab 1 it has its own column,
        // because it is the grouping — and the group header is the name change.
        if (filAba == 0 && addon[0]) {
          TxtLinha ad = txt_linha_corta(TXT_MINI, addon, 148, 151, 160, 255, tw);
          txt_desenhar_alpha(ad, tx, y + 8.0f + l.h + 4.0f, aTexto * 0.85f);
        }
      } }

    if (filAba == 0) {
      { const char *est = naFila ? "Na fila" : "Na Home";
        int er = naFila ? 226 : 150, eg = naFila ? 186 : 214, eb = naFila ? 108 : 158;
        // The "Estado" column is also the REMOVE action: with focus on it, it says so.
        if (foco && filCampo == 1) { est = "Remover"; er = 240; eg = 200; eb = 200; }
        l = txt_linha_corta(TXT_CALLOUT, est, er, eg, eb, 255, AJ_FIL_COL[1].w);
        txt_desenhar_alpha(l, cx + AJ_FIL_COL[1].x, y + (AJ_FIL_LINHA - l.h) * 0.5f, 1.0f); }
      { int aceita = fil_aceita_tipo(idx);
        const char *rot = aceita ? fil_tipo_rotulo(fil_linha_tipo(idx)) : "Fixo";
        int cc = aceita ? 220 : 150;
        l = txt_linha_corta(TXT_CALLOUT, rot, cc, cc, cc, 255, AJ_FIL_COL[2].w);
        txt_desenhar_alpha(l, cx + AJ_FIL_COL[2].x, y + (AJ_FIL_LINHA - l.h) * 0.5f, aTexto); }
      { l = txt_linha_corta(TXT_CALLOUT, fil_tam_rotulo(fil_linha_tam(idx)), 220, 220, 220, 255, AJ_FIL_COL[3].w);
        txt_desenhar_alpha(l, cx + AJ_FIL_COL[3].x, y + (AJ_FIL_LINHA - l.h) * 0.5f, aTexto); }
    } else {
      // GROUP: the addon name appears on the FIRST row of each block and vanishes
      // on the following ones — it is the grouping the person asked for, without spending a
      // header row on a list that is already long.
      const char *addon = fil_linha_addon(idx);
      const char *rot = addon[0] ? addon : i18n(fil_origem_rotulo(fil_linha_origem(idx)));
      int primeiro = !filForaAgrupada || (i == 0) ||
                     strcasecmp(fil_linha_addon(filLista[i - 1]), addon) != 0 ||
                     fil_linha_origem(filLista[i - 1]) != fil_linha_origem(idx);
      if (primeiro) {
        l = txt_linha_corta(TXT_CALLOUT, rot, 200, 203, 212, 255, AJ_FIL_COL[1].w + AJ_FIL_COL[2].w);
        txt_desenhar_alpha(l, cx + AJ_FIL_COL[1].x, y + (AJ_FIL_LINHA - l.h) * 0.5f, 1.0f);
      }
      { const char *acao = foco ? "OK  Adicionar à Home" : "";
        l = txt_linha(TXT_CALLOUT, acao, 150, 214, 158, 255);
        txt_desenhar_alpha(l, cx + AJ_FIL_COL[3].x, y + (AJ_FIL_LINHA - l.h) * 0.5f, 1.0f); }
    }
    y += AJ_FIL_LINHA + AJ_FIL_LGAP;
  }

  // Position in the list: with 200 rows the scroll bar would be 6 px.
  if (n > 0) {
    // THE HIGHLIGHT DOES NOT ENTER THE COUNT. It is in the list, but it is not a row:
    // saying "1 of 8" with the tab showing "7 of 7" would be two numbers of the same
    // set that do not match, and whoever reads believes the one that is nearest.
    int fileirasN = n - (filAba == 0 ? 1 : 0);
    if (filAba == 0 && filFoco == 0) snprintf(buf, sizeof buf, "%s", i18n("Destaque"));
    else if (filFoco >= n) snprintf(buf, sizeof buf, "%s", i18n("Botão"));
    else snprintf(buf, sizeof buf, i18n("%d de %d"),
                  filFoco + (filAba == 0 ? 0 : 1), fileirasN);
    l = txt_linha(TXT_CAPTION, buf, 156, 159, 168, 255);
    txt_desenhar(l, cx + AJ_FIL_W - 40.0f - l.w, filCabecY);
  }

  // BUTTONS at the end of the list, side by side. "Fora" tab: "Agrupar por addon" (the
  // grouped/alphabetical toggle) and "Atualizar tudo". "Na Home" tab: only
  // "Atualizar tudo" — there the order is the home's and the person is the one who arranges it.
  { float sy = y + 14.0f, bw = AJ_FIL_W - 48.0f, bx = cx + 24.0f;
    int nb = (filAba == 1) ? 2 : 1, b;
    float cada = (bw - (nb - 1) * 16.0f) / nb;
    for (b = 0; b < nb; b++) {
      int ehAgrupar = (filAba == 1 && b == 0);
      int pos = ehAgrupar ? n : (filAba == 1 ? n + 1 : n);
      int foco = (filFoco == pos && !filNaBarra);
      const char *rot = ehAgrupar ? (filForaAgrupada ? "Agrupado por addon · OK: lista alfabética"
                                                     : "Alfabética · OK: agrupar por addon")
                                  : "Atualizar tudo";
      GfxRect btn = { bx + b * (cada + 16.0f), sy, cada, 52.0f };
      // Focused button: filled with the accent colour, dark text, no ring.
      if (foco) gfx_cor(btn, 26.0f / cada, ar, ag, ab, 1.0f);
      else gfx_cor(btn, 26.0f / cada, NV_COR_FOCO_R, NV_COR_FOCO_G, NV_COR_FOCO_B, 0.30f);
      { int ct = foco ? AJ_TEXTO_ESCURO : 220;
        l = txt_linha(TXT_CALLOUT, rot, ct, ct, ct, 255); }
      txt_desenhar(l, btn.x + (btn.w - l.w) * 0.5f, btn.y + (btn.h - l.h) * 0.5f);
    } }

  // THE FOCUSED ROW'S CARD: which addon it came from, movie or series, and how many
  // titles it has NOW (omitted before the Home assembles — "0 titulos" would be
  // a lie about a row that may be full).
  if (n > 0 && filFoco >= 0 && filFoco < n && !filNaBarra &&
      filLista[filFoco] == AJ_FIL_DESTAQUE) {
    l = txt_linha_corta(TXT_CALLOUT, heroFonteRotulo(), 232, 234, 241, 255,
                        AJ_FIL_W - 80.0f);
    txt_desenhar(l, cx + 40.0f, cartao.y + AJ_FIL_H - 232.0f);
    l = txt_linha_corta(TXT_MINI,
        i18n("Automático usa os primeiros títulos do catálogo; o sorteio troca a cada abertura; uma fileira mostra os títulos dela."),
        170, 173, 182, 255, AJ_FIL_W - 80.0f);
    txt_desenhar(l, cx + 40.0f, cartao.y + AJ_FIL_H - 200.0f);
  } else if (n > 0 && filFoco >= 0 && filFoco < n && !filNaBarra) {
    int idx = filLista[filFoco];
    int orig = fil_linha_origem(idx);
    const char *addon = fil_linha_addon(idx);
    const char *cont  = fil_linha_conteudo(idx);
    int itens = fil_linha_itens(idx);
    char ficha[220];
    int k = snprintf(ficha, sizeof ficha, "%s", i18n(fil_origem_rotulo(orig)));
    if (addon && addon[0]) k += snprintf(ficha + k, sizeof ficha - (size_t)k, "  ·  %s", addon);
    if (cont && cont[0])   k += snprintf(ficha + k, sizeof ficha - (size_t)k, "  ·  %s", i18n(cont));
    if (itens >= 0)
      snprintf(ficha + k, sizeof ficha - (size_t)k,
               itens == 1 ? i18n("  ·  %d título") : i18n("  ·  %d títulos"), itens);
    l = txt_linha_corta(TXT_CALLOUT, ficha, 232, 234, 241, 255, AJ_FIL_W - 80.0f);
    txt_desenhar(l, cx + 40.0f, cartao.y + AJ_FIL_H - 232.0f);
    // THE SECOND LINE BELONGS TO THE FOCUSED COLUMN when it has something to explain. The
    // row's origin was already said in the line above (the label and the addon); with
    // focus on "Card" or "Tamanho" the question of whoever is there is a different one.
    { const char *frase = !strcmp(fil_chave(idx), FIL_AGENDA_CHAVE)
          ? (fil_linha_oculta(idx)
             ? "Próximos episódios das séries que você segue, numa linha do tempo. Começa desligada: OK põe na Home."
             : "Próximos episódios das séries que você segue, numa linha do tempo.")
          : !fil_eh_trakt(fil_chave(idx)) ? fil_origem_ajuda(orig)
          : fil_linha_oculta(idx)
          ? "Fileira do seu Trakt, direto da sua conta, sem addon. Começa desligada: OK põe na Home."
          : "Fileira do seu Trakt, direto da sua conta, sem addon.";
      if (filAba == 0 && !filPegou) {
        if (filCampo == 2)
          frase = fil_aceita_tipo(idx)
                ? aj_fil_forma_ajuda(fil_linha_tipo(idx))
                : "Esta fileira tem forma própria: ver a frase abaixo do nome.";
        else if (filCampo == 3)
          frase = "O fator vale sobre a medida do tipo, então a proporção do card não muda.";
      }
      l = txt_linha_corta(TXT_MINI, frase, 170, 173, 182, 255, AJ_FIL_W - 760.0f); }
    txt_desenhar(l, cx + 40.0f, cartao.y + AJ_FIL_H - 200.0f);
  }

  // THE PREVIEW OF THE FOCUSED COLUMN, in the free space to the right of the instructions.
  //
  // It only appears on the "Card" and "Tamanho" columns, which are the ones that offer a
  // choice without saying what it does. On the others the space stays empty on
  // purpose: drawing something there always would teach people to ignore the corner.
  if (filAba == 0 && !filPegou && !filNaBarra &&
      filFoco >= 0 && filFoco < n && filLista[filFoco] >= 0 &&
      (filCampo == 2 || filCampo == 3)) {
    int idx = filLista[filFoco];
    int aceita = fil_aceita_tipo(idx);
    int tipo = aceita ? fil_linha_tipo(idx) : FIL_TIPO_AUTO;
    int tam = fil_linha_tam(idx);
    // The strip starts after the instructions column (which takes ~700px) and
    // sets the shapes on a common baseline: it is the baseline that lets one compare
    // height between them, which is half the information.
    // BOTTOM RIGHT CORNER, which is the only free rectangle of the card: the card
    // takes the left just above, and of the four instruction lines the longest
    // ends 788px from the card's left edge. MEASURED on the capture,
    // not estimated — that is how the first two attempts came out on top of
    // the text.
    float px = cx + 850.0f, base = cartao.y + AJ_FIL_H - 24.0f;
    float esc = 0.19f;   // 322 (o card mais alto) x 0,19 = 61px
    int t;
    // ONLY THE CHOSEN ONE IS NAMED. Six labels side by side do not fit without
    // an ellipsis, and an ellipsis on a 9-character label teaches nothing — the
    // shapes explain themselves by the drawing, and the chosen one's name is already in the column.
    if (filCampo == 2) {
      float x = px;
      for (t = 0; t < FIL_TIPO_N; t++) {
        float w = AJ_FIL_FORMA[t].w * esc;
        desenhaForma(x, base, t, esc, t == tipo, ar, ag, ab);
        if (t == tipo) {
          TxtLinha rot = txt_linha(TXT_MINI, fil_tipo_rotulo(t), 236, 238, 243, 255);
          txt_desenhar(rot, x + (w - rot.w) * 0.5f,
                       base - AJ_FIL_FORMA[t].h * esc - rot.h - 6.0f);
        }
        x += w + 22.0f;
      }
    } else {
      // SIZE: the SAME shape three times, at the three factors. What changes is the
      // size, so showing three different shapes would be changing two things.
      float x = px;
      int formaBase = (aceita && tipo != FIL_TIPO_AUTO) ? tipo : FIL_TIPO_CARTAZ;
      for (t = 0; t < FIL_TAM_N; t++) {
        float e = esc * fil_tam_escala(t);
        float w = AJ_FIL_FORMA[formaBase].w * e;
        desenhaForma(x, base, formaBase, e, t == tam, ar, ag, ab);
        if (t == tam) {
          char rot[48];
          TxtLinha lr;
          snprintf(rot, sizeof rot, "%s  %.0f%%", i18n(fil_tam_rotulo(t)),
                   (double)(fil_tam_escala(t) * 100.0f));
          lr = txt_linha(TXT_MINI, rot, 236, 238, 243, 255);
          txt_desenhar(lr, x + (w - lr.w) * 0.5f,
                       base - AJ_FIL_FORMA[formaBase].h * e - lr.h - 6.0f);
        }
        x += w + 46.0f;
      }
    }
  }

  // THE INSTRUCTION, written on the screen: the pick-up-and-move gesture is not discovered
  // on its own on a D-pad, and it changes with the item in hand and with the tab.
  y = cartao.y + AJ_FIL_H - 168.0f;
  if (filPegou == 2) {
    txt_bloco(TXT_CAPTION,
              "↑ ↓  Mover o bloco do addon\n← →  Mover so a fileira\nOK  Soltar aqui\nVoltar  Cancelar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 4);
  } else if (filPegou) {
    txt_bloco(TXT_CAPTION,
              "↑ ↓  Mover a fileira\n← →  Mover o bloco do addon\nOK  Soltar aqui\nVoltar  Cancelar o movimento",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 4);
  } else if (filNaBarra) {
    txt_bloco(TXT_CAPTION, "← →  Trocar de aba\n↓  Voltar à lista\nVoltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 3);
  } else if (filFoco >= 0 && filFoco < n && filLista[filFoco] == AJ_FIL_DESTAQUE) {
    txt_bloco(TXT_CAPTION,
              "← →  Trocar o que aparece no destaque\n"
              "OK  Avançar para a próxima fonte\n"
              "↑ no topo  Abas\nVoltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 4);
  } else if (filAba == 1 && filFoco < n) {
    txt_bloco(TXT_CAPTION,
              "↑ ↓  Escolher fileira · segure para pular por letra\n"
              "OK  Adicionar à Home (entra na fila se a Home estiver cheia)\n"
              "↑ no topo  Abas\nVoltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 4);
  } else if ((filAba == 0 && filFoco == n) || (filAba == 1 && filFoco == n + 1)) {
    txt_bloco(TXT_CAPTION,
              "OK  Sincronizar a conta e refazer a Home agora (addons, coleções e fileiras)\nVoltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 2);
  } else if (filAba == 1 && filFoco == n) {
    txt_bloco(TXT_CAPTION, "OK  Alternar entre agrupado por addon e lista alfabética\nVoltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 2);
  } else {
    txt_bloco(TXT_CAPTION,
              "↑ ↓  Escolher fileira\n← →  Trocar de coluna\n"
              "OK  Pegar e mover (coluna Fileira) · Remover, trocar card e tamanho nas outras\n"
              "Voltar  Fechar",
              206, 209, 218, cx + 40.0f, y, AJ_FIL_W - 80.0f, 36, 1, 4);
    if (filFoco < n && filCampo == 2 && !fil_aceita_tipo(filLista[filFoco])) {
      // WIDTH UP TO THE STRIP OF SHAPES, and not the card's. The note sits at the same
      // height as the last instruction line ("Voltar Fechar", which is short) and,
      // with the full width, the two overlapped — visible in the album
      // capture. 800 px stop before the strip and after the instruction's text.
      l = txt_linha_corta(TXT_MINI, motivoFormaFixa(fil_chave(filLista[filFoco])),
                          176, 179, 188, 255, 800.0f);
      txt_desenhar(l, cx + 40.0f, cartao.y + AJ_FIL_H - 24.0f);
    }
  }

  // NOTICE ("Home cheia...", "Adicionada..."): a pill in the card's footer for
  // a few seconds. It is the visible answer to OK, which on the "Fora" tab changes
  // nothing in the row the person is looking at.
  if (filAviso[0] && SDL_GetTicks() < filAvisoAte) {
    l = txt_linha(TXT_CALLOUT, filAviso, 20, 22, 28, 255);
    { GfxRect pil = { cx + (AJ_FIL_W - l.w - 56.0f) * 0.5f, cartao.y + AJ_FIL_H - 84.0f, l.w + 56.0f, 48.0f };
      gfx_cor(pil, NV_RAIO_PILL, 0.96f, 0.86f, 0.52f, 0.96f);
      txt_desenhar(l, pil.x + 28.0f, pil.y + (pil.h - l.h) * 0.5f); }
  }
}

// PANEL OF THE "MEMORIA USADA POR IMAGENS" ROW: the number the row cuts is
// here whole, plus what it does not say on its own — how much the ceiling is, how much of the
// cache is what is ON SCREEN now, whether it has been evicting, and how the ceiling was
// chosen. Owner's request (16/09): "show the real value and not cut off, and
// put a chart and usage statistics beside it". Returns the height used.
//
// The numbers come from the cache itself (tex_estatisticas, tex_orcamento_info,
// tex_historico), not from calculations done here: if the cache changes its rule, the
// panel changes with it.
static float linhaStat(float x, float y, float w, const char *rot, const char *val) {
  TxtLinha r = txt_linha(TXT_CAPTION, rot, 156, 159, 168, 255);
  TxtLinha v = txt_linha_corta(TXT_CAPTION, val, 226, 228, 236, 255, w - r.w - 16.0f);
  txt_desenhar(r, x, y);
  txt_desenhar(v, x + w - v.w, y);
  return 34.0f;
}

// PRESSURE COLOUR of the cache: green with headroom, yellow near the ceiling, red
// pressed against it. Owner's request (16/09): the chart and the bar now say with
// colour what the number says with digits. The bands come from the behaviour measured
// in tex_cache.c: above ~90% the cache evicts on every new art (pressed against it),
// between 70 and 90 it still absorbs a screen of rows without evicting.
static void corPressao(float t, float *r, float *g, float *b) {
  if (t < 0.70f)      { *r = 0.24f; *g = 0.86f; *b = 0.52f; }   // #3ddc84
  else if (t < 0.90f) { *r = 0.96f; *g = 0.78f; *b = 0.30f; }   // ambar
  else                { *r = 0.93f; *g = 0.30f; *b = 0.30f; }   // vermelho
}

static float desenhaPainelImagens(float x, float y, float w) {
  float y0 = y;
  int itens = 0, pend = 0, quentes = 0, mb = 0, fixo = 0, slots = 0;
  long bytes = 0, bytesQ = 0, memTotal = 0, teto;
  long hist[120]; int nh, i;
  char a[96], b[96];
  tex_estatisticas(&itens, &pend, &bytes, &quentes, &bytesQ);
  tex_orcamento_info(&mb, &memTotal, &fixo, &slots);
  teto = tex_orcamento_bytes();
  if (teto <= 0) teto = 1;

  // 1. THE BAR: used over the ceiling, in the accent colour. The ceiling SHOWN is the
  // effective one (tex_orcamento_bytes), not the decided `mb`: on the retina Mac the
  // budget is mb x 4 and the row said "139 de 96 MB". On the TV the two are
  // the same.
  snprintf(a, sizeof a, i18n("%.1f de %d MB · %d%%"), bytes / 1048576.0,
           (int)(teto / 1048576), (int)(bytes * 100 / teto));
  y += linhaStat(x, y, w, i18n("Ocupado"), a);
  { GfxRect trilho = { x, y, w, 8.0f };
    float t = (float)bytes / (float)teto; if (t > 1.0f) t = 1.0f;
    float pr, pg, pb;
    GfxRect cheio = { x, y, w * t, 8.0f };
    GfxRect naTela = { x, y, w * ((float)bytesQ / (float)teto), 8.0f };
    corPressao(t, &pr, &pg, &pb);
    gfx_cor(trilho, 0.5f, 0.94f, 0.94f, 0.96f, 0.16f);
    if (cheio.w > 0.5f) gfx_cor(cheio, 0.5f, pr, pg, pb, 0.55f);
    // The stretch that is ON SCREEN now, stronger: it is the part that cannot
    // be evicted without flicker (see `quente` in tex_cache.c).
    if (naTela.w > 0.5f && naTela.w <= cheio.w) gfx_cor(naTela, 0.5f, pr, pg, pb, 1.0f);
    y += 8.0f + 22.0f; }

  // 2. THE CHART: occupancy over the last two minutes, one column per second,
  // on the ceiling's scale. A flat line is a cache that has settled; sawtooth is
  // cyclic eviction — the shape of the defect this cache had.
  nh = tex_historico(hist, 120);
  { float gh = 84.0f, gx = x, gw = w;
    GfxRect fundo = { gx, y, gw, gh };
    gfx_cor(fundo, 0.0f, 1.0f, 1.0f, 1.0f, 0.06f);
    if (nh > 1) {
      float passo = gw / 120.0f;
      for (i = 0; i < nh; i++) {
        float t = (float)hist[i] / (float)teto;
        float h = gh * t, pr, pg, pb;
        if (h > gh) h = gh;
        if (h < 1.0f) continue;
        // Each column with the pressure colour of THAT second: a chart that
        // goes green, rises to yellow and turns red is the story of the
        // cache filling — and a continuous red band is it pressed against the ceiling.
        corPressao(t, &pr, &pg, &pb);
        GfxRect col = { gx + gw - (float)(nh - i) * passo, y + gh - h, passo + 0.5f, h };
        gfx_cor(col, 0.0f, pr, pg, pb, 0.80f);
      }
      // Reference lines at 70% and 90%, so the eye knows where the colour turns.
      { GfxRect l70 = { gx, y + gh * 0.30f, gw, 1.0f };
        GfxRect l90 = { gx, y + gh * 0.10f, gw, 1.0f };
        gfx_cor(l70, 0.0f, 1.0f, 1.0f, 1.0f, 0.10f);
        gfx_cor(l90, 0.0f, 1.0f, 1.0f, 1.0f, 0.10f); }
    }
    { TxtLinha l = txt_linha(TXT_MINI, i18n("últimos 2 min · escala do teto"), 130, 133, 142, 255);
      txt_desenhar(l, gx, y + gh + 6.0f); }
    y += gh + 34.0f; }

  // 3. AS ESTATISTICAS.
  snprintf(a, sizeof a, i18n("%d imagens · %.1f MB"), quentes, bytesQ / 1048576.0);
  y += linhaStat(x, y, w, i18n("Na tela agora"), a);
  snprintf(a, sizeof a, i18n("%d imagens · %d em carregamento"), itens, pend);
  y += linhaStat(x, y, w, i18n("No cache"), a);
  snprintf(a, sizeof a, i18n("%d de %d"), itens + pend, slots);
  y += linhaStat(x, y, w, i18n("Vagas"), a);
  snprintf(a, sizeof a, i18n("%ld · %ld da tela"), tex_despejos_total, tex_despejos_quentes_total);
  y += linhaStat(x, y, w, i18n("Despejadas na sessão"), a);
  snprintf(a, sizeof a, i18n("%.1f MB"), tex_cache_disco_bytes() / 1048576.0);
  y += linhaStat(x, y, w, i18n("Baixado na sessão"), a);
  if (fixo == 1)      snprintf(b, sizeof b, "%s", i18n("cravado nesta build"));
  else if (fixo == 2) snprintf(b, sizeof b, "%s", "NUVIO_TEX_MB");
  else if (fixo == 3) snprintf(b, sizeof b, "%s", i18n("escolhido em Ajustes"));
  else if (memTotal > 0) snprintf(b, sizeof b, i18n("pela RAM da TV (%.1f GB)"), memTotal / 1024.0);
  else snprintf(b, sizeof b, "%s", i18n("padrão"));
  // The ceiling shown is the effective one (on the retina Mac it is mb x 4; on the TV, the same).
  snprintf(a, sizeof a, "%d MB · %s", (int)(teto / 1048576), b);
  y += linhaStat(x, y, w, i18n("Teto"), a);
  return y - y0;
}


// PREVIEW DRAWN IN THE HELP PANEL (owner, 20/09/2026: "icons and charts on
// the ones that lack them"). It is not an image: it is the same primitives as the screen, with the
// option's CURRENT VALUE — changing the option changes the drawing at once. Only for what has
// a shape: poster size and corner, Continuar assistindo style, row
// limit, home layout, maximum quality. Returns the height taken.
static void previaCartaz(float x, float y, float w, float h, float raioPx, float ar, float ag, float ab, float a) {
  float r = raioPx / (w < h ? w : h);
  if (r > 0.5f) r = 0.5f;
  gfx_cor((GfxRect){ x, y, w, h }, r, 0.30f, 0.32f, 0.38f, a);
  // Um "poster" abstrato: faixa clara em cima, titulo em baixo.
  gfx_cor((GfxRect){ x + w * 0.18f, y + h * 0.14f, w * 0.64f, h * 0.10f }, 0.5f, 0.86f, 0.87f, 0.90f, 0.35f * a);
  gfx_cor((GfxRect){ x + w * 0.12f, y + h * 0.78f, w * 0.50f, h * 0.06f }, 0.5f, ar, ag, ab, 0.9f * a);
}
static float desenhaPrevia(int op, float x, float y, float w) {
  float ar, ag, ab, y0 = y;
  ajustes_acento(&ar, &ag, &ab);
  switch (op) {
    case AJ_LARGURA_DP: case AJ_RAIO_DP: {
      // Three posters at the CHOSEN size (dp x 2 = screen px), side by side
      // as in the row; the middle one focused. The scale is 1:1 with the home until it
      // fits the panel's width.
      float cw = (float)valor[AJ_LARGURA_DP] * 2.0f, ch = cw * 1.5f, gap = 18.0f;
      float esc = (3.0f * cw + 2.0f * gap > w) ? w / (3.0f * cw + 2.0f * gap) : 1.0f;
      float raio = ajustes_raio_poster_px() * esc;
      int i;
      cw *= esc; ch *= esc; gap *= esc;
      if (ch > 300.0f) { esc = 300.0f / ch; cw *= esc; ch *= esc; gap *= esc; raio *= esc; }
      for (i = 0; i < 3; i++) {
        float px = x + (float)i * (cw + gap);
        if (i == 1) gfx_cor((GfxRect){ px - 4.0f, y - 4.0f, cw + 8.0f, ch + 8.0f }, (raio + 4.0f) / (cw + 8.0f), ar, ag, ab, 0.95f);
        previaCartaz(px, y, cw, ch, raio, ar, ag, ab, 1.0f);
      }
      { char t[80];
        snprintf(t, sizeof t, i18n("%d px de largura · canto de %d px, como na home"), (int)(valor[AJ_LARGURA_DP] * 2), (int)ajustes_raio_poster_px());
        TxtLinha l = txt_linha_corta(TXT_MINI, t, 130, 133, 142, 255, w);
        txt_desenhar(l, x, y + ch + 10.0f);
        return ch + 10.0f + l.h + 8.0f; }
    }
    case AJ_FIL_LIMITE: {
      // A miniature home: hero on top and N rows, N = the limit.
      int n = valor[AJ_FIL_LIMITE], i;
      float mh = 300.0f, hero = 70.0f, fil = 22.0f, gap = 8.0f;
      gfx_cor((GfxRect){ x, y, w, mh }, 12.0f / mh, 0.09f, 0.095f, 0.11f, 1.0f);
      gfx_cor((GfxRect){ x + 12.0f, y + 12.0f, w - 24.0f, hero }, 8.0f / hero, 0.22f, 0.24f, 0.30f, 1.0f);
      for (i = 0; i < n; i++) {
        float fy = y + 12.0f + hero + 12.0f + (float)i * (fil + gap);
        int k;
        if (fy + fil > y + mh - 8.0f) break;
        for (k = 0; k < 7; k++)
          gfx_cor((GfxRect){ x + 12.0f + (float)k * ((w - 24.0f) / 7.0f), fy, (w - 24.0f) / 7.0f - 6.0f, fil },
                  4.0f / fil, 0.28f, 0.30f, 0.36f, 1.0f);
      }
      { char t[80];
        snprintf(t, sizeof t, i18n("%d fileiras abaixo do herói"), n);
        TxtLinha l = txt_linha_corta(TXT_MINI, t, 130, 133, 142, 255, w);
        txt_desenhar(l, x, y + mh + 10.0f);
        return mh + 10.0f + l.h + 8.0f; }
    }
    case AJ_CW_ESTILO: {
      // The three styles, the chosen one highlighted: card (16:9 with text
      // below), wide (16:9 with text inside), poster (2:3).
      int est = valor[AJ_CW_ESTILO], i;
      float cw = (w - 2.0f * 18.0f) / 3.0f;
      for (i = 0; i < 3; i++) {
        float px = x + (float)i * (cw + 18.0f), ch = i == 2 ? cw * 1.5f : cw * 0.5625f;
        float al = (i == est) ? 1.0f : 0.35f;
        if (i == est) gfx_cor((GfxRect){ px - 4.0f, y - 4.0f, cw + 8.0f, ch + 8.0f }, 12.0f / (cw + 8.0f), ar, ag, ab, 0.95f);
        gfx_cor((GfxRect){ px, y, cw, ch }, 8.0f / (cw < ch ? cw : ch), 0.30f, 0.32f, 0.38f, al);
        gfx_cor((GfxRect){ px + 10.0f, y + ch - 12.0f, cw * 0.5f, 4.0f }, 0.5f, ar, ag, ab, 0.9f * al);
        if (i != 2 && i == 0) {
          TxtLinha l = txt_linha(TXT_MINI, i18n("Título · T1E3"), 200, 203, 210, 255);
          txt_desenhar_alpha(l, px, y + ch + 8.0f, al);
        }
      }
      return cw * 1.5f + 8.0f + 30.0f;
    }
    case AJ_LANDSCAPE: case AJ_HERO_CHEIO: case AJ_HERO: {
      // The miniature home with the hero full-screen or not, and posters
      // landscape or portrait.
      float mh = 300.0f;
      int cheio = valor[AJ_HERO_CHEIO] == 0, deitado = valor[AJ_LANDSCAPE] == 0, semHero = valor[AJ_HERO] != 0, k;
      float hero = semHero ? 0.0f : (cheio ? 150.0f : 96.0f);
      gfx_cor((GfxRect){ x, y, w, mh }, 12.0f / mh, 0.09f, 0.095f, 0.11f, 1.0f);
      if (!semHero) gfx_cor((GfxRect){ x + (cheio ? 0.0f : 12.0f), y + (cheio ? 0.0f : 12.0f), w - (cheio ? 0.0f : 24.0f), hero },
                            (cheio ? 12.0f : 8.0f) / hero, 0.22f, 0.24f, 0.30f, 1.0f);
      { float cw = deitado ? (w - 24.0f) / 4.0f - 8.0f : (w - 24.0f) / 6.0f - 8.0f;
        float ch = deitado ? cw * 0.5625f : cw * 1.5f, fy = y + hero + 24.0f;
        int n = deitado ? 4 : 6;
        for (k = 0; k < n; k++)
          if (fy + ch < y + mh - 8.0f)
            gfx_cor((GfxRect){ x + 12.0f + (float)k * (cw + 8.0f), fy, cw, ch }, 6.0f / (cw < ch ? cw : ch), 0.28f, 0.30f, 0.36f, 1.0f); }
      { TxtLinha l = txt_linha_corta(TXT_MINI,
            semHero ? i18n("Sem herói: as fileiras sobem") : cheio ? i18n("Herói em tela cheia, fileiras por cima") : i18n("Herói contido, fileiras abaixo"),
            130, 133, 142, 255, w);
        txt_desenhar(l, x, y + mh + 10.0f);
        return mh + 10.0f + l.h + 8.0f; }
    }
    case AJ_QUALIDADE: {
      // Four bars, one per resolution; the ones the ceiling lets through are lit.
      static const char *R[] = { "720p", "1080p", "4K" };
      int teto = valor[AJ_QUALIDADE], i;   // 0 auto, 1 4K, 2 1080p, 3 720p
      float bw = (w - 2.0f * 14.0f) / 3.0f;
      for (i = 0; i < 3; i++) {
        int passa = teto == 0 || (teto == 1) || (teto == 2 && i <= 1) || (teto == 3 && i == 0);
        float bh = 40.0f + (float)i * 40.0f, px = x + (float)i * (bw + 14.0f);
        gfx_cor((GfxRect){ px, y + 120.0f - bh, bw, bh }, 6.0f / bw, passa ? ar : 0.30f, passa ? ag : 0.32f, passa ? ab : 0.38f, passa ? 0.9f : 0.6f);
        { TxtLinha l = txt_linha(TXT_MINI, R[i], 200, 203, 210, 255);
          txt_desenhar(l, px + (bw - l.w) * 0.5f, y + 128.0f); }
      }
      return 128.0f + 30.0f;
    }
    default: return 0.0f;
  }
  (void)y0;
}

void ajustes_desenhar(Uint32 agora) {
  // Own opaque background: the screen covers everything and cannot depend on whoever drew
  // before it — without this the home shows between the list rows.
  GfxRect tela = { 0, 0, NV_TELA_W, NV_TELA_H };
  // The screen was already cleared with THIS SAME COLOUR by glClearColor/glClear in
  // main.c before app_desenhar. Painting over it was a full-screen
  // layer thrown away per frame — and the dominant cost on this GPU is fill
  // rate (gfx.c records that TWO full-screen layers dropped the
  // Mali-G71 to ~40fps). Do not restore it without first changing the clear colour.
  (void)tela;
  montarTela();

  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  ajustes_fundo_desfocado();

  int sec = secAtual;
  const Item *itSec = &TELA[secIni[sec]];
  const Item *itFoco = &TELA[focoItem];
  int noGrupo = !focoIndice && itFoco->tipo == IT_GRP;
  const char *ajuda = focoIndice ? SECAO_AJUDA[sec]
                    : noGrupo ? itFoco->sub
                    : focoOp >= 0 ? ajudaOpcao(focoOp) : itSec->sub;
  desenhaIndice();
  // The glass card behind the options: from the first row to the last one on
  // screen, so a short category gets a short card, like on 1.6.
  { float ini = AJ_TOPO - scrollY + AJ_SEC_CABEC - 14.0f;
    float fim = AJ_TOPO - scrollY + yDoItem(secFim(sec) - 1) + alturaItem(secFim(sec) - 1) + 6.0f;
    if (ini < AJ_TOPO) ini = AJ_TOPO;
    if (fim > AJ_BASE) fim = AJ_BASE;
    if (fim > ini + 40.0f) {
      GfxRect card = { AJ_LISTA_X - 16.0f, ini, AJ_LISTA_W + 32.0f, fim - ini };
      if (ajustes_fundo_oled()) {
        // OLED: a solid, slightly lifted surface instead of glass over art.
        gfx_cor(card, 26.0f / card.h, 0.075f, 0.078f, 0.086f, 1.0f);
        gfx_rect(card, 0, GFX_ANEL, 0, 0.002f, 0, 26.0f / card.h, 1.0f, 1.0f, 1.0f, 0.08f);
      } else {
        gfx_cor(card, 26.0f / card.h, 0.80f, 0.80f, 0.82f, 0.13f);
        gfx_rect(card, 0, GFX_ANEL, 0, 0.002f, 0, 26.0f / card.h, 1.0f, 1.0f, 1.0f, 0.16f);
      }
    } }
  // Aparencia uses the full width for the swatches. In the other categories, the
  // column on the right keeps the explanations and previews that already existed.
  float grupoAnt = gfx_opacidade_grupo;
  unsigned long recInfo = txt_recusadas;
  { int chave = focoIndice ? -1 - sec : focoItem * 1000 + focoOp + 1;
    if (chave != infoChave) {
      infoChave = chave; infoPronto = 0; infoPrimeiro = 1; infoDesde = agora;
    } }
  if (!infoPronto) { gfx_opacidade_grupo = 0.0f; txt_reforco(8); }
  else if (!ajustes_animacoes_reduzidas() && agora - infoProntoEm < 140u)
    gfx_opacidade_grupo = grupoAnt * (float)(agora - infoProntoEm) / 140.0f;
  if (sec == 1) {
    TxtLinha dica = txt_linha_corta(TXT_CAPTION, ajuda, 214, 214, 218, 255, 750.0f);
    txt_desenhar(dica, 1816.0f - dica.w, AJ_TOPO + 20.0f);
  } else {
    GfxRect info = { AJ_INFO_X, AJ_TOPO + AJ_SEC_CABEC - 14.0f,
                     NV_TELA_W - AJ_INFO_X - 56.0f, AJ_BASE - AJ_TOPO - AJ_SEC_CABEC };
    const char *nome = focoIndice ? itSec->titulo
                     : noGrupo ? itFoco->titulo : OPCOES[focoOp].rotulo;
    float ix = info.x, iw = info.w, iy = info.y + 10.0f;
    gfx_recorte(info.x - 4.0f, info.y, info.w + 8.0f, info.h);
    iy += txt_bloco(TXT_HEADLINE, nome, 246, 246, 248, ix, iy, iw, 43.0f, 1.0f, 2);
    iy += 14.0f;
    iy += txt_bloco(TXT_CAPTION, ajuda, 218, 218, 222, ix, iy, iw, 31.0f, 1.0f, 7);
    // THE LOG LINK, big enough to read off the TV and type on a phone.
    if (!focoIndice && !noGrupo && focoOp == AJ_ENVIAR_LOG && avisos_envio_estado() == 2 &&
        avisos_envio_link()[0]) {
      TxtLinha cab = txt_linha(TXT_CAPTION, i18n("Link do log:"), 175, 214, 172, 255);
      TxtLinha lk = txt_linha_corta(TXT_TITULO2, avisos_envio_link(), 246, 246, 248, 255, iw);
      iy += 22.0f;
      txt_desenhar(cab, ix, iy); iy += cab.h + 8.0f;
      txt_desenhar(lk, ix, iy); iy += lk.h;
    }
    if (!focoIndice && !noGrupo && focoOp >= 0) {
      const char *efeito = efeitoOpcao(focoOp);
      if (efeito) {
        iy += 14.0f;
        iy += txt_bloco(TXT_CAPTION, efeito, 175, 214, 172, ix, iy, iw, 31.0f, 1.0f, 4);
      }
      iy += 24.0f;
      if (focoOp == AJ_ESPACO) desenhaPainelImagens(ix, iy, iw);
      else desenhaPrevia(focoOp, ix, iy, iw);
    }
    gfx_sem_recorte();
  }
  gfx_opacidade_grupo = grupoAnt;
  if (!infoPronto && (txt_recusadas == recInfo || agora - infoDesde > AJ_AQUECE_MAX_MS)) {
    infoPronto = 1;
    // Complete on its first frame (cached text): show it at once, no fade.
    infoProntoEm = infoPrimeiro ? agora - 1000u : agora;
  }
  infoPrimeiro = 0;

  gfx_recorte(AJ_LISTA_X - NV_ANEL_FOCO, AJ_TOPO,
               AJ_LISTA_W + NV_ANEL_FOCO * 2, AJ_BASE - AJ_TOPO);
  float y = AJ_TOPO - scrollY;
  int aquecePag = !paginaPronta;
  float aPag = aquecePag ? 1.0f : anim_suave(paginaA);
  float dxPag = aquecePag ? 0.0f : (1.0f - aPag) * 28.0f;
  unsigned long recPag = txt_recusadas;
  if (aquecePag) { gfx_opacidade_grupo = 0.0f; txt_reforco(8); }
  { int i;
    // CATEGORY HEADER: title and subtitle, the web's `settings-content-header`.
    // The subtitle is what says what the category covers before
    // going down through it.
    float aC = anim_clamp((y - (AJ_TOPO - 70.0f)) / 60.0f, 0.0f, 1.0f) * aPag;
    if (aC > 0.005f && y < AJ_BASE) {
      TxtLinha ts = txt_linha(TXT_HEADLINE, itSec->titulo, 236, 238, 242, 255);
      TxtLinha tsub = txt_linha_corta(TXT_CAPTION, itSec->sub, 160, 163, 172, 255,
                                      AJ_LISTA_W - AJ_PAD * 2.0f);
      txt_desenhar_alpha(ts, AJ_LISTA_X + AJ_PAD + dxPag, y, aC);
      txt_desenhar_alpha(tsub, AJ_LISTA_X + AJ_PAD + dxPag, y + ts.h + 8.0f, aC);
    }
    y += AJ_SEC_CABEC;
    for (i = secIni[sec] + 1; i < secFim(sec); i++) {
      const Item *it = &TELA[i];
      if (!visivel(i)) continue;
      if (it->tipo == IT_ROT) {
        // Block label plus a thin rule: without the rule, a grey label in the middle of
        // dark rows reads as one more disabled row.
        float aS = anim_clamp((y - (AJ_TOPO - 70.0f)) / 60.0f, 0.0f, 1.0f) * aPag;
        if (aS > 0.005f && y < AJ_BASE) {
          TxtLinha tsub = txt_linha(TXT_CAPTION, it->titulo, 156, 159, 168, 255);
          GfxRect fio = { AJ_LISTA_X + AJ_PAD + tsub.w + 18.0f + dxPag,
                          y + AJ_SUB_CABEC - 22.0f,
                          AJ_LISTA_W - AJ_PAD * 2.0f - tsub.w - 18.0f, 1.0f };
          txt_desenhar_alpha(tsub, AJ_LISTA_X + AJ_PAD + dxPag,
                             y + AJ_SUB_CABEC - tsub.h - 12.0f, aS);
          if (fio.w > 20.0f)
            gfx_cor(fio, 0.5f, 0.60f, 0.62f, 0.68f, 0.20f * aS);
        }
      } else if (it->tipo == IT_GRP) {
        desenhaGrupo(i, y, animItem[i], dxPag, aPag);
      } else if (it->tipo == IT_OPC) {
        desenhaLinha(i, y, animItem[i], dxPag, aPag);
      }
      y += alturaItem(i);
    }
  }
  gfx_sem_recorte();
  if (aquecePag) {
    gfx_opacidade_grupo = grupoAnt;
    if (txt_recusadas == recPag || agora - paginaDesde > AJ_AQUECE_MAX_MS)
      paginaPronta = 1;
  }

  float total = yDoItem(secFim(sec) - 1) + alturaItem(secFim(sec) - 1);
  float janela = AJ_BASE - AJ_TOPO;
  if (total > janela) {
    float altura = janela * janela / total;
    float sy = AJ_TOPO + (janela - altura) * anim_clamp(scrollY / (total - janela), 0, 1);
    gfx_cor((GfxRect){ AJ_LISTA_X + AJ_LISTA_W + 18, AJ_TOPO, 3, janela },
            0.5f, 0.60f, 0.62f, 0.66f, 0.14f);
    gfx_cor((GfxRect){ AJ_LISTA_X + AJ_LISTA_W + 18, sy, 3, altura },
            0.5f, 0.80f, 0.82f, 0.86f, 0.8f);
  }

}

int ajustes_modal_aberta(void) {
  TraEstado ta = traktauth_estado();
  SmkEstado sa = simklauth_estado();
  return filAberta || escolhaAberta || favoritosAberto || buscaAberta || teclado_aberto() || campo_aberto() ||
         ta == TRA_PEDINDO || ta == TRA_AGUARDANDO || ta == TRA_ERRO ||
         sa == SMK_PEDINDO || sa == SMK_AGUARDANDO || sa == SMK_ERRO;
}

// Drawn after the top bar: it belongs to the screen's background and has to
// stay behind the sheet, including when the background is captured for blur.
void ajustes_modal_desenhar(Uint32 agora) {
  if (filAberta) desenhaFileiras();
  if (escolhaAberta) desenhaEscolha();
  if (favoritosAberto) desenhaFavoritos();
  if (buscaAberta) desenhaBusca();

  // On top of everything: while a link is in progress, it is the screen's
  // question.
  { TraEstado ta = traktauth_estado();
    SmkEstado sa = simklauth_estado();
    if (ta == TRA_PEDINDO || ta == TRA_AGUARDANDO || ta == TRA_ERRO)
      desenhaVinculo("o Trakt", traktauth_codigo(), traktauth_url(),
                     traktauth_erro(), ta == TRA_AGUARDANDO);
    else if (sa == SMK_PEDINDO || sa == SMK_AGUARDANDO || sa == SMK_ERRO)
      desenhaVinculo("o Simkl", simklauth_codigo(), simklauth_url(),
                     simklauth_erro(), sa == SMK_AGUARDANDO); }

  // The typing modal is the last: it is always the screen's most recent question,
  // and has to stay on top even of the link card.
  if (teclado_aberto()) teclado_desenhar(agora);
  campo_desenhar(agora);
}
