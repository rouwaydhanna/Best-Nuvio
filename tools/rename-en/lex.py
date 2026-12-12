import os
import re,sys,collections
TOK=re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|\.?\d(?:[eEpP][+-]|[\w.])*|[A-Za-z_][A-Za-z0-9_]*|\s+|.', re.S)
def idents(text):
    for m in TOK.finditer(text):
        t=m.group(0)
        if t[0].isalpha() or t[0]=='_': yield t
if __name__=='__main__':
    c=collections.Counter()
    for f in sys.argv[1:]:
        c.update(idents(open(f,encoding='utf-8',errors='replace').read()))
    for k,v in c.most_common(): print(v,k)
