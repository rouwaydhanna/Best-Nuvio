# Translate log lines that tests look for (C literals and shell quoted strings).
import os
import re,json,glob,sys
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
T=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'tr','log-strings.json')))
SPEC=re.compile(r'%%|%[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|j|t|L)?[diouxXeEfgGcspn]')
def parts(fmt):
    out=[];pos=0
    for m in SPEC.finditer(fmt):
        out.append(('lit',fmt[pos:m.start()])); out.append(('pct' if m.group(0)=='%%' else 'spec',m.group(0))); pos=m.end()
    out.append(('lit',fmt[pos:])); return out
def rx(ps):
    r=''
    for k,v in ps:
        r+= re.escape(v) if k=='lit' else ('%' if k=='pct' else '(.+?)')
    return r
def render(ps,vals):
    s='';i=0
    for k,v in ps:
        if k=='lit': s+=v
        elif k=='pct': s+='%'
        else:
            if i>=len(vals): return s,False
            s+=vals[i]; i+=1
    return s,True
by_tag={}
for pt,en in T.items():
    m=re.match(r'\[[^\]]+\]',pt)
    if m: by_tag.setdefault(m.group(0),[]).append((pt,en))
def translate(body):
    m=re.match(r'\[[^\]]+\]',body)
    if not m or m.group(0) not in by_tag or len(body)<len(m.group(0))+4: return None
    for pt,en in by_tag[m.group(0)]:
        p=pt.replace('\\n',''); e=en.replace('\\n','')
        pp=parts(p); ep=parts(e)
        if SPEC.sub('',p).count('%')!=0: pass
        mm=re.fullmatch(rx(pp),body)
        if mm:
            r,_=render(ep,list(mm.groups())); return r
        # prefix: cut pt parts
        for cut in range(len(pp),0,-1):
            sub=pp[:cut]
            if sub[-1][0]!='lit': continue
            for L in range(len(sub[-1][1]),0,-1):
                trial=sub[:-1]+[('lit',sub[-1][1][:L])]
                mm=re.fullmatch(rx(trial),body)
                if mm:
                    vals=list(mm.groups())
                    r,full=render(ep,vals)
                    return r
    return None
n=0
for f in sorted(glob.glob('tests/*.c'))+sorted(glob.glob('tests/*.sh')):
    s=open(f,encoding='utf-8').read()
    pat=r'"((?:\\.|[^"\\\n])*)"' if f.endswith('.c') else r"'([^'\n]*)'|\"((?:\\.|[^\"\\\n])*)\""
    def g(m):
        global n
        body=m.group(1) if m.group(1) is not None else m.group(2)
        if not body or '[' not in body: return m.group(0)
        t=translate(body)
        if t is None or t==body: return m.group(0)
        n+=1; q=m.group(0)[0]
        return q+t+q
    s2=re.sub(pat,g,s)
    if s2!=s: open(f,'w',encoding='utf-8').write(s2)
print('logtests:',n,'test strings translated')
