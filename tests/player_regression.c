#include "streams.h"
#include "catalog.h"
#include "episodes.h"
#include "player.h"
#include "settings.h"
#include "tracks.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "extras.h"
#include "trakt.h"
#include "addons.h"
#include "net.h"
#include "detail.h"
#include "home.h"
#include "menu.h"
#include "profiles.h"
#include "pointer.h"
#include "resume.h"
#include "subtitle.h"
#include "intro.h"
#include "profile.h"
#include "saved_panel.h"
#include "saved.h"
#include "social.h"
#include "pause_screen.h"
#include "deck.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int cat_history_state_item(int idx_);
extern void cat_history_set_id(const char *imdb, const char *kind, int watched);

// THE KEYDOWN+KEYUP PAIR, and not just the KEYDOWN. The episodes sheet started
// deciding OK on the key's RELEASE, because it is what knows the DURATION — and
// the duration is what separates "open the episode" from "hold to mark as
// watched". Sending only the press left the tap half done, and the test caught
// that in the first round. A real remote always sends both.
static void keycode(SDL_Keycode k) {
  SDL_Event e={0};
  e.type=SDL_KEYDOWN;e.key.keysym.sym=k;episodes_event(&e);
  e.type=SDL_KEYUP;episodes_event(&e);
}
static void keyPlayer(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;player_event(&e);
}
static void keyTracks(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;tracks_event(&e);
}
static void advanceControls(int n) {
  for (int i = 0; i < n; i++) keyPlayer(SDLK_RIGHT);
}
static void keyMenu(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;menu_event(&e);
}
// Settings > Playback > Player controls: 1 = the round buttons, 0 = the film's light (2.1).
static void playerControls(int round_) {
  char dir[]="/tmp/nuvio-player-look-XXXXXX",file[256];assert(mkdtemp(dir));
  snprintf(file,sizeof file,"%s/ajustes.txt",dir);
  FILE *f=fopen(file,"w");assert(f);
  fprintf(f,"estilo16Local 0\nbarraDireitaLocal 0\npaginaAbasLocal 0\nstyle20Local 0\neyesLocal 0\noneRowLocal %d\nplayerLookLocal %d\n",!round_,round_);   // one row off: no picture over a film that never comes
  fclose(f);settings_dir(dir);unlink(file);
  assert(settings_player_light()==!round_);
}
// THE FILM'S LIGHT: Left and Right seek in every state, Down opens the rows and Up goes
// back out of them. (Back needs a film that plays: the walks "scenes" and "words".)
static void testDeck(void) {
  player_open(0,NULL);player_set_episode(2,4);
  player_hide_controls();assert(!player_controls_visible());
  { float p0=player_pos_sec();
    keyPlayer(SDLK_RIGHT);assert(player_controls_visible()&&player_pos_sec()>p0+5.0f);
    keyPlayer(SDLK_RIGHT);assert(player_pos_sec()>p0+15.0f);
    keyPlayer(SDLK_LEFT);keyPlayer(SDLK_LEFT);assert(player_pos_sec()<p0+5.0f);
    keyPlayer(SDLK_RETURN);assert(!deck_row_is_open()); }
  player_hide_controls();
  keyPlayer(SDLK_DOWN);assert(player_controls_visible()&&!deck_row_is_open());
  keyPlayer(SDLK_DOWN);assert(deck_row_is_open()&&!strcmp(deck_word(),"Subtitles"));
  { float p0=player_pos_sec();                     // on the words, sideways changes the row
    keyPlayer(SDLK_RIGHT);assert(player_pos_sec()==p0&&!strcmp(deck_word(),"Audio"));
    keyPlayer(SDLK_LEFT);assert(!strcmp(deck_word(),"Subtitles")); }
  keyPlayer(SDLK_DOWN);keyPlayer(SDLK_UP);assert(deck_row_is_open());
  keyPlayer(SDLK_UP);assert(!deck_row_is_open()&&player_controls_visible());
  assert(!player_asked_tracks()&&!player_asked_sources()&&!episodes_is_open());
  player_end();assert(!deck_row_is_open());
}
static void test(void) {
  playerControls(1);
  profile_start();profile_open();
  assert(profile_is_open());
  { ProfileData pd={0};
    snprintf(pd.name_str,sizeof pd.name_str,"Perfil de teste");
    snprintf(pd.user,sizeof pd.user,"teste");
    pd.period[0]='J'; pd.period[1]=0;
    profile_set_data(&pd);
    profile_set_loading(1);
    profile_set_error("rede indisponível");
    profile_set_data(NULL);
  }
  // Without a snapshot, OK on the full screen asks for a retry. (This stretch covered
  // the "Sua atividade" side panel, removed: its three buttons — Fechar,
  // Atualizar, Ver perfil completo — no longer exist, because the two shortcuts
  // that opened the panel now go straight to the destination. What is left testable
  // is the refresh request and Back.)
  SDL_Event pe={0};pe.type=SDL_KEYDOWN;pe.key.keysym.sym=SDLK_RETURN;
  profile_event(&pe);
  assert(profile_asked_update());
  pe.key.keysym.sym=SDLK_ESCAPE;profile_event(&pe);
  assert(!profile_is_open() && profile_wants_quit());

  // SAVED PANEL, what the BLUE key opens now. With the list empty it has
  // no row at all, so OK cannot invent an open request — it was the
  // easiest path to an out-of-range index.
  spanel_open();
  assert(spanel_is_open() && spanel_visible());
  { SDL_Event if_={0};if_.type=SDL_KEYDOWN;
    if_.key.keysym.sym=SDLK_DOWN;spanel_event(&if_);
    if_.key.keysym.sym=SDLK_RETURN;spanel_event(&if_);
    assert(saved_n()>0 || spanel_asked_open()==NULL);
    if_.key.keysym.sym=SDLK_LEFT;spanel_event(&if_);
    assert(!spanel_is_open()); }
  char json[24000];size_t p=0;
  SubtitleCue *lc=NULL;
  int nc=subtitle_extract("WEBVTT\n\n00:00:01.000 --> 00:00:03.250\n<i>Olá &amp; bem-vindo</i>\n\n2\n00:00:04,000 --> 00:00:06,000\nSegunda linha\n",&lc);
  assert(nc==2&&lc[0].start==1.0&&lc[0].end_pos==3.25&&!strcmp(lc[0].text,"Olá & bem-vindo"));free(lc);
  // TheIntroDB FORMAT, which replaced api.introdb.app: key with ARRAY,
  // times in MILLISECONDS and "credits" in place of "outro". The old payload
  // ("intro":{"start_sec":12,...}) no longer exists in any response. The
  // fine coverage of the reader is in tests/intro.sh; here only the thread
  // that proves the player still sees the two types is left.
  IntroSpan it[3];int ni=intro_extract("{\"intro\":[{\"start_ms\":12000,\"end_ms\":44000}],"
                                         "\"credits\":[{\"start_ms\":3000000,\"end_ms\":3060000}]}",it,3);
  assert(ni==2&&it[0].kind==INTRO_INTRO&&it[0].end_pos==44&&it[1].kind==INTRO_CREDITS);
  char sub_url[256];
  video_normalize_url_subtitle("https://subs.example/file/123",sub_url,sizeof sub_url);
  assert(!strcmp(sub_url,"https://subs.example/file/123.srt"));
  video_normalize_url_subtitle("https://subs.example/file/123?x=1",sub_url,sizeof sub_url);
  assert(!strcmp(sub_url,"https://subs.example/file/123.srt?x=1"));
  video_normalize_url_subtitle("https://subs.example/file/123.VTT?x=1",sub_url,sizeof sub_url);
  assert(!strcmp(sub_url,"https://subs.example/file/123.VTT?x=1"));
  p+=snprintf(json+p,sizeof json-p,"{\"streams\":[");
  for(int i=0;i<40;i++) p+=snprintf(json+p,sizeof json-p,
    "%s{\"name\":\"Fonte %d\",\"url\":\"https://example.invalid/%d\",\"behaviorHints\":{\"filename\":\"Silo.S02E04.%s\"}}",
    i?",":"",i,i,i==37?"2160p.DV.Atmos.mp4":"1080p.DVDRip.mkv");
  snprintf(json+p,sizeof json-p,"]}");
  Stream *v=NULL;int n=stream_extract(json,"Fixture",&v);
  assert(n==40 && v[37].dolbyVision && v[37].mp4 && v[37].dolbyAtmos && v[37].height_px==2160);
  assert(!v[0].dolbyVision);
  stream_set_list(v,n);free(v);
  assert(stream_n()==40 && stream_auto()==37 && stream_item(40)==NULL);
  stream_set_list(NULL,0);assert(stream_n()==0 && stream_auto()==-1);
  n=stream_extract("{\"streams\":[{\"infoHash\":\"abc\"},{\"externalUrl\":\"https://example.invalid\"},{\"url\":\"https://example.invalid/a.mp4\",\"title\":\"4K [DV] Atmos\"}]}","Fixture",&v);
  // THREE, AND NOT ONE. This assertion said `n==1`, from when a source without a URL was
  // garbage to be discarded. Debrid support changed the contract and the line stayed
  // behind: a bare infoHash IS a valid source — the URL is born later, in
  // stream_set_list (streams.c:146), and stream_parse.c:40 records
  // the why ("as AIOStreams sends it"). externalUrl also counts, as a URL.
  //
  // What this case really proves, and why it exists, is that the flags
  // come out of the "title" field when there is no "name" or "description" — and it is the only
  // place where many addons put the quality.
  assert(n==3);
  assert(!v[0].url[0] && !strcmp(v[0].infoHash,"abc"));      // torrent puro
  assert(!strcmp(v[1].url,"https://example.invalid"));       // externalUrl vira url
  assert(v[2].mp4 && v[2].dolbyVision && v[2].height_px==2160); // flags do "title"
  free(v);
  char long_f[4500];memset(long_f,'a',sizeof long_f);memcpy(long_f,"https://example.invalid/",24);long_f[4090]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\",\"name\":\"DV/HDR 4K MP4\"}]}",long_f);
  n=stream_extract(json,"Fixture",&v);assert(n==1 && strlen(v[0].url)==4090 && v[0].dolbyVision);free(v);
  long_f[4090]='a';long_f[4400]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\"}]}",long_f);
  n=stream_extract(json,"Fixture",&v);assert(n==0);free(v);
  CatItem c={0};snprintf(c.kind,sizeof c.kind,"series");snprintf(c.title_text,sizeof c.title_text,"Silo");
  c.nSeasons=2;c.seasons[0]=1;c.seasons[1]=2;cat_set(&c,1);
  CatEp eps[40]={0};
  for(int i=0;i<40;i++){eps[i].season=i/20+1;eps[i].episode2=i%20+1;snprintf(eps[i].name_str,sizeof eps[i].name_str,"Episode %d",i+1);}
  cat_set_episodes(0,eps,40);assert(cat_n_episodes(0)==40);
  episodes_open(0,2,4);episodes_update(.016f);keycode(SDLK_RETURN);
  int t=0,e=0;assert(!episodes_is_open() && !episodes_chose(&t,&e));
  episodes_open(0,2,4);episodes_update(.016f);keycode(SDLK_DOWN);keycode(SDLK_RETURN);
  assert(episodes_chose(&t,&e) && t==2 && e==5);
  assert(!episodes_chose(&t,&e));
  player_open(0,NULL);player_set_episode(2,4);
  // THE ABBREVIATION FOLLOWS THE LANGUAGE: T for Temporada in Portuguese, S for Season in
  // English. It was the fix for issue #12 — the sentence is built with snprintf, and
  // i18n now wraps the FORMAT, so "T%dE%d" has a pair in the table.
  //
  // This line demanded a fixed "T2E4", and so it depended on the MACHINE'S LANGUAGE:
  // settings.c reads the real ajustes.txt, and on this bench it is in English
  // (ingles=1), so the label came out "S2E4" and the test died here. Asking
  // ajustes itself takes the machine out of the equation.
  assert(strstr(player_line_episode(), settings_lang_english() ? "S2E4" : "T2E4"));
  assert(strstr(player_line_episode(),"Episode 24"));
  assert(player_next_episode()&&player_next_episode()->season==2&&player_next_episode()->episode2==5);
  // 1.6 row: DOWN on the row opens "Audio and subtitles" on the subtitles column.
  keyPlayer(SDLK_DOWN);assert(player_asked_tracks()==2);
  assert(player_controls_visible());
  keyPlayer(SDLK_UP);assert(player_focus_in_bar());       // the bar sits above the row
  keyPlayer(SDLK_DOWN);assert(!player_focus_in_bar() && player_controls_visible());
  advanceControls(20);keyPlayer(SDLK_LEFT);keyPlayer(SDLK_RETURN);   // Sources, left of Aspect
  assert(player_asked_sources());
  assert(player_loading());player_end();
  // 1.6: UP goes row -> bar and stays there; it never opens the sheet. DOWN
  // from the bar returns to the row, and only DOWN on the row opens it.
  player_open(0,NULL);player_set_episode(2,4);
  keyPlayer(SDLK_UP);assert(player_focus_in_bar());
  keyPlayer(SDLK_UP);assert(player_focus_in_bar() && !player_asked_tracks());
  keyPlayer(SDLK_DOWN);assert(!player_focus_in_bar() && !player_asked_tracks());
  keyPlayer(SDLK_RETURN);assert(!player_asked_tracks()); // back on Play
  player_end();
  tracks_open_em(1);assert(tracks_is_open());
  keyTracks(SDLK_UP);keyTracks(SDLK_RETURN); // Ajustes de legenda
  assert(tracks_is_open());
  keyTracks(SDLK_ESCAPE);assert(tracks_is_open()); // Volta para faixas
  keyTracks(SDLK_ESCAPE);assert(!tracks_is_open());
  tracks_open_em(0);assert(tracks_is_open());
  keyTracks(SDLK_UP);keyTracks(SDLK_RETURN); // Mixagem
  assert(tracks_is_open());
  keyTracks(SDLK_ESCAPE);assert(tracks_is_open());
  keyTracks(SDLK_ESCAPE);assert(!tracks_is_open());
  // #109: the key that reveals the controls decides the focus. With the focus on
  // Subtitles and the controls hidden, OK pauses and the controls come up ON PLAY
  // — the next OK toggles again instead of opening the subtitles sheet.
  // A session without a URL also has no video of its own (record 1518).
  player_open(0,NULL);assert(!player_has_video());player_set_episode(2,4);
  advanceControls(20);keyPlayer(SDLK_LEFT);   // focus on Sources
  player_hide_controls();assert(!player_controls_visible());   // BACK, once a source plays
  keyPlayer(SDLK_RETURN);assert(player_controls_visible());
  keyPlayer(SDLK_RETURN);assert(!player_asked_sources());
  // The physical Play/Pause key (SDLK_PAUSE, translated by the Samsung shell)
  // with the controls UP and the focus on Subtitles: toggles, does not open the sheet.
  advanceControls(20);keyPlayer(SDLK_LEFT);
  keyPlayer(SDLK_PAUSE);keyPlayer(SDLK_RETURN);assert(!player_asked_sources());
  player_end();
  // #122: the text AVPlay delivers in onsubtitlechange becomes plain text
  // for the overlay (SRT with HTML tags, ASS with {\tags} and \N).
  { char t[256];
    snprintf(t,sizeof t,"<i>Olá</i><br/><font color=\"#ff0\">mundo</font>\n");
    player_clear_subtitle_native(t);assert(!strcmp(t,"Olá\nmundo"));
    snprintf(t,sizeof t,"{\\an8}{\\i1}Letreiro\\Nsegunda\\hlinha{\\i0}");
    player_clear_subtitle_native(t);assert(!strcmp(t,"Letreiro\nsegunda linha"));
    // As Tizen 10's AVPlay really delivered it (emulator, MKV with SRT):
    // "Primeira fala\r\u0000" — the NUL cuts the string, the \r is left over.
    snprintf(t,sizeof t,"Primeira fala\r");
    player_clear_subtitle_native(t);assert(!strcmp(t,"Primeira fala"));
    snprintf(t,sizeof t,"Tom &amp; Jerry &lt;3");
    player_clear_subtitle_native(t);assert(!strcmp(t,"Tom & Jerry <3"));
    // Outside Samsung there is no embedded subtitle for the app to draw.
    assert(!player_text_subtitle_native(t,sizeof t)&&!t[0]); }
  // #121: with the controls HIDDEN, left/right is seek, as on
  // YouTube and Netflix — the controls come up with the focus ON THE BAR and the first
  // tap already moves 10 s. Before they came up with the focus on the buttons and the next tap
  // switched buttons instead of advancing.
  player_open(0,NULL);player_set_episode(2,4);
  player_hide_controls();assert(!player_controls_visible());
  { float p0=player_pos_sec();
    keyPlayer(SDLK_RIGHT);
    assert(player_controls_visible() && player_focus_in_bar());
    assert(player_pos_sec()>p0+5.0f);
    // #128: a seek that starts hidden brings up ONLY the bar and the time, and stays
    // that way while the person only seeks.
    assert(player_so_bar());
    keyPlayer(SDLK_RIGHT);assert(player_focus_in_bar()&&player_pos_sec()>p0+15.0f);
    keyPlayer(SDLK_LEFT);assert(player_focus_in_bar()&&player_pos_sec()<p0+25.0f);
    assert(player_so_bar()); }
  // DOWN takes the focus to the row; there left/right go back to switching buttons.
  // And the controls come back WHOLE (#128).
  keyPlayer(SDLK_DOWN);assert(!player_focus_in_bar()&&player_controls_visible());
  assert(!player_so_bar());
  keyPlayer(SDLK_RETURN);assert(player_controls_visible());   // OK no Play: alterna
  { float p1=player_pos_sec();
    advanceControls(3);   // Restart
    assert(!player_focus_in_bar()&&player_pos_sec()==p1);
    keyPlayer(SDLK_DOWN);assert(player_asked_tracks()==2); }   // Audio and subtitles
  // From the row, UP goes to the bar and DOWN comes back to the same button.
  keyPlayer(SDLK_UP);assert(player_focus_in_bar());
  keyPlayer(SDLK_DOWN);assert(player_controls_visible()&&!player_focus_in_bar());
  assert(!player_so_bar());
  { float p = player_pos_sec();
    assert(p > 0);
    keyPlayer(SDLK_RETURN);assert(player_pos_sec() == 0); }   // Restart
  // #128: hidden seek and then OK — the OK confirms the seek and brings everything.
  player_hide_controls();assert(!player_controls_visible());
  keyPlayer(SDLK_LEFT);assert(player_so_bar());
  keyPlayer(SDLK_RETURN);assert(player_controls_visible()&&!player_so_bar());
  player_end();
  playerControls(0);testDeck();playerControls(1);
  strcpy(c.kind,"movie");cat_set(&c,1);player_open(0,NULL);
  player_set_episode(2,4);assert(!player_line_episode()[0]);
  advanceControls(20);keyPlayer(SDLK_LEFT);
  keyPlayer(SDLK_RETURN);assert(player_asked_sources() && !episodes_is_open());
  player_end();strcpy(c.kind,"series");

  // --- ISSUE #101: THE SOURCE LIST BELONGS TO AN EPISODE --------------------------
  //
  // The report: finish S2E4, go down the carousel to S2E5, and the player
  // opens S2E4's source — and the "Fontes" sheet inside the player lists those of
  // S2E4. streams.c's list is ONE, global, and until now it was ANONYMOUS: nobody
  // could ask which episode it was for, so it was enough for one path not to
  // redo the search for the next episode to play the previous one's source
  // with no error in the log.
  //
  // The three assertions below fail on 1.3.12: the list survived the
  // episode change intact.
  strcpy(c.imdb,"tt0000101");cat_set(&c,1);cat_set_episodes(0,eps,40);
  { Stream fs;memset(&fs,0,sizeof fs);
    snprintf(fs.label2,sizeof fs.label2,"Fonte do T2E4");
    snprintf(fs.url,sizeof fs.url,"https://example.invalid/s02e04.mp4");
    fs.mp4=1;fs.height_px=1080;
    player_open(0,NULL);player_set_episode(2,4);
    stream_set_target("tt0000101:2:4");stream_set_list(&fs,1);
    assert(stream_n()==1 && stream_list_of_target("tt0000101:2:4"));
    player_sub_style()->delayMs = 1700;
    player_sub_style_changed();
    // LATE RE-CALL with the SAME episode must not discard anything:
    // player_update calls this function every frame while the episode's
    // name does not arrive, and discarding there would cost one search per frame.
    player_set_episode(2,4);
    assert(stream_n()==1);
    assert(player_sub_style()->delayMs == 1700);
    // The user went down to E5: the E4 list is no longer valid.
    player_set_episode(2,5);
    assert(stream_n()==0 && !stream_list_of_target("tt0000101:2:4"));
    assert(player_sub_style()->delayMs == 0);
    player_end(); }
  c.imdb[0]=0;cat_set(&c,1);cat_set_episodes(0,eps,40);

  // --- ISSUE #102: THE SHEET OPENS ON THE CURRENT EPISODE, AND STAYS THERE -----
  //
  // Two halves of the same report. The first: the sheet was born with scroll=0
  // and the spring carried it to the episode — "loads on E1 and then jumps".
  // The second: the republished catalog (cat_set_all zeroes nEps on
  // purpose) empties the list for a few frames, and the focus clamp put the
  // sheet on the first episode of the season when it came back. That is the
  // "goes back to E1 by itself if the user takes a while" — what holds the
  // user in place is the menu on top.
  //
  // T2E12 is the 12th row of season 2 (eps[20..39] = T2E1..T2E20), outside the
  // visible area: it needs scrolling, which is why the scroll is the proof.
  episodes_open(0,2,12);episodes_update(.016f);
  assert(episodes_focus_line()==11);
  { float r=episodes_scroll();
    assert(r>1200.f);                 // already scrolled on the FIRST frame, no spring
    episodes_update(.016f);
    assert(episodes_scroll()==r); } // and still: there is no jump to see
  cat_set(&c,1);                  // discovery republished the catalog
  episodes_update(.016f);         // the sheet is left without a list for a few frames
  assert(cat_n_episodes(0)==0);
  cat_set_episodes(0,eps,40);    // e ela volta
  episodes_update(.016f);
  assert(episodes_focus_line()==11);
  assert(episodes_scroll()>1200.f);
  episodes_close();

  // --- ISSUE #100: A SINGLE "WATCHED" THRESHOLD --------------------------------
  //
  // The app had two numbers for the same event. These cases are the distance
  // between them:
  //
  //   18 min (1080 s), no credits marker. The "next episode" card comes up at
  //   960 s (the 2-minute rule) = 88.9% of the episode. The OLD rule in
  //   player_end only rounded to the end within the last 60 s, and without
  //   that rounding trakt.c sends /scrobble/pause, which marks nothing.
  //   Accepting the next episode that the app itself offered left the episode
  //   unmarked — the #100 report.
  assert(player_rule_card(960,1080,0,0,120));   // the app says: it's over, take the next one
  assert(!(960 >= 1080 - 60));                // the OLD rule said: not over
  assert(player_rule_finished(960,1080,0));  // now both say the same thing
  //   An accepted credits marker decides on its own, here as on the card: 50 min
  //   with credits at 45 (300 s remain = the window of a 50 min episode).
  assert(player_rule_finished(2700,3000,2700));
  assert(!player_rule_finished(2600,3000,2700));
  //   And what did NOT finish keeps not finishing: half the episode marks
  //   nothing, with or without a marker.
  assert(!player_rule_finished(540,1080,0) && !player_rule_card(540,1080,0,0,120));
  assert(!player_rule_finished(0,0,0));      // without a duration there is nothing to conclude

  // The top bar walks through the destinations horizontally. Settings sits on
  // the right; the avatar on the left opens the compact profile menu.
  menu_start();menu_open();keyMenu(SDLK_RIGHT);keyMenu(SDLK_RETURN);
  assert(menu_dest()==MENU_FETCH && menu_changed_dest() && !menu_changed_dest());
  menu_open();keyMenu(SDLK_RIGHT);keyMenu(SDLK_RETURN);
  assert(menu_dest()==MENU_LIBRARY && menu_changed_dest());   // 2.0: Home, Find, Yours
  menu_open();keyMenu(SDLK_RIGHT);keyMenu(SDLK_RIGHT);keyMenu(SDLK_RETURN);   // the bell sits between
  assert(menu_dest()==MENU_SETTINGS && menu_changed_dest());
  menu_open();keyMenu(SDLK_DOWN);
  assert(!menu_is_open() && menu_dest()==MENU_SETTINGS);
  assert(!menu_label(MENU_EXPLORE)[0] && !menu_label(MENU_GUIDE)[0] &&
         !menu_label(MENU_PROFILE)[0]);
  menu_set_dest(MENU_GUIDE);assert(menu_dest()==MENU_START);
  menu_set_dest(MENU_FETCH);
  // The avatar on the left is gone with the three places: LEFT stays on Home.
  menu_start();menu_open();keyMenu(SDLK_LEFT);keyMenu(SDLK_RETURN);
  assert(!menu_is_open() && menu_dest()==MENU_START && !menu_asked_manage_profiles());
  char folder[]="/tmp/nuvio-progress-test-XXXXXX",file[256];assert(mkdtemp(folder));
  snprintf(file,sizeof file,"%s/catalogo.txt",folder);
  FILE *fp=fopen(file,"w");assert(fp);fclose(fp);
  cat_load(folder);strcpy(c.imdb,"tt0000001");cat_set(&c,1);
  c.progress=95;assert(cat_history_state_item(0)<0);
  cat_history_set_id("tt0000001","series",1);
  assert(cat_history_state_item(0)==1);
  cat_history_set_id("tt0000001:2:4","series",0);
  assert(cat_history_state_item(0)==0);
  cat_save_progress_ep(0,500,1000,2,4);
  c.season=1;c.episode2=1;strcpy(c.nameEpisode,"Nome antigo");
  cat_set(&c,1);
  assert(cat_item(0)->season==2 && cat_item(0)->episode2==4 && cat_item(0)->progress==50);
  assert(!cat_item(0)->nameEpisode[0]);
  unlink(file);snprintf(file,sizeof file,"%s/progresso.txt",folder);unlink(file);rmdir(folder);

  // LIVE CHANNEL: the LG remote's scancodes (SDL_webOS.h) become requests
  // — CH+/- = zap in guide order, DOWN and BLUE = overlay. In a MOVIE the
  // same keys must not trigger any of this.
  { CatItem tv={0};
    snprintf(tv.kind,sizeof tv.kind,"channel");
    snprintf(tv.title_text,sizeof tv.title_text,"Canal Teste");
    snprintf(tv.imdb,sizeof tv.imdb,"cs:channel:teste");
    cat_set(&tv,1);
    player_open(0,NULL);
    assert(player_is_open());
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480; /* CH_UP */
      player_event(&e);assert(player_asked_zap()==1 && !player_asked_zap()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=481; /* CH_DOWN */
      player_event(&e);assert(player_asked_zap()==-1); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_event(&e);assert(player_asked_guide()==1 && !player_asked_guide()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=489; /* BLUE */
      player_event(&e);assert(player_asked_guide()==1); }
    // REPUBLISH MID-SESSION: discovery swaps the per-row item vector
    // (cat_set), and the player's index now points at another title. The
    // channel session must NOT die with it — Down keeps opening the overlay
    // and player_id_channel returns the frozen id.
    { CatItem movie={0};
      snprintf(movie.kind,sizeof movie.kind,"movie");
      snprintf(movie.title_text,sizeof movie.title_text,"Filme Que Entrou No Lugar");
      snprintf(movie.imdb,sizeof movie.imdb,"tt9999999");
      cat_set(&movie,1); }
    assert(!strcmp(player_id_channel(),"cs:channel:teste"));
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_event(&e);assert(player_asked_guide()==1); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_event(&e);assert(player_asked_zap()==1); }
    // player_mark_channel: whoever opened from the guide marks the session even
    // if the index already came out wrong from an earlier republish.
    player_end();
    { CatItem movie={0}, marked={0};
      snprintf(movie.kind,sizeof movie.kind,"movie");
      snprintf(movie.imdb,sizeof movie.imdb,"tt8888888");
      cat_set(&movie,1);
      player_open(0,NULL);
      assert(!player_id_channel()[0]);
      snprintf(marked.imdb,sizeof marked.imdb,"cs:channel:marcado");
      snprintf(marked.title_text,sizeof marked.title_text,"Canal Marcado");
      snprintf(marked.kind,sizeof marked.kind,"channel");
      player_mark_channel(&marked);
      assert(!strcmp(player_id_channel(),"cs:channel:marcado"));
      { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
        player_event(&e);assert(player_asked_guide()==1); }
    }
    // And outside a channel, CH+/- is not zap: it follows the player's normal path.
    player_end();
    strcpy(tv.kind,"movie");cat_set(&tv,1);player_open(0,NULL);
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_event(&e);assert(!player_asked_zap()); }
    player_end();
    strcpy(tv.kind,"series");cat_set(&tv,1);
  }
  puts("PASS: 40 sources, DV in filename, DVD negative, no fake sources, 40 episodes, focus/selection and episode title.");
}

static void capture(const char *name_str,SDL_Window *win,int panel) {
  for(int i=0;i<90;i++) {
    SDL_PumpEvents();txt_new_frame();tex_new_frame();tex_pump(6);
    if(panel!=6) player_update(1.f/60,SDL_GetTicks());
    episodes_update(1.f/60);
    stream_sheet_update(1.f/60,SDL_GetTicks());tracks_update(1.f/60,SDL_GetTicks());
    glClearColor(.025,.025,.03,1);glClear(GL_COLOR_BUFFER_BIT);
    if(panel<4) player_draw(SDL_GetTicks());
    if(panel==6) pause_screen_draw(SDL_GetTicks(),0);
    if(panel==5) {
      profile_update(1.f/60,SDL_GetTicks());profile_draw(SDL_GetTicks());
    }
    if(panel==4) {
      CatItem c=*cat_item(0);c.season=2;c.episode2=4;c.remainingMin=85;c.progress=34;
      strcpy(c.nameEpisode,"The Harmonium");
      // A light background and a wide corner make visible any veil that goes past
      // the rounded mask, as on the card over the Home hero.
      gfx_color((GfxRect){150,330,1430,310},0,.45f,.25f,.25f,1);
      for(int k=0;k<3;k++) {
        GfxRect r={180+k*470.f,360,440,248};
        gfx_color(r,.16f,.18f+.05f*k,.24f,.30f,1);
        resume_draw(&c,r,.16f);
      }
      menu_update(1.f/60,SDL_GetTicks());menu_draw(SDL_GetTicks());
    }
    if(panel==1) episodes_draw();
    if(panel==2) stream_sheet_draw(SDL_GetTicks());
    if(panel==3) tracks_draw(SDL_GetTicks());
    if(i==89) {
      if(panel==4) {
        // The four points are outside the 40 px radius of the art, but inside the
        // old fixed 14 px radius veil. They must keep the light background.
        const int xs[2]={185,615}, ys[2]={365,603};
        for(int cy=0;cy<2;cy++)for(int cx=0;cx<2;cx++) {
          unsigned char corner[4];
          glReadPixels(xs[cx],1079-ys[cy],1,1,GL_RGBA,GL_UNSIGNED_BYTE,corner);
          assert(corner[0]>80);
        }
      }
      unsigned char *pix=malloc(1920*1080*4);assert(pix);
      glReadPixels(0,0,1920,1080,GL_RGBA,GL_UNSIGNED_BYTE,pix);
      SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,1920,1080,32,SDL_PIXELFORMAT_RGBA32);assert(s);
      for(int y=0;y<1080;y++)memcpy((char*)s->pixels+y*s->pitch,pix+(1079-y)*1920*4,1920*4);
      assert(SDL_SaveBMP(s,name_str)==0);SDL_FreeSurface(s);free(pix);
    }
    SDL_GL_SwapWindow(win);SDL_Delay(8);
  }
}
int main(int argc,char **argv) {
  assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0);
  test();
  if(argc<2)return 0;
  if(!strcmp(argv[1],"--social")) {
    net_prepare();assert(trakt_load("deploy/app/art"));
    CatItem *social=calloc(8,sizeof *social);assert(social);
    int n=trakt_social(social,8);assert(n>0);
    for(int i=0;i<n;i++)assert(social[i].imdb[0]&&social[i].country[0]&&social[i].title_text[0]);
    printf("PASS: %d real activities, with author and title.\n",n);free(social);return 0;
  }
  if(!strcmp(argv[1],"--live")) {
    net_prepare();
    addons_load("deploy/app/art");addons_fetch("tt14688458:2:4","series");
    for(int i=0;i<900 && addons_state()==ADD_FETCHING;i++)SDL_Delay(100);
    assert(addons_state()!=ADD_FETCHING);
    int dv=0,mp4dv=0;
    for(int i=0;i<stream_n();i++) {
      const Stream *s=stream_item(i);dv+=!!s->dolbyVision;
      if(s->mp4 && s->dolbyVision) {mp4dv++;printf("MP4/DV at position %d of %d\n",i+1,stream_n());}
    }
    printf("LIVE Silo T2E4: %d direct sources, %d DV, %d MP4/DV (no URL exposed).\n",stream_n(),dv,mp4dv);
    addons_fetch_subtitles("tt14688458:2:4","series");
    for(int i=0;i<300 && addons_n_subtitles()==0;i++)SDL_Delay(100);
    assert(addons_n_subtitles()>0);
    for(int i=0;i<addons_n_subtitles();i++) {
      const Subtitle *l=addons_subtitle(i);
      assert(l && strstr(l->label2,"T2E4"));
    }
    { const Subtitle *l=addons_subtitle(0);char *s=l?net_download(l->url,20):NULL;
      SubtitleCue *v=NULL;int n=s?subtitle_extract(s,&v):0;
      assert(n>10);free(v);free(s);
      printf("LIVE OpenSubtitles: file downloaded and parsed by the overlay (%d blocks).\n",n); }
    printf("LIVE OpenSubtitles: %d subtitles, all confirmed for T2E4 (no URL exposed).\n",
           addons_n_subtitles());
    addons_end();
    if(trakt_load("deploy/app/art")) {
      extras_request("tt14688458",1,0);
      for(int i=0;i<300 && !extras_progress_ready();i++)SDL_Delay(100);
      int t=0,e=0;
      printf("LIVE Trakt: histórico=%s, próximo=%s",extras_progress_ready()?"recebido":"indisponível",extras_next_episode(&t,&e)?"yes":"não informado");
      if(t&&e)printf(" T%dE%d",t,e);
      puts(" (consulta somente leitura)");
      if(t&&e) {
        CatItem c={0};strcpy(c.imdb,"tt14688458");strcpy(c.kind,"series");strcpy(c.title_text,"Silo");
        cat_set(&c,1);
        HomeItem it={0};it.idx_=0;it.rect=(GfxRect){0,0,320,180};it.title_text=c.title_text;
        detail_open(&it);int dt=0,of=0;
        assert(detail_ep_focus(&dt,&of) && dt==t && of==e);
        puts("PASS: Play button target matches the real next episode from Trakt.");
      }
    }
    fflush(stdout);_exit(0);   // detached threads are still working: exit() would pull the floor from under them
  }
  IMG_Init(IMG_INIT_PNG|IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_Window *w=SDL_CreateWindow("Nuvio: player review",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,1920,1080,SDL_WINDOW_OPENGL|SDL_WINDOW_SHOWN);assert(w);
  SDL_GLContext gl=SDL_GL_CreateContext(w);assert(gl);SDL_GL_SetSwapInterval(0);
  glViewport(0,0,1920,1080);gfx_size_target(1920,1080);assert(gfx_start());
  assert(txt_start("deploy/app",1));tex_start(64);
  gfx_icons_dir("deploy/app/art");
  if(!strcmp(argv[1],"--profile")) {
    ProfileData d={0};net_prepare();
    tex_cache_dir("deploy/app/art/cache");
    assert(trakt_load("deploy/app/art"));assert(trakt_profile(&d));
    profile_start();profile_open();profile_set_data(&d);
    capture("/tmp/nuvio-profile.bmp",w,5);
    SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
    profile_event(&e);capture("/tmp/nuvio-profile-calendar.bmp",w,5);
    for(int i=0;i<6;i++)profile_event(&e);
    capture("/tmp/nuvio-profile-ranks.bmp",w,5);
    // The profile side panel no longer exists; the equivalent capture today
    // is the Saved panel, which occupies the same frame.
    spanel_open();spanel_update(1.0f,SDL_GetTicks());
    capture("/tmp/nuvio-salvos-painel.bmp",w,5);
    fflush(stdout);_exit(0);   // detached threads are still working: exit() would pull the floor from under them
  }
  cat_load("deploy/app/art");
  CatItem c={0};if(cat_n())c=*cat_item(0);
  for(int i=0;i<cat_n();i++) if(!strcmp(cat_item(i)->title_text,"Silo")){c=*cat_item(i);break;}
  /* The package may not contain Silo: do not pair the logo of another work. */
  if(strcmp(c.title_text,"Silo"))c.logo[0]=c.backdrop[0]=c.poster[0]=0;
  c.imdb[0]=0;snprintf(c.kind,sizeof c.kind,"series");snprintf(c.title_text,sizeof c.title_text,"Silo");
  snprintf(c.meta,sizeof c.meta,"2024 · 2 temporadas");
  snprintf(c.synopsis,sizeof c.synopsis,"Juliette descobre segredos do silo enquanto busca respostas sobre o mundo exterior.");
  c.nSeasons=3;c.seasons[0]=1;c.seasons[1]=2;c.seasons[2]=3;cat_set(&c,1);
  const char *names[]={"The Engineer","Order","Solo","The Harmonium","Descent"};
  CatEp ep[5]={0};
  for(int i=0;i<5;i++) {
    ep[i].season=2;ep[i].episode2=i+1;snprintf(ep[i].name_str,sizeof ep[i].name_str,"%s",names[i]);
    snprintf(ep[i].data,sizeof ep[i].data,"5 de dezembro de 2024");snprintf(ep[i].duration,sizeof ep[i].duration,"53 min");
    snprintf(ep[i].synopsis,sizeof ep[i].synopsis,"Juliette sets out on a dangerous quest to retrieve a suit so she can return home.");
  }
  cat_set_episodes(0,ep,5);player_open(0,NULL);player_set_episode(2,4);
  capture("/tmp/nuvio-player-loading.bmp",w,0);
  // #128: seek started with the controls hidden — only bar and time. The
  // pair of captures shows the before (bar only) and the after of DOWN (all).
  { SDL_Event e={0};e.type=SDL_KEYDOWN;
    e.key.keysym.sym=SDLK_DOWN;player_event(&e);capture("/tmp/nuvio-player-escondido.bmp",w,0);
    e.key.keysym.sym=SDLK_RIGHT;player_event(&e);assert(player_so_bar());
    capture("/tmp/nuvio-player-busca.bmp",w,0);
    e.key.keysym.sym=SDLK_DOWN;player_event(&e);assert(!player_so_bar());
    capture("/tmp/nuvio-player-busca-cheio.bmp",w,0); }
  { Uint32 now=SDL_GetTicks();
    pause_screen_update(1.f/60,now,1,0,"S2E4 · The Harmonium");
    for(int i=0;i<60;i++) pause_screen_update(1.f/60,now+5001,1,0,"S2E4 · The Harmonium");
    assert(pause_screen_visible());
    capture("/tmp/nuvio-player-pause.bmp",w,6);
    pause_screen_close(); }
  // A key while paused restarts the 5 s wait: the pause screen must not come
  // up 5 s after pausing while the person is still browsing the controls.
  { Uint32 now=SDL_GetTicks();
    pause_screen_update(1.f/60,now,1,0,"x");
    pause_screen_update(1.f/60,now+4000,1,0,"x");
    pause_screen_defer();
    pause_screen_update(1.f/60,now+4001,1,0,"x");
    pause_screen_update(1.f/60,now+8000,1,0,"x");
    assert(!pause_screen_visible());
    pause_screen_update(1.f/60,now+9002,1,0,"x");
    assert(pause_screen_visible());
    pause_screen_close(); }
  episodes_open(0,2,4);capture("/tmp/nuvio-player-episodes.bmp",w,1);episodes_close();
  Stream s[5]={0};
  for(int i=0;i<5;i++) {
    snprintf(s[i].label2,sizeof s[i].label2,"Silo S02 E04");snprintf(s[i].provider,sizeof s[i].provider,"Addon de teste");
    snprintf(s[i].description,sizeof s[i].description,"English | Portuguese\nSilo.S02E04.2160p.WEB.DV.Atmos.mp4");
    s[i].mp4=s[i].dolbyVision=s[i].dolbyAtmos=1;s[i].height_px=2160;s[i].sizeMB=11264;
  }
  stream_set_list(s,5);stream_sheet_context(player_line_episode());stream_sheet_open();
  capture("/tmp/nuvio-player-sources.bmp",w,2);
  tracks_open_em(1);capture("/tmp/nuvio-player-subtitles.bmp",w,3);
  keyTracks(SDLK_UP);keyTracks(SDLK_RETURN);
  capture("/tmp/nuvio-player-subtitle-style.bmp",w,3);
  tracks_open_em(0);capture("/tmp/nuvio-player-audio.bmp",w,3);
  menu_start();capture("/tmp/nuvio-player-cards.bmp",w,4);
  menu_open();capture("/tmp/nuvio-player-menu.bmp",w,4);
  menu_close();menu_start();menu_open();keyMenu(SDLK_LEFT);
  keyMenu(SDLK_RETURN);
  capture("/tmp/nuvio-player-profile-menu.bmp",w,4);
  menu_close();
  // Magic Remote: hover reveals the center labels; leaving collapses the menu.
  { SDL_Event m={0};
    menu_start();
    pointer_test_window(1920,1080);
    pointer_start();
    m.type=SDL_MOUSEMOTION;m.motion.x=960;m.motion.y=68;
    assert(pointer_event(&m,menu_event));
    pointer_frame(SDL_GetTicks());menu_draw(SDL_GetTicks());pointer_draw();
    m.motion.x=961;
    assert(pointer_event(&m,menu_event));
    assert(menu_is_open());
    m.motion.x=100;m.motion.y=200;
    assert(pointer_event(&m,menu_event));
    menu_update(1.f/60,SDL_GetTicks());
    assert(!menu_is_open()); }
  tex_end();txt_end();gfx_end();SDL_GL_DeleteContext(gl);SDL_DestroyWindow(w);SDL_Quit();
  puts("PASS: review captures in /tmp/nuvio-player-*.bmp (test data, no real playback).");
  fflush(stdout);_exit(0);   // detached threads are still working
}
