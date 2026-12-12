# Hand fixes for tests/strings that check text the translation changed.
import os
import re
def sub(p,a,b,count=1):
    s=open(p,encoding='utf-8').read()
    if a not in s: print('fixtests: not found in',p,':',a[:60]); return
    s=s.replace(a,b) if count==0 else s.replace(a,b,count)
    open(p,'w',encoding='utf-8').write(s)
sub('tests/posplay.c','"[posplay] relacionados em"','"[posplay] related at"',0)
sub('tests/posplay.c','The line "[posplay] relacionados em ..."','The line "[posplay] related at ..."')
sub('tests/player_prefs.c','"escrever"','"write"',0); sub('tests/player_prefs.c','"ler"','"read"',0)
p='tests/player_prefs.sh'; s=open(p).read(); s=re.sub(r'(nuvio-player-prefs-tests) ler\b',r'\1 read',s); open(p,'w').write(s)
# gif reasons (log text)
G={'"anima"':'"animates"','"sem focusGifUrl e a capa nao e GIF"':'"no focusGifUrl and the cover is not a GIF"',
 '"sem focusGifUrl e a capa ainda nao chegou"':'"no focusGifUrl and the cover hasn\'t arrived yet"',
 '"arquivo do GIF ainda nao chegou"':'"GIF file hasn\'t arrived yet"','"veio GIF mas o arquivo saiu do disco"':'"got a GIF but the file left the disk"',
 '"o arquivo nao e GIF"':'"the file is not a GIF"','"GIF de 1 quadro"':'"1-frame GIF"',
 '"recusado pelo orcamento de animacao (ver a linha [gif] acima)"':'"refused by the animation budget (see the [gif] line above)"',
 '"animacoes reduzidas"':'"reduced animations"','"este aparelho nao anima GIF (webOS ou TV de 1 GB)"':'"this device doesn\'t animate GIFs (webOS or 1 GB TV)"'}
for a,b in G.items(): sub('src/gif_collection.c','return '+a,'return '+b)
s=open('tests/gif_collection.c',encoding='utf-8').read()
s=s.replace('[gif] cartaz \\"','[gif] poster \\"').replace('nao anima: ','doesn\'t animate: ').replace('(magica ','(magic ')
for a,b in G.items():
    if a=='"anima"': s=s.replace(a,b)
    else: s=s.replace(a[1:-1],b[1:-1])
open('tests/gif_collection.c','w',encoding='utf-8').write(s)
sub('tests/debrid.c','"TorBox é gratuita"','"TorBox account is free"'); sub('tests/debrid.c','"Premiumize é gratuita"','"Premiumize account is free"')
sub('src/ass_render.c','eventos=%d fontes=%d','events=%d fonts=%d')
s=open('tests/addonslista.sh',encoding='utf-8').read()
s=s.replace("'[addons] Formato antigo: resposta sem fonte: {","'[addons] Formato antigo: reply without sources: {").replace("'[addons] Fonte e catalogo: resposta sem fonte: {","'[addons] Fonte e catalogo: reply without sources: {")
open('tests/addonslista.sh','w',encoding='utf-8').write(s)

sub('tests/xtream.c','!strcmp(c[0].category, "Sports")','!strcmp(c[0].category, "Esportes")')
sub('tests/sleep.c','"15 min (faltam 15)"','"15 min (15 left)"'); sub('tests/sleep.c','"(faltam 10)"','"(10 left)"')
sub('tests/debrid.c','"contas de debrid"','"debrid accounts are free"')
sub('tests/watched.c','[simkl] historico add 3 eps de tt0903747 -> ok','[simkl] history add 3 eps of tt0903747 -> ok')
sub('tests/simkl_cw.sh','["Ambas", "Conta Nuvio", "Trakt", "Simkl"]','["Both", "Nuvio account", "Trakt", "Simkl"]')
sub('tests/simkl_cw.sh','["Lista do Nuvio", "Watchlist do Trakt", "Plan to Watch do Simkl"]','["Nuvio list", "Trakt watchlist", "Simkl Plan to Watch"]')

p='tests/syncordem.sh'; s=open(p,encoding='utf-8').read()
s=s.replace("[catordem] ordem guardada no cache local (perfil 2)","[cat_order] order saved in the local cache (profile 2)")
s=s.replace("[catordem] ordem restaurada do cache local (perfil 2)","[cat_order] order restored from the local cache (profile 2)")
s=s.replace("restaurada|guardada|ordem da conta","restored|saved|in the account order")
open(p,'w',encoding='utf-8').write(s)

p='tests/player_prefs.sh'; s=open(p).read(); s=s.replace('nuvio-player-prefs-tests escrever','nuvio-player-prefs-tests write'); open(p,'w').write(s)
sub('tests/debrid.c','[debrid] TorBox: recusa da conta (HTTP 403)','[debrid] TorBox: refused by the account (HTTP 403)')
sub('tests/syncordem.sh',"'[sync] ciclo do perfil 1 descartado'","'[sync] profile 1 cycle discarded'")
sub('tests/throughput.c','strstr(throughput_hint(90000), "Remux 4K")','strstr(throughput_hint(90000), "4K remux")')
sub('tests/throughput.c','strstr(throughput_hint(35000), "remux 1080p")','strstr(throughput_hint(35000), "1080p remux")')

s=open('tests/gif_collection.c',encoding='utf-8').read(); s=s.replace('| capa")','| cover")').replace("este aparelho nao anima GIF","this device doesn't animate GIFs"); open('tests/gif_collection.c','w',encoding='utf-8').write(s)
sub('tests/syncordem.sh',"'nao tento de novo nesta sessao'","'not trying again this session'")
p='tools/i18n-scan.py'; s=open(p,encoding='utf-8').read()
for a,b in [('"open_", "fetch", "error",','"abrir", "buscar", "erro",'),('"sources", "subtitle", "more", "nao", "poster",','"fontes", "legenda", "mais", "nao", "poster",'),
            ('    "rows", "ordem-da-conta",','    "fileiras", "ordem-da-conta",'),('"episode2", "episódio",','"episodio", "episódio",'),('\n    "by",\n','\n    "por",\n')]:
    if a not in s: print('scan not found',a)
    s=s.replace(a,b)
open(p,'w',encoding='utf-8').write(s)
# C code in shell heredocs, -DX=Y values, greps of C names without src/ on the line
import json as _j, re as _r
_M=_j.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'lastmap.json'),encoding='utf-8'))['ids']
for p in ('tests/search_request.sh','tests/search_shot.sh'):
    s=open(p,encoding='utf-8').read()
    def _hd(m): return m.group(1)+_r.sub(r'[A-Za-z_]\w*',lambda t:_M.get(t.group(0),t.group(0)),m.group(2))+m.group(3)
    s=_r.sub(r"(<<'EOF'\n)(.*?)(\nEOF)",_hd,s,flags=_r.S); open(p,'w',encoding='utf-8').write(s)
sub('tests/audio_playback.sh','-DSDL_QueueAudio=audioCapturar','-DSDL_QueueAudio=audioCapture')
sub('tests/auto_source.sh',"grep -q 'fonteauto_primeira'","grep -q 'auto_source_first'")
sub('tests/settings_sections.py','static const Item TELA\\[\\]','static const Item SCREEN\\[\\]')
p='tests/addonslista.c'; s=open(p,encoding='utf-8').read()
for a,b in [('"2 add-ons responderam: nenhum tem este título"','"2 add-ons answered: none has this title"'),
            ('"1 sem este título · 1 sem resposta"','"1 without this title · 1 didn\'t answer"'),
            ('"Reconfigure Fonte e catalogo no site do add-on"','"Reconfigure Fonte e catalogo on the add-on\'s website"'),
            ('"Formato antigo não respondeu"','"Formato antigo didn\'t answer"'),
            ('"Formato antigo respondeu: não tem este título"','"Formato antigo answered: it doesn\'t have this title"'),
            ('"Canal TV não tem fonte para este canal agora"','"Canal TV has no source for this channel right now"')]:
    if a not in s: print('addonslista not found',a)
    s=s.replace(a,b)
open(p,'w',encoding='utf-8').write(s)
