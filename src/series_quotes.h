// QUOTES AND PRODUCTION SHEET, for SERIES AND MOVIES. It is the owner's second request
// about the title page, and the part of it that depended most on research: almost
// everything that seems to exist for "trivia" and "famous quotes" has no
// queryable source.
//
// WHAT WAS MEASURED BEFORE WRITING THIS (16/09/2026) — read before proposing
// any other source:
//
//   IMDb        has trivia and quotes, and HAS NO public API. Scraping is out.
//   TMDB        has NO trivia nor quotes. Checked against the real api:
//               `append_to_response=trivia,quotes` is accepted and silently IGNORED,
//               and /movie/<id> returns none of those keys.
//   Wikiquote   HAS them, is free, and has an api (MediaWiki). It is the source of the quotes.
//   Wikidata    HAS the production facts in structured fields (budget,
//               box office, filming location, award, broadcaster, episodes) and
//               HAS the link from the imdb id to the Wikiquote page. It is the source
//               of the sheet, and the only honest path from "imdb id -> Wikiquote".
//
// MEASURED COVERAGE of Wikiquote (not assumed — 30 titles queried):
//   MOVIE: 11 of 14 had a page with lines (Matrix, Dune 2, Dark Knight, Good
//     Will Hunting, Pulp Fiction, Forrest Gump, Barbie, Knives Out, EEAAO, Kung
//     Fu Panda 4, HTTYD 2025). No page: The Holdovers, The Menu, Planet
//     Earth II (documentary).
//   SERIES: 4 of 12 had lines on the MAIN page (Severance 62, The Bear
//     153, Rick and Morty 21, Breaking Bad 11). Friends, Avatar, Game of
//     Thrones, The Sopranos, The Office and House of Cards have a page WITHOUT lines —
//     they are indexes that point to per-season subpages, and THE NAME OF THOSE
//     SUBPAGES IS NOT DEDUCIBLE: "Stranger Things/Season 1" exists, "Breaking
//     Bad/Season 1" doesn't. That is why this module does NOT chase subpages: it would be
//     a network trip that fails most of the time.
//
// Accepted consequence, stated on screen: for series, the section often
// doesn't appear. No invented quote is used to fill it.
//
// --- THE JUMP TO THE TIMESTAMP: MEASURED AND DISCARDED -------------------------
//
// The owner asked whether the line could be linked to the movie's minute and open straight
// there. The technical path exists (subtitle.h already converts SRT/VTT into cues
// with time, and the subtitle addon already answers by imdb id), and it WAS MEASURED:
//
//   matching the Wikiquote lines against the English OpenSubtitles subtitle,
//   normalizing punctuation and case:
//     The Dark Knight     80 lines tested -> 21 exact + 16 approximate = 46%
//     Forrest Gump        55              -> 13 + 14                   = 49%
//     Pulp Fiction        78              -> 21 + 23                   = 56%
//     Good Will Hunting   79              ->  6 +  5                   = 13%
//     The Matrix          THERE IS NO English subtitle in the addon (27 in other
//                         languages) — can't even try.
//
// That is, half of the lines don't match, and even those that match bring a time that
// is valid for THAT subtitle file — another cut, another encoding, with
// or without "previously on", and the time drifts from seconds to minutes. A button
// that gets the scene wrong in half the cases is worse than no button.
//
// So ONLY THE QUOTES remain on the detail page, which is what the owner said
// to do if it wasn't possible ("se nao der deixe so as frase tb na pagina de
// detalhes"). What is measured above is what would need to change for this to become
// discussable again: a source of lines ALREADY WITH time, per release.
#ifndef NV_SERIES_QUOTES_H
#define NV_SERIES_QUOTES_H
#include "gfx.h"

#define SF_PHRASE_MAX 6
#define SF_FACT_MAX  6

// Opens the section. ONLY CALL WHEN THE PERSON ENTERS IT. `imdb` accepts
// "tt1234567" and the composite key "tt1234567:2:4". It serves movies and series — the
// query is per work, not per episode.
void series_quotes_open(const char *imdb);
void series_quotes_close(void);
int  series_quotes_loading(void);

// --- FRASES ------------------------------------------------------------------
int  series_quotes_n(void);
const char *series_quotes_who(int i);    // character; "" when the page doesn't say
const char *series_quotes_text(int i);
// Name of the Wikiquote page they came from, for the on-screen credit.
const char *series_quotes_page(void);
// 1 when the page read is the Portuguese one; 0 when it is the English one. Changes the label:
// an English line under an app in Portuguese needs to say it is in English.
int  series_quotes_em_portuguese(void);

// --- PRODUCTION SHEET --------------------------------------------------------
// It is NOT called "Curiosidades". They are Wikidata fields, each with its own
// label; there is nothing here rewritten from a synopsis.
int  series_quotes_n_facts(void);
const char *series_quotes_fact_label(int i);
const char *series_quotes_fact_value(int i);

void series_quotes_select(int i);
int  series_quotes_selected(void);

// --- DESENHO -----------------------------------------------------------------
float series_quotes_draw(GfxRect r);        // painel de frases
float series_quotes_draw_facts(GfxRect r);  // painel da ficha

#endif
