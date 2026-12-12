import os
import re
def load_dict():
    D={}
    for f in ['dict1.txt','dict2.txt','dict3.txt']:
        for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'')+f):
            l=l.strip()
            if '=' in l:
                k,v=l.split('=',1); D[k]=re.split(r'[ _]+',v)
    return D
ABBR=set("cat ep eps cw gif tex trakt imdb tmdb simkl hero rec gl js jsw ui ass pgs vtt srt url id ids ms px max min mp ok tv nv api img len pos ptr buf idx tmp ctx str num rgb hdr sdr fps cap txt cmd cfg msg qr mkv hls epg vod xtream addon addons cache poster logo meta json http https lru sync mini auto net box top end new old bar pin row tab key ref".split())
def _en():
    from wordfreq import zipf_frequency as z, top_n_list
    return set(w for w in top_n_list('en',60000) if len(w)>=3 and w.isalpha() and z(w,'en')>=3.4 and z(w,'en')>=z(w,'pt'))
def segmenter(D):
    EN=_en(); z=__import__('wordfreq').zipf_frequency
    PT=set(k for k in D if len(k)>=3 or k in ('ep','aj'))
    known=PT|EN|ABBR
    def seg(w):
        if w in D or len(w)<6: return None
        if z(w,'en')>=2.5 or z(w,'pt')>=2.5: return None
        n=len(w); best=[None]*(n+1); best[0]=[]
        for i in range(n):
            if best[i] is None: continue
            for j in range(i+2,n+1):
                p=w[i:j]
                if p in known:
                    c=best[i]+[p]
                    if best[j] is None or len(c)<len(best[j]): best[j]=c
        r=best[n]
        if not r or len(r)<2: return None
        if not any(p in PT and D[p]!=[p] for p in r): return None
        out=[]
        for p in r: out+= D[p] if p in D else [p]
        return out
    return seg
if __name__=='__main__':
    D=load_dict(); seg=segmenter(D)
    import collections
    words=[l.split()[1] for l in open('words.txt')]
    for w in words:
        s=seg(w)
        if s: print(w,'->','_'.join(s))
