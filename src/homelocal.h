#ifndef NV_HOMELOCAL_H
#define NV_HOMELOCAL_H

#include "catalogo.h"

// Localized query only for the visible highlight. Doesn't block the drawing;
// the returned pointers are valid until the next call on the main thread.
int homelocal_obter(const CatItem *item, const char **titulo,
                    const char **sinopse);

#endif
