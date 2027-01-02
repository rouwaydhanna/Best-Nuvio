// The app's own texts are in English, and only in English (since 2.27.5).
//
// i18n() marks a text that goes to the screen. It used to look it up in a table of
// translations; now it is the text itself, and the compiler checks the formats
// inside it. tools/i18n-scan.py reads the marks. New code doesn't need it.
#ifndef NV_LANG_H
#define NV_LANG_H

#define i18n(s) (s)

#endif
