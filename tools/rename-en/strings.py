#!/usr/bin/env python3
# After apply.py: translate log strings, switch UI literals to English, flip i18n table.
import os
import re,sys,glob,json
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from lex import TOK
import logx
T=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'tr','log-strings.json')))
tab=open('src/lang_tab.h',encoding='utf-8').read()
pairs=re.findall(r'\{\s*"((?:\\.|[^"\\])*)"\s*,\s*"((?:\\.|[^"\\])*)"\s*\}',tab)
P={}
for p,e in pairs: P.setdefault(p,e)
def uiish(b): return bool(re.search(r'[ A-ZÀ-ú%:·…!?]',b))
CMP=re.compile(r'^(str(n)?(case)?cmp|strstr|strcasestr|memcmp|strncasecmp)$')
files=[f for f in sorted(glob.glob('src/*.[ch]')) if 'lang_tab' not in f]
tfiles=[f for f in sorted(glob.glob('tests/*.[ch]')) if not f.endswith(('/lang.c','/catfileira.c','/profile_picker.c'))]
# 1. bodies compared anywhere -> excluded
excl=set()
for f in files:
    ms=[m for m in TOK.finditer(open(f,encoding='utf-8').read()) if not m.group(0).isspace() and not m.group(0).startswith(('//','/*'))]
    st=[]
    for k,m in enumerate(ms):
        x=m.group(0)
        if x=='(': st.append(ms[k-1].group(0) if k else '')
        elif x==')': st and st.pop()
        elif x in (';','{','}'): st=[]
        elif x[0]=='"' and any(CMP.match(n) for n in st): excl.add(x[1:-1])
# also exclude bodies used in fprintf to files / persisted? (format strings w/o UI) - covered by uiish heuristics
nlog=nui=0; used=set(); nui_g=[0]
for f in files+tfiles:
    text=open(f,encoding='utf-8').read()
    logpos={s:(e,b) for s,e,b in logx.log_literals(text)}
    out=[];last=0
    # adjacent literals ("a" "b") form one C string: translate the group as a whole
    toks=[m for m in TOK.finditer(text)]
    groups=[];cur=[]
    for m in toks:
        x=m.group(0)
        if x[0]=='"': cur.append(m)
        elif x.isspace() or x.startswith(('//','/*')): continue
        else:
            if cur: groups.append(cur)
            cur=[]
    if cur: groups.append(cur)
    gstart={};skip=set()
    for g in groups:
        if len(g)<2 or g[0].start() in logpos: continue
        cat=''.join(m.group(0)[1:-1] for m in g)
        for m in g[1:]: skip.add(m.start())
        if cat in P and P[cat]!=cat and uiish(cat) and cat not in excl:
            e=P[cat]; parts=re.findall(r'.*?\\n|.+$',e) or [e]
            ind='\n'+' '*(g[0].start()-text.rfind('\n',0,g[0].start())-1)
            gstart[g[0].start()]=(g[-1].end(),ind.join('"'+p+'"' for p in parts)); used.add(cat); nui_g[0]+=1
        else: skip.add(g[0].start())
    for m in toks:
        x=m.group(0)
        if x[0]!='"': continue
        if m.start()<last: continue
        if m.start() in gstart:
            end,rep=gstart[m.start()]; out.append(text[last:m.start()]); out.append(rep); last=end; continue
        if m.start() in skip and m.start() not in logpos: continue
        b=x[1:-1]; new=None
        if m.start() in logpos:
            if b in T and T[b]!=b: new=T[b]; nlog+=1
        elif b in P and P[b]!=b and uiish(b) and b not in excl and not text[max(0,m.start()-30):m.start()].rstrip().endswith('include'):
            new=P[b]; nui+=1; used.add(b)
        if new is not None:
            out.append(text[last:m.start()]); out.append('"'+new+'"'); last=m.end()
    out.append(text[last:])
    new=''.join(out)
    if new!=text: open(f,'w',encoding='utf-8').write(new)
print('log',nlog,'ui',nui,'groups',nui_g[0],'excluded-compared',len(excl&set(P)))
# 2. reverse table en->pt
def ub(s): return re.sub(r'\\(.)',lambda m:{'n':'\n','t':'\t'}.get(m.group(1),m.group(1)),s).encode()
rev={}
for p,e in pairs:
    if p==e: continue
    if e not in rev or (p in used and rev[e] not in used): rev[e]=p
items=sorted(rev.items(),key=lambda kv:ub(kv[0]))
with open('src/lang_tab_pt.h','w',encoding='utf-8') as fh:
    fh.write('// GENERATED from lang_tab.h, kept sorted by UTF-8 BYTES of the English key.\n// English (as written in the code) -> Portuguese. See lang.h.\n')
    for e,p in items: fh.write('  { "%s", "%s" },\n'%(e,p))
print('reverse entries',len(items))
