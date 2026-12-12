import os
import re
p='CLAUDE.md'; s=open(p,encoding='utf-8').read()
s=s.replace("- New UI text needs a translation: `python3 tools/i18n-add.py file.tsv`.\n- Names are Portuguese, comments English.",
"- UI text is written in English; add its Portuguese with\n  `python3 tools/i18n-add.py file.tsv` (lines `English<TAB>Portuguese`).\n- Everything is English: names, files, comments, logs (renamed in 1.6.31).\n  Persisted keys and file names on the TV (settings keys, `agenda-p1.txt`,\n  `.nuvio` paths, JSON fields) stay as they were: don't rename them without\n  a migration.")
open(p,'w',encoding='utf-8').write(s)
p='docs/DEVELOPING.md'; s=open(p,encoding='utf-8').read()
s=s.replace("File and function names are Portuguese; comments are English.","Everything is English (identifiers, files, comments, logs) since 1.6.31.")
s=re.sub(r"\| `src/lang_tab.h` \|[^\n]*\|","| `src/lang_tab_pt.h` | Portuguese UI translations, keyed by the English literal, **sorted by UTF-8 bytes**. |\n| `src/lang_tab.h` | The older table keyed by Portuguese: still translates Portuguese literals left in the code and Portuguese data when the UI is English. |",s)
a=s.index("## Translations"); b=s.index("## ",a+5)
s=s[:a]+"""## Translations

UI text is written in English in the code and translated to Portuguese at draw
time when the interface is Portuguese (`src/lang_tab_pt.h`). New on-screen text
needs an entry: put `English<TAB>Portuguese` lines in a file and run
`python3 tools/i18n-add.py file.tsv` (it keeps the byte order the lookup
needs), then `bash tools/test-all.sh i18n`. Never call `i18n()` off the UI
thread.

`src/lang_tab.h` (Portuguese -> English) is the table from before the code was
translated (1.6.31). Some literals stayed Portuguese on purpose because they are
compared with data (genre names, TMDB departments); this table still shows them
in English.

## Names and persisted data

The code was renamed from Portuguese to English in 1.6.31 by
`tools/rename-en/` (a word dictionary plus clash checks). Strings that are
stored or exchanged were NOT renamed: settings keys and values, file names on
the TV (`agenda-p1.txt`, `fileirasui-p1.txt`, `vitrine-regiao.txt`, the
`.nuvio` paths), JSON fields, luna/service names and app ids. If you rename one
of those, migrate the old file or key in the same commit.

"""+s[b:]
open(p,'w',encoding='utf-8').write(s)
