#!/bin/bash
# Hand fixes after apply.py + strings.py (run from repo root).
set -e
sed -i -E 's/^# precisa: (.*)$/# needs: \1/; /^# needs:/ s/\brede\b/net/g' tests/*.sh
sed -i -E 's/precisa: /needs: /g; s/# precisa:/# needs:/g; s/\brede\b/net/g' tools/test-all.sh
sed -i -E 's/\bFALHA\b/FAIL/g; s/PASSOU-JA/PASSES-NOW/g; s/\bconhecida\b/known/g; s/\broda\b/run_test/g; s/\btem\(\)/has()/; s/! tem /! has /; s/export -f run_test tem/export -f run_test has/; s/_resultado\.txt/_results.txt/g; s/nuvio-linux-notices/nuvio-linux-warnings/g' tools/test-all.sh
sed -i -E 's/nuvio-linux-notices/nuvio-linux-warnings/g' tools/build-linux.sh
sed -i -E 's#tests/conhecidas\.txt#tests/known.txt#g; s/"conhecida"/"known"/g; s/`conhecida`/`known`/g; s/`FALHA`/`FAIL`/g; s/`PASSOU-JA`/`PASSES-NOW`/g; s/PASSOU-JA/PASSES-NOW/g; s/# precisa:/# needs:/g; s/rede \| sips/net | sips/; s/nuvio-linux-avisos/nuvio-linux-warnings/g' docs/DEVELOPING.md CLAUDE.md tests/known.txt 2>/dev/null || true
# i18n tool now targets the English->Portuguese table
python3 - <<'PY'
p='tools/i18n-add.py'; s=open(p,encoding='utf-8').read()
s=s.replace('"src/lang_tab.h"','"src/lang_tab_pt.h"')
s=s.replace('Adds or replaces translations in src/lang_tab.h','Adds or replaces Portuguese translations in src/lang_tab_pt.h')
s=s.replace('"<Portuguese literal>\\t<English>"','"<English literal>\\t<Portuguese>"')
s=s.replace('src/lang_tab.h   # explicit table','src/lang_tab.h   # the older pt->en table')
s=s.replace('fresh_ones','new_strings').replace('novas.tsv','new_strings.tsv').replace('novas.tsv:','new_strings.tsv:')
open(p,'w',encoding='utf-8').write(s)
PY
grep -rl 'NV_VER_AVISOS\|nuvio-linux-avisos\|nuvio-linux-notices' --exclude-dir=.git . | xargs -r sed -i 's/NV_VER_AVISOS/NV_SHOW_WARNINGS/g; s/nuvio-linux-avisos/nuvio-linux-warnings/g; s/nuvio-linux-notices/nuvio-linux-warnings/g'
python3 $(dirname "$0")/docs_patch.py
python3 $(dirname "$0")/scan_patch.py
