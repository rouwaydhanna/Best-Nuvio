import os
import re,sys,glob,collections,json
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from lex import TOK
from wordfreq import zipf_frequency as z
LOGF=re.compile(r'^(printf|puts|nv_log\w*|SDL_Log\w*|nvLog|__nvDiag|perror|emscripten_log)$')
def isptish(body):
    ws=re.findall(r'[A-Za-zÀ-ú]{3,}',body)
    return any(z(w.lower(),'pt')>z(w.lower(),'en')+0.5 and z(w.lower(),'pt')>2.0 for w in ws)
def log_literals(text):
    """yield (start,end,body) of literal tokens that are log text"""
    ms=[m for m in TOK.finditer(text) if not m.group(0).isspace() and not m.group(0).startswith(('//','/*'))]
    stack=[]
    for k,m in enumerate(ms):
        x=m.group(0)
        if x=='(':
            name=ms[k-1].group(0) if k>0 else ''
            if name in ('fprintf','fputs','vfprintf'):
                # first arg / last arg stream
                arg=ms[k+1].group(0) if k+1<len(ms) else ''
                if name=='fputs':
                    # find stream after literal: approximate: look ahead for stderr before ')'
                    j=k+1; ok=False
                    while j<len(ms) and ms[j].group(0)!=';':
                        if ms[j].group(0) in ('stderr','stdout'): ok=True
                        j+=1
                    name='printf' if ok else name
                else:
                    name='printf' if arg in ('stderr','stdout') else name
            stack.append(name)
        elif x==')':
            if stack: stack.pop()
        elif x in (';','{','}'): stack=[]
        elif x[0]=='"':
            body=x[1:-1]
            if any(LOGF.match(n) for n in stack) and isptish(body):
                yield m.start(),m.end(),body
