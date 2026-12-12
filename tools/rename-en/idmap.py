import os
import re,json,sys,collections
import seg
KW=set("auto break case char const continue default do double else enum extern float for goto if inline int long register restrict return short signed sizeof static struct switch typedef union unsigned void volatile while _Bool bool true false NULL main errno stdin stdout stderr assert offsetof va_list va_start va_end va_arg define include ifdef ifndef endif undef pragma defined elif".split())
PROTECT=set("do_fancy_upsampling".split())
D=seg.load_dict()
SEG=re.compile(r'(_+|\d+|[A-Z]+(?![a-z])|[A-Z]?[a-z]+)')
def translate(i):
    segs=SEG.findall(i)
    if ''.join(segs)!=i: return i
    camel = bool(re.search(r'[a-z][A-Z]',i))
    out=[];changed=False
    for s in segs:
        if s[0]=='_' or s[0].isdigit(): out.append(s); continue
        w=s.lower()
        ws=D.get(w)
        if not ws or ws==[w]: out.append(s); continue
        changed=True
        if s.isupper() and len(s)>1: out.append('_'.join(x.upper() for x in ws))
        elif s[0].isupper(): out.append(''.join(x.capitalize() for x in ws))
        elif camel: out.append(ws[0]+''.join(x.capitalize() for x in ws[1:]))
        else: out.append('_'.join(ws))
    return ''.join(out) if changed else i
def build(ids, overrides):
    sysg=set(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'sys_glob.txt')).read().split())
    M={};bad=[]
    for i in ids:
        if i in sysg or i in KW or i in PROTECT: continue
        t=overrides.get(i) or translate(i)
        if t==i: continue
        if t in KW or t in sysg: bad.append((i,t)); continue
        M[i]=t
    return M,bad
if __name__=='__main__':
    ids=[l.split()[1] for l in open('proj_ids.txt')]
    ov=json.load(open('overrides.json')) if len(sys.argv)>1 else {}
    M,bad=build(ids,ov)
    print(len(M)); print(' '.join(f'{a}>{b}' for a,b in bad))
