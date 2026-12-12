// Ponte com os addons (protocolo Stremio) — as fontes de verdade.
//
// Um addon e uma URL base; as fontes de um titulo saem de
//   <base>/stream/<movie|series>/<id>.json
// e vem como {"streams":[{name,title|description,url,behaviorHints},...]}.
// Nao ha autenticacao propria: a chave, quando existe, ja vem embutida no
// caminho da URL do addon (por isso addons.txt e conteudo sensivel do dono e
// nao deve ir para repositorio nenhum).
//
// A busca BLOQUEIA e roda num fio proprio. O resultado entra por
// stream_set_list, e a tela so precisa olhar addons_state().
#ifndef NV_ADDONS_H
#define NV_ADDONS_H
#include <stddef.h>
#include <stdint.h>

// Limite compartilhado pelo leitor da conta e pela lista em memoria. Manter
// os dois iguais evita descartar addons do fim da ordem antes de resolver as
// fontes das colecoes que apontam para eles.
#define ADD_LIST_MAX 32
#define ADD_URL_MAX 4096
#define ADD_REQUEST_URL_MAX (ADD_URL_MAX + 1024)

typedef enum { ADD_STOPPED = 0, ADD_FETCHING, ADD_READY, ADD_EMPTY } AddState;

// Le art/addons.txt (nome<TAB>url por linha). Sem ele a lista fica vazia.
int  addons_load(const char *dirArt);

// Lista vinda da CONTA, substituindo o arquivo. E isto que torna o pacote
// distribuivel: enquanto a lista sair de art/addons.txt, o .ipk carrega as
// chaves de debrid de quem o montou embutidas nas URLs.
//
// Uma lista VAZIA e ignorada de proposito. O servidor pode responder vazio por
// perfil errado, 401 mal tratado ou queda — e nenhum desses e "o usuario
// removeu todos os addons". Trocar por vazio deixaria a pessoa sem fonte
// nenhuma e sem entender por que.
typedef struct { char name_str[64]; char url[ADD_URL_MAX]; int active; } AddonRemote;
// Devolve 1 quando a lista MUDOU e foi aplicada; 0 quando nada mudou, quando
// veio vazia, ou quando nada nela era utilizavel. Quem chama usa isso para
// decidir se vale remontar o catalogo — e nao para saber quantos addons ha.
int  addons_set_list(const AddonRemote *list, int n);
// Tipo do titulo da busca de fontes em curso (movie, series, tv, channel).
// A folha usa isto para mostrar as instalacoes de filme/serie mesmo sem fonte.
const char *addons_kind_target(void);

// DE QUEM E A LISTA DE AGORA. O sync chama addons_mark_da_account(perfil) toda
// vez que a resposta da conta para o perfil ATIVO foi aplicada — mudando a
// lista ou nao —; addons_load (o art/addons.txt do pacote) e
// addons_forget voltam a 0. addons_profile_da_list devolve esse perfil, 0
// quando a lista nao veio da conta.
//
// Existe para a poda de fileiras (row_prune_catalogs): no arranque a primeira
// volta da descoberta roda com a lista do PACOTE, e podar com ela apagava as
// escolhas do perfil sobre os addons que so a conta dele tem.
void addons_mark_da_account(int profile);
int  addons_profile_da_list(void);

// Lista atual, para o sync poder empurrar de volta o que este aparelho tem.
int  addons_export(AddonRemote *out2, int max);

// Esquece a lista da conta. Chamado ao SAIR: sem isto, a proxima pessoa a usar
// esta TV navega com os addons da anterior — e como as chaves de debrid vao
// embutidas nas URLs, ela tambem consome a assinatura da anterior — ate o
// primeiro sync terminar. Ficar sem fonte por alguns segundos e o
// comportamento correto de "ninguem logado".
void addons_forget(void);
int  addons_n(void);
// Numero que sobe a cada mudanca na lista de addons (conta, liga/desliga,
// adicao). app.c refaz a busca de fontes do titulo aberto quando ele muda —
// era o titulo aberto antes de a lista da conta chegar ficando sem fonte.
unsigned addons_version(void);
const char *addons_base(int i);   // URL base, sem /manifest.json
// Monta recurso Stremio e recoloca a query configurada apos o caminho.
int addons_build_url(int i, const char *resource, char *dst, size_t size);
const char *addons_id_manifest(int i);   // "id" do manifesto; "" ate a sonda ler
const char *addons_name_by_id(const char *id);   // nome de exibicao; "" se nao ha
const char *addons_base_by_id(const char *idManifest);   // "" ate a sonda conhecer o id
int  addons_has_catalog(int i);  // 1 quando o addon fornece catalogo
int  addons_has_meta(int i);      // 1 quando o manifesto declara meta

// Dispara a busca das fontes de `imdb` ("tt1234567", ou "tt1234567:1:2" para
// episodio). Volta na hora; o resultado chega por stream_set_list.
//
// CONSULTA O CACHE ANTES DA REDE (source_cache.h): canal que o guia engatilhou
// responde sem fio nenhum, e canal cujo prefetch esta na rede agora e esperado
// em vez de repetido. O caminho de rede e o de sempre.
// Origem do proximo alvo (base do addon que publicou o canal). Com ela a busca
// pergunta SO a esse addon; vazia, pergunta a todos. Ver targetBase em addons.c.
void addons_set_origin(const char *base);
void addons_fetch(const char *imdb, const char *kind);

// A mesma consulta, SINCRONA E REENTRANTE, e addons_query — declarada em
// source_cache.h, e nao aqui, porque a assinatura precisa de Stream (streams.h,
// que puxa SDL) e este cabecalho e incluido por modulos que os testes compilam
// sem SDL (tests/collections_module.sh). Definida em addons.c.

// --- legendas externas (OpenSubtitles) ---------------------------------------
// Addon de legenda responde em /subtitles/<tipo>/<id>.json com
// {"subtitles":[{lang,url,subtitleFileName,...}]}. Sao dezenas por titulo, a
// A UI virtualiza a lista. Reservamos entradas para todos os provedores,
// inclusive quando o primeiro retorna dezenas de arquivos.
#define SUB_MAX 1024

typedef struct {
  char label2[64];   // "Portugues (BR)  ·  Silo.S01E05.WEB"
  char lang[16];
  char provider[64];
  char id[512];     // provider ID / release shown by the Enhanced menu
  char url[4096];
  char headers[2048];
  char file[256]; // nome completo, sem truncar para o rotulo visual
  char release[256]; // versao de release, quando distinta do nome da legenda
  double fps;        // 0 quando o addon nao declara a taxa
} Subtitle;

void addons_fetch_subtitles(const char *imdb, const char *kind);
void addons_fetch_subtitles_source(const char *id,const char *kind,
  const char *filename,const char *videoHash,uint64_t videoSize);

// REFAZ a busca do titulo que esta carregado agora, descartando a lista atual.
//
// addons_fetch_subtitles DECLINA quando o id pedido e o que ja esta em memoria
// — e a decisao certa, senao cada quadro do detalhe refaria dezenas de
// requisicoes. Mas a lista depende TAMBEM do idioma preferido (gruposIdioma), e
// trocar o idioma em Ajustes nao mudava id nenhum: a folha de legendas
// continuava mostrando exatamente o que o idioma anterior deixou, o que do sofa
// se le como "mudei no ajuste e nada muda" (issue #9). Chamar isto e o que
// torna o ajuste observavel sem enfraquecer a guarda.
//
// Sem titulo carregado nao faz nada.
void addons_subtitles_restart(void);

int  addons_n_subtitles(void);
unsigned addons_subtitles_version(void);
// 1 quando a busca do titulo pedido TERMINOU (a lista nao cresce mais). 0
// enquanto o fio corre e tambem quando nada foi pedido: sem pedido, a lista em
// memoria pode ser de outro titulo. Quem liga legenda sozinho (tracks.c, #129)
// precisa dessa distincao; a folha nao, ela so mostra o que ha.
int  addons_subtitles_ready(void);
const Subtitle *addons_subtitle(int i);


// --- lista para a tela de addons --------------------------------------------
//
// A conta pode ter addon DESLIGADO, e ele continua na lista: some das consultas
// mas aparece na tela, para poder ser religado sem pegar o celular.
enum { ADD_CATALOG = 0, ADD_STREAM, ADD_SUBTITLE };

const char *addons_name(int i);
int  addons_active(int i);
int  addons_toggle(int i);          // devolve o estado NOVO
// Acrescenta um addon sem refazer a lista (ver a nota em addons.c). 1 = entrou,
// 0 = lista cheia ou ja instalado. Quem chama deve chamar sync_dirty_addons().
int  addons_add(const char *name_str, const char *urlManifest);
// O addon fornece este recurso? Ate a sonda responder e uma suposicao
// otimista; addons_probed() diz qual dos dois casos e.
int  addons_provides(int i, int what);
int  addons_probed(int i);
// Le o manifesto de cada addon num fio proprio, uma vez por lista.
//
// SO SERVE COMO RESERVA hoje, e a distincao importa: ela era chamada de um
// lugar so — a tela de addons dos Ajustes (addons_ui.c) — entao quem nunca abria
// aquela tela passava a sessao INTEIRA com `addon[].id` vazio. Como o id do
// manifesto e a chave que addons_base_by_id usa, e como as fontes das colecoes
// da conta guardam esse id e nenhuma URL, TODA colecao da conta abria vazia. E
// a causa raiz do issue #10, e ela nao estava em nenhuma das funcoes que
// pareciam culpadas. O caminho normal agora e addons_manifest_read, abaixo.
void addons_probe_manifests(void);

// O MANIFESTO DO ADDON `i`, JA BAIXADO POR OUTRO. Preenche id, nome e
// capacidades a partir de `corpo`.
//
// Existe para nao baixar o mesmo arquivo duas vezes: discovery.c ja le o
// manifesto de todo addon no arranque, para enumerar os catalogos. Antes desta
// funcao havia dois leitores do mesmo arquivo com propositos diferentes, e o
// que rodava sempre (o da descoberta) jogava fora exatamente o dado que faltava
// ao outro.
//
// CONCORRENCIA, dita e nao escondida: escreve em `addon[i]` do fio de quem
// chama, e outros fios leem esse vetor sem trava — o que ja era verdade da
// sonda. O pior caso e uma leitura de `id` pela metade num quadro; quem depende
// dele (see_all.c) reconfere por quadro. `base`, que e o campo que os fios de
// busca usam, nao e tocado aqui.
void addons_manifest_read(int i, const char *body_text);

// OS CATALOGOS DE CANAL QUE O MANIFESTO DECLARA (type tv/channel/channels/
// live/iptv), lidos pela mesma passagem de addons_manifest_read. Existe para
// o Guia de TV NAO baixar o manifesto de novo: a descoberta ja leu todos no
// arranque, em paralelo, e o guia refazia os mesmos GETs em serie — MEDIDO
// como a maior parte da espera para o guia abrir. Devolve quantos copiou para
// `saida`; -1 quando o manifesto deste addon ainda nao foi lido (ai o guia
// baixa ele mesmo, como antes).
typedef struct { char kind[16], id[96], name_str[96]; } AddCatChannel;
#define ADD_CHANNEL_MAX 4
int addons_catalogs_channel(int i, AddCatChannel *out2, int max);

// POR QUE A ULTIMA BUSCA NAO TROUXE FONTE, em frase curta ja traduzida
// ("4 add-ons responderam: nenhum tem este título", "Comet não respondeu",
// "Nenhum add-on de fontes instalado"). Devolve 1 e escreve em `dst`; 0
// quando a causa nao e conhecida (lista do cache, busca em curso, ou algum
// addon trouxe fonte). Chamar do fio da UI, depois de addons_state() sair de
// ADD_FETCHING.
int addons_reason_empty(char *dst, unsigned n);

AddState addons_state(void);
// HA BUSCA DE FONTES EM ANDAMENTO? Leitura pura, sem os efeitos de
// addons_state (que junta o fio e PUBLICA a lista — app.c evita chama-la
// durante a verificacao de fonte, e quem so quer saber se pode usar a rede nao
// deve ter esse efeito por tabela). E o que source_cache.c pergunta antes de
// arrancar um prefetch.
int  addons_busy(void);
void addons_end(void);

#endif
