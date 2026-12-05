// Short sheet of a director for the detail and filmography: photo, bio, birth
// and the titles they are known for. All from TMDB, from the NAME (the
// collection only has the name). It doesn't block: asking is querying, frame
// by frame. The sheet is only published after confirming the name and the
// director identity on TMDB.
#ifndef NV_DIRETOR_H
#define NV_DIRETOR_H
void diretor_pedir(const char *nome);        // cacheia; falhas retomam com backoff
int  diretor_pronto(const char *nome);       // 1 when the sheet arrived
const char *diretor_foto(const char *nome);  // URL original, ou ""
const char *diretor_hero(const char *nome);  // original backdrop of a known work
const char *diretor_bio(const char *nome);
const char *diretor_meta(const char *nome);  // "Diretor · Nascido em ... · Lugar"
const char *diretor_conhecido(const char *nome); // "A · B · C"
#endif
