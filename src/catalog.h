// Catalogo de titulos vindo de um arquivo, no lugar das listas fixas no codigo.
//
// Existe porque testar layout com nomes inventados esconde problemas reais: os
// titulos de verdade tem tamanhos muito diferentes ("CODA" contra "Assassinos
// da Lua das Flores"), acentos, e sinopses que nao cabem em tres linhas. Cada
// item tambem carrega o LOGO do titulo, que e o que o app da Apple desenha no
// lugar do nome em texto.
#ifndef NV_CATALOG_H
#define NV_CATALOG_H

#include <string.h>

// 40 titulos hoje (14 do historico do dono + 26 dos catalogos). A folga evita
// o corte silencioso que ja aconteceu: com 32 os oito ultimos sumiam sem aviso.
// Nao ha mais teto de catalogo: o vetor cresce conforme a rede entrega. Um
// numero fixo aqui sempre foi arbitrario — comecou em 32, virou 48, 160, 260,
// e a watchlist do dono continuava batendo no limite. O que limita de verdade
// e o cache de TEXTURA, que tem teto proprio e so guarda o que esta na tela;
// o item em si custa ~3,5 KB de texto.
//
// CAT_MAX sobrevive so como teto de seguranca contra resposta absurda.
#define CAT_MAX 2000
#define CAT_TEMP_MAX 64
// Elenco guardado por titulo. O Cinemeta traz 3-5 nomes no `cast` do meta e era
// isso que a tela mostrava (issue #94); quem completa a fileira e o TMDB, que
// photosOfCast acrescenta depois de enriquecer os que ja vieram. A pagina de
// detalhe desenha ate NV_DETF_EL_MAX (18), entao 12 ainda nao enche a fileira
// inteira — e o teto que cabe sem inchar o CatItem que o cache grava em disco.
#define CAT_CAST_MAX 12

typedef struct {
  char backdrop[512];
  // Variantes de arte preservadas para o hero. `backdrop` continua sendo a
  // arte efetiva do catalogo, enquanto estas tres guardam as origens quando
  // elas chegam separadas — sem obrigar a TV a consultar a rede ao trocar a
  // fonte no Ajustes.
  char backdropCatalog[512]; // background vindo do addon/Cinemeta
  char backdropTmdb[512];     // backdrop vindo do TMDB
  char backdropTrakt[512];    // fanart vindo do Trakt
  char poster[512];
  char logo[512];      // vazio quando o titulo nao tem logo
  char title_text[160];
  char genre_name[160];    // "Programa de TV · Drama · Misterio"
  char meta[96];       // "2022 · 3 temporadas"
  char age_rating[8];
  char synopsis[900];
  // Elenco real: nome, papel e a foto (quando o TMDB tem). Sem isto a secao
  // "Elenco e equipe" fica com nomes inventados, e nomes inventados nao testam
  // o layout — os de verdade tem tamanhos que quebram a coluna.
  // `tmdb` e o id da PESSOA no TMDB, nao do titulo: e a chave para abrir a
  // filmografia dela (/person/<id>?append_to_response=combined_credits), que e
  // o que o web faz no `openCastDetail`. Sem ele o unico caminho seria procurar
  // por nome, que erra em homonimo e em nome com acento.
  struct { char name_str[64]; char role[64]; char photo[512]; long tmdb; } cast[CAT_CAST_MAX];
  int nCast;
  char direction[128];
  // Nota da critica em porcentagem e o logo do servico onde o titulo esta. Sao
  // as duas coisas que a linha tecnica do app da Apple mostra alem do ano e da
  // duracao — sem elas a linha fica com metade da informacao.
  int  rating;              // 0 = desconhecida
  // Pais de producao, para a ultima linha de meta do detalhe (o web mostra
  // 'United States of America' ali). Vem do /meta, nao do catalogo.
  char country[64];
  char provLogo[512];
  char provName[64];
  // Onde assistir alem da assinatura: aluguel e compra na regiao BR do TMDB.
  // Vazios = o servico nao oferece o titulo por esse meio aqui. O detalhe
  // encolhe a secao de acordo — um card sem dado e pior que a ausencia dele.
  char rentLogo[512];
  char rentName[64];
  char compLogo[512];
  char compName[64];
  // Identificador do titulo no IMDb ("tt11280740") e o tipo que os addons usam
  // ("movie"/"series"). Vem de art/ids.txt, resolvido pelo Cinemeta — sem ele
  // nao ha como perguntar fontes a addon nenhum.
  // Quanto do titulo o dono ja assistiu, 0..100. Vem do app web (chave
  // watchProgressItems), quarta coluna de extra.txt. 0 = nao comecou.
  int  progress;
  // Legenda do card em "Continue Assistindo". Serie mostra "T1, E8 · 16 min";
  // filme mostra so o tempo que falta. Temporada/episodio ficam em 0 no filme,
  // e e isso que separa os dois casos no desenho.
  int  season, episode2;
  int  remainingMin;
  char nameEpisode[120]; // titulo do episodio em andamento, nunca nome do arquivo
  // Temporadas que a serie tem, na ordem. Sai do campo `videos` do Cinemeta,
  // buscado quando o titulo abre. 0 = ainda nao se sabe (ou e filme), e as
  // abas caem no padrao de 3 que existia fixo.
  //
  // 64 E NAO 12 (#79, Owlphibia: South Park e Os Simpsons paravam na T12).
  // 12 era o que cabia na fileira de abas sem rolar; South Park tem 27
  // temporadas, Os Simpsons 37, SNL 50. A fileira rola; o teto so precisa
  // caber na struct. Mudar o tamanho invalida o cache em disco sozinho (ver
  // a nota sobre sizeof(CatItem) abaixo).
  int  seasons[CAT_TEMP_MAX];
  int  nSeasons;
  // Vem do Trakt: 1 se esta na watchlist do dono, 1 se esta na colecao dele.
  // Ficam no item e nao numa tabela a parte da biblioteca porque o catalogo e
  // reconstruido da rede — uma tabela por indice apontaria para outro titulo
  // depois da primeira atualizacao.
  int  inList, inCollection;
  // 64 E NAO 16. O campo nasceu para "tt11280740", e 16 bastava. O id de um
  // addon de canal e "cs:channel:globo-tv-integracao-ituiutaba" — 16 bytes
  // cortavam TODO canal da Globo em "cs:channel:glob": todos viravam o mesmo
  // item (clicar num abria outro), e /stream/channel/cs:channel:glob.json
  // voltava vazio ("source error"). Medido no Mac com a conta do dono, #37.
  // O cache em disco carrega sizeof(CatItem) no cabecalho e se invalida
  // sozinho com esta mudanca.
  char imdb[64];
  char kind[8];
  // Alguns catalogos publicam uma temporada de antologia como titulo proprio.
  // `imdb` continua sendo a identidade do card; o ID da serie principal e usado
  // apenas para consultar episodios, fontes e progresso dessa temporada.
  char imdbSource[24];
  int seasonSource;
  // Autoria do feed social, separada dos metadados do filme.
  char socialName[96], socialSlug[128], socialAvatar[768], socialAction[64];
  // Id do titulo no TMDB, quando a busca por imdb_id ja o resolveu (ver
  // photosOfCast em discovery.c). Era descartado; e por ele que se chega a
  // COLECAO do filme, que o TMDB so expoe por id proprio.
  long tmdb;
  // QUANDO isto foi visto pela ultima vez, em ms desde a epoca. 0 = nao se sabe.
  //
  // Existe para ordenar a fileira "Continuar assistindo", que agora une DUAS
  // fontes (o /sync/playback do Trakt e o progresso da conta Nuvio, que e o que
  // chega do celular). Sem um instante que viaje COM o item nao ha como decidir
  // qual das duas versoes da mesma obra e a atual, e a fileira sairia na ordem
  // de quem respondeu primeiro.
  //
  // Precisa morar no CatItem, e nao num vetor paralelo, porque
  // trakt_decorate_batch COMPACTA o lote (tira quem ficou sem poster ou
  // "a seguir" sem confirmacao): um vetor de instantes indexado por posicao
  // dessincroniza ali, em silencio.
  long long resumedMs;
  // Posicao absoluta da conta, inclusive quando duration=0.
  double posSec;
  double durationSec;
  int resumeFollowing;
  int resumeManaged; /* Watch-service snapshot; catalog cannot reproject it. */
} CatItem;

// Watched check of a card (catalog.c): finished progress or watched history
// under its IMDb or TMDB id. And the matching setter for mark/unmark.
int  cat_item_watched(const CatItem *c);
void cat_item_set_watched(const CatItem *c, int watched);

static inline const char *cat_id_source(const CatItem *item) {
  return item && item->imdbSource[0] ? item->imdbSource : item ? item->imdb : "";
}

static inline int cat_id_lizzie(const char *id) {
  return id && !strncmp(id, "tmdb:299939", 11) && (!id[11] || id[11] == ':');
}

// Um episodio de serie. Vem de art/episodios.txt, gerado a partir do campo
// `videos` do Cinemeta (/meta/series/<id>.json) — os mesmos episodios que os
// addons indexam, entao o que a tela lista e o que da para pedir fonte.
typedef struct {
  int  season, episode2;
  char name_str[120];
  char duration[16];    // "38 min"; vazio quando o Cinemeta nao informa
  // Data por EXTENSO, como o web: "27 de janeiro de 2023". Ele usa
  // toLocaleDateString com {month:"long", day:"numeric", year:"numeric"}
  // (metaDetailsScreen.js:1387) — "27/01/2023" era invencao do port. 16 bytes
  // nao cabiam: "15 de novembro de 2024" tem 22.
  //
  // Quem desenha encurta para so o ano quando `showFullReleaseDate` esta
  // desligado (settings_data_complete()); o ano sao os 4 ultimos caracteres.
  char data[40];
  char synopsis[420];
  char thumb[512];     // still do episodio; vazio cai na arte do titulo
  // Nota do episodio x10 (83 = 8,3), 0 = desconhecida. O Cinemeta nao tem voto
  // por episodio; quem preenche e o TMDB (/tv/<id>/season/<n>), uma viagem por
  // temporada, no fio de desc_episodes (issue #87). O campo NAO invalida
  // cache nenhum: o unico dump binario e o do CatItem (catalogo-rede.bin) e
  // episodios.txt e texto, campo a campo — ambos leem o que sabem ler.
  int  rating;
} CatEp;

// Le <dir>/catalogo.txt. Devolve quantos itens carregou (0 = nenhum, e quem
// chama deve seguir com o que tiver).
int  cat_load(const char *dirArt);

// --- CACHE EM DISCO DO CATALOGO MONTADO PELA REDE ----------------------------
//
// Medido na TV: 14,5 s entre abrir o app e o catalogo da rede estar completo, e
// TODA abertura refazia os ~30 pedidos. O catalogo do PACOTE (catalogo.txt)
// cobria esse vao com 40 titulos estaticos que nao sao os do dono.
//
// Aqui o que a descoberta montou e gravado como esta na memoria e relido na
// proxima abertura, antes de qualquer rede. A rede continua rodando por cima e
// substitui quando chega — o cache nao e a verdade, e o que mostrar enquanto a
// verdade nao chega.
//
// Formato BINARIO e nao texto: CatItem e POD (so vetores de char e inteiros,
// nenhum ponteiro), entao gravar em bloco e correto e dispensa um serializador
// que teria de ser mantido em sincronia com a struct a cada campo novo. O
// cabecalho guarda `sizeof(CatItem)` e uma versao: se a struct mudar, o arquivo
// e RECUSADO em vez de lido torto. Ler lixo aqui seria pior que nao ter cache.
//
// ONDE O ARQUIVO MORA. `dirArt` continua no parametro por compatibilidade com
// os chamadores, mas e o ULTIMO recurso: as duas funcoes preferem data_dir(),
// a pasta gravavel descoberta no arranque. No alvo Tizen `dirArt` e /app/art,
// que vem de --preload-file e portanto e MEMFS — RAM apagada a cada recarga —,
// e la o cache NUNCA sobreviveu a fechar o app: toda abertura refazia os ~30
// pedidos e os 14,5 s medidos acima. A escolha fica dentro de catalog.c, e nao
// nos chamadores, porque quem le (home.c) e quem grava (discovery.c) sao
// arquivos diferentes e tem de concordar. Ver a nota longa em pathCache.
int  cat_write_cache(const char *dirArt);
int  cat_write_cache_if_identity(const char *dirArt, const char *ownerExpected,
                                    int profileExpected);
// Devolve 1 se carregou. Chamar DEPOIS de cat_load: ele substitui o
// catalogo do pacote quando o cache existe e e valido.
int  cat_read_cache(const char *dirArt);

// APAGA O CACHE DO CATALOGO. 1 se havia arquivo e ele saiu.
//
// TEM DE SER CHAMADA NO LOGOUT, em sync_forget_user, junto das outras onze
// coisas que ja sao esquecidas ali. Sem isso, a primeira abertura depois de
// trocar de conta mostra a home da conta ANTERIOR — watchlist, continuar
// assistindo, feed de amigos com nome e avatar — ate a rede substituir.
//
// E o dano nao para no estetico: cada CatRow grava `base[600]`, campo desse
// tamanho porque o Xperience embute um JWT no CAMINHO do addon (ver a nota do
// campo). Um cache que sobrevive ao logout e credencial do usuario anterior
// deixada em disco, do mesmo tipo que fez collections.json ser excluido do
// pacote em tools/arm.sh.
//
// O cabecalho tambem grava a identidade (o `sub` do JWT e o perfil ativo) e
// cat_read_cache RECUSA E APAGA o que nao bater — mas isso e a rede de
// seguranca, nao a porta da frente: enquanto o arquivo estiver la, ele estara
// la. A verificacao cobre um caso que o logout nao ve, a troca de PERFIL dentro
// da mesma conta, que nao passa por sync_forget_user.
int  cat_erase_cache(void);
// 1 enquanto o que esta na tela veio do CACHE, e nao da rede desta sessao.
//
// A descoberta publica cada fileira assim que ela chega, o que e certo numa
// tela vazia e ERRADO sobre o cache: a home iria de 16 fileiras para 1 e
// voltaria a crescer na frente do dono. Com o cache no ar, ela espera o
// catalogo completo. Sem cache, publica em partes como antes.
int  cat_of_cache(void);
void cat_cache_replaced(void);

int  cat_n(void);
// O ponteiro devolvido (e os campos dele: backdrop, poster, logo) vale ate o
// FIM DO QUADRO em que foi pedido, mesmo que a descoberta troque o catalogo
// quantas vezes for nesse meio tempo. Nao guarde de um quadro para o outro:
// guarde o indice, ou copie. Ver cat_frame.
const CatItem *cat_item(int i);
// VIRADA DE QUADRO, chamada pelo fio de desenho no comeco de cada quadro
// (main.c), num ponto onde nenhum ponteiro de cat_item() esta na mao.
//
// E o que decide quando um bloco trocado fora pode ser liberado. Antes ele
// morria na troca SEGUINTE — e duas trocas dentro de um quadro (a publicacao
// por fileira, ou a montagem junto do fio de "Continuar assistindo") liberavam
// o bloco em que o desenho ainda lia: `item->backdrop` chegava ao cache de
// textura como lixo binario ("[tex] decode falhou (Couldn't open ���̑C)").
// Agora o bloco so e liberado depois que o quadro seguinte a troca COMECOU.
void cat_frame(void);
// Quantos blocos trocados fora ainda esperam a virada de quadro. Para teste.
int  cat_blocks_retired(void);

// Indice do titulo com este IMDb id, ou -1. O id do catalogo pode trazer
// episodio ("tt123:2:1"); a comparacao para no primeiro ':' dos dois lados.
//
// Existe para abrir um titulo a partir de um id que veio de FORA do catalogo —
// a filmografia de um ator e a aba "Mais como este" devolvem tt..., e sem esta
// busca nao haveria como saber se aquele titulo e um dos que ja temos meta.
// Onde progresso.txt e gravado. Passou a ser necessario com o login: o
// progresso e dado DO USUARIO e nao pode morar na pasta do pacote, que e a
// mesma para todo mundo que usar o aparelho. Chamar depois de cat_load.
void cat_dir_recording(const char *dir);

int cat_index_by_imdb(const char *imdb);

// Acrescenta um titulo ao FIM e devolve o indice, ou -1. Para o titulo que veio
// de fora do catalogo (filmografia de ator, "Mais como este"). Ver a nota sobre
// a troca de bloco em catalog.c.
int cat_append(const CatItem *item);

// Acrescenta `qtd` itens numa UNICA troca de bloco e escreve os indices em
// `outIdx` (pode ser NULL). Devolve quantos entraram.
//
// Use este, e nao cat_append em laco, sempre que houver mais de um: aquele
// copia o catalogo inteiro por chamada, e a busca chegava a mover dezenas de MB
// no fio de desenho a cada tecla.
int cat_append_batch(const CatItem *v, int count, int *outIdx);
// A watchlist/colecao do Trakt por cima do bloco da tela, SEM trocar fileira:
// titulo que ja esta no catalogo so ganha a marca (inList/inCollection, em todas
// as copias), o resto entra no fim, como cat_append_batch. Nada sai — a
// publicacao completa da descoberta e quem poda o que deixou a lista. Devolve
// quantos entraram.
int cat_merge_lists(const CatItem *v, int count);

// Atualiza o espelho local de "esta na watchlist". A verdade e o Trakt, mas
// esperar o proximo ciclo de descoberta para o botao mudar de cara faria o
// toque parecer sem efeito.
void cat_set_in_list(int i, int inList);
// Por TITULO, em todas as copias do catalogo (ver catalog.c).
int  cat_set_in_list_imdb(const char *imdb, int inList);
int  cat_imdb_in_list(const char *imdb);   // alguma copia do titulo esta salva

// Grava onde o dono parou NESTE app: escreve em progress.c (pendente, com a
// chave do web) e atualiza o item. E o caminho do player.
// Apaga a posicao de retomada de UM item, so no catalogo em memoria. Quem
// apaga o registro persistido e prog_remove; esta funcao existe para o card
// sair da fileira "Continuar assistindo" no mesmo quadro, sem esperar a
// proxima remontagem do catalogo.
// Tira um item da janela da fileira que o contem, sem mexer nas outras (as
// janelas sao disjuntas). Devolve 1 se achou. Ver a nota em catalog.c: zerar
// o progresso apaga a legenda mas deixa o card na fileira, e era isso que fazia
// a remocao de "Continuar assistindo" so aparecer na proxima abertura (#22).
int cat_remove_item_da_row(int idx_);
// Tira de "Continuar assistindo" todos os cards da OBRA de `imdb` (composto ou
// nao), por identidade e sob a trava dos publicadores — o indice guardado pela
// modal pode ter mudado de dono com uma refacao em voo. Sobe cat_revision, entao
// a home remonta no mesmo quadro. Devolve quantos cards sairam.
int cat_remove_resume(const char *imdb);
void cat_reset_progress(int idx_);

void cat_reapply_progress(void);
void cat_save_progress(int idx_, double posSec, double durSec);
void cat_save_progress_ep(int idx_, double posSec, double durSec, int season, int episode2);

// So a MEMORIA do item (barra, minutos restantes, episodio em andamento), sem
// tocar em arquivo. E o que o sync usa para o que veio da conta — a decisao de
// gravar ou nao ja foi tomada em progress.c.
void cat_apply_progress(int idx_, double posSec, double durSec, int season, int episode2);

// O item passa a apontar para outro episodio, sem mexer em progresso. Pos-play
// usa ao pular para o proximo: e dele que sai o rotulo do player.
void cat_point_episode(int idx_, int season, int episode2);

// Episodios do titulo `indexItem`. Filme devolve 0 — e o que a tela usa para
// decidir se mostra a secao de episodios.
// Substitui o catalogo inteiro pelo que veio da rede. Os caminhos de arte
// passam a ser URLs — o tex_cache baixa e guarda em disco sozinho.
void cat_set(const CatItem *list, int n);

// --- FILEIRAS DA HOME --------------------------------------------------------
// O app web nao tem fileira fixa. Cada fileira e UM CATALOGO de UM addon, e a
// lista sai de `homeCatalogPrefs` (por perfil), aplicada em
// `sortAndFilterRowsInternal` (js/ui/screens/home/homeScreen.js:9856):
//
//   1. junta catalogos e colecoes num mapa indexado por `homeCatalogKey`
//   2. `ensureOrderKeysWithPrefs` devolve a ordem salva com as chaves NOVAS
//      acrescentadas no FIM — catalogo que apareceu depois entra por ultimo
//   3. tira as desativadas, conferindo DUAS chaves: `homeCatalogDisableKey`
//      (<baseUrl>_<tipo>_<catalogoId>_<nome>) e `homeCatalogKey`
//   4. aplica `customTitles[homeCatalogKey]` sobre o nome do catalogo
//   5. colecoes com `pinToTop` vao na frente e nunca sao cortadas
//   6. corta o total em `getHomeRowLimit()`
//
// O teto para NOS e 16: `HOME_MAX_ROWS_LEGACY_TV` em homeConstants.js, o ramo
// que `isLegacyTvRuntime()` escolhe — e esta TV e exatamente esse caso. O 40 do
// `HOME_MAX_ROWS_DEFAULT` e do navegador de mesa.
#define CAT_ROW_MAX 16

typedef struct {
  char key2[192];   // homeCatalogKey: <addonId>_<tipo>_<catalogoId>
  char title_text[96];   // ja formatado, com o sufixo de tipo
  char kind[16];     // "movie" | "series" | tipos de canal ("channels" tem 9)
  // DE ONDE A FILEIRA VEIO. A chave acima identifica o catalogo mas nao serve
  // para CHAMAR de novo: ela carrega o id do ADDON, nao o endereco dele.
  // Sem estes dois nao ha como pedir a continuacao da lista, que e o que a tela
  // "Ver tudo" faz — ela chama o mesmo catalogo com `skip`.
  // 600 e nao 300: o Xperience embute um JWT no CAMINHO e a base dele tem 367
  // caracteres. Com 300 ela era truncada em silencio, a URL montada aqui virava
  // outra coisa e o catalogo respondia sem `metas` — a tela "Ver tudo" abria
  // vazia sem nenhum erro. addons.c ja usa 600 pelo mesmo motivo.
  char base[600];
  char catId[96];
  // Janela no vetor de itens. As fileiras NAO tem vetor proprio: apontam para
  // o catalogo unico, que e o que a biblioteca e a busca varrem. Duplicar os
  // itens por fileira custaria ~3,5 KB por titulo repetido.
  int  ini, n;
  // 1 = resposta valida explicitamente vazia. A linha permanece na
  // estrutura para que uma resposta parcial nao desloque as seguintes.
  int state;
} CatRow;

int cat_n_rows(void);
const CatRow *cat_row(int r);   // NULL fora da faixa
int cat_copy_row(const char *key2, CatItem *items, int max,
                       CatRow *meta);

// Refaz SO a fileira "continue_watching" (issue #38): os itens novos tomam o
// lugar da janela dela no vetor unico, as demais fileiras deslizam no `ini` e
// a revisao sobe para a home remontar. Chamada pelo fio dedicado da
// descoberta — montarContinuar faz rede e nao pode rodar no desenho.
void cat_swap_resume(const CatItem *list, int count);

// Troca itens E fileiras de uma vez. Tem de ser uma chamada so: com duas, o fio
// do desenho pega um quadro com as fileiras novas apontando para os itens
// velhos, e a janela (ini,n) cai fora do vetor.
// TROCA SO A LISTA DE FILEIRAS, mantendo os itens onde estao.
//
// As fileiras sao janelas (ini,n) no vetor de itens, entao reordena-las, filtrar
// algumas ou mudar o limite NAO exige tocar nos itens — e portanto nao exige
// buscar nada de novo na rede. Existe para separar "rebuscar" de "remontar":
// mudanca de ordem, de colecao ou do limite e so remontagem, e disparar um ciclo
// inteiro de descoberta por causa dela era o que fazia a home carregar um
// catalogo, trocar por outro e so entao assentar na ordem certa.
//
// Mesma disciplina de cat_set_all para nao precisar de trava: zera a
// contagem primeiro (o desenho ve zero fileiras por um quadro), preenche, e so
// entao sobe a contagem. Os itens nao se movem, entao as janelas continuam
// validas o tempo todo.
void cat_republish_rows(const CatRow *rows_, int nNew);

// Assinatura do que a home desenha (fileiras + identidade dos itens). A
// descoberta compara a do candidato com a da tela e SO publica se mudou.
unsigned long cat_signature(void);
unsigned long cat_signature_of(const CatItem *list, int count,
                                const CatRow *fl, int nf);
void cat_set_all(const CatItem *list, int count,
                      const CatRow *rows_, int nRows_);


// Substitui os episodios de UM titulo. Chamado quando o detalhe abre.
void cat_set_episodes(int indexItem, const CatEp *list, int n);

// Substitui UM item, preservando o resto. Usado quando o detalhe abre e traz
// elenco, direcao e temporadas que o catalogo da fileira nao tinha.
void cat_update_item(int idx_, const CatItem *new_one);

// Titulos parecidos com o de `indice`: mesmo tipo (filme/serie) e pelo menos um
// genero em comum, os de nota mais alta primeiro. Devolve quantos escreveu.
//
// Nao ha endpoint de "similares" no protocolo dos addons — o Cinemeta nao tem e
// o Xperience so oferece "More Like X" para os titulos recentes do dono, nao
// para um qualquer. Cruzar genero dentro do catalogo que ja esta carregado
// responde na hora, sem rede, e acerta o suficiente para a fileira valer.
int           cat_similar(int idx_, int *out2, int max);

// Quantas vezes o catalogo INTEIRO foi trocado. Muda => todo indice guardado
// fora daqui deixou de valer, e as faixas de episodio foram zeradas.
unsigned      cat_revision(void);
// Sobe a cada mudanca em QUALQUER item (marca de lista, progresso, item novo,
// substituido ou removido), alem de toda troca do bloco. Barata de ler por
// quadro; quem deriva uma lista do catalogo reconstroi so quando ela muda.
unsigned      cat_revision_items(void);
int           cat_n_episodes(int indexItem);
const CatEp  *cat_episode(int indexItem, int i);   // indice circular; NULL se o catalogo esta vazio

#endif
