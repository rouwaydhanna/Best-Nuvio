#ifndef NV_RESTRICTION_H
#define NV_RESTRICTION_H
// AGE-RATING LIMIT PER PROFILE (Better Nuvio 1.6 "Classificação máxima").
// Stored on this TV only, one file per profile: restricao-p<N>.txt.
// Index 0 = no limit; 1.. = the ages in RESTRICAO_IDADES.
#define RESTRICTION_N 6
extern const char *RESTRICTION_LABELS[RESTRICTION_N];

// Loads the limit of profile `perfil` (call at startup and on every profile switch).
void restriction_load(int profile);
int  restriction_limit(void);
void restriction_set(int idx_);
// Minimum age for a certification string ("PG-13", "16", "TV-MA", "L"...),
// or -1 when unknown.
int  restriction_age(const char *cert);
// 1 when the active profile's limit blocks a title with this certification.
// Unknown certifications are never blocked.
int  restriction_blocks(const char *cert);
#endif
