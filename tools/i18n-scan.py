#!/usr/bin/env python3
"""Acha texto de interface que NAO passa pela tabela de traducao.

POR QUE EXISTE. Tres rodadas do issue #12 foram resolvidas a mao, e a cada
release o relator mandava foto de mais uma tela em portugues. Varredura a mao
nao termina: erra o literal partido em dois, erra o acento escrito como \\uXXXX,
e nao sabe dizer se a chave existe na tabela.

DUAS FAMILIAS DE DEFEITO, e elas se consertam de formas diferentes:

  1. LITERAL DESENHADO SEM CHAVE. text.c chama i18n() em tudo que desenha, entao
     um literal solto TRADUZ — se a chave estiver na tabela. Sem a chave ele
     aparece em portugues. Conserto: acrescentar a linha em lang_tab.h.

  2. FRASE MONTADA COM snprintf. A string final ("Retomar T1E1") nunca casa com
     chave nenhuma. Conserto: envolver o FORMATO — snprintf(b, n, i18n("..."), x)
     — que e como as telas ja consertadas fazem.

Uso:
    python3 tools/i18n-scan.py          # lista o que falta
    python3 tools/i18n-scan.py --tabela # so as linhas prontas para colar
"""
import re, sys, pathlib, unicodedata

RAIZ = pathlib.Path(__file__).resolve().parent.parent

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

def literais_colados(texto, i):
    """Le a sequencia de literais adjacentes que comeca em `texto[i]` == '"'."""
    partes, n = [], len(texto)
    while i < n:
        while i < n and texto[i] in " \t\n\r\\":
            i += 1
        if i >= n or texto[i] != '"':
            break
        i += 1
        atual = []
        while i < n and texto[i] != '"':
            if texto[i] == "\\":
                atual.append(texto[i]); i += 1
                if i < n: atual.append(texto[i]); i += 1
            else:
                atual.append(texto[i]); i += 1
        i += 1
        partes.append("".join(atual))
    return "".join(partes), i

def decodificar(s):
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

def chaves_da_tabela():
    txt = (RAIZ / "src/lang_tab.h").read_text(encoding="utf-8")
    # Both tables: English literals are keys of lang_tab_pt.h, Portuguese
    # literals left in the code are keys of the older lang_tab.h.
    txt += "\n" + (RAIZ / "src/lang_tab_pt.h").read_text(encoding="utf-8")
    chaves = set()
    for linha in txt.splitlines():
        m = re.match(r'\s*\{\s*"((?:[^"\\]|\\.)*)"\s*,', linha)
        if m: chaves.add(decodificar(m.group(1)))
    return chaves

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

def eh_frase(s):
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

RE_FUNC_ROTULO = re.compile(
    r"(?<![A-Za-z0-9_])(" + "|".join(FUNCOES_ROTULO_PT) + r")\s*\(")
# i18n( immediately before the call: i18n(ling_nome(...)) is correct.
RE_I18N_ANTES = re.compile(r"i18n\s*\(\s*$")

# CHECKED ONE BY ONE, each with the reason — the same discipline as IGNORAR up
# above. Without this list section (3) can't become a test (achar_rotulo_
# sem_i18n() alone can't tell "safe" from "they forgot").
IGNORAR_FUNCAO = {
    # The very DEFINITION of ling_nome() in langs.c contains "ling_nome(" in the
    # header (`const char *ling_nome(const char *c) {`) — it is not a
    # CALL, and the regex doesn't tell the difference. It only exists once in this file.
    "langs.c",
    # settings.c:167 keeps ling_nome() RAW on purpose: rotulosDeIdioma() runs
    # once per screen opening, not per frame. What really translates is
    # desenhaLinha->txt_linha_corta, every frame, with the CURRENT language —
    # exactly like this screen's other labels (V_QUALIDADE etc.), which
    # also stay in Portuguese in the vector and only become English at draw time. i18n()
    # here would pin the list to the language from when the screen opened.
    "settings.c:167",
    # addons.c:680 runs on the subtitle fetch thread, where i18n() is not safe.
    # The stored Portuguese language name is translated when drawn, in
    # tracks.c rotuloLegenda().
    "addons.c:680",
}

def achar_rotulo_sem_i18n(txt, linha_de, ctx_fn, re_desenho, re_nao_e_tela, nome_arq):
    """Toda chamada a uma FUNCOES_ROTULO_PT que nem e i18n(...), nem e
    argumento DIRETO de uma funcao de desenho, nem log/comparacao — as tres
    formas seguras. O resto e uma string que vai ser MONTADA (snprintf) sem
    traducao, o buraco desta secao."""
    achados = []
    if nome_arq in IGNORAR_FUNCAO:
        return achados
    for m in RE_FUNC_ROTULO.finditer(txt):
        j = m.start()
        while j > 0 and txt[j-1] in " \t\n":
            j -= 1
        pedaco = txt[max(0, j-6):j]
        if RE_I18N_ANTES.search(pedaco):
            continue
        ctx = ctx_fn(txt, m.start())
        if re_desenho.search(ctx) or re_nao_e_tela.search(ctx):
            continue
        ln = linha_de(m.start())
        if f"{nome_arq}:{ln}" in IGNORAR_FUNCAO:
            continue
        achados.append((m.group(1), ln))
    return achados

# Calls whose text does NOT go to the screen: log, comparison, file, network.
# It is the list that separates "[rede] OpenSSL travado para %d regioes" (log, stays in
# Portuguese on purpose) from "Nenhuma fonte" (interface, has to translate).
NAO_E_TELA = ("printf", "fprintf", "puts", "fputs", "perror", "milestone",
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

RE_NAO_E_TELA = re.compile(
    r"(?<![A-Za-z0-9_])(" + "|".join(re.escape(f) for f in NAO_E_TELA) + r")")

# AN HTTP HEADER IS NOT SCREEN, and its shape is unmistakable: "Name: value",
# with the name in ASCII and a hyphen. It was needed because the Portuguese heuristic matches
# pieces of User-Agent — stalker.c's MAG250 sends "... ver: 2 rev: 250",
# and `ver` is in the list of interface words. A header marked as
# screen text would make the suite accuse a translation that doesn't exist, and a test
# that accuses what is not a defect teaches people to ignore the test.
RE_CABECALHO_HTTP = re.compile(r"^[A-Za-z][A-Za-z0-9-]{1,40}: ")

def contexto(txt, i):
    """O trecho de codigo que antecede o literal, ate o comeco da instrucao."""
    j = i
    while j > 0 and txt[j-1] not in ";{}":
        j -= 1
    return txt[j:i]

# NOT INTERFACE, checked one by one. Each entry here is a decision, not an
# "I don't know what this is": without this list the tool can't become a test, and without
# becoming a test it doesn't prevent the next regression.
IGNORAR = {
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
    "-perfil",                      # sufixo de nome de arquivo (settings.c)
    "library.h", "catalog.h", "rows.h", "profile.h", "subtitle.h", "history.h",
    "perfil.txt",                   # #include e nome de arquivo
    "com.webos.media.client.nuvio", # id do cliente LS2
    # LS2 service names (video.c): luna bus addresses, not UI copy.
    "com.webos.applicationManager", "com.webos.audio", "com.webos.memorymanager",
    # Accent-folding table for Settings search (settings.c dobrar), not drawn.
    "àáâãäçèéêëìíîïñòóôõöùúûüýÀÁÂÃÄÇÈÉÊËÌÍÎÏÑÒÓÔÕÖÙÚÛÜÝ",
    "abrir", "buscar", "erro",      # nomes de operacao do bridge JS (video_tizen.c)
    "fontes", "legenda", "mais", "nao", "poster",  # chaves internas, nao rotulo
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

def sem_corpo_em_js(txt):
    """Apaga o corpo dos EM_JS/EM_ASM, trocando por espaco e mantendo o \n.

    O corpo de um EM_JS e JAVASCRIPT escrito dentro de um arquivo .c, e esta
    varredura le C. As aspas simples do JS ("don't", 'texto') nao sao literais
    de caractere, e os literais de string que estao la sao codigo de ponte —
    nunca texto de tela, porque quem desenha e o lado C.

    Sem isto, cada comentario ou string nova dentro do EM_JS de video_tizen.c
    virava um "literal desenhado sem chave na tabela". Aconteceu em 17/09 com
    nove achados de uma vez, todos falsos, e o sinal verdadeiro se perde no meio
    de ruido assim.

    Troca por espacos em vez de remover para que os deslocamentos — e portanto
    os numeros de linha de todo o resto do arquivo — continuem valendo.
    """
    saida = list(txt)
    for m in re.finditer(r"(?<![A-Za-z0-9_])EM_(?:JS|ASM|ASM_INT|ASM_DOUBLE)\s*\(", txt):
        i = m.end() - 1          # no "(" de abertura
        nivel, j = 0, i
        while j < len(txt):
            if txt[j] == "(": nivel += 1
            elif txt[j] == ")":
                nivel -= 1
                if nivel == 0: break
            j += 1
        for k in range(m.start(), min(j + 1, len(txt))):
            if saida[k] != "\n":
                saida[k] = " "
    return "".join(saida)


def varrer():
    chaves = chaves_da_tabela()
    faltando_tabela, faltando_i18n = {}, {}
    faltando_funcao = {}
    for arq in sorted((RAIZ / "src").glob("*.c")):
        if arq.name == "lang.c":
            continue
        txt = arq.read_text(encoding="utf-8")
        txt = sem_corpo_em_js(txt)
        # numero da linha por deslocamento
        quebras = [0]
        for k, c in enumerate(txt):
            if c == "\n":
                quebras.append(k)
        def linha_de(off):
            lo, hi = 0, len(quebras) - 1
            while lo < hi:
                mid = (lo + hi + 1) // 2
                if quebras[mid] <= off: lo = mid
                else: hi = mid - 1
            return lo + 1

        for nome, ln in achar_rotulo_sem_i18n(txt, linha_de, contexto, RE_DESENHO,
                                              RE_NAO_E_TELA, arq.name):
            faltando_funcao.setdefault(nome, []).append(f"{arq.name}:{ln}")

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
            bruto, i = literais_colados(txt, i)
            s = decodificar(bruto)
            if not eh_frase(s):
                continue
            if re.fullmatch(r"aj_[a-z0-9-]+", s):
                continue                      # settings icon name (SEC/botao)
            if ("gl_FragColor" in s or "uniform " in s or "varying " in s
                    or "void main()" in s):
                continue                      # codigo de shader (gfx.c)
            ctx = contexto(txt, ini)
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
            direto = (RE_DESENHO.search(ctx) is not None
                      or RE_I18N.search(ctx) is not None)
            if not direto and not PT.search(s):
                continue
            # BY WHOLE NAME, not by substring: "printf" matches inside
            # "snprintf", and that is how "A seguir" (posplay.c) — one of the
            # screens in #12's photo — slipped by in this very tool.
            # Every text built with snprintf was being silently discarded.
            if RE_NAO_E_TELA.search(ctx):
                continue
            if RE_CABECALHO_HTTP.match(s):
                continue
            onde = f"{arq.name}:{linha_de(ini)}"
            # ASSEMBLY: the format has to be wrapped at the source, because the
            # final string never matches a key. Without "%", the literal reaches
            # the screen whole and the key is enough.
            if "%" in s and "i18n" not in ctx.split("(")[0][-40:] and "i18n" not in ctx:
                if s not in IGNORAR:
                    faltando_i18n.setdefault(s, []).append(onde)
            elif s not in chaves and s not in IGNORAR:
                faltando_tabela.setdefault(s, []).append(onde)
    return faltando_tabela, faltando_i18n, faltando_funcao

if __name__ == "__main__":
    tab, fmt, func = varrer()
    if "--tabela" in sys.argv:
        for s in sorted(tab): print('  { "%s", "" },' % s.replace('"', '\\"'))
        sys.exit(0)
    print("=== (1) literal desenhado SEM chave na tabela: %d ===" % len(tab))
    for s in sorted(tab):
        print("  %-72s %s" % (repr(s)[:72], ", ".join(tab[s][:3])))
    print()
    print("=== (2) snprintf em portugues SEM i18n no formato: %d ===" % len(fmt))
    for s in sorted(fmt):
        print("  %-72s %s" % (repr(s)[:72], ", ".join(fmt[s][:3])))
    print()
    print("=== (3) funcao que devolve rotulo em portugues, chamada sem i18n(): %d ===" % len(func))
    for s in sorted(func):
        print("  %-72s %s" % (s, ", ".join(func[s][:6])))
    sys.exit(1 if (tab or fmt or func) else 0)
