import os
import re,json,sys,collections,subprocess
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import scope, idmap as IM
ALT={}
for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'alt.txt')):
    if '=' in l: k,v=l.strip().split('=',1); ALT[k]=re.split(r'[ _]+',v) if not v.endswith('_') else [v]
def alt_translate(o,k):
    D2=dict(IM.D); D2.update({a:b for a,b in ALT.items()})
    save=IM.D; IM.D=D2
    try: t=IM.translate(o)
    finally: IM.D=save
    return t
SYSG=set(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'sys_glob.txt')).read().split())|IM.KW
def resolve(M,files,counts):
    ov={}
    for it in range(6):
        bad=scope.conflicts(files,M)
        if not bad: break
        allt=set(M.values())|set(counts)
        for t,os_ in bad.items():
            os_=sorted(os_,key=lambda o:(o in M, -counts.get(o,0)))  # unchanged first, then frequent
            used={t}
            for o in os_[1:]:
                if o not in M: continue
                c=alt_translate(o,0)
                if c in used or c==o or c in allt or c in SYSG:
                    n=2
                    while f"{t}{n}" in used or f"{t}{n}" in allt: n+=1
                    c=f"{t}{n}"
                used.add(c); M[o]=c; ov[o]=c; allt.add(c)
        print('iter',it,len(bad),'conflicts',file=sys.stderr)
    return ov
