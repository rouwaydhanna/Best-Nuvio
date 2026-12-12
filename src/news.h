// LATEST NEWS FOR A TITLE, for the Agenda's context menu.
//
// Owner's request (21/09/2026): "let's get the latest news for each
// title". Source: Google News's search RSS, which needs no key, accepts
// any origin and returns headline, outlet and date. HEADLINES only: the TV does not
// open links, so the list is what you read, not an index to click.
//
//   https://news.google.com/rss/search?q="<titulo>"&hl=pt-BR&gl=BR&ceid=BR:pt-419
//
// The language follows the interface's (settings_lang_english). One network pass
// per title, on its own thread, with in-memory and disk cache for 6 h
// (noticias-<imdb>.txt, data_write_light). The drawing loop only reads.
#ifndef NV_NEWS_H
#define NV_NEWS_H

#define NOT_MAX 12

typedef struct {
  char title_text[240];   // headline, already without the trailing " - Outlet"
  char source2[80];     // veiculo
  char data[16];      // "20 set" / "20 Sep", pronta para desenhar
  long key2;         // YYYYMMDD, to sort from newest to oldest
} News;

// Fires the search (once per imdb; repeating is free). `serie` only changes the
// support word in the query ("serie"/"filme") to disambiguate titles.
void news_request(const char *imdb, const char *title_text, const char *net, int series2);
// 1 when the network has already answered (with or without headlines).
int  news_answered(const char *imdb);
int  news_n(const char *imdb);
const News *news_item(const char *imdb, int i);

#endif
