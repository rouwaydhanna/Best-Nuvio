#ifndef NV_RESTRICAO_H
#define NV_RESTRICAO_H
// AGE-RATING LIMIT PER PROFILE (Better Nuvio 1.6 "Classificação máxima").
// Stored on this TV only, one file per profile: restricao-p<N>.txt.
// Index 0 = no limit; 1.. = the ages in RESTRICAO_IDADES.
#define RESTRICAO_N 6
extern const char *RESTRICAO_ROTULOS[RESTRICAO_N];

// Loads the limit of profile `perfil` (call at startup and on every profile switch).
void restricao_carregar(int perfil);
int  restricao_limite(void);
void restricao_definir(int indice);
// Minimum age for a certification string ("PG-13", "16", "TV-MA", "L"...),
// or -1 when unknown.
int  restricao_idade(const char *cert);
// 1 when the active profile's limit blocks a title with this certification.
// Unknown certifications are never blocked.
int  restricao_bloqueia(const char *cert);
#endif
