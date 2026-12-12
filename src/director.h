// Short sheet of a director for the detail and filmography: photo, bio, birth
// and the titles they are known for. All from TMDB, from the NAME (the
// collection only has the name). It doesn't block: asking is querying, frame
// by frame. The sheet is only published after confirming the name and the
// director identity on TMDB.
#ifndef NV_DIRECTOR_H
#define NV_DIRECTOR_H
void director_request(const char *name_str);        // cacheia; falhas retomam com backoff
int  director_ready(const char *name_str);       // 1 when the sheet arrived
const char *director_photo(const char *name_str);  // URL original, ou ""
const char *director_hero(const char *name_str);  // original backdrop of a known work
const char *director_bio(const char *name_str);
const char *director_meta(const char *name_str);  // "Diretor · Nascido em ... · Lugar"
const char *director_known(const char *name_str); // "A · B · C"
#endif
