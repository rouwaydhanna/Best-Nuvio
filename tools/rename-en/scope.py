import os
import re,collections
from lex import TOK
def units(text):
    toks=[m.group(0) for m in TOK.finditer(text)]
    toks=[t for t in toks if not t.isspace() and not t.startswith('//') and not t.startswith('/*') and not t.startswith('#')]
    # drop preprocessor lines crude: handled by lexer? keep
    depth=0; par=0; fs=set(); cur=None; prev=''; prev2=''
    st=[]; out=[]
    for k,t in enumerate(toks):
        if t=='{':
            back=toks[max(0,k-3):k]
            isrec=any(b in ('struct','union','enum') for b in back) or (k>0 and toks[k-1] in ('=',',','{'))
            st.append(set() if isrec else None)
            if depth==0 and not isrec: cur=set()
            depth+=1; prev2,prev=prev,t; continue
        if t=='}':
            depth-=1
            s=st.pop() if st else None
            if s is not None: out.append(s)
            if depth<=0:
                depth=0
                if cur is not None: out.append(('F',cur)); cur=None
            prev2,prev=prev,t; continue
        if t=='(' : par+=1
        elif t==')': par=max(0,par-1)
        elif t[0].isalpha() or t[0]=='_':
            member = prev in ('.','->') or (prev=='>' and prev2=='-')
            nxt=toks[k+1] if k+1<len(toks) else ''
            if st and st[-1] is not None and nxt in (';',',','[',':') and not member: st[-1].add(t)
            if not member:
                if cur is not None: cur.add(t)
                elif depth==0 and (par==0 or nxt=='('): fs.add(t)
                elif depth>0 and cur is None and st and st[-1] is not None and prev in ('{',',') : fs.add(t) # enum consts
        prev2,prev=prev,t
    return fs,out
def tmap(ids,M):
    d=collections.defaultdict(set)
    for i in ids: d[M.get(i,i)].add(i)
    return d
def conflicts(files,M):
    per=[];hdr=set()
    for f in files:
        fs,us=units(open(f,encoding='utf-8',errors='replace').read())
        if f.endswith('.h'): hdr|=fs
        per.append((f,fs,us))
    H=tmap(hdr,M)
    bad=collections.defaultdict(set)
    def chk(d):
        for t,o in d.items():
            if len(o)>1: bad[t]|=o
    chk(H)
    for f,fs,us in per:
        FH=tmap(fs,M)
        for t,o in H.items(): FH[t]=FH[t]|o
        chk(FH)
        for u in us:
            if isinstance(u,tuple):
                L=tmap(u[1],M)
                for t,o in L.items():
                    allo=o|FH.get(t,set())
                    if len(allo)>1: bad[t]|=allo
            else: chk(tmap(u,M))
    return bad
