#!/usr/bin/env python3
"""Roroflix opening sounds, all synthesised here (no samples).
Every sound lands on the same three beats as the pictures: ro 0.50, ro 0.95,
flix 1.40, then the hand-over to Home from 2.5 to 3.15 s.
  python3 sounds.py OUTDIR   -> eyes/reels/line/curtain .wav (48 kHz stereo)"""
import sys, numpy as np
from scipy.signal import butter, sosfilt, fftconvolve
from scipy.io import wavfile
SR = 48000; DUR = 4.3; N = int(SR * DUR); T = np.arange(N) / SR
B = (.5, .95, 1.4)
rng = np.random.default_rng(7)
hz = lambda m: 440 * 2 ** ((m - 69) / 12)

def bus(): return np.zeros((N, 2))
def put(b, x, t, gain=1., pan=0.):
    i = int(t * SR); n = min(len(x), N - i)
    if n <= 0: return
    a = (pan + 1) * np.pi / 4
    b[i:i+n, 0] += x[:n] * gain * np.cos(a) * 1.414; b[i:i+n, 1] += x[:n] * gain * np.sin(a) * 1.414
def tt(d): return np.arange(int(d * SR)) / SR
def filt(x, kind, f, order=2): return sosfilt(butter(order, f, kind, fs=SR, output='sos'), x)
def noise(d): return rng.standard_normal(int(d * SR))
def ramp(t, a, r, d):            # attack a, release starts at d-r
    return np.clip(t / a, 0, 1) * np.clip((d - t) / r, 0, 1)
def reverb(b, sec=1.6, wet=.2, dark=4200, pre=.018):
    n = int(sec * 1.4 * SR); t = np.arange(n) / SR; out = np.zeros_like(b)
    for ch in (0, 1):
        ir = filt(rng.standard_normal(n), 'low', dark) * np.exp(-6.2 * t / sec) * np.clip(t / .012, 0, 1)
        ir = filt(ir, 'high', 180); ir /= np.sqrt((ir ** 2).sum())
        src = b[:, ch] * .75 + b[:, 1 - ch] * .25
        w = fftconvolve(src, ir)[:N]; p = int(pre * SR); out[p:, ch] = w[:N - p]
    return b + out * wet

def marimba(f, d=1.1, bright=1.):
    t = tt(d); x = np.sin(2*np.pi*f*t) * np.exp(-t*5.2)
    x += .28*bright*np.sin(2*np.pi*f*3.94*t) * np.exp(-t*17) + .10*bright*np.sin(2*np.pi*f*9.6*t) * np.exp(-t*42)
    k = filt(noise(.02), 'band', (900, 4200)) * np.linspace(1, 0, int(.02*SR)); x[:len(k)] += k * .12
    return x * np.clip(t/.0015, 0, 1) * np.clip((d-t)/.05, 0, 1)
def bell(f, d=2., idx=1.6, ratio=3.5):
    t = tt(d); m = np.sin(2*np.pi*f*ratio*t) * idx * np.exp(-t*7)
    return np.sin(2*np.pi*f*t + m) * np.exp(-t*2.6) * np.clip(t/.003, 0, 1) * np.clip((d-t)/.1, 0, 1)
def epiano(f, d=2.):
    t = tt(d); m = np.sin(2*np.pi*f*t) * 1.1*np.exp(-t*3) + .5*np.sin(2*np.pi*f*14*t)*np.exp(-t*28)
    return np.sin(2*np.pi*f*t + m) * np.exp(-t*1.9) * np.clip(t/.004, 0, 1) * np.clip((d-t)/.15, 0, 1)
def thump(f=62, d=.35):
    t = tt(d); return np.sin(2*np.pi*(f*t + 26*(1-np.exp(-t*34))/34*2)) * np.exp(-t*13) * np.clip(t/.003, 0, 1)
def pluck(f, d=.9, damp=.35):    # plucked string: decaying harmonics
    t = tt(d); x = np.zeros_like(t)
    for k in range(1, 15):
        if f*k > 9000: break
        x += np.sin(2*np.pi*f*k*t*(1+.00012*k*k)) * np.sin(np.pi*k*.21) / k * np.exp(-t*(3.4 + damp*k*3.2))
    return x * np.clip(t/.002, 0, 1) * np.clip((d-t)/.05, 0, 1)

def voice(f0, forms, amp, bw=(80, 100, 140, 200), gains=(1, .62, .34, .16), roll=1.05):
    """Sung vowel by adding harmonics shaped by moving formants. f0, amp: arrays; forms: 4 arrays."""
    ph = 2*np.pi*np.cumsum(f0)/SR; x = np.zeros_like(f0)
    for k in range(1, 34):
        f = f0*k
        if f.min() > 8000: break
        g = sum(q / np.sqrt(1 + ((f-F)/w)**2) for F, w, q in zip(forms, bw, gains))
        x += np.sin(ph*k + .3*k*k) * g / k**roll * (f < 8500)
    return x * amp
def glide(t, pts):               # smooth curve through (time, value)
    ts, vs = zip(*pts); y = np.interp(t, ts, vs); n = int(.012*SR); k = np.hanning(n*2+1); k /= k.sum()
    return np.convolve(np.pad(y, n, mode='edge'), k, 'valid')
def ro(note, d=.42, up=1.):
    t = tt(d); f0 = glide(t, [(0, hz(note-1.6)), (.09, hz(note)), (d*.6, hz(note)), (d, hz(note-.5))]) * (1 + .006*np.sin(2*np.pi*5.6*t))
    F = [glide(t, p) * up for p in ([(0, 330), (.05, 330), (.14, 520), (d, 470)], [(0, 1050), (.05, 1060), (.15, 860), (d, 780)],
         [(0, 1420), (.06, 1480), (.17, 2420), (d, 2450)], [(0, 3100), (d, 3300)])]
    return voice(f0, F, glide(t, [(0, 0), (.035, .75), (.12, 1), (d*.55, .85), (d, 0)]))
def flix(note, up=1.):
    d = .23; t = tt(d); f0 = glide(t, [(0, hz(note-.6)), (.06, hz(note)), (d, hz(note+.3))])
    F = [glide(t, p) * up for p in ([(0, 340), (.05, 360), (.1, 410), (d, 400)], [(0, 1150), (.05, 1250), (.11, 2050), (d, 2000)], [(0, 2700), (d, 2750)], [(0, 3500), (d, 3600)])]
    v = voice(f0, F, glide(t, [(0, 0), (.03, .6), (.09, 1), (.17, .9), (.205, 0), (d, 0)]), gains=(1, .7, .4, .2))
    out = np.zeros(int(.62*SR)); o = int(.085*SR); out[o:o+len(v)] = v
    f = filt(noise(.1), 'band', (2600, 9500)) * np.hanning(int(.1*SR)); out[:len(f)] += f * .10           # f
    kk = filt(noise(.02), 'band', (1500, 4200)) * np.exp(-tt(.02)*220); p = int(.325*SR); out[p:p+len(kk)] += kk*.32   # k
    s = filt(noise(.16), 'high', 5200) * glide(tt(.16), [(0, 0), (.02, 1), (.07, .8), (.16, 0)]); p = int(.345*SR); out[p:p+len(s)] += s*.085  # s
    return out
def whoosh(d, f1, f2, shape):    # noise whose centre slides from f1 to f2
    x = noise(d); n = 24; L = len(x); y = np.zeros(L); hop = L//n
    t = np.linspace(0, 1, L); fs = np.geomspace(f1, f2, n); win = np.maximum(0, 1 - np.abs(t[None, :]*(n-1) - np.arange(n)[:, None]))
    for k in range(n): y += filt(x, 'band', (fs[k]*.72, min(fs[k]*1.4, 20000))) * win[k]
    return y * np.interp(t, *shape)

def eyes():
    b = bus()
    for n, (note, pan) in enumerate(((55, -.22), (60, .22))):
        put(b, ro(note), B[n]-.05, .42, pan); put(b, ro(note+12, up=1.18), B[n]-.05, .13, -pan); put(b, ro(note, up=.94), B[n]-.042, .16, pan*2.5)
        put(b, marimba(hz(note+12)), B[n], .22, pan); put(b, thump(70), B[n], .5)
    put(b, flix(64), B[2]-.1, .46, 0); put(b, flix(76, 1.18), B[2]-.1, .14, .3); put(b, flix(64, .95), B[2]-.092, .16, -.35)
    for i, m in enumerate((60, 67, 72, 76, 79)): put(b, marimba(hz(m), 1.4), B[2]+i*.028, .23, -.4+i*.2)
    put(b, thump(65, .45), B[2], .6)
    for i, m in enumerate((79, 84)): put(b, marimba(hz(m), .5, .5), 1.72+i*.09, .09, .3)        # the glance at "flix"
    put(b, filt(noise(.03), 'band', (1400, 3800))*np.exp(-tt(.03)*160), 2.27, .22); put(b, marimba(hz(91), .4), 2.34, .10, -.2)   # the wink
    put(b, whoosh(.75, 260, 2600, ((0, .5, .85, 1), (0, .45, 1, 0))), 2.46, .16)
    t = tt(.62); f = hz(60)*2**(1.6*(t/.62)**1.5); put(b, np.sin(2*np.pi*np.cumsum(f)/SR)*np.interp(t, (0, .1, .5, .62), (0, .5, 1, 0)), 2.5, .08)
    put(b, bell(hz(84), 1.1, .7), 3.1, .09)
    return reverb(b, 1.1, .17)

def reels():
    b = bus()
    def roll(d, up):             # a reel rolling on wood: rumble pulsing with each hole
        t = tt(d); sp = np.interp(t, (0, d), (1.1, .75) if up else (.7, 1.5)); wob = .55+.45*np.sin(2*np.pi*np.cumsum(17*sp)/SR)
        x = filt(noise(d), 'band', (90, 420))*1.5 + filt(noise(d), 'band', (700, 1500))*.18
        return x * wob * np.interp(t/d, (0, .75, 1), (0, 1, .85) if up else (.3, 1, 0))
    def clack(): 
        t = tt(.16); return sum(a*np.sin(2*np.pi*f*t)*np.exp(-t*q) for f, a, q in ((410, .8, 34), (985, .5, 48), (1720, .32, 70))) + filt(noise(.16), 'band', (1200, 5200))*np.exp(-t*170)*.8
    r = roll(.46, 1); L = len(r); i0 = int(.04*SR); p = np.linspace(.9, -.35, L); b[i0:i0+L, 0] += r*np.cos((p+1)*np.pi/4)*1.25; b[i0:i0+L, 1] += r*np.sin((p+1)*np.pi/4)*1.25
    r = roll(.42, 1); L = len(r); i0 = int(.53*SR); p = np.linspace(.9, .0, L); b[i0:i0+L, 0] += r*np.cos((p+1)*np.pi/4)*1.25; b[i0:i0+L, 1] += r*np.sin((p+1)*np.pi/4)*1.25
    for n, (m, pan) in enumerate(((57, -.35), (62, 0))):
        put(b, clack(), B[n], .70, pan); put(b, marimba(hz(m), 1.2), B[n], .36, pan); put(b, marimba(hz(m+12), 1.), B[n], .24, pan); put(b, epiano(hz(m), 1.2), B[n], .10, pan); put(b, thump(68), B[n], .6)
    for i, m in enumerate((50, 57, 62, 66, 69)): put(b, epiano(hz(m), 2.4), B[2]+i*.012, .13, -.3+i*.15)
    for i, m in enumerate((62, 66, 69, 74)): put(b, marimba(hz(m), 1.4), B[2]+i*.045, .26, -.1+i*.16); put(b, clack(), B[2]+i*.045, .10, -.1+i*.16)
    put(b, thump(60, .5), B[2], .75)
    put(b, bell(hz(86), 1.8, .9), 1.78, .16, .35)                                          # the play dot lands
    for k in np.arange(.1, 2.5, 1/18): put(b, filt(noise(.006), 'band', (2500, 7000))*np.exp(-tt(.006)*600), k, .035+.01*rng.random(), .5)   # projector
    r = roll(.75, 0); L = len(r); i0 = int(2.44*SR); p = np.linspace(-.7, 1, L); b[i0:i0+L, 0] += r*np.cos((p+1)*np.pi/4)*1.3; b[i0:i0+L, 1] += r*np.sin((p+1)*np.pi/4)*1.3
    return reverb(b, .9, .14)

def line():
    b = bus()
    t = tt(1.85); v = np.interp(t, (0, .1, .25, .42, .5, .6, .8, .93, 1.0, 1.2, 1.5, 1.85), (0, .25, .9, .4, .3, .9, 1, .35, .5, 1, .7, 0))
    x = noise(1.85); s = filt(x, 'band', (2800, 5200))*v**1.6*.8 + filt(x, 'band', (5200, 10500))*v**2*.7
    pan = np.linspace(-.7, .7, len(s)); i0 = int(.1*SR); b[i0:i0+len(s), 0] += s*np.cos((pan+1)*np.pi/4)*.16; b[i0:i0+len(s), 1] += s*np.sin((pan+1)*np.pi/4)*.16
    f = hz(64)*2**(np.interp(t, (0, .4, .85, 1.85), (0, 0, 7, 24))/12); put(b, np.sin(2*np.pi*np.cumsum(f)/SR)*np.interp(t, (0, .4, 1.3, 1.85), (0, .5, .8, 0)), .1, .035)
    for n, m in enumerate((64, 71)): put(b, epiano(hz(m), 2.6), B[n]-.01, .26, -.3+n*.3); put(b, bell(hz(m+12), 2.2, .8), B[n], .10, .3-n*.2); put(b, np.sin(2*np.pi*hz(40)*tt(.9))*ramp(tt(.9), .02, .7, .9), B[n], .13)
    for i, m in enumerate((52, 59, 64, 68, 71, 76, 78)): put(b, epiano(hz(m), 2.8), B[2]+i*.05, .15, -.5+i*.17)
    for i, m in enumerate((76, 80, 83, 88)): put(b, bell(hz(m), 2.4, .7), B[2]+.06+i*.075, .075, -.3+i*.22)
    pt = tt(2.6); pad = sum(np.sin(2*np.pi*hz(m)*(1+d)*pt + q) for m in (52, 59, 64, 68) for d, q in ((-.0016, 0), (.0017, 1.3))); put(b, filt(pad, 'low', 1800)*np.interp(pt, (0, .5, 1.3, 2.6), (0, 1, .7, 0)), 1.35, .03)
    put(b, bell(hz(83), 1.4, .6), 1.93, .09, .3); put(b, bell(hz(88), 1.2, .7), 3.06, .13, -.55)     # the dot; then the mark under Home
    put(b, whoosh(.6, 5200, 1700, ((0, .4, 1), (0, 1, 0))), 2.46, .035)
    return reverb(b, 2.2, .30, 6500)

def curtain():
    b = bus()
    def saws(m, t, det=(-.0045, -.0014, .0019, .005)):     # small string section
        x = np.zeros_like(t)
        for d in det:
            f = hz(m)*(1+d)*(1+.0032*np.sin(2*np.pi*(5.1+d*60)*t+d*900)); ph = 2*np.pi*np.cumsum(f)/SR + d*4000
            for k in range(1, 22):
                if hz(m)*k > 7500: break
                x += np.sin(ph*k)/k**1.25
        return x
    def clunk():                                       # a theatre light switching on
        t = tt(.22); return sum(a*np.sin(2*np.pi*f*t)*np.exp(-t*q) for f, a, q in ((178, .9, 26), (612, .35, 40), (1430, .22, 46), (2380, .15, 60))) + filt(noise(.22), 'band', (900, 4000))*np.exp(-t*120)*.8
    t = tt(.95); put(b, filt(saws(69, t)*.5 + saws(62, t)*.35, 'low', 1500)*np.interp(t, (0, .35, .7, .95), (0, 1, .8, 0)), 0, .085, .1)    # the pit, tuning
    for n, (m, pan) in enumerate(((62, -.35), (66, .05))):
        put(b, clunk(), B[n], .34, pan)
        for o, g in ((0, .52), (-12, .42), (12, .12)): put(b, pluck(hz(m+o), 1.), B[n], g, pan+o*.01)
    put(b, clunk(), B[2], .30, .2)
    for o in (50, 57, 62, 66, 69, 74): put(b, pluck(hz(o), 1.3), B[2], .26, (o-62)*.03)
    d = 2.6; t = tt(d); env = np.interp(t, (0, .05, .3, 1.35, 1.75, d), (0, .55, .5, 1, .8, 0))
    ch = bus()
    for i, m in enumerate((38, 50, 57, 62, 66, 69, 74)):
        x = saws(m, t); lo = filt(x, 'low', 1100); hi = filt(x, 'low', 4200); k = np.interp(t, (0, .4, 1.4, d), (.1, .15, .9, .3)); put(ch, (lo*(1-k)+hi*k)*env, B[2], .030 if m > 40 else .045, -.6+i*.2)
    b += ch
    put(b, np.sin(2*np.pi*hz(38)*tt(1.6))*np.interp(tt(1.6), (0, .01, .3, 1.6), (0, 1, .6, 0)), B[2], .22)
    put(b, filt(noise(1.5), 'high', 5500)*np.interp(tt(1.5), (0, 1.0, 1.15, 1.5), (0, .8, 1, 0))**2, 1.75, .030)      # brushed cymbal
    put(b, whoosh(1.4, 1300, 420, ((0, .35, .8, 1), (0, 1, .6, 0))), 1.75, .10, -.5); put(b, whoosh(1.4, 1200, 400, ((0, .35, .8, 1), (0, 1, .6, 0))), 1.75, .10, .5)   # velvet
    for i, m in enumerate((74, 78, 81, 86)): put(b, bell(hz(m), 1.4, .5), 2.72+i*.07, .055, -.3+i*.2)
    return reverb(b, 1.9, .26, 5200)

def master(b):
    b = np.stack([filt(b[:, c], 'high', 32) for c in (0, 1)], 1)
    b *= np.interp(T, (0, .004, 3.5, DUR-.02, DUR), (0, 1, 1, 0, 0))[:, None]
    b /= np.abs(b).max(); b = np.tanh(b*1.25)/np.tanh(1.25)
    return b
if __name__ == '__main__':
    import subprocess, re, os
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    for f in (eyes, reels, line, curtain):
        b = master(f()); p = f'{out}/{f.__name__}.wav'
        wavfile.write(p, SR, (b*32000).astype('<i2'))
        e = subprocess.run(['ffmpeg', '-hide_banner', '-i', p, '-af', 'ebur128', '-f', 'null', '-'], capture_output=True, text=True).stderr
        I = float(re.findall(r'I:\s+(-?[\d.]+) LUFS', e)[-1]); g = min(10**((-17.5-I)/20), .89/np.abs(b).max())      # same loudness for all four
        wavfile.write(p, SR, (b*g*32767).astype('<i2')); print(f.__name__, 'LUFS', I, 'gain', round(g, 2), 'peak', round(np.abs(b*g).max(), 2))
