#include "streams.h"
#include "catalogo.h"
#include "episodios.h"
#include "player.h"
#include "ajustes.h"
#include "faixas.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "extras.h"
#include "trakt.h"
#include "addons.h"
#include "rede.h"
#include "detail.h"
#include "home.h"
#include "menu.h"
#include "perfis.h"
#include "ponteiro.h"
#include "continuar.h"
#include "legenda.h"
#include "intro.h"
#include "perfil.h"
#include "salvospainel.h"
#include "salvos.h"
#include "social.h"
#include "pausao.h"
#include <SDL2/SDL_image.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int cat_historico_estado_item(int indice);
extern void cat_historico_definir_id(const char *imdb, const char *tipo, int visto);

// THE KEYDOWN+KEYUP PAIR, and not just the KEYDOWN. The episodes sheet started
// deciding OK on the key's RELEASE, because it is what knows the DURATION — and
// the duration is what separates "open the episode" from "hold to mark as
// watched". Sending only the press left the tap half done, and the test caught
// that in the first round. A real remote always sends both.
static void tecla(SDL_Keycode k) {
  SDL_Event e={0};
  e.type=SDL_KEYDOWN;e.key.keysym.sym=k;episodios_evento(&e);
  e.type=SDL_KEYUP;episodios_evento(&e);
}
static void teclaPlayer(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;player_evento(&e);
}
static void teclaFaixas(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;faixas_evento(&e);
}
static void avancarControles(int n) {
  for (int i = 0; i < n; i++) teclaPlayer(SDLK_RIGHT);
}
static void teclaMenu(SDL_Keycode k) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=k;menu_evento(&e);
}
static void testar(void) {
  perfil_iniciar();perfil_abrir();
  assert(perfil_aberto());
  { PerfilDados pd={0};
    snprintf(pd.nome,sizeof pd.nome,"Perfil de teste");
    snprintf(pd.usuario,sizeof pd.usuario,"teste");
    pd.periodo[0]='J'; pd.periodo[1]=0;
    perfil_definir_dados(&pd);
    perfil_definir_carregando(1);
    perfil_definir_erro("rede indisponível");
    perfil_definir_dados(NULL);
  }
  // Without a snapshot, OK on the full screen asks for a retry. (This stretch covered
  // the "Sua atividade" side panel, removed: its three buttons — Fechar,
  // Atualizar, Ver perfil completo — no longer exist, because the two shortcuts
  // that opened the panel now go straight to the destination. What is left testable
  // is the refresh request and Back.)
  SDL_Event pe={0};pe.type=SDL_KEYDOWN;pe.key.keysym.sym=SDLK_RETURN;
  perfil_evento(&pe);
  assert(perfil_pediu_atualizar());
  pe.key.keysym.sym=SDLK_ESCAPE;perfil_evento(&pe);
  assert(!perfil_aberto() && perfil_quer_sair());

  // SAVED PANEL, what the BLUE key opens now. With the list empty it has
  // no row at all, so OK cannot invent an open request — it was the
  // easiest path to an out-of-range index.
  spainel_abrir();
  assert(spainel_aberto() && spainel_visivel());
  { SDL_Event se={0};se.type=SDL_KEYDOWN;
    se.key.keysym.sym=SDLK_DOWN;spainel_evento(&se);
    se.key.keysym.sym=SDLK_RETURN;spainel_evento(&se);
    assert(salvos_n()>0 || spainel_pediu_abrir()==NULL);
    se.key.keysym.sym=SDLK_LEFT;spainel_evento(&se);
    assert(!spainel_aberto()); }
  char json[24000];size_t p=0;
  LegendaCue *lc=NULL;
  int nc=legenda_extrair("WEBVTT\n\n00:00:01.000 --> 00:00:03.250\n<i>Olá &amp; bem-vindo</i>\n\n2\n00:00:04,000 --> 00:00:06,000\nSegunda linha\n",&lc);
  assert(nc==2&&lc[0].inicio==1.0&&lc[0].fim==3.25&&!strcmp(lc[0].texto,"Olá & bem-vindo"));free(lc);
  // TheIntroDB FORMAT, which replaced api.introdb.app: key with ARRAY,
  // times in MILLISECONDS and "credits" in place of "outro". The old payload
  // ("intro":{"start_sec":12,...}) no longer exists in any response. The
  // fine coverage of the reader is in tests/intro.sh; here only the thread
  // that proves the player still sees the two types is left.
  IntroTrecho it[3];int ni=intro_extrair("{\"intro\":[{\"start_ms\":12000,\"end_ms\":44000}],"
                                         "\"credits\":[{\"start_ms\":3000000,\"end_ms\":3060000}]}",it,3);
  assert(ni==2&&it[0].tipo==INTRO_ABERTURA&&it[0].fim==44&&it[1].tipo==INTRO_CREDITOS);
  char legurl[256];
  video_normalizar_url_legenda("https://subs.example/file/123",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.srt"));
  video_normalizar_url_legenda("https://subs.example/file/123?x=1",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.srt?x=1"));
  video_normalizar_url_legenda("https://subs.example/file/123.VTT?x=1",legurl,sizeof legurl);
  assert(!strcmp(legurl,"https://subs.example/file/123.VTT?x=1"));
  p+=snprintf(json+p,sizeof json-p,"{\"streams\":[");
  for(int i=0;i<40;i++) p+=snprintf(json+p,sizeof json-p,
    "%s{\"name\":\"Fonte %d\",\"url\":\"https://example.invalid/%d\",\"behaviorHints\":{\"filename\":\"Silo.S02E04.%s\"}}",
    i?",":"",i,i,i==37?"2160p.DV.Atmos.mp4":"1080p.DVDRip.mkv");
  snprintf(json+p,sizeof json-p,"]}");
  Stream *v=NULL;int n=stream_extrair(json,"Fixture",&v);
  assert(n==40 && v[37].dolbyVision && v[37].mp4 && v[37].dolbyAtmos && v[37].altura==2160);
  assert(!v[0].dolbyVision);
  stream_definir_lista(v,n);free(v);
  assert(stream_n()==40 && stream_automatico()==37 && stream_item(40)==NULL);
  stream_definir_lista(NULL,0);assert(stream_n()==0 && stream_automatico()==-1);
  n=stream_extrair("{\"streams\":[{\"infoHash\":\"abc\"},{\"externalUrl\":\"https://example.invalid\"},{\"url\":\"https://example.invalid/a.mp4\",\"title\":\"4K [DV] Atmos\"}]}","Fixture",&v);
  // THREE, AND NOT ONE. This assertion said `n==1`, from when a source without a URL was
  // garbage to be discarded. Debrid support changed the contract and the line stayed
  // behind: a bare infoHash IS a valid source — the URL is born later, in
  // stream_definir_lista (streams.c:146), and stream_parse.c:40 records
  // the why ("as AIOStreams sends it"). externalUrl also counts, as a URL.
  //
  // What this case really proves, and why it exists, is that the flags
  // come out of the "title" field when there is no "name" or "description" — and it is the only
  // place where many addons put the quality.
  assert(n==3);
  assert(!v[0].url[0] && !strcmp(v[0].infoHash,"abc"));      // torrent puro
  assert(!strcmp(v[1].url,"https://example.invalid"));       // externalUrl vira url
  assert(v[2].mp4 && v[2].dolbyVision && v[2].altura==2160); // flags do "title"
  free(v);
  char longa[4500];memset(longa,'a',sizeof longa);memcpy(longa,"https://example.invalid/",24);longa[4090]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\",\"name\":\"DV/HDR 4K MP4\"}]}",longa);
  n=stream_extrair(json,"Fixture",&v);assert(n==1 && strlen(v[0].url)==4090 && v[0].dolbyVision);free(v);
  longa[4090]='a';longa[4400]=0;
  snprintf(json,sizeof json,"{\"streams\":[{\"url\":\"%s\"}]}",longa);
  n=stream_extrair(json,"Fixture",&v);assert(n==0);free(v);
  CatItem c={0};snprintf(c.tipo,sizeof c.tipo,"series");snprintf(c.titulo,sizeof c.titulo,"Silo");
  c.nTemporadas=2;c.temporadas[0]=1;c.temporadas[1]=2;cat_definir(&c,1);
  CatEp eps[40]={0};
  for(int i=0;i<40;i++){eps[i].temporada=i/20+1;eps[i].episodio=i%20+1;snprintf(eps[i].nome,sizeof eps[i].nome,"Episódio %d",i+1);}
  cat_definir_episodios(0,eps,40);assert(cat_n_episodios(0)==40);
  episodios_abrir(0,2,4);episodios_atualizar(.016f);tecla(SDLK_RETURN);
  int t=0,e=0;assert(!episodios_aberto() && !episodios_escolheu(&t,&e));
  episodios_abrir(0,2,4);episodios_atualizar(.016f);tecla(SDLK_DOWN);tecla(SDLK_RETURN);
  assert(episodios_escolheu(&t,&e) && t==2 && e==5);
  assert(!episodios_escolheu(&t,&e));
  player_abrir(0,NULL);player_definir_episodio(2,4);
  // THE ABBREVIATION FOLLOWS THE LANGUAGE: T for Temporada in Portuguese, S for Season in
  // English. It was the fix for issue #12 — the sentence is built with snprintf, and
  // i18n now wraps the FORMAT, so "T%dE%d" has a pair in the table.
  //
  // This line demanded a fixed "T2E4", and so it depended on the MACHINE'S LANGUAGE:
  // ajustes.c reads the real ajustes.txt, and on this bench it is in English
  // (ingles=1), so the label came out "S2E4" and the test died here. Asking
  // ajustes itself takes the machine out of the equation.
  assert(strstr(player_linha_episodio(), ajustes_idioma_ingles() ? "S2E4" : "T2E4"));
  assert(strstr(player_linha_episodio(),"Episódio 24"));
  assert(player_proximo_episodio()&&player_proximo_episodio()->temporada==2&&player_proximo_episodio()->episodio==5);
  // 1.6 row: DOWN on the row opens "Audio and subtitles" on the subtitles column.
  teclaPlayer(SDLK_DOWN);assert(player_pediu_faixas()==2);
  assert(player_controles_visiveis());
  teclaPlayer(SDLK_UP);assert(player_foco_na_barra());       // the bar sits above the row
  teclaPlayer(SDLK_DOWN);assert(!player_foco_na_barra() && player_controles_visiveis());
  avancarControles(20);teclaPlayer(SDLK_LEFT);teclaPlayer(SDLK_RETURN);   // Sources, left of Aspect
  assert(player_pediu_fontes());
  assert(player_carregando());player_encerrar();
  // 1.6: UP goes row -> bar and stays there; it never opens the sheet. DOWN
  // from the bar returns to the row, and only DOWN on the row opens it.
  player_abrir(0,NULL);player_definir_episodio(2,4);
  teclaPlayer(SDLK_UP);assert(player_foco_na_barra());
  teclaPlayer(SDLK_UP);assert(player_foco_na_barra() && !player_pediu_faixas());
  teclaPlayer(SDLK_DOWN);assert(!player_foco_na_barra() && !player_pediu_faixas());
  teclaPlayer(SDLK_RETURN);assert(!player_pediu_faixas()); // back on Play
  player_encerrar();
  faixas_abrir_em(1);assert(faixas_aberta());
  teclaFaixas(SDLK_UP);teclaFaixas(SDLK_RETURN); // Ajustes de legenda
  assert(faixas_aberta());
  teclaFaixas(SDLK_ESCAPE);assert(faixas_aberta()); // Volta para faixas
  teclaFaixas(SDLK_ESCAPE);assert(!faixas_aberta());
  faixas_abrir_em(0);assert(faixas_aberta());
  teclaFaixas(SDLK_UP);teclaFaixas(SDLK_RETURN); // Mixagem
  assert(faixas_aberta());
  teclaFaixas(SDLK_ESCAPE);assert(faixas_aberta());
  teclaFaixas(SDLK_ESCAPE);assert(!faixas_aberta());
  // #109: the key that reveals the controls decides the focus. With the focus on
  // Subtitles and the controls hidden, OK pauses and the controls come up ON PLAY
  // — the next OK toggles again instead of opening the subtitles sheet.
  // A session without a URL also has no video of its own (record 1518).
  player_abrir(0,NULL);assert(!player_tem_video());player_definir_episodio(2,4);
  avancarControles(20);teclaPlayer(SDLK_LEFT);   // focus on Sources
  player_esconder_controles();assert(!player_controles_visiveis());   // BACK, once a source plays
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis());
  teclaPlayer(SDLK_RETURN);assert(!player_pediu_fontes());
  // The physical Play/Pause key (SDLK_PAUSE, translated by the Samsung shell)
  // with the controls UP and the focus on Subtitles: toggles, does not open the sheet.
  avancarControles(20);teclaPlayer(SDLK_LEFT);
  teclaPlayer(SDLK_PAUSE);teclaPlayer(SDLK_RETURN);assert(!player_pediu_fontes());
  player_encerrar();
  // #122: the text AVPlay delivers in onsubtitlechange becomes plain text
  // for the overlay (SRT with HTML tags, ASS with {\tags} and \N).
  { char t[256];
    snprintf(t,sizeof t,"<i>Olá</i><br/><font color=\"#ff0\">mundo</font>\n");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Olá\nmundo"));
    snprintf(t,sizeof t,"{\\an8}{\\i1}Letreiro\\Nsegunda\\hlinha{\\i0}");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Letreiro\nsegunda linha"));
    // As Tizen 10's AVPlay really delivered it (emulator, MKV with SRT):
    // "Primeira fala\r\u0000" — the NUL cuts the string, the \r is left over.
    snprintf(t,sizeof t,"Primeira fala\r");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Primeira fala"));
    snprintf(t,sizeof t,"Tom &amp; Jerry &lt;3");
    player_limpar_legenda_nativa(t);assert(!strcmp(t,"Tom & Jerry <3"));
    // Outside Samsung there is no embedded subtitle for the app to draw.
    assert(!player_texto_legenda_nativa(t,sizeof t)&&!t[0]); }
  // #121: with the controls HIDDEN, left/right is seek, as on
  // YouTube and Netflix — the controls come up with the focus ON THE BAR and the first
  // tap already moves 10 s. Before they came up with the focus on the buttons and the next tap
  // switched buttons instead of advancing.
  player_abrir(0,NULL);player_definir_episodio(2,4);
  player_esconder_controles();assert(!player_controles_visiveis());
  { float p0=player_posicao_seg();
    teclaPlayer(SDLK_RIGHT);
    assert(player_controles_visiveis() && player_foco_na_barra());
    assert(player_posicao_seg()>p0+5.0f);
    // #128: a seek that starts hidden brings up ONLY the bar and the time, and stays
    // that way while the person only seeks.
    assert(player_so_barra());
    teclaPlayer(SDLK_RIGHT);assert(player_foco_na_barra()&&player_posicao_seg()>p0+15.0f);
    teclaPlayer(SDLK_LEFT);assert(player_foco_na_barra()&&player_posicao_seg()<p0+25.0f);
    assert(player_so_barra()); }
  // DOWN takes the focus to the row; there left/right go back to switching buttons.
  // And the controls come back WHOLE (#128).
  teclaPlayer(SDLK_DOWN);assert(!player_foco_na_barra()&&player_controles_visiveis());
  assert(!player_so_barra());
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis());   // OK no Play: alterna
  { float p1=player_posicao_seg();
    avancarControles(3);   // Restart
    assert(!player_foco_na_barra()&&player_posicao_seg()==p1);
    teclaPlayer(SDLK_DOWN);assert(player_pediu_faixas()==2); }   // Audio and subtitles
  // From the row, UP goes to the bar and DOWN comes back to the same button.
  teclaPlayer(SDLK_UP);assert(player_foco_na_barra());
  teclaPlayer(SDLK_DOWN);assert(player_controles_visiveis()&&!player_foco_na_barra());
  assert(!player_so_barra());
  { float p = player_posicao_seg();
    assert(p > 0);
    teclaPlayer(SDLK_RETURN);assert(player_posicao_seg() == 0); }   // Restart
  // #128: hidden seek and then OK — the OK confirms the seek and brings everything.
  player_esconder_controles();assert(!player_controles_visiveis());
  teclaPlayer(SDLK_LEFT);assert(player_so_barra());
  teclaPlayer(SDLK_RETURN);assert(player_controles_visiveis()&&!player_so_barra());
  player_encerrar();
  strcpy(c.tipo,"movie");cat_definir(&c,1);player_abrir(0,NULL);
  player_definir_episodio(2,4);assert(!player_linha_episodio()[0]);
  avancarControles(20);teclaPlayer(SDLK_LEFT);
  teclaPlayer(SDLK_RETURN);assert(player_pediu_fontes() && !episodios_aberto());
  player_encerrar();strcpy(c.tipo,"series");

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
  strcpy(c.imdb,"tt0000101");cat_definir(&c,1);cat_definir_episodios(0,eps,40);
  { Stream fs;memset(&fs,0,sizeof fs);
    snprintf(fs.rotulo,sizeof fs.rotulo,"Fonte do T2E4");
    snprintf(fs.url,sizeof fs.url,"https://example.invalid/s02e04.mp4");
    fs.mp4=1;fs.altura=1080;
    player_abrir(0,NULL);player_definir_episodio(2,4);
    stream_definir_alvo("tt0000101:2:4");stream_definir_lista(&fs,1);
    assert(stream_n()==1 && stream_lista_do_alvo("tt0000101:2:4"));
    player_leg_estilo()->atrasoMs = 1700;
    player_leg_estilo_mudou();
    // LATE RE-CALL with the SAME episode must not discard anything:
    // player_atualizar calls this function every frame while the episode's
    // name does not arrive, and discarding there would cost one search per frame.
    player_definir_episodio(2,4);
    assert(stream_n()==1);
    assert(player_leg_estilo()->atrasoMs == 1700);
    // The user went down to E5: the E4 list is no longer valid.
    player_definir_episodio(2,5);
    assert(stream_n()==0 && !stream_lista_do_alvo("tt0000101:2:4"));
    assert(player_leg_estilo()->atrasoMs == 0);
    player_encerrar(); }
  c.imdb[0]=0;cat_definir(&c,1);cat_definir_episodios(0,eps,40);

  // --- ISSUE #102: THE SHEET OPENS ON THE CURRENT EPISODE, AND STAYS THERE -----
  //
  // Two halves of the same report. The first: the sheet was born with scroll=0
  // and the spring carried it to the episode — "loads on E1 and then jumps".
  // The second: the republished catalog (cat_definir_tudo zeroes nEps on
  // purpose) empties the list for a few frames, and the focus clamp put the
  // sheet on the first episode of the season when it came back. That is the
  // "goes back to E1 by itself if the user takes a while" — what holds the
  // user in place is the menu on top.
  //
  // T2E12 is the 12th row of season 2 (eps[20..39] = T2E1..T2E20), outside the
  // visible area: it needs scrolling, which is why the scroll is the proof.
  episodios_abrir(0,2,12);episodios_atualizar(.016f);
  assert(episodios_foco_linha()==11);
  { float r=episodios_rolagem();
    assert(r>1200.f);                 // already scrolled on the FIRST frame, no spring
    episodios_atualizar(.016f);
    assert(episodios_rolagem()==r); } // and still: there is no jump to see
  cat_definir(&c,1);                  // discovery republished the catalog
  episodios_atualizar(.016f);         // the sheet is left without a list for a few frames
  assert(cat_n_episodios(0)==0);
  cat_definir_episodios(0,eps,40);    // e ela volta
  episodios_atualizar(.016f);
  assert(episodios_foco_linha()==11);
  assert(episodios_rolagem()>1200.f);
  episodios_fechar();

  // --- ISSUE #100: A SINGLE "WATCHED" THRESHOLD --------------------------------
  //
  // The app had two numbers for the same event. These cases are the distance
  // between them:
  //
  //   18 min (1080 s), no credits marker. The "next episode" card comes up at
  //   960 s (the 2-minute rule) = 88.9% of the episode. The OLD rule in
  //   player_encerrar only rounded to the end within the last 60 s, and without
  //   that rounding trakt.c sends /scrobble/pause, which marks nothing.
  //   Accepting the next episode that the app itself offered left the episode
  //   unmarked — the #100 report.
  assert(player_regra_proximo(960,1080,0));   // the app says: it's over, take the next one
  assert(!(960 >= 1080 - 60));                // the OLD rule said: not over
  assert(player_regra_concluiu(960,1080,0));  // now both say the same thing
  //   An accepted credits marker decides on its own, here as on the card: 50 min
  //   with credits at 45 (300 s remain = the window of a 50 min episode).
  assert(player_regra_concluiu(2700,3000,2700));
  assert(!player_regra_concluiu(2600,3000,2700));
  //   And what did NOT finish keeps not finishing: half the episode marks
  //   nothing, with or without a marker.
  assert(!player_regra_concluiu(540,1080,0) && !player_regra_proximo(540,1080,0));
  assert(!player_regra_concluiu(0,0,0));      // without a duration there is nothing to conclude

  // The top bar walks through the destinations horizontally. Settings sits on
  // the right; the avatar on the left opens the compact profile menu.
  menu_iniciar();menu_abrir();teclaMenu(SDLK_RIGHT);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_BUSCAR && menu_mudou_destino() && !menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_RIGHT);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_BIBLIOTECA && menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_RIGHT);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_AGENDA && menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_RIGHT);teclaMenu(SDLK_RETURN);
  assert(menu_destino()==MENU_AJUSTES && menu_mudou_destino());
  menu_abrir();teclaMenu(SDLK_DOWN);
  assert(!menu_aberto() && menu_destino()==MENU_AJUSTES);
  assert(!menu_rotulo(MENU_EXPLORAR)[0] && !menu_rotulo(MENU_GUIA)[0] &&
         !menu_rotulo(MENU_PERFIL)[0]);
  menu_definir_destino(MENU_GUIA);assert(menu_destino()==MENU_INICIO);
  menu_definir_destino(MENU_BUSCAR);
  menu_iniciar();menu_abrir();teclaMenu(SDLK_LEFT);teclaMenu(SDLK_RETURN);
  assert(menu_aberto());
  for(int p=0;p<CONTA_PERFIL_MAX+1;p++)teclaMenu(SDLK_DOWN);
  teclaMenu(SDLK_RETURN);
  assert(!menu_aberto() && menu_pediu_gerenciar_perfis() &&
         !menu_pediu_gerenciar_perfis());
  char pasta[]="/tmp/nuvio-progress-test-XXXXXX",arquivo[256];assert(mkdtemp(pasta));
  snprintf(arquivo,sizeof arquivo,"%s/catalogo.txt",pasta);
  FILE *fp=fopen(arquivo,"w");assert(fp);fclose(fp);
  cat_carregar(pasta);strcpy(c.imdb,"tt0000001");cat_definir(&c,1);
  c.progresso=95;assert(cat_historico_estado_item(0)<0);
  cat_historico_definir_id("tt0000001","series",1);
  assert(cat_historico_estado_item(0)==1);
  cat_historico_definir_id("tt0000001:2:4","series",0);
  assert(cat_historico_estado_item(0)==0);
  cat_salvar_progresso_ep(0,500,1000,2,4);
  c.temporada=1;c.episodio=1;strcpy(c.nomeEpisodio,"Nome antigo");
  cat_definir(&c,1);
  assert(cat_item(0)->temporada==2 && cat_item(0)->episodio==4 && cat_item(0)->progresso==50);
  assert(!cat_item(0)->nomeEpisodio[0]);
  unlink(arquivo);snprintf(arquivo,sizeof arquivo,"%s/progresso.txt",pasta);unlink(arquivo);rmdir(pasta);

  // LIVE CHANNEL: the LG remote's scancodes (SDL_webOS.h) become requests
  // — CH+/- = zap in guide order, DOWN and BLUE = overlay. In a MOVIE the
  // same keys must not trigger any of this.
  { CatItem tv={0};
    snprintf(tv.tipo,sizeof tv.tipo,"channel");
    snprintf(tv.titulo,sizeof tv.titulo,"Canal Teste");
    snprintf(tv.imdb,sizeof tv.imdb,"cs:channel:teste");
    cat_definir(&tv,1);
    player_abrir(0,NULL);
    assert(player_aberto());
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480; /* CH_UP */
      player_evento(&e);assert(player_pediu_zap()==1 && !player_pediu_zap()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=481; /* CH_DOWN */
      player_evento(&e);assert(player_pediu_zap()==-1); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_evento(&e);assert(player_pediu_guia()==1 && !player_pediu_guia()); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=489; /* BLUE */
      player_evento(&e);assert(player_pediu_guia()==1); }
    // REPUBLISH MID-SESSION: discovery swaps the per-row item vector
    // (cat_definir), and the player's index now points at another title. The
    // channel session must NOT die with it — Down keeps opening the overlay
    // and player_id_canal returns the frozen id.
    { CatItem filme={0};
      snprintf(filme.tipo,sizeof filme.tipo,"movie");
      snprintf(filme.titulo,sizeof filme.titulo,"Filme Que Entrou No Lugar");
      snprintf(filme.imdb,sizeof filme.imdb,"tt9999999");
      cat_definir(&filme,1); }
    assert(!strcmp(player_id_canal(),"cs:channel:teste"));
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
      player_evento(&e);assert(player_pediu_guia()==1); }
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_evento(&e);assert(player_pediu_zap()==1); }
    // player_marcar_canal: whoever opened from the guide marks the session even
    // if the index already came out wrong from an earlier republish.
    player_encerrar();
    { CatItem filme={0}, marcado={0};
      snprintf(filme.tipo,sizeof filme.tipo,"movie");
      snprintf(filme.imdb,sizeof filme.imdb,"tt8888888");
      cat_definir(&filme,1);
      player_abrir(0,NULL);
      assert(!player_id_canal()[0]);
      snprintf(marcado.imdb,sizeof marcado.imdb,"cs:channel:marcado");
      snprintf(marcado.titulo,sizeof marcado.titulo,"Canal Marcado");
      snprintf(marcado.tipo,sizeof marcado.tipo,"channel");
      player_marcar_canal(&marcado);
      assert(!strcmp(player_id_canal(),"cs:channel:marcado"));
      { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
        player_evento(&e);assert(player_pediu_guia()==1); }
    }
    // And outside a channel, CH+/- is not zap: it follows the player's normal path.
    player_encerrar();
    strcpy(tv.tipo,"movie");cat_definir(&tv,1);player_abrir(0,NULL);
    { SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=480;
      player_evento(&e);assert(!player_pediu_zap()); }
    player_encerrar();
    strcpy(tv.tipo,"series");cat_definir(&tv,1);
  }
  puts("PASS: 40 fontes, DV em filename, DVD negativo, sem fontes fictícias, 40 episódios, foco/seleção e título do episódio.");
}

static void captura(const char *nome,SDL_Window *win,int painel) {
  for(int i=0;i<90;i++) {
    SDL_PumpEvents();txt_novo_quadro();tex_novo_quadro();tex_bombear(6);
    if(painel!=6) player_atualizar(1.f/60,SDL_GetTicks());
    episodios_atualizar(1.f/60);
    stream_folha_atualizar(1.f/60,SDL_GetTicks());faixas_atualizar(1.f/60,SDL_GetTicks());
    glClearColor(.025,.025,.03,1);glClear(GL_COLOR_BUFFER_BIT);
    if(painel<4) player_desenhar(SDL_GetTicks());
    if(painel==6) pausao_desenhar(SDL_GetTicks(),0);
    if(painel==5) {
      perfil_atualizar(1.f/60,SDL_GetTicks());perfil_desenhar(SDL_GetTicks());
    }
    if(painel==4) {
      CatItem c=*cat_item(0);c.temporada=2;c.episodio=4;c.restanteMin=85;c.progresso=34;
      strcpy(c.nomeEpisodio,"The Harmonium");
      // A light background and a wide corner make visible any veil that goes past
      // the rounded mask, as on the card over the Home hero.
      gfx_cor((GfxRect){150,330,1430,310},0,.45f,.25f,.25f,1);
      for(int k=0;k<3;k++) {
        GfxRect r={180+k*470.f,360,440,248};
        gfx_cor(r,.16f,.18f+.05f*k,.24f,.30f,1);
        continuar_desenhar(&c,r,.16f);
      }
      menu_atualizar(1.f/60,SDL_GetTicks());menu_desenhar(SDL_GetTicks());
    }
    if(painel==1) episodios_desenhar();
    if(painel==2) stream_folha_desenhar(SDL_GetTicks());
    if(painel==3) faixas_desenhar(SDL_GetTicks());
    if(i==89) {
      if(painel==4) {
        // The four points are outside the 40 px radius of the art, but inside the
        // old fixed 14 px radius veil. They must keep the light background.
        const int xs[2]={185,615}, ys[2]={365,603};
        for(int cy=0;cy<2;cy++)for(int cx=0;cx<2;cx++) {
          unsigned char canto[4];
          glReadPixels(xs[cx],1079-ys[cy],1,1,GL_RGBA,GL_UNSIGNED_BYTE,canto);
          assert(canto[0]>80);
        }
      }
      unsigned char *pix=malloc(1920*1080*4);assert(pix);
      glReadPixels(0,0,1920,1080,GL_RGBA,GL_UNSIGNED_BYTE,pix);
      SDL_Surface *s=SDL_CreateRGBSurfaceWithFormat(0,1920,1080,32,SDL_PIXELFORMAT_RGBA32);assert(s);
      for(int y=0;y<1080;y++)memcpy((char*)s->pixels+y*s->pitch,pix+(1079-y)*1920*4,1920*4);
      assert(SDL_SaveBMP(s,nome)==0);SDL_FreeSurface(s);free(pix);
    }
    SDL_GL_SwapWindow(win);SDL_Delay(8);
  }
}
int main(int argc,char **argv) {
  assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_TIMER)==0);
  testar();
  if(argc<2)return 0;
  if(!strcmp(argv[1],"--social")) {
    rede_preparar();assert(trakt_carregar("deploy/app/art"));
    CatItem *social=calloc(8,sizeof *social);assert(social);
    int n=trakt_social(social,8);assert(n>0);
    for(int i=0;i<n;i++)assert(social[i].imdb[0]&&social[i].pais[0]&&social[i].titulo[0]);
    printf("PASS: %d atividades reais, com autoria e titulo.\n",n);free(social);return 0;
  }
  if(!strcmp(argv[1],"--live")) {
    rede_preparar();
    addons_carregar("deploy/app/art");addons_buscar("tt14688458:2:4","series");
    for(int i=0;i<900 && addons_estado()==ADD_BUSCANDO;i++)SDL_Delay(100);
    assert(addons_estado()!=ADD_BUSCANDO);
    int dv=0,mp4dv=0;
    for(int i=0;i<stream_n();i++) {
      const Stream *s=stream_item(i);dv+=!!s->dolbyVision;
      if(s->mp4 && s->dolbyVision) {mp4dv++;printf("MP4/DV na posição %d de %d\n",i+1,stream_n());}
    }
    printf("LIVE Silo T2E4: %d fontes diretas, %d DV, %d MP4/DV (nenhuma URL exposta).\n",stream_n(),dv,mp4dv);
    addons_buscar_legendas("tt14688458:2:4","series");
    for(int i=0;i<300 && addons_n_legendas()==0;i++)SDL_Delay(100);
    assert(addons_n_legendas()>0);
    for(int i=0;i<addons_n_legendas();i++) {
      const Legenda *l=addons_legenda(i);
      assert(l && strstr(l->rotulo,"T2E4"));
    }
    { const Legenda *l=addons_legenda(0);char *s=l?rede_baixar(l->url,20):NULL;
      LegendaCue *v=NULL;int n=s?legenda_extrair(s,&v):0;
      assert(n>10);free(v);free(s);
      printf("LIVE OpenSubtitles: arquivo baixado e interpretado pelo overlay (%d blocos).\n",n); }
    printf("LIVE OpenSubtitles: %d legendas, todas confirmadas para T2E4 (nenhuma URL exposta).\n",
           addons_n_legendas());
    addons_encerrar();
    if(trakt_carregar("deploy/app/art")) {
      extras_pedir("tt14688458",1,0);
      for(int i=0;i<300 && !extras_progresso_pronto();i++)SDL_Delay(100);
      int t=0,e=0;
      printf("LIVE Trakt: histórico=%s, próximo=%s",extras_progresso_pronto()?"recebido":"indisponível",extras_proximo_episodio(&t,&e)?"sim":"não informado");
      if(t&&e)printf(" T%dE%d",t,e);
      puts(" (consulta somente leitura)");
      if(t&&e) {
        CatItem c={0};strcpy(c.imdb,"tt14688458");strcpy(c.tipo,"series");strcpy(c.titulo,"Silo");
        cat_definir(&c,1);
        HomeItem it={0};it.indice=0;it.rect=(GfxRect){0,0,320,180};it.titulo=c.titulo;
        detail_abrir(&it);int dt=0,de=0;
        assert(detail_ep_foco(&dt,&de) && dt==t && de==e);
        puts("PASS: alvo do botão Reproduzir coincide com o próximo episódio real do Trakt.");
      }
    }
    return 0;
  }
  IMG_Init(IMG_INIT_PNG|IMG_INIT_JPG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
#ifndef __APPLE__  /* NV_GL_ES_LINUX: on Linux the app draws with GLES2, like the TV */
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_Window *w=SDL_CreateWindow("Nuvio: revisão do player",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,1920,1080,SDL_WINDOW_OPENGL|SDL_WINDOW_SHOWN);assert(w);
  SDL_GLContext gl=SDL_GL_CreateContext(w);assert(gl);SDL_GL_SetSwapInterval(0);
  glViewport(0,0,1920,1080);gfx_tamanho_alvo(1920,1080);assert(gfx_iniciar());
  assert(txt_iniciar("deploy/app",1));tex_iniciar(64);
  gfx_icones_dir("deploy/app/art");
  if(!strcmp(argv[1],"--profile")) {
    PerfilDados d={0};rede_preparar();
    tex_cache_dir("deploy/app/art/cache");
    assert(trakt_carregar("deploy/app/art"));assert(trakt_perfil(&d));
    perfil_iniciar();perfil_abrir();perfil_definir_dados(&d);
    captura("/tmp/nuvio-profile.bmp",w,5);
    SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.sym=SDLK_DOWN;
    perfil_evento(&e);captura("/tmp/nuvio-profile-calendar.bmp",w,5);
    for(int i=0;i<6;i++)perfil_evento(&e);
    captura("/tmp/nuvio-profile-ranks.bmp",w,5);
    // The profile side panel no longer exists; the equivalent capture today
    // is the Saved panel, which occupies the same frame.
    spainel_abrir();spainel_atualizar(1.0f,SDL_GetTicks());
    captura("/tmp/nuvio-salvos-painel.bmp",w,5);
    return 0;
  }
  cat_carregar("deploy/app/art");
  CatItem c={0};if(cat_n())c=*cat_item(0);
  for(int i=0;i<cat_n();i++) if(!strcmp(cat_item(i)->titulo,"Silo")){c=*cat_item(i);break;}
  /* The package may not contain Silo: do not pair the logo of another work. */
  if(strcmp(c.titulo,"Silo"))c.logo[0]=c.backdrop[0]=c.poster[0]=0;
  c.imdb[0]=0;snprintf(c.tipo,sizeof c.tipo,"series");snprintf(c.titulo,sizeof c.titulo,"Silo");
  snprintf(c.meta,sizeof c.meta,"2024 · 2 temporadas");
  snprintf(c.sinopse,sizeof c.sinopse,"Juliette descobre segredos do silo enquanto busca respostas sobre o mundo exterior.");
  c.nTemporadas=3;c.temporadas[0]=1;c.temporadas[1]=2;c.temporadas[2]=3;cat_definir(&c,1);
  const char *nomes[]={"The Engineer","Order","Solo","The Harmonium","Descent"};
  CatEp ep[5]={0};
  for(int i=0;i<5;i++) {
    ep[i].temporada=2;ep[i].episodio=i+1;snprintf(ep[i].nome,sizeof ep[i].nome,"%s",nomes[i]);
    snprintf(ep[i].data,sizeof ep[i].data,"5 de dezembro de 2024");snprintf(ep[i].duracao,sizeof ep[i].duracao,"53 min");
    snprintf(ep[i].sinopse,sizeof ep[i].sinopse,"Juliette sets out on a dangerous quest to retrieve a suit so she can return home.");
  }
  cat_definir_episodios(0,ep,5);player_abrir(0,NULL);player_definir_episodio(2,4);
  captura("/tmp/nuvio-player-loading.bmp",w,0);
  // #128: seek started with the controls hidden — only bar and time. The
  // pair of captures shows the before (bar only) and the after of DOWN (all).
  { SDL_Event e={0};e.type=SDL_KEYDOWN;
    e.key.keysym.sym=SDLK_DOWN;player_evento(&e);captura("/tmp/nuvio-player-escondido.bmp",w,0);
    e.key.keysym.sym=SDLK_RIGHT;player_evento(&e);assert(player_so_barra());
    captura("/tmp/nuvio-player-busca.bmp",w,0);
    e.key.keysym.sym=SDLK_DOWN;player_evento(&e);assert(!player_so_barra());
    captura("/tmp/nuvio-player-busca-cheio.bmp",w,0); }
  { Uint32 agora=SDL_GetTicks();
    pausao_atualizar(1.f/60,agora,1,0,"S2E4 · The Harmonium");
    for(int i=0;i<60;i++) pausao_atualizar(1.f/60,agora+5001,1,0,"S2E4 · The Harmonium");
    assert(pausao_visivel());
    captura("/tmp/nuvio-player-pause.bmp",w,6);
    pausao_fechar(); }
  // A key while paused restarts the 5 s wait: the pause screen must not come
  // up 5 s after pausing while the person is still browsing the controls.
  { Uint32 agora=SDL_GetTicks();
    pausao_atualizar(1.f/60,agora,1,0,"x");
    pausao_atualizar(1.f/60,agora+4000,1,0,"x");
    pausao_adiar();
    pausao_atualizar(1.f/60,agora+4001,1,0,"x");
    pausao_atualizar(1.f/60,agora+8000,1,0,"x");
    assert(!pausao_visivel());
    pausao_atualizar(1.f/60,agora+9002,1,0,"x");
    assert(pausao_visivel());
    pausao_fechar(); }
  episodios_abrir(0,2,4);captura("/tmp/nuvio-player-episodes.bmp",w,1);episodios_fechar();
  Stream s[5]={0};
  for(int i=0;i<5;i++) {
    snprintf(s[i].rotulo,sizeof s[i].rotulo,"Silo S02 E04");snprintf(s[i].provedor,sizeof s[i].provedor,"Addon de teste");
    snprintf(s[i].descricao,sizeof s[i].descricao,"English | Portuguese\nSilo.S02E04.2160p.WEB.DV.Atmos.mp4");
    s[i].mp4=s[i].dolbyVision=s[i].dolbyAtmos=1;s[i].altura=2160;s[i].tamanhoMB=11264;
  }
  stream_definir_lista(s,5);stream_folha_contexto(player_linha_episodio());stream_folha_abrir();
  captura("/tmp/nuvio-player-sources.bmp",w,2);
  faixas_abrir_em(1);captura("/tmp/nuvio-player-subtitles.bmp",w,3);
  teclaFaixas(SDLK_UP);teclaFaixas(SDLK_RETURN);
  captura("/tmp/nuvio-player-subtitle-style.bmp",w,3);
  faixas_abrir_em(0);captura("/tmp/nuvio-player-audio.bmp",w,3);
  menu_iniciar();captura("/tmp/nuvio-player-cards.bmp",w,4);
  menu_abrir();captura("/tmp/nuvio-player-menu.bmp",w,4);
  menu_fechar();menu_iniciar();menu_abrir();teclaMenu(SDLK_LEFT);
  teclaMenu(SDLK_RETURN);
  captura("/tmp/nuvio-player-profile-menu.bmp",w,4);
  menu_fechar();
  // Magic Remote: hover reveals the center labels; leaving collapses the menu.
  { SDL_Event m={0};
    menu_iniciar();
    ponteiro_teste_janela(1920,1080);
    ponteiro_iniciar();
    m.type=SDL_MOUSEMOTION;m.motion.x=960;m.motion.y=68;
    assert(ponteiro_evento(&m,menu_evento));
    ponteiro_quadro(SDL_GetTicks());menu_desenhar(SDL_GetTicks());ponteiro_desenhar();
    m.motion.x=961;
    assert(ponteiro_evento(&m,menu_evento));
    assert(menu_aberto());
    m.motion.x=100;m.motion.y=200;
    assert(ponteiro_evento(&m,menu_evento));
    menu_atualizar(1.f/60,SDL_GetTicks());
    assert(!menu_aberto()); }
  tex_encerrar();txt_encerrar();gfx_encerrar();SDL_GL_DeleteContext(gl);SDL_DestroyWindow(w);SDL_Quit();
  puts("PASS: capturas de revisão em /tmp/nuvio-player-*.bmp (dados de teste, sem reprodução real).");return 0;
}
