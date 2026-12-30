#!/usr/bin/env python3
"""Writes src/sub_case_words.h, for subtitles that come in all caps (src/sub_case.c):
the words that keep capital letters in the middle of a sentence, and the plain ones. A
word in neither list is taken for a name.

  npm pack dictionary-en            (hunspell en_US, made from SCOWL)
  python3 -I tools/subtitles/make-words.py package/index.dic

The dictionary says which words only exist with a capital (Claire, Disneyland, TV).
Words that exist both ways (jack, china) are settled by hand below, by what people
mean when they say them in a film or a show."""
import os, re, sys

def expand(dic, aff):
    """Every word the Hunspell pair spells, as (word, came with a capital)."""
    rules = {}
    for l in open(aff, encoding='utf8'):
        p = l.split()
        if len(p) >= 5 and p[0] in ('SFX', 'PFX'):
            rules.setdefault(p[1], []).append((p[0], '' if p[2] == '0' else p[2], '' if p[3].split('/')[0] == '0' else p[3].split('/')[0], p[4]))
    for l in open(dic, encoding='utf8').read().split('\n')[1:]:
        w, _, flags = l.strip().partition('/')
        yield w
        ends, starts = [w], []
        for f in flags:
            for kind, off, on, when in rules.get(f, ()):
                if kind == 'SFX' and w.endswith(off) and re.search('(?:' + when + ')$', w): ends.append(w[:len(w) - len(off)] + on)
                elif kind == 'PFX': starts.append(on)
        yield from ends[1:]
        yield from (on + e for on in starts for e in ends)

# Exist without a capital too, but in speech they are nearly always the name.
ADD = """
God John Mike Charlie Jimmy Jack Tony Chuck Ted Nick Tom Ray Robin Don Harry Hank Miller Laurel
Lily Lance Billy Bob Bobby Lee Griffin Sheila Daisy Jay Roger Ken Barney Martin Rick Holly China
Maria Smith Veronica Terry Phoebe Jean Peter Christian Bible Batman Teddy Thanksgiving Google Soviet
Potter Holocaust Heather Romeo Ford Catholic Dale Drake Carol Ed Max Joe Sam Dan Al Jo Tim Jim Ben
Jerry Josh Jenny Molly Polly Sally Lucy Nancy Willy Harley Duncan Hector Japan French Dutch Jordan
Paris Berlin Texas Sidney Sydney Harvard Mrs Mr Ms Dr TV OK II III ID HR DC PD NY FBI CIA NYPD LAPD
DMV CSI ATM USA UK EU DJ MC BBQ IQ PhD CEO CFO DNA HIV GPS ICU EMT ADHD OCD PTSD UPS NBA NFL
NASA AIDS CPR DVD CD PC SUV BMW VIP RSVP ASAP AC HBO CNN NBC CBS ABC BBC ESPN MTV SATs GPA PTA MVP
YMCA UCLA NYU MIT USC BFF OMG LOL FYI XL PJs MRI CT IRS IPO HOA RV UV PR
iPhone iPad iPod iTunes iCloud eBay YouTube Facebook Instagram Twitter Netflix Uber Skype FaceTime
WhatsApp Snapchat TikTok Wi-Fi Xbox PlayStation LinkedIn PayPal Amazon Costco Walmart Ikea IKEA Lego
FedEx Tylenol Advil Botox Prius Tesla Honda Toyota Lexus Porsche Starbucks McDonald's Wendy's Pixar
Broadway Hollywood Hamptons Americans Yankees Dodgers Lakers Olympics Phil Claire Cam Joey Pepper Adderall Johnny Iris Felicity Dean Abed Blair Tracy Haley Alex Luke
Cameron Mitchell Gloria Manny Lily Dylan Andy Pepper's Jackie Nate Brian Vegas Aaron Bo Dino
""".split()
# In the dictionary only with a capital, or wrong for speech.
DROP = set("""
led ups gen ese ups goth feds worms masters honorable adrenalin reunion fields bros mister downs
un si de da di du del dos et que se th tu wa wi ne ba www http reid as us ma ha ho hm mm uh um ah eh
wed sat sun mon fri thu tue mar jan feb apr jun jul aug sep oct nov dec sec min max. ave blvd rd hts
winters graves walls numbers acts jobs windows gates chambers burns bridges weeks powers flowers parks
yo pl ex ii. mid non pre ed. dud mac gaga ada sic ark thy ass tit pus bub sis bro nan bah lib
mani gris blondie missy afro stairmaster jones. bart. dot dunno wanna gonna gotta kinda sorta yeah nah
yep nope okay huh whoa wow ooh aah hmm shh psst phew ugh oof yay dude dudes hon babe
""".split())

# Said in films and shows, plain, and not in the dictionary.
SLANG = """
meth meds badass dumbass jackass smartass hardass asshat douchebag dickwad butthead asshole assholes shithead shithole
bullshit bullshitting horseshit apeshit batshit dipshit dogshit shitstorm motherfucker motherfuckers motherfucking
fucker fuckers fuckin friggin freakin frickin freaking fricking gangbanger wingman bestie besties juju mojo whatcha
gotcha betcha lemme gimme outta oughta coulda woulda shoulda musta hafta lotsa lotta helluva cuz 'cause 'em 'til
c'mon y'all ma'am d'you ol goin doin nothin somethin anythin everythin mornin evenin alrighty yay hup whoo woo hoo yoo boo
yadda blah bam wham geez jeez sheesh aww eww ew nuh uhh umm mmm hmmm ahh ooo ohh ahem achoo tsk psst brr grr zzz
aha hah heh hee tee ta da dum la na ooh yo-yo erm oy vey mazel tov hotdog hotdogs donut donuts selfie selfies hashtag emoji
emojis app apps blog blogger vlog email emails texting unfriend google googled googling wifi binge laptop smartphone
podcast livestream online offline website voicemail voicemails backup login username password screenshot dvr
workout workouts makeover sleepover sleepovers playdate playdates babysit babysitter mancave staycation hangover hungover
roomie roomies homie homies hottie hotties cutie cuties sweetie sweetums honeybunch grandkid grandkids grandbaby stepdad
stepmom stepson stepdaughter bff dudes sensei dojo karaoke sudoku tofu kombucha quinoa guac guacamole mojito mojitos
smoothie smoothies cupcake cupcakes sriracha edamame gluten vegan vegans latte lattes barista baristas frappuccino mani pedi
spa botoxed tase tased taser tasers perp perps unsub juvie improv retcon spoiler spoilers sitcom sitcoms mixtape
seatbelt seatbelts shoebox offline mailroom doghouse sunblock sunscreen snuck dreamt axe duffel cufflinks keychain barstool
minivan hatchback backseat backyard barbecue barbeque diorama trampoline snowboarding skateboarding parkour zumba pilates
gazillion bajillion zillion kajillion ginormous humongous awesomeness craziness weirdo weirdos wacko whacko nutjob loser
bro bros sis dibs mumbo jumbo hocus pocus okey dokey okie itsy bitsy teensy weensy lovey dovey artsy fartsy hanky panky
kung fu judo tae kwon cha rumba merengue whisky arse arsehole bollocks bloke blokes mum mums mummy grey tyre cheque
cheques pyjamas moustache programme jewellery aluminium ageing cosy sceptical manoeuvre
hola hasta luego si mi mis tu tus su sus el la los las un una uno unos por para que con sin como cuando donde quien pero muy mas
bien bueno buena buenos buenas dias noches tardes gracias nada amor amiga amigo amigas amigos abuela abuelita abuelo mama mami
papa papi papito mijo mija hijo hija hijos hermano hermana primo prima tia tio nino nina ninos chico chica dios mio santo
santa ay caramba vamos vamonos aqui alla ahora siempre nunca todo todos toda esto esta este eso esa ese es son soy eres
estoy estas esta estan tengo tiene tienes quiero quieres puedo puede hace hacer hablar habla ingles casa vida loco loca
feliz navidad fiesta salud corazon cojones pendejo pendejos cabron cabrones puta puto mierda culo gordo gordita flaca
arroz pollo frijoles empanada empanadas arepa arepas quinceanera senora senor senorita querida querido perdon
oui non je ne sais quoi mon ami cherie bonjour bonsoir merci beaucoup bon voyage appetit sacre bleu voila vous tres
ciao grazie prego bella ragazzo danke bitte mein nein ja gut
""".split()
# Endings and beginnings that sub_case.c takes off by itself (its ENDS and STARTS).
ENDS = [e.split('>') for e in """s> es> ies>y ied>y ier>y iest>y ily>y ed> ed>e ing> ing>e in> in>e er> er>e ers> ers>e est> est>e
  ly> ness> able> able>e ment> y> ion> ion>e ise>ize ised>ize ising>ize our>or ours>ors""".split()]
STARTS = 'un re dis in mis pre non over out hyper super under anti'.split()

def main():
    low, cap = set(), {}
    for w in expand(sys.argv[1], sys.argv[1][:-3] + 'aff'):
        if not re.fullmatch(r"[A-Za-z][A-Za-z']*", w) or w.endswith("'s"): continue
        if w == w.lower(): low.add(w)
        else: cap.setdefault(w.lower(), set()).add(w)
    def stem(k, low):   # the same as plain() in sub_case.c
        for end, put in ENDS + [('', '')]:
            if not k.endswith(end) or len(k) - len(end) < 3: continue
            root = k[:len(k) - len(end)] + put
            if end and root in low: return True
            if end and len(root) > 3 and root[-1] == root[-2] and root[:-1] in low: return True
            for on in STARTS:
                if root.startswith(on) and len(root) - len(on) > 2 and root[len(on):] in low: return True
        return False
    def common(k): return k in low or (k.endswith('s') and k[:-1] in low)
    out = {}
    for k, forms in cap.items():
        if len(k) < 3 or k in DROP or common(k) or "'" in k: continue
        # "Sam" before "SAM", "TV" when there is nothing else.
        out[k] = sorted(forms, key=lambda f: (sum(c.isupper() for c in f), f))[0]
    for w in ADD:
        out[w.lower()] = w
    words = [out[k] for k in sorted(out)]
    # Short ones first: a word is left out when its ending comes off a word that is kept.
    kept = set()
    for w in sorted((low | DROP | set(SLANG)) - set(out), key=lambda w: (len(w), w)):
        if re.fullmatch(r"[a-z']{2,}", w) and not stem(w, kept): kept.add(w)
    plain = sorted(kept)
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, '../../src/sub_case_words.h'), 'w') as f:
        f.write('// Generated by tools/subtitles/make-words.py: do not edit by hand.\n'
                '// From the Hunspell en_US dictionary (SCOWL, copyright Kevin Atkinson; see NOTICE.md).\n'
                '// In alphabetical order, small letters, for a binary search.\n')
        for name, text, items in (('WORDS', 'Keep their capitals.', words), ('PLAIN', 'Never need one.', plain)):
            f.write('// %s\nstatic const char *const %s[] = {\n' % (text, name))
            line = ' '
            for w in items:
                item = ' "%s",' % w
                if len(line) + len(item) > 110: f.write(line + '\n'); line = ' '
                line += item
            f.write(line + '\n};\n')
    print(len(words), 'with capitals,', len(plain), 'plain')
main()
