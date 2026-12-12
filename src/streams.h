// Escolha da fonte de reproducao.
//
// Duas coisas moram aqui: a REGRA de qual stream tocar quando ninguem escolhe,
// e a FOLHA que lista as fontes quando o usuario quer escolher na mao.
//
// A regra vem do dono, e a ordem importa: MP4 em 4K com Dolby Vision primeiro;
// nao havendo, o primeiro da lista. "Automatico" nunca deve travar por falta do
// preferido — um app que abre a lista de fontes toda vez que o melhor formato
// falta transfere ao usuario um trabalho que e da maquina.
//
// Lista real dos addons. Resposta vazia permanece vazia, sem fontes de exemplo.
#ifndef NV_STREAMS_H
#define NV_STREAMS_H
#include <SDL2/SDL.h>
#include <stdint.h>
#include "catalog.h"

// A lista cresce conforme a resposta dos addons; a UI virtualiza as linhas.

typedef struct {
  char label2[192];     // Nome curto da fonte
  char provider[96];
  char addonName[96];  // Nome do addon instalado, preservado mesmo se a fonte declara provider
  char title_text[256];    // title da fonte; pode ser diferente de name e description
  // 1024 e nao 512. MEDIDO: os links de reproducao do AIOStreams tem 525 a 547
  // caracteres (dois segmentos assinados), e com 512 TODOS eram cortados em
  // silencio. O servidor entao respondia com um MP4 de aviso de 120s que TOCA
  // NORMALMENTE — o app parecia funcionar e mostrava o cartao de erro. Nao ha
  // erro para detectar nesse caminho, so o tamanho do campo.
  char url[4096];
  int  height_px;          // 2160, 1080, 720...
  int  dolbyVision;
  int  dolbyAtmos;
  uint64_t badges;     // classificados uma vez, nunca regex no desenho
  int  mp4;             // 1 = MP4 progressivo; 0 = HLS ou outro
  long sizeMB;       // 0 quando desconhecido
  char description[2048];
  char file[512];
  char videoHash[64];
  uint64_t videoSize; // exact bytes supplied by the addon, for subtitle lookup
  // O QUE O ADDON DECLARA COMO "a mesma fonte" entre episodios:
  // behaviorHints.bingeGroup, a convencao do Stremio. Quem manda o campo
  // resolve o casamento entre episodios SEM heuristica nenhuma — e o proprio
  // addon dizendo "este stream e o mesmo daquele". Vazio e o normal: muitos
  // addons nao mandam, e source_pref.c cai na assinatura de audio quando falta.
  //
  // 128 e folga sobre o que a convencao produz ("torrentio|1080p",
  // "mediafusion|<servico>|<qualidade>"): sao rotulos de agrupamento, nao
  // texto livre. Cortado dos dois lados igual continua casando, pelo mesmo
  // motivo de SOURCE_PREF_TRACK.
  char bingeGroup[128];
  // Stream SEM url, so com o hash do torrent (Torrentio/Comet sem debrid na
  // URL). So entra na lista quando debrid_active(); a url e preenchida na
  // verificacao, por debrid_resolve.
  char infoHash[48];
  int  fileIdx;         // -1 quando o addon nao disse
  // CABECALHOS QUE O ADDON EXIGE, de behaviorHints.proxyHeaders.request, uma
  // linha "Nome: valor" por cabecalho (o mesmo formato que net.h aceita).
  //
  // Nao e enfeite: medido em 17/09 contra o addon do relato #, o CDN responde
  // 403 sem Referer/Origin/User-Agent e 200 com eles. Ate aqui o parser entrava
  // em behaviorHints so para pegar o bingeGroup e jogava o resto fora, entao
  // TODO addon que depende de Referer estava quebrado nos dois alvos.
  //
  // Provedores JS podem enviar Referer, User-Agent e varios cabecalhos
  // adicionais. Um provedor real ultrapassou 490 bytes; preserva a linha
  // inteira sem cortar silenciosamente o User-Agent no fim.
  char headers[1024];
  // O ADDON DIZ QUE A FONTE NAO ESTA EM CACHE NO DEBRID (o "P2P" do TorBox):
  // "⏳" do AIOStreams, "[TB download]"/"[RD download]" do Torrentio, "⬇" ou
  // "uncached" no nome/descricao. Abrir o link manda o servico BAIXAR, e o que
  // toca antes de terminar e um clipe de aviso de ~8 s (registros 1136, 2191,
  // 2501). Serve a duas coisas: o automatico poe estas no fim da fila (points()
  // em streams.c), e a escolha manual avisa na tela que o servico esta
  // baixando. Nao exclui nada: escolhida a dedo, toca como na 1.3.5.
  int  outsideCache;
  // SEEDERS the addon wrote in its text ("👤 152", "Seeders: 9"): see
  // source_seeders in source_badges.c. hasSeeders = 0 when the text names none,
  // so a zeroed Stream (memset) is "unknown" and never "0 seeders".
  int  seeders;
  int  hasSeeders;
} Stream;

// Parser sem rede: o chamador libera *saida. Retorna -1 se a alocacao falhar.
int stream_extract(const char *json, const char *provider, Stream **out2);
void stream_set_current(int idx_);
int stream_current(void);
void stream_sheet_context(const char *text);
void stream_sheet_force(int idx_);
// Identidade da rota de fontes: copia os campos necessários do título aberto.
void stream_sheet_identity(const CatItem *item);
int stream_sheet_reload(void);

// Substitui a lista do titulo corrente. Chamar quando os addons responderem.
void stream_set_list(const Stream *list, int n);

// DE QUEM E A LISTA QUE ESTA EM MEMORIA — issue #101.
//
// Ate a 1.3.12 a lista aqui era global E ANONIMA: um vetor de fontes sem
// nenhum registro do episodio para o qual foi pedida. Quem a usava (a escolha
// automatica em app.c e a folha de fontes) so podia confiar que quem trocou de
// episodio tambem mandou refazer a busca. Bastava UM caminho nao mandar para o
// E6 reproduzir a fonte do E5 — sem erro nenhum no log, porque nao ha erro: a
// lista estava la, valida, do episodio errado.
//
// O alvo e o mesmo id que vai aos addons ("tt1234567:temporada:episodio", ou o
// id do canal). stream_set_target carimba o PROXIMO pedido; a lista que
// chegar herda o carimbo, porque quem publica (addons.c) nao conhece o alvo em
// que o app esta — ele conhece o dele, que pode ja estar obsoleto.
//
// stream_list_of_target devolve 0 tambem quando a lista esta vazia ou sem
// carimbo: em duvida a resposta e "nao e sua", e o custo de errar para este
// lado e uma busca a mais.
void stream_set_target(const char *id);
int  stream_list_of_target(const char *id);
// Descarta a lista porque ela e de outro alvo. `porque` so entra no log.
void stream_invalidate(const char *because);
int  stream_n(void);
const Stream *stream_item(int i);

// Indice do stream que o modo automatico escolhe, ou -1 se a lista esta vazia.
int  stream_auto(void);
// Exclui uma candidata que ja foi entregue ao player e travou no pipeline.
// A exclusao vale so para a lista atual; uma resposta nova limpa a memoria.
int  stream_auto_delete(int idx_);

// A FONTE LEMBRADA DESTE TITULO, quando ela existe nesta lista. Quem decide
// qual e (provedor + trilha de audio) e source_pref.c; aqui ela e um indice que
// stream_first_good poe NA FRENTE da fila de verificacao, e que a folha
// marca na tela. -1 desliga.
//
// Nao substitui stream_auto(): a preferida e uma CANDIDATA, verificada
// como as outras. Sumiu da lista, ou o link nao resolve, e a pontuacao assume
// sem que ninguem precise escolher nada.
//
// A lista nova zera isto (stream_set_list): indice da lista de ontem
// aponta para outra fonte hoje.
void stream_prefer(int idx_);
int  stream_preferred(void);

// Ha quantos ms a lista chegou. Os links de reproducao dos servicos de debrid
// sao ASSINADOS E EXPIRAM: usar um link de minutos atras faz o servidor
// redirecionar para um video de aviso ("This playback link couldn't be
// verified", 120s, 720p) que TOCA NORMALMENTE — ou seja, falha parecendo
// sucesso. Renovar antes de reproduzir e o que evita isso.
Uint32 stream_age_ms(void);

// Percorre as fontes na ordem da regra e devolve a primeira cujo link resolve
// para conteudo DE VERDADE, testando ate `tentativas`. -1 se nenhuma serve.
// BLOQUEIA — chamar de fio proprio.
//
// EM SERIE, UMA URL POR VEZ, e para na primeira que serve (issue #130): cada
// candidata conferida de debrid vira um arquivo na conta da pessoa. Com
// "Fonte automatica" em "Primeira da lista" `tentativas` vira 1 — so a fonte
// que vai tocar e conferida. As que falham saem da fila desta lista
// (stream_auto_delete) e nao sao conferidas de novo.
int  stream_first_good(int attempts);

// 1 quando o texto da fonte diz "fora de cache" (ver Stream.outsideCache).
// Publica para o parser e o teste; a lista ja vem com o campo preenchido.
int  stream_text_outside_of_cache(const char *text);

// A PONTUACAO DA FONTE AUTOMATICA (modo "Melhor fonte") e o teto de
// "Qualidade maxima", para quem precisa ordenar uma lista que NAO e a do
// titulo aberto: o teste de velocidade do diagnostico mede primeiro a fonte
// que o automatico escolheria, com a mesma regra, sem copia-la.
long stream_points(const Stream *s);
int  stream_fits_no_ceiling(const Stream *s);

// TORRENT SEM URL ESCOLHIDO A DEDO NA FOLHA. A escolha manual chamava
// player_set_source(s->url) com a url VAZIA — e player_set_source volta
// calado com url vazia: o player ficava em "carregando" para sempre. So o
// automatico passava por debrid_resolve (registros 1739, 2325: "fonte
// escolhida: Torrentio 1080p" e nenhuma linha "[video] URL" depois).
//
// BLOQUEIA (rede do debrid) — chamar de fio proprio. Resolve com
// debrid_resolve_chosen, que PODE mandar o servico baixar um torrent fora
// de cache, porque quem escolheu foi a pessoa. `geracao` e a de
// stream_list_gen() no momento da escolha: lista trocada no meio devolve
// -1 sem gravar nada.
//   1  -> `url` pronta (e gravada na linha, para a proxima vez)
//   2  -> DEBRID_DOWNLOADING: `servico` e `pct` dizem quem baixa e quanto falta
//   0  -> nao deu; -1 -> lista trocada
unsigned stream_list_gen(void);
int  stream_resolve_chosen(int i, unsigned gen, char *url, unsigned nu,
                               char *service, unsigned ns, int *pct);

// CANAL AO VIVO: a primeira fonte da lista cuja PLAYLIST tem segmento, com as
// candidatas conferidas em paralelo. Existe porque a verificacao de filme
// (stream_first_good) custa um net_url_final de 10 s por candidata, e porque
// entregar a primeira sem conferir custava 12 s de watchdog POR FONTE MORTA —
// medido em quase dois minutos num canal com seis mortas. Ver a nota longa na
// definicao. Devolve -1 quando nenhuma respondeu com segmento.
int  stream_channel_first_live(int attempts);

// Classe da fonte que stream_channel_first_live acabou de escolher:
// 1 = VIVA (playlist com segmento), 3 = MUDA (nao respondeu a tempo), 0 = nenhuma.
// Serve para o chamador dar prazo menor a quem ja provou estar ruim.
int  stream_channel_class_chosen(void);

// A proxima fonte a tentar depois de `atual`, na fila que a sonda montou
// (viva, incerta, muda, morta; teto antes de acima dele). -1 = acabou. Sem
// fila valida para a lista atual, a ordem do addon (atual + 1).
int  stream_channel_next(int current);
// 1 quando a fonte `idx` merece o prazo cheio de abertura: viva, incerta, ou
// sonda que nao achou nenhuma viva (nao informou nada). 0 = muda/morta numa
// lista em que outras responderam, prazo curto.
int  stream_channel_deadline_long(int idx);

// --- folha de fontes (a lista que sobe por cima do player/detalhe) ---
void stream_sheet_open(void);
int  stream_sheet_is_open(void);
// QUANTAS LINHAS A FOLHA MOSTRA AGORA — issue #132 ("so 1 fonte listada"). A
// folha lista a lista INTEIRA de stream_set_list; so os filtros que a
// pessoa liga NA PROPRIA FOLHA (provedor, "MP4") tiram linha. A verificacao do
// automatico, "Fonte automatica" (Melhor/Primeira da lista), as candidatas que
// falharam (stream_auto_delete) e a fonte fora de cache NAO escondem
// nada. tests/sources_list.sh prende isso; abrir a folha escreve a contagem no
// log ("[fonte] folha: N de M na lista"), para o proximo relato dizer onde caiu.
int  stream_sheet_n(void);
void stream_sheet_event(const SDL_Event *e);
void stream_sheet_update(float dt, Uint32 now);
void stream_sheet_draw(Uint32 now);
// Devolve 1 uma vez quando o usuario escolheu, com o indice em *escolhido.
int  stream_sheet_chose(int *chosen);

#endif
