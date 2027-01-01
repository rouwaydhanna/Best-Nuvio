#!/usr/bin/env python3
"""Finds PORTUGUESE interface text that would reach the English screen.

The app is English only since 2027-01-01: new text needs no Portuguese, and English
text without an entry in a table is fine (see looks_portuguese). What is left to find is
old Portuguese in the code that no table turns into English.

WHY IT EXISTS. Three rounds of issue #12 were solved by hand, and every
release the reporter sent a photo of one more screen in Portuguese. A sweep by hand
never ends: it misses the literal split in two, misses the accent written as \\uXXXX,
and can't tell whether the key exists in the table.

TWO FAMILIES OF DEFECT, and they are fixed in different ways:

  1. LITERAL DRAWN WITHOUT A KEY. text.c calls i18n() on everything it draws, so
     a loose literal TRANSLATES — if the key is in the table. Without the key it
     shows in Portuguese. Fix: write it in English in the code.

  2. PHRASE BUILT WITH snprintf. The final string ("Resume S1E1") never matches
     any key. Fix: wrap the FORMAT — snprintf(b, n, i18n("..."), x)
     — which is how the screens already fixed do it.

Usage:
    python3 tools/i18n-scan.py          # lists what's missing
    python3 tools/i18n-scan.py --tabela # only the lines ready to paste
"""
import re, sys, pathlib, unicodedata

ROOT = pathlib.Path(__file__).resolve().parent.parent

# The text.c functions that call i18n() on the `s` argument. txt_tracking is in the
# list on purpose: it measures AND draws, and wasn't going through i18n.
DESENHO = ("txt_line", "txt_line_cut", "txt_line_family",
           "txt_line_cut_family", "txt_block", "txt_block_dir",
           "txt_tracking",
           # Wrappers and table macros whose string arguments end up in the
           # functions above. Without them, a label written as ACAO("...") in
           # settings.c or centro(TXT_BODY, "...") in addons_ui.c only counted
           # when the Portuguese heuristic recognized it, and "Miniaturas na
           # barra (Seekr)" reached the English settings screen that way.
           "ACTION", "ESC", "READ", "SEC", "center", "button", "text",
           "optionPlugin", "drawLink", "keyboard_open_with", "linePanel",
           "reorderActionDraw")

# A C literal may come split ("abc" "def") and with escapes. Joins and decodes.
LIT = re.compile(r'"((?:[^"\\]|\\.)*)"(?:\s*"((?:[^"\\]|\\.)*)")*')

def literals_colados(texto, i):
    """Le a sequencia de literais adjacentes que comeca em `texto[i]` == '"'."""
    parts, n = [], len(texto)
    while i < n:
        while i < n and texto[i] in " \t\n\r\\":
            i += 1
        if i >= n or texto[i] != '"':
            break
        i += 1
        current = []
        while i < n and texto[i] != '"':
            if texto[i] == "\\":
                current.append(texto[i]); i += 1
                if i < n: current.append(texto[i]); i += 1
            else:
                current.append(texto[i]); i += 1
        i += 1
        parts.append("".join(current))
    return "".join(parts), i

def decode_(s):
    # \xNN, \uNNNN and the simple escapes. bytes -> utf-8, which is how the table stores it.
    out, i, n = bytearray(), 0, len(s)
    simples = {"n": 10, "t": 9, "r": 13, "0": 0, '"': 34, "\\": 92, "'": 39}
    while i < n:
        c = s[i]
        if c != "\\":
            out += c.encode("utf-8"); i += 1; continue
        i += 1
        if i >= n: break
        e = s[i]; i += 1
        if e == "x":
            h = ""
            while i < n and len(h) < 2 and s[i] in "0123456789abcdefABCDEF":
                h += s[i]; i += 1
            if h: out.append(int(h, 16))
        elif e == "u":
            h = s[i:i+4]; i += 4
            try: out += chr(int(h, 16)).encode("utf-8")
            except ValueError: pass
        elif e in simples:
            out.append(simples[e])
        else:
            out += e.encode("utf-8")
    return out.decode("utf-8", "replace")

def keys_da_table():
    txt = (ROOT / "src/lang_tab.h").read_text(encoding="utf-8")
    # Both tables: English literals are keys of lang_tab_pt.h, Portuguese
    # literals left in the code are keys of the older lang_tab.h.
    txt += "\n" + (ROOT / "src/lang_tab_pt.h").read_text(encoding="utf-8")
    keys = set()
    for linha in txt.splitlines():
        m = re.match(r'\s*\{\s*"((?:[^"\\]|\\.)*)"\s*,', linha)
        if m: keys.add(decode_(m.group(1)))
    return keys

# Words and marks that only appear in Portuguese. It isn't for deciding what to
# TRANSLATE (every drawn literal is interface); it is for choosing, among the
# many snprintf in the code, which are screen phrases and which are logs.
PT = re.compile(
    r"[áàâãéêíóôõúçÁÀÂÃÉÊÍÓÔÕÚÇ]|"
    r"\b(de|da|do|das|dos|em|para|com|sem|que|nao|não|uma|um|os|as|ao|à|"
    r"você|voce|seu|sua|todos|nenhum|nenhuma|mais|menos|ver|abrir|fechar|"
    r"episódio|episodio|temporada|fonte|fontes|legenda|legendas|assistir|"
    r"assistindo|reproduzir|adicionar|remover|buscar|carregando|erro|"
    r"agora|depois|antes|entre|sobre|desde|ainda|apenas|somente|"
    # Words WITHOUT an accent that the app uses and that have no stopword at all in the
    # phrase: "A seguir" and "Personalizar" slipped by in the first version
    # of this list, and they are precisely two of the screens in issue #12's photo.
    r"seguir|personalizar|marcar|desmarcar|restaurar|padrao|padrão|opcoes|"
    r"opções|biblioteca|conta|perfil|tela|catalogo|catálogo|fileira|fileiras|"
    r"poster|pôster|destaque|amigos|historico|histórico|informacao|"
    r"informação|aguarde|selecionar|navegar|fechar|"
    # Words from the THREE phrases that leaked in v1.0.35 ("Conhecido por %s",
    # "%d curtidas", "0 a %d por dia"): none of them had a stopword from the list
    # above, so gate 2 didn't see them and they went to the TV in Portuguese.
    r"por|dia|dias|curtidas|conhecido|título|titulo|títulos|titulos|"
    r"coleção|colecao|gênero|genero|nudez|leve|moderado|severo)\b",
    re.IGNORECASE)

# Words of PT that are English words too. They prove nothing by themselves.
ENGLISH_TOO = {"do", "as", "os", "com", "poster", "para", "sobre"}

def looks_portuguese(s):
    s = re.sub(r"%[-+0-9.]*l*[a-zA-Z]", " ", s)     # the "dE" of S%dE%d is no word
    return any(m.group(0).lower() not in ENGLISH_TOO for m in PT.finditer(s))

def eh_phrase(s):
    """Tem cara de frase de interface? Descarta formato puro, id, url, chave JSON."""
    if len(s) < 3: return False
    if s.startswith(("http", "/", "tt", "{", "[", "#")): return False
    # PATH AND URL built with %s. startswith alone doesn't catch "%s/catalogo.txt"
    # nor "luna://com.webos.media/%s", and after the format rule started
    # letting phrases with "%" in, the four became fixed noise.
    if "://" in s: return False
    if re.search(r"/[A-Za-z0-9._-]+\.[A-Za-z]{2,4}$", s): return False
    # PURE FORMAT x PHRASE THAT CONTAINS A FORMAT, and the difference cost three
    # Portuguese phrases in v1.0.35. The old rule discarded every ASCII
    # literal with "%" inside — and "Conhecido por  %s", "%d curtidas" and
    # "0 a %d por dia" are exactly that: no accent, only letters and a
    # specifier. Now it strips the specifiers and asks whether a word was LEFT;
    # if none was, then it is a pure format ("%s/%s", "%d de %d").
    if "%" in s:
        resto = re.sub(r"%[-+0-9.*# ]*[a-zA-Z]", " ", s)
        if not re.search(r"[a-zA-ZáàâãéêíóôõúçÁ-Ú]{3}", resto): return False
    if not re.search(r"[a-zA-ZáàâãéêíóôõúçÁ-Ú]{3}", s): return False
    return True

# THIRD FAMILY OF DEFECT, found in the player's subtitle/audio menu
# (issues #41/#42): A FUNCTION THAT RETURNS A LABEL ALREADY IN PORTUGUESE, called without
# i18n() around it. ling_nome() (langs.c) is the measured case — it returns
# "Português", "Inglês" etc from a table of its own, and not from lang_tab.h — but
# the list covers any such function as soon as one appears.
#
# WHY THE SWEEP ABOVE DOESN'T CATCH THIS: that one looks at string literals.
# `ling_nome(f->idioma)` is not a literal, it is a call — the text it
# returns only exists at run time. A direct call to a drawing function
# (`txt_linha_corta(TXT_X, ling_nome(c), ...)`) still translates, because
# text.c applies i18n() ON TOP of whatever the function returns, literal or not.
# The hole is the INVERSE: `ling_nome(...)` thrown inside a snprintf/vsnprintf
# that BUILDS a composite string ("%s  ·  %s") without passing that piece through
# i18n() first — the final string never matches any key in the table, and never
# will, so it stays in Portuguese forever. See video.c/video_tizen.c
# (audio track label) and addons.c (OpenSubtitles subtitle label):
# all three had exactly this hole.
FUNCOES_ROTULO_PT = ("lang_name",)

RE_FUNC_LABEL = re.compile(
    r"(?<![A-Za-z0-9_])(" + "|".join(FUNCOES_ROTULO_PT) + r")\s*\(")
# i18n( immediately before the call: i18n(ling_nome(...)) is correct.
RE_I18N_BEFORE = re.compile(r"i18n\s*\(\s*$")

# CHECKED ONE BY ONE, each with the reason — the same discipline as IGNORAR up
# above. Without this list section (3) can't become a test (achar_rotulo_
# sem_i18n() alone can't tell "safe" from "they forgot").
IGNORAR_FUNC = {
    # The very DEFINITION of ling_nome() in langs.c contains "ling_nome(" in the
    # header (`const char *ling_nome(const char *c) {`) — it is not a
    # CALL, and the regex doesn't tell the difference. It only exists once in this file.
    "langs.c",
}

# A single call that is right WITHOUT i18n() says so itself, in a comment on the
# same line: `// i18n-ok: <reason>`. Never list "file.c:123" here: any edit
# above the call shifts the line and the check fails for nothing.
MARK_OK = "i18n-ok:"

def find_label_no_i18n(txt, line_of, ctx_fn, re_desenho, re_not_e_screen, name_file):
    """Every call to a FUNCOES_ROTULO_PT that is neither i18n(...), nor a
    DIRECT argument of a drawing function, nor log/comparison — the three
    safe forms. The rest is a string that will be BUILT (snprintf) without
    translation, the hole of this section."""
    achados = []
    if name_file in IGNORAR_FUNC:
        return achados
    for m in RE_FUNC_LABEL.finditer(txt):
        j = m.start()
        while j > 0 and txt[j-1] in " \t\n":
            j -= 1
        chunk = txt[max(0, j-6):j]
        if RE_I18N_BEFORE.search(chunk):
            continue
        ctx = ctx_fn(txt, m.start())
        if re_desenho.search(ctx) or re_not_e_screen.search(ctx):
            continue
        ln = line_of(m.start())
        end = txt.find("\n", m.end())
        if MARK_OK in txt[m.end():end if end >= 0 else len(txt)]:
            continue
        achados.append((m.group(1), ln))
    return achados

# Calls whose text does NOT go to the screen: log, comparison, file, network.
# It is the list that separates "[rede] OpenSSL travado para %d regioes" (log, stays in
# Portuguese on purpose) from "Nenhuma fonte" (interface, has to translate).
NOT_E_SCREEN = ("printf", "fprintf", "puts", "fputs", "perror", "milestone",
              "strcmp", "strncmp", "strcasecmp", "strstr", "strchr", "strrchr",
              "getenv", "setenv", "fopen", "unlink", "remove", "rename",
              "mkdir", "system", "dlopen", "dlsym", "js_", "jsw_", "rede_",
              "curl_", "SDL_Log", "addons_fetch", "cat_indice_por",
              "lang_register", "assert", "_Static_assert",
              "EM_ASM", "MAIN_THREAD",
              # AN ICON NAME IS NOT TEXT. gfx_icone receives the basename of the rasterized
              # SVG ("guia-fontes", "menu_home"), and the Portuguese heuristic
              # matched "fontes" — the tool asked for a translation of
              # a file name. Accusing what is not a defect teaches people to ignore
              # the test, which is how this class of defect survives.
              "gfx_icon", "gfx_icons_dir", "extras_path_brand_name",
              "tex_get", "tex_file",
              # FAKE DATA for the notices center (NUVIO_AVISOS_DEMO): it imitates
              # what the network would bring, it is not a screen label.
              "demoNotice")

RE_DESENHO = re.compile(
    r"(?<![A-Za-z0-9_])(" + "|".join(DESENHO) + r")\s*\(")

# i18n( right before the literal. The author ALREADY said that it is screen — there is nothing
# to run a heuristic on after that.
RE_I18N = re.compile(r"(?<![A-Za-z0-9_])i18n\s*\(\s*$")

RE_NOT_E_SCREEN = re.compile(
    r"(?<![A-Za-z0-9_])(" + "|".join(re.escape(f) for f in NOT_E_SCREEN) + r")")

# AN HTTP HEADER IS NOT SCREEN, and its shape is unmistakable: "Name: value",
# with the name in ASCII and a hyphen. It was needed because the Portuguese heuristic matches
# pieces of User-Agent — stalker.c's MAG250 sends "... ver: 2 rev: 250",
# and `ver` is in the list of interface words. A header marked as
# screen text would make the suite accuse a translation that doesn't exist, and a test
# that accuses what is not a defect teaches people to ignore the test.
RE_HEADER_HTTP = re.compile(r"^[A-Za-z][A-Za-z0-9-]{1,40}: ")

def context(txt, i):
    """The code stretch before the literal, up to the start of the statement."""
    j = i
    while j > 0 and txt[j-1] not in ";{}":
        j -= 1
    return txt[j:i]

# NOT INTERFACE, checked one by one. Each entry here is a decision, not an
# "I don't know what this is": without this list the tool can't become a test, and without
# becoming a test it doesn't prevent the next regression.
IGNORAR = {
    "POR PRT PORTUGAL",             # how channel lists write a country (live_names.c), never drawn
    # Portuguese weekday names of the screensaver date (screensaver.c): that table
    # is only used with the interface in Portuguese; English has its own.
    "sábado", "terça-feira",
    # Proper names, the same in both languages, now that ESC()/SEC() count as drawing.
    "Dolby Atmos", "Dolby Vision", "MDBList", "Plugins", "Simkl", "TMDB",
    "0123456789abcdef",             # hex keypad alphabet for the Seekr key (keyboard.c)
    "plugins-opcoes-%.72s-p%d.txt",  # file name (plugins.c)
    "abrir fonte",                  # operation name passed to the error log (video_mac.c)
    # Debug overlay diagnostics (ass_render.c), developer text, not UI copy.
    "presentation-time libass; eventos=%d fontes=%d time=%lldms render=%.2fms max=%.2fms",
    "-perfil",                      # file name suffix (settings.c)
    "library.h", "catalog.h", "rows.h", "profile.h", "subtitle.h", "history.h",
    "perfil.txt",                   # #include and file name
    "com.webos.media.client.nuvio", # id do cliente LS2
    "com.webos.avconnector.%s-%d-%u",   # the same for questions to the TV's services (tv_bus.c)
    # LS2 service names (video.c): luna bus addresses, not UI copy.
    "com.webos.applicationManager", "com.webos.audio", "com.webos.memorymanager",
    # Accent-folding table for Settings search (settings.c dobrar), not drawn.
    "àáâãäçèéêëìíîïñòóôõöùúûüýÀÁÂÃÄÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝ",
    "abrir", "buscar", "erro",      # nomes de operacao do bridge JS (video_tizen.c)
    "fontes", "legenda", "mais", "nao", "poster",  # internal keys, not a label
    "fileiras", "ordem-da-conta",  # partes do contexto no log de home_state.c
    # Stop points of the condemned lap (discovery.c, CONDENADA): log only.
    "antes de pedir os catalogos", "depois da atividade dos amigos",
    "depois do continuar assistindo", "depois dos catalogos",
    "depois dos manifestos", "esperando os catalogos", "lendo os manifestos",
    "crédit", "crédito",            # palavra procurada no capitulo do MKV
    "episodio", "episódio",         # palavra procurada no nome do video TMDB (extras.c)
    # Proper name and acronym: the same in both languages.
    "IMDb", "Trakt", "YouTube", "PIN", "AI-powered",
    # Accent -> base letter table for title normalization (trailer_apple.c):
    # data, not a label.
    "ÀÁÂÃÄÅàáâãäåÈÉÊËèéêëÌÍÎÏìíîïÒÓÔÕÖØòóôõöøÙÚÛÜùúûüÝýÿÑñÇç",
    # ISO 639-2 for Portuguese (langs.c). It became a candidate when "por" went into
    # the list of Portuguese words; it is a language code, not a label.
    "por",
    # THE SAME CODE IN UPPERCASE (source_pref.c). It is the value of the TERMOS table,
    # which translates "portugues"/"brazilian"/"nacional" into a language code to
    # COMPARE two sources against each other. It never reaches the screen: the whole signature
    # ("BR+DUB+POR") only appears in a diagnostic printf.
    "POR",
    # Not screen: the preferences file header and two log lines
    # that the Portuguese heuristic has no way to tell apart from phrases.
    "# Fileiras da Home, escolha DESTE aparelho. Nunca e enviada para\n"
    "# a conta nem para o Trakt.\n",
    "%d addons · %d progressos · %d vistos · %d na lista · %d coleções%s",
    "hdr do pipeline: %s (fonte DV=%d)",
    # Three milestones from video.c/video_tizen.c. The buffer is built in one statement
    # and handed to marco() in the NEXT, so marco — which is already in
    # NAO_E_TELA — is outside the context the sweep reads. They are log.
    "pipeline erro: %.60s",
    # Header marker of mkvass's font sidecar (file on disk) and
    # assrender's status line, which only goes to the log. "fontes" matched
    # the list of Portuguese words; neither reaches the screen.
    "NVASS-FONTES-1\n",
    "%s; eventos=%d fontes=%d fontselect=%d cobertura=%lld-%lldms render=%lluus quadro=%zuB",
    "mkv: %d faixas lidas, %d legendas com idioma",
    "seek para %ds",
    # The four reasons of the [col] diagnostic (discovery.c). They are DATA IN A
    # VECTOR, not a printf argument: the sweep looks at what comes before the
    # literal and there is only an initializer brace there, so NAO_E_TELA has no
    # way to recognize them. They stay in Portuguese on purpose — whoever reads is whoever
    # opens an issue, and the whole line around them is already Portuguese.
    "nenhuma colecao usa este addon",
    "colecao tem o addon, mas com outro tipo",
    "colecao tem addon e tipo, mas outro id de catalogo",
    "CASOU — nao engoliu porque o grupo esta oculto",
    # The reasons from motivoTV() (tracks.c, #92): why the ASS track stayed with
    # the TV instead of the app's overlay. They are a function's `return "..."` and only go
    # to the printf "[legenda] faixa N -> TV: motivo" — the same case as the
    # [col] reasons above: log in Portuguese on purpose, for whoever sends
    # the record in the issue.
    # #92, v1.4.7: if the VIDEO was already open when an mkvass Range
    # failed (momentoVideo, mkvass.c), and the reason for the loose video on the
    # prefetch line (player.c). Both only go to a diagnostic printf, through a
    # `return`/ternary that the sweep doesn't link to the printf.
    # The reasons from gifcol_motivo_texto() (gif_collection.c, #141): why the
    # focused collection poster doesn't animate. `return "..."` that only goes to the
    # printf "[gif] cartaz ... nao anima: motivo" — log for the issue.
    "sem focusGifUrl e a capa nao e GIF",
    "sem focusGifUrl e a capa ainda nao chegou",
    "arquivo do GIF ainda nao chegou",
    "veio GIF mas o arquivo saiu do disco",
    "o arquivo nao e GIF",
    "GIF de 1 quadro",
    "recusado pelo orcamento de animacao (ver a linha [gif] acima)",
    "este aparelho nao anima GIF (webOS ou TV de 1 GB)",
    "antes do video",
    "com video aberto",
    "teto vencido, o resto segue em segundo plano",
    "faixa inexistente",
    "sem URL da fonte",
    "mkvass ja desistiu desta faixa nesta sessao",
    "fonte nao e MKV (nao ha sonda)",
    "sonda do cabecalho ainda nao voltou",
    "sonda voltou sem par para esta faixa (ver [mkv] legendas da TV x arquivo)",
    "codec nao e ASS/SSA: a TV desenha bem",
    "sem ordinal no arquivo",
    # Those of motivoNoGo() (tracks.c): the same case, for the line "[legenda]
    # mkvass no-go N (motivo)". What goes to the SCREEN are the warnings with i18n().
    "nao e MKV",
    "servidor sem Range",
    "faixa nao e ASS",
    "sem indice da faixa",
    "sem CueRelativePosition",
}

def no_body_em_js(txt):
    """Blanks the body of EM_JS/EM_ASM, replacing it with spaces and keeping the \n.

    The body of an EM_JS is JAVASCRIPT written inside a .c file, and this
    sweep reads C. JS single quotes ("don't", 'texto') are not character
    literals, and the string literals there are bridge code —
    never screen text, because the C side is what draws.

    Without this, every new comment or string inside video_tizen.c's EM_JS
    became a "literal drawn without a key in the table". It happened on 17/09 with
    nine findings at once, all false, and the real signal gets lost in the middle
    of noise like that.

    Replaces with spaces instead of removing so that the offsets — and therefore
    the line numbers of the rest of the file — stay valid.
    """
    out_ = list(txt)
    for m in re.finditer(r"(?<![A-Za-z0-9_])EM_(?:JS|ASM|ASM_INT|ASM_DOUBLE)\s*\(", txt):
        i = m.end() - 1          # no "(" de abertura
        level, j = 0, i
        while j < len(txt):
            if txt[j] == "(": level += 1
            elif txt[j] == ")":
                level -= 1
                if level == 0: break
            j += 1
        for k in range(m.start(), min(j + 1, len(txt))):
            if out_[k] != "\n":
                out_[k] = " "
    return "".join(out_)


def sweep():
    keys = keys_da_table()
    missing_table, missing_i18n = {}, {}
    missing_func = {}
    for file in sorted((ROOT / "src").glob("*.c")):
        if file.name == "lang.c":
            continue
        txt = file.read_text(encoding="utf-8")
        txt = no_body_em_js(txt)
        # line number by offset
        breaks = [0]
        for k, c in enumerate(txt):
            if c == "\n":
                breaks.append(k)
        def line_of(off):
            lo, hi = 0, len(breaks) - 1
            while lo < hi:
                mid = (lo + hi + 1) // 2
                if breaks[mid] <= off: lo = mid
                else: hi = mid - 1
            return lo + 1

        for name_, ln in find_label_no_i18n(txt, line_of, context, RE_DESENHO,
                                              RE_NOT_E_SCREEN, file.name):
            missing_func.setdefault(name_, []).append(f"{file.name}:{ln}")

        # Outside comments and outside #include: walks and catches each block of adjacent
        # literals only once.
        i, n = 0, len(txt)
        while i < n:
            c = txt[i]
            if c == "/" and i + 1 < n and txt[i+1] == "/":
                i = txt.find("\n", i);  i = n if i < 0 else i;  continue
            if c == "/" and i + 1 < n and txt[i+1] == "*":
                i = txt.find("*/", i);  i = n if i < 0 else i + 2;  continue
            if c == "'":
                i += 3 if txt[i+1:i+2] != "\\" else 4;  continue
            if c != '"':
                i += 1;  continue
            ini = i
            raw, i = literals_colados(txt, i)
            s = decode_(raw)
            if not eh_phrase(s):
                continue
            if re.fullmatch(r"aj_[a-z0-9-]+", s):
                continue                      # settings icon name (SEC/botao)
            if ("gl_FragColor" in s or "uniform " in s or "varying " in s
                    or "void main()" in s):
                continue                      # codigo de shader (gfx.c)
            ctx = context(txt, ini)
            # TWO LAYERS, and the difference between them has already cost a regression
            # in this tool.
            #
            # A literal handed DIRECTLY to a drawing function is interface by
            # definition: there is nothing to run a heuristic on, it is either in the table or in
            # IGNORAR. It was by requiring "Portuguese look" here too that
            # "↑ Voltar aos filtros · Voltar: menu" (library.c) — which the
            # first version caught — went back to slipping by.
            #
            # Outside drawing (snprintf into a buffer that will be drawn) you
            # can't tell from context whether it is screen or log, and there the
            # Portuguese heuristic is worth it.
            #
            # THIRD GATE, and it exists for a measured case: a literal
            # inside i18n() that does NOT go straight to a drawing function
            # (typically `snprintf(buf, tam, "%s", i18n("..."))`) was only checked
            # if the Portuguese heuristic liked it. It didn't like
            # "Setas: mover  ·  OK: entrar" — with no obvious PT marker
            # — and the key left the screen in Portuguese in the whole English UI.
            # Writing i18n( IS the declaration that it is interface; after
            # it, guessing the language only serves to be wrong.
            direct = (RE_DESENHO.search(ctx) is not None
                      or RE_I18N.search(ctx) is not None)
            if not direct and not PT.search(s):
                continue
            if not looks_portuguese(s):
                continue                      # English needs no entry
            # BY WHOLE NAME, not by substring: "printf" matches inside
            # "snprintf", and that is how "A seguir" (posplay.c) — one of the
            # screens in #12's photo — slipped by in this very tool.
            # Every text built with snprintf was being silently discarded.
            if RE_NOT_E_SCREEN.search(ctx):
                continue
            if RE_HEADER_HTTP.match(s):
                continue
            where = f"{file.name}:{line_of(ini)}"
            # ASSEMBLY: the format has to be wrapped at the source, because the
            # final string never matches a key. Without "%", the literal reaches
            # the screen whole and the key is enough.
            if "%" in s and "i18n" not in ctx.split("(")[0][-40:] and "i18n" not in ctx:
                if s not in IGNORAR:
                    missing_i18n.setdefault(s, []).append(where)
            elif s not in keys and s not in IGNORAR:
                missing_table.setdefault(s, []).append(where)
    return missing_table, missing_i18n, missing_func

if __name__ == "__main__":
    tab, fmt, func = sweep()
    if "--tabela" in sys.argv:
        for s in sorted(tab): print('  { "%s", "" },' % s.replace('"', '\\"'))
        sys.exit(0)
    print("=== (1) Portuguese literal drawn without its English: %d ===" % len(tab))
    for s in sorted(tab):
        print("  %-72s %s" % (repr(s)[:72], ", ".join(tab[s][:3])))
    print()
    print("=== (2) snprintf em portugues SEM i18n no formato: %d ===" % len(fmt))
    for s in sorted(fmt):
        print("  %-72s %s" % (repr(s)[:72], ", ".join(fmt[s][:3])))
    print()
    print("=== (3) function returning a Portuguese label, called without i18n(): %d ===" % len(func))
    for s in sorted(func):
        print("  %-72s %s" % (s, ", ".join(func[s][:6])))
    sys.exit(1 if (tab or fmt or func) else 0)
