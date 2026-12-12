#!/usr/bin/env python3
# Rename Portuguese identifiers/file names to English. Run from repo root.
import os
import re,os,sys,json,subprocess,collections
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import idmap as IM
from lex import TOK
R=os.getcwd()
def git(*a): return subprocess.run(['git',*a],capture_output=True,text=True,check=True).stdout
files=[f for f in git('ls-files').split('\n') if f]
BIN=re.compile(r'\.(png|jpg|jpeg|webp|ttf|otf|gif|ipk|svg|ico|mp4|woff2?|wasm|bin|zip|gz)$',re.I)
cfiles=[f for f in files if re.match(r'(src|tests|tools)/.*\.[ch]$',f) and not f.startswith(('src/vendor/','tools/rename-en/'))]
# 1. ids
ids=collections.Counter()
for f in cfiles:
    for m in TOK.finditer(open(f,encoding='utf-8',errors='replace').read()):
        t=m.group(0)
        if t[0].isalpha() or t[0]=='_': ids[t]+=1
ov=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'overrides.json')))
M,bad=IM.build(ids,ov)
if bad: print('BAD',bad)
import resolve as RS
RS.resolve(M,cfiles,ids)
# 2. file map
TOOLS={'tools/compila-linux.sh':'build-linux.sh','tools/testa-tudo.sh':'test-all.sh','tools/testa-ipk.sh':'test-ipk.sh',
 'tools/teste-avplay.c':'test-avplay.c','tools/teste-avplay.sh':'test-avplay.sh','tools/teste-tizen-ass.c':'test-tizen-ass.c',
 'tools/teste-tizen-ass.sh':'test-tizen-ass.sh','tools/depura-mac.sh':'debug-mac.sh','tools/decodificador.js':'decoder.js',
 'tools/diag-agregado.py':'diag-aggregate.py','tools/i18n-adicionar.py':'i18n-add.py','tools/varredura-i18n.py':'i18n-scan.py',
 'tools/icones-lucide.sh':'lucide-icons.sh','tools/qr_conferir.py':'qr_check.py','tools/qr_despejo.c':'qr_dump.c','tools/preview/tecla.c':'key.c','tests/colecoes.sh':'collections_module.sh','tests/colecoes.c':'collections.c'}
def tr_name(stem):
    parts=re.split(r'([-_.])',stem); out=[]
    for p in parts:
        if p in '-_.' : out.append(p); continue
        segs=re.findall(r'\d+|[A-Za-z]+',p); o=''
        for s in segs:
            ws=IM.D.get(s.lower())
            o+= ('_'.join(ws) if ws else s)
        out.append(o)
    return ''.join(out)
FM={}
for f in files:
    d,b=os.path.split(f)
    if f in TOOLS: FM[f]=os.path.join(d,TOOLS[f]); continue
    if f.startswith('tools/rename-en/'): continue
    if not (re.match(r'src/[^/]+$',f) or re.match(r'tests/[^/]+$',f) or re.match(r'tools/[^/]+$',f)): continue
    stem,ext=(b.split('.',1)+[''])[:2]
    n=tr_name(stem)
    if n!=stem: FM[f]=os.path.join(d,n+('.'+ext if ext else ''))
# collisions
tgt=collections.Counter(FM.values())
for f,t in list(FM.items()):
    if (t in files and t not in FM) or tgt[t]>1: print('FILE COLLISION',f,t)
# basename map + test stem map
BM={os.path.basename(a):os.path.basename(b) for a,b in FM.items()}
SM={}
for a,b in FM.items():
    if a.startswith(('tests/','tools/')):
        sa=os.path.basename(a).split('.')[0]; sb=os.path.basename(b).split('.')[0]
        if sa!=sb: SM[sa]=sb
json.dump({'ids':M,'files':FM},open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'lastmap.json'),'w'),indent=0,ensure_ascii=False)
if '--dry' in sys.argv: print(len(M),'ids',len(FM),'files'); sys.exit()
# 3. git mv
for a,b in FM.items(): git('mv',a,b)
files=[FM.get(f,f) for f in files]
BRE=re.compile(r'(?<![\w-])('+'|'.join(re.escape(k) for k in sorted(BM,key=len,reverse=True))+r')(?![\w-])')
def sub_base(s): return BRE.sub(lambda m:BM[m.group(1)],s)
SRE=re.compile(r'(?<![\w-])('+'|'.join(re.escape(k) for k in sorted(SM,key=len,reverse=True))+r')(?![\w])')
def sub_stem(s): return SRE.sub(lambda m:SM[m.group(1)],s)
IDLIKE=re.compile(r'[A-Za-z_]\w*')
def idlike(t,nxt):
    return '_' in t or re.search(r'[a-z][A-Z]',t) or nxt=='('
def sub_idlike(s):
    def f(m):
        t=m.group(0); nxt=s[m.end():m.end()+1]
        return M[t] if t in M and idlike(t,nxt) else t
    return IDLIKE.sub(f,s)
WORD=re.compile(r'\w+')
NOTR=set('then else elif done case esac function local export read return shift exit eval exec trap wait echo printf test true false break continue source alias unset declare readonly while until select time type kill pass with from import class def lambda yield global assert raise try except finally async await none None True False const let var new this typeof delete void '''.split())
def tr_tok(t):
    if len(t)<4 or t in NOTR: return t
    if t in M and ('_' in t or re.search(r'[a-z][A-Z]',t)): return M[t]
    if t in M: return IM.translate(t) if IM.translate(t)!=t else M[t]
    return t
DFLAG=re.compile(r'(?<=-[DU])\w+')
VAR=re.compile(r'(\$\{?)(\w+)')
def code_scan(s,lang):
    # returns list of (kind,text) kind in code/str/com
    if lang=='sh': pat=r"(?P<com>(?:(?<=\s)|^)#[^\n]*)|(?P<str>'[^']*'|\"(?:\\.|[^\"\\])*\")"
    elif lang=='py': pat=r"(?P<com>#[^\n]*)|(?P<str>\"\"\"[\s\S]*?\"\"\"|\'\'\'[\s\S]*?\'\'\'|'(?:\\.|[^'\\\n])*'|\"(?:\\.|[^\"\\\n])*\")"
    else: pat=r"(?P<com>//[^\n]*|/\*[\s\S]*?\*/)|(?P<str>`(?:\\.|[^`\\])*`|'(?:\\.|[^'\\\n])*'|\"(?:\\.|[^\"\\\n])*\")"
    out=[];pos=0
    for m in re.finditer(pat,s,re.M):
        out.append(('code',s[pos:m.start()])); out.append(('com' if m.group('com') else 'str',m.group(0))); pos=m.end()
    out.append(('code',s[pos:])); return out
def sub_code(s):
    def f(m):
        t=m.group(0); a=s[m.start()-1:m.start()]; z=s[m.end():m.end()+1]
        if a=='$' or (a=='{' and s[m.start()-2:m.start()-1]=='$'): return tr_tok(t)
        if a in '/.' and a or z=='/' : return t
        if a=='-' and t[:1] in 'DU' and t[1:] in M: return t[0]+M[t[1:]]
        if a=='-': return t
        return tr_tok(t)
    return WORD.sub(f,s)
CODEISH=re.compile(r'\\\(|\(\)|->|\w\(|;|\b(if|return|static|int|char|void)\b')
def sub_strflags(s,lang):
    if CODEISH.search(s):
        def g(m):
            t=m.group(0); a=s[m.start()-1:m.start()] if m.start()>0 else ''
            if a in ('/','.'): return t
            if a=='$' or a=='{' and s[m.start()-2:m.start()-1]=='$': return tr_tok(t)
            z=s[m.end():m.end()+2]
            if t in M and ('_' in t or re.search(r'[a-z][A-Z]',t) or z.startswith('(') or z.startswith('\\(')): return M[t]
            return tr_tok(t) if t in M else t
        return WORD.sub(g, s)
    s=IDLIKE.sub(lambda m: M[m.group(0)] if m.group(0) in M and ('_' in m.group(0) or re.search(r'[a-z][A-Z]',m.group(0))) else m.group(0), s)
    s=re.sub(r'(-[DU])(\w+)',lambda m:m.group(1)+M.get(m.group(2),m.group(2)),s)
    if lang=='sh': s=VAR.sub(lambda m:m.group(1)+tr_tok(m.group(2)),s)
    return s
GREPCTX=re.compile(r'\b(rg|grep|egrep)\b[^|;\n]*$')
def sub_grep(s):
    def g(m):
        t=m.group(0); a=s[m.start()-1:m.start()] if m.start()>0 else ''
        if a=='$' or (a=='{' and s[m.start()-2:m.start()-1]=='$'): return tr_tok(t)
        if a in ('/','.'): return t
        return M.get(t,t)
    return WORD.sub(g,s)
SHNAME=re.compile(r'(?:^|[\s;(&|])(?:local\s+|export\s+|readonly\s+|declare\s+(?:-\w+\s+)?)?([A-Za-z_]\w*)\+?=|\bfor\s+([A-Za-z_]\w*)\s+in\b|\bread\s+(?:-\w+\s+)*([A-Za-z_]\w*)|^\s*(?:function\s+)?([A-Za-z_][\w-]*)\s*\(\)|\blocal\s+([A-Za-z_][\w ]*)$',re.M)
def sh_names(s):
    n=set()
    for m in SHNAME.finditer(s):
        for g in m.groups():
            if g: n.update(g.split())
    return n
def sub_pyjs(s,lang):
    out=[]
    for k,t in code_scan(s,lang):
        if k=='str':
            q=t.lstrip('rbuRBUf'); pre=t[:len(t)-len(q)]
            if len(q)>=2 and q[0]==q[-1] and q[1:-1] in M and re.fullmatch(r'[A-Za-z_]\w*',q[1:-1]) and (CUR.endswith('i18n-scan.py') or '_' in q[1:-1] or re.search(r'[a-z][A-Z]',q[1:-1])): out.append(pre+q[0]+M[q[1:-1]]+q[0])
            else: out.append(IDLIKE.sub(lambda m: M[m.group(0)] if m.group(0) in M and ('_' in m.group(0) or re.search(r'[a-z][A-Z]',m.group(0))) else m.group(0), t))
        else: out.append(t)
    return ''.join(out)
def sub_full(s,lang):
    if lang=='sh':
        names=sh_names(s)
        global tr_tok
        base_tr=tr_tok
        tr_tok=lambda t,_b=base_tr: _b(t) if t in names else t
        try: return _sub_full(s,lang)
        finally: tr_tok=base_tr
    return _sub_full(s,lang)
def _sub_full(s,lang):
    out=[]; prev=''; pos=0
    for k,t in code_scan(s,lang):
        line_end=s.find('\n',pos+len(t)); line_end=len(s) if line_end<0 else line_end
        rest=s[pos+len(t):line_end]; pos+=len(t)
        if k=='code': out.append(sub_code(t)); prev=t
        elif k=='str' and lang=='sh' and GREPCTX.search(prev) and (re.search(r'\brg\b',prev) or 'src/' in rest or 'tests/' in rest): out.append(sub_grep(t))
        elif k=='str' and lang=='sh' and GREPCTX.search(prev): out.append(t)
        elif k=='str' and lang=='py' and re.fullmatch(r'[rbuRBU]?(["\'])[A-Za-z_]\w*\1',t) and t.strip('rbuRBU')[1:-1] in M:
            q=t.strip('rbuRBU'); pre=t[:len(t)-len(q)]; out.append(pre+q[0]+M[q[1:-1]]+q[0])
        elif k=='str': out.append(sub_strflags(t,lang))
        else: out.append(t)
    return ''.join(out)
def do_c(text):
    out=[]
    for m in TOK.finditer(text):
        t=m.group(0)
        if t[0].isalpha() or t[0]=='_': out.append(M.get(t,t))
        elif t.startswith('//') or t.startswith('/*'): out.append(sub_idlike(sub_base(t)))
        elif t[0]=='"': out.append(sub_base(t))
        else: out.append(t)
    return ''.join(out)
changed=0
for f in files:
    CUR=f
    if BIN.search(f) or f.startswith(('src/vendor/','tools/rename-en/')) or f.startswith('homebrew/') or not os.path.isfile(f): continue
    try: text=open(f,encoding='utf-8').read()
    except UnicodeDecodeError: continue
    ext=os.path.splitext(f)[1]
    if re.match(r'(src|tests|tools)/.*\.[ch]$',f): new=do_c(text)
    elif f.startswith(('tests/','tools/')) and not f.startswith('tests/fixtures/') and ext in ('.sh','.py','.js','.cjs','.mjs',''):
        lang={'.sh':'sh','':'sh','.py':'py'}.get(ext,'js')
        new=sub_full(sub_base(text),lang) if lang=='sh' else sub_pyjs(sub_base(text),lang)
    elif ext in ('.md','.yml','.yaml','.txt') or f=='CLAUDE.md':
        new=sub_idlike(sub_stem(sub_base(text)))
    else:
        new=sub_base(text)
    if new!=text: open(f,'w',encoding='utf-8').write(new); changed+=1
print(len(M),'ids',len(FM),'files moved',changed,'files changed')
