#ifndef NV_HOME_LOCAL_H
#define NV_HOME_LOCAL_H

#include "catalog.h"

// Localized query only for the visible highlight. Doesn't block the drawing;
// the returned pointers are valid until the next call on the main thread.
int home_local_get(const CatItem *item, const char **title_text,
                    const char **synopsis);

#endif
