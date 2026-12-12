import os
import re
t=open('/tmp/all.i').read()
names=set(re.findall(r'^#define\s+(\w+)',t,re.M))
t=re.sub(r'^#.*$','',t,flags=re.M)
toks=re.findall(r"'(?:\\.|[^'\\])*'|\"(?:\\.|[^\"\\])*\"|[A-Za-z_]\w*|[{}()\[;,=*]|\S",t)
stack=[];par=0;prev=['','','','']
for k,tok in enumerate(toks):
    if tok=='{': stack.append('enum' if 'enum' in prev[-4:] else 'o'); prev.append(tok); continue
    if tok=='}':
        if stack: stack.pop()
        prev.append(tok); continue
    if tok=='(': par+=1
    elif tok==')': par=max(0,par-1)
    elif re.match(r'[A-Za-z_]',tok) and 'o' not in stack:
        nxt=toks[k+1] if k+1<len(toks) else ''
        if stack and stack[-1]=='enum' and prev[-1] in ('{',','): names.add(tok)
        elif not stack and par==0 and nxt in ('(',';','=','[',','): names.add(tok)
        elif not stack and par==1 and nxt==')' and prev[-1]=='*' and prev[-2]=='(': names.add(tok)
    prev.append(tok)
open('sys_glob.txt','w').write('\n'.join(sorted(names)))
print(len(names))
