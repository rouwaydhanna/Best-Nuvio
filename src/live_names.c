#include "live_names.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

// ------------------------------------------------------------- countries

// Code, name, the file in the public guide, and other words lists use for it.
static const struct { const char *code, *name, *guide, *words; } COUNTRY[] = {
  { "SE", "Sweden", "SE1", "SWE SWEDEN SVERIGE SWEDISH SCHWEDEN" },
  { "NO", "Norway", "NO1", "NOR NORWAY NORGE NORWEGIAN" },
  { "DK", "Denmark", "DK1", "DEN DNK DENMARK DANMARK DANISH" },
  { "FI", "Finland", "FI1", "FIN FINLAND SUOMI FINNISH" },
  { "IS", "Iceland", "", "ICELAND ISLAND" },
  { "UK", "United Kingdom", "UK1", "GB GBR ENGLAND BRITAIN BRITISH UNITEDKINGDOM" },
  { "IE", "Ireland", "IE1", "IRL IRELAND IRISH" },
  { "US", "United States", "US2", "USA UNITEDSTATES AMERICA AMERICAN" },
  { "CA", "Canada", "CA2", "CAN CANADA CANADIAN" },
  { "DE", "Germany", "DE1", "GER DEU GERMANY DEUTSCHLAND GERMAN" },
  { "AT", "Austria", "AT1", "AUT AUSTRIA OSTERREICH" },
  { "CH", "Switzerland", "CH1", "CHE SUI SWITZERLAND SCHWEIZ SUISSE" },
  { "NL", "Netherlands", "NL1", "NLD NETHERLANDS NEDERLAND HOLLAND DUTCH" },
  { "BE", "Belgium", "BE2", "BEL BELGIUM BELGIE BELGIQUE" },
  { "LU", "Luxembourg", "LU1", "LUX LUXEMBOURG" },
  { "FR", "France", "FR1", "FRA FRANCE FRENCH" },
  { "ES", "Spain", "ES1", "ESP SPAIN ESPANA SPANISH" },
  { "PT", "Portugal", "PT1", "POR PRT PORTUGAL" },
  { "IT", "Italy", "IT1", "ITA ITALY ITALIA ITALIAN" },
  { "GR", "Greece", "GR1", "GRE GRC GREECE HELLAS GREEK" },
  { "CY", "Cyprus", "CY1", "CYP CYPRUS" },
  { "MT", "Malta", "MT1", "MLT MALTA" },
  { "PL", "Poland", "PL1", "POL POLAND POLSKA POLISH" },
  { "CZ", "Czechia", "CZ1", "CZE CZECH CZECHIA CESKO" },
  { "SK", "Slovakia", "SK1", "SVK SLOVAKIA SLOVENSKO" },
  { "HU", "Hungary", "HU1", "HUN HUNGARY MAGYAR" },
  { "RO", "Romania", "RO1", "ROU ROMANIA ROMANIAN" },
  { "BG", "Bulgaria", "BG1", "BUL BGR BULGARIA" },
  { "RS", "Serbia", "RS1", "SRB SERBIA SRBIJA" },
  { "HR", "Croatia", "HR1", "CRO HRV CROATIA HRVATSKA" },
  { "BA", "Bosnia and Herzegovina", "BA1", "BIH BOSNIA BOSNA" },
  { "SI", "Slovenia", "", "SVN SLOVENIA" },
  { "MK", "North Macedonia", "", "MKD MACEDONIA" },
  { "AL", "Albania", "AL1", "ALB ALBANIA SHQIP" },
  { "XK", "Kosovo", "", "KOSOVO" },
  { "ME", "Montenegro", "", "MNE MONTENEGRO" },
  { "TR", "Turkey", "TR1", "TUR TURKEY TURKIYE TURKISH" },
  { "UA", "Ukraine", "UA1", "UKR UKRAINE" },
  { "RU", "Russia", "", "RUS RUSSIA RUSSIAN" },
  { "BY", "Belarus", "", "BLR BELARUS" },
  { "MD", "Moldova", "", "MDA MOLDOVA" },
  { "EE", "Estonia", "", "EST ESTONIA EESTI" },
  { "LV", "Latvia", "LV1", "LVA LATVIA" },
  { "LT", "Lithuania", "LT1", "LTU LITHUANIA" },
  { "GE", "Georgia", "", "GEORGIA" },
  { "AM", "Armenia", "", "ARM ARMENIA" },
  { "AZ", "Azerbaijan", "", "AZE AZERBAIJAN" },
  { "KZ", "Kazakhstan", "KZ1", "KAZ KAZAKHSTAN" },
  { "IL", "Israel", "IL1", "ISR ISRAEL" },
  { "AE", "United Arab Emirates", "AE1", "UAE EMIRATES" },
  { "SA", "Saudi Arabia", "SA2", "KSA SAUDI SAUDIARABIA" },
  { "EG", "Egypt", "", "EGY EGYPT" },
  { "IQ", "Iraq", "", "IRQ IRAQ" },
  { "IR", "Iran", "", "IRN IRAN PERSIAN" },
  { "SY", "Syria", "", "SYR SYRIA" },
  { "LB", "Lebanon", "", "LBN LEBANON" },
  { "MA", "Morocco", "", "MAR MOROCCO MAROC" },
  { "DZ", "Algeria", "", "DZA ALGERIA ALGERIE" },
  { "TN", "Tunisia", "", "TUN TUNISIA" },
  { "AF", "Afghanistan", "", "AFG AFGHANISTAN" },
  { "PK", "Pakistan", "", "PAK PAKISTAN" },
  { "IN", "India", "IN1", "IND INDIA INDIAN HINDI" },
  { "BD", "Bangladesh", "", "BGD BANGLADESH" },
  { "CN", "China", "", "CHN CHINA CHINESE" },
  { "HK", "Hong Kong", "HK1", "HKG HONGKONG" },
  { "TW", "Taiwan", "", "TWN TAIWAN" },
  { "JP", "Japan", "JP1", "JPN JAPAN" },
  { "KR", "South Korea", "KR1", "KOR KOREA SOUTHKOREA" },
  { "TH", "Thailand", "TH1", "THA THAILAND THAI" },
  { "VN", "Vietnam", "VN1", "VNM VIETNAM" },
  { "ID", "Indonesia", "ID1", "IDN INDONESIA" },
  { "MY", "Malaysia", "MY1", "MYS MALAYSIA" },
  { "SG", "Singapore", "SG1", "SGP SINGAPORE" },
  { "PH", "Philippines", "PH2", "PHL PHILIPPINES" },
  { "AU", "Australia", "AU1", "AUS AUSTRALIA" },
  { "NZ", "New Zealand", "NZ1", "NZL NEWZEALAND" },
  { "ZA", "South Africa", "ZA1", "ZAF SOUTHAFRICA" },
  { "NG", "Nigeria", "NG1", "NGA NIGERIA" },
  { "KE", "Kenya", "KE1", "KEN KENYA" },
  { "SO", "Somalia", "", "SOM SOMALIA SOMALI" },
  { "BR", "Brazil", "BR1", "BRA BRAZIL BRASIL" },
  { "MX", "Mexico", "MX1", "MEX MEXICO" },
  { "AR", "Argentina", "AR1", "ARG ARGENTINA" },
  { "CL", "Chile", "CL1", "CHL CHILE" },
  { "CO", "Colombia", "CO1", "COL COLOMBIA" },
  { "PE", "Peru", "PE1", "PER PERU" },
  { "VE", "Venezuela", "", "VEN VENEZUELA" },
  { "EC", "Ecuador", "EC1", "ECU ECUADOR" },
  { "UY", "Uruguay", "UY1", "URY URUGUAY" },
  { "DO", "Dominican Republic", "DO1", "DOM DOMINICAN" },
  { "CU", "Cuba", "", "CUB CUBA" },
  { "JM", "Jamaica", "JM1", "JAM JAMAICA" },
};
#define N_COUNTRY ((int)(sizeof COUNTRY / sizeof COUNTRY[0]))

int live_country_n(void) { return N_COUNTRY; }
const char *live_country_name(int i)  { return i >= 0 && i < N_COUNTRY ? COUNTRY[i].name : ""; }
const char *live_country_code(int i)  { return i >= 0 && i < N_COUNTRY ? COUNTRY[i].code : ""; }
const char *live_country_guide(int i) { return i >= 0 && i < N_COUNTRY ? COUNTRY[i].guide : ""; }

static int codeN(const char *s, int n) {
  if (n != 2) return -1;
  if (!strncasecmp(s, "GB", 2)) s = "UK";
  for (int i = 0; i < N_COUNTRY; i++) if (!strncasecmp(COUNTRY[i].code, s, 2)) return i;
  return -1;
}
int live_country_of_code(const char *code) { return code ? codeN(code, (int)strlen(code)) : -1; }

static int listed(const char *words, const char *w, int n) {
  for (const char *p = words; *p; ) {
    const char *e = strchr(p, ' ');
    int l = e ? (int)(e - p) : (int)strlen(p);
    if (l == n && !strncasecmp(p, w, (size_t)n)) return 1;
    p += l; while (*p == ' ') p++;
  }
  return 0;
}
// A whole word, or two joined ("UNITED KINGDOM"). `codes` = two letters count too.
static int countryWord(const char *w, int n, int codes) {
  if (n < 2 || n > 20) return -1;
  if (n == 2) return codes ? codeN(w, n) : -1;
  for (int i = 0; i < N_COUNTRY; i++) if (listed(COUNTRY[i].words, w, n)) return i;
  return -1;
}

int live_country_of_link(const char *url) {
  const char *p = url ? strstr(url, "/countries/") : NULL;
  if (!p) return -1;
  p += 11;
  return p[0] && p[1] && p[2] == '.' ? codeN(p, 2) : -1;
}

static int isWord(unsigned char c) { return isalnum(c) || c >= 0x80; }

// Two letters are only a country when they stand in front of a mark: "SE: ", "SE | ", "|SE|",
// "[SE]", "SE - ". "IT Crowd" and "NO Limits" are not Italy and Norway.
static int codeInFront(const char *s, int *len) {
  const char *p = s;
  int n = 0, c;
  while (*p == ' ') p++;
  int open = *p == '|' || *p == '[' || *p == '(';
  if (open) p++;
  while (*p == ' ') p++;
  while (isalpha((unsigned char)p[n])) n++;
  if (n < 2 || n > 3) return -1;
  { const char *q = p + n;
    while (*q == ' ') q++;
    if (!(*q == ':' || *q == '|' || *q == ']' || (*q == ')' && open) || (*q == '-' && q > p + n && q[1] == ' ') ||
          !strncmp(q, "\xe2\x97\x89", 3) || !strncmp(q, "\xe2\x94\x82", 3) || !strncmp(q, "\xe2\x80\xa2", 3) ||
          !strncmp(q, "\xe2\x96\x8e", 3) || !strncmp(q, "\xe2\x9c\xa6", 3) || !strncmp(q, "\xe2\x98\x85", 3))) return -1;
    c = n == 2 ? codeN(p, 2) : countryWord(p, n, 0);
    if (c < 0) return -1;
    q += (unsigned char)*q >= 0x80 ? 3 : 1;
    while (*q == ' ' || *q == '|' || *q == ':') q++;
    if (len) *len = (int)(q - s); }
  return c;
}

static int countryInText(const char *s) {
  int c = codeInFront(s, NULL);
  if (c >= 0) return c;
  const char *p = s, *before = NULL;
  int beforeN = 0;
  while (*p) {
    while (*p && !isWord((unsigned char)*p)) p++;
    int n = 0;
    while (isWord((unsigned char)p[n])) n++;
    if (!n) break;
    c = countryWord(p, n, 0);
    if (c >= 0) return c;
    if (before && beforeN + n < 24) {
      char two[48];
      snprintf(two, sizeof two, "%.*s%.*s", beforeN, before, n, p);
      c = countryWord(two, beforeN + n, 0);
      if (c >= 0) return c;
    }
    before = p; beforeN = n;
    p += n;
  }
  // The title is nothing but a code.
  while (*s == ' ') s++;
  { int n = (int)strlen(s); while (n && s[n - 1] == ' ') n--; return codeN(s, n); }
}

int live_country(const char *tvgId, const char *groupTitle, const char *rawName) {
  int c;
  if (rawName && (c = codeInFront(rawName, NULL)) >= 0) return c;
  if (groupTitle && groupTitle[0] && (c = countryInText(groupTitle)) >= 0) return c;
  if (tvgId && tvgId[0]) {
    const char *at = strchr(tvgId, '@'), *end = at ? at : tvgId + strlen(tvgId), *dot = end;
    // "Frasier.us@CA" is the one made for Canada. SD is a quality there, not Sudan.
    if (at && strlen(at + 1) == 2 && strcasecmp(at + 1, "SD") && strcasecmp(at + 1, "HD") &&
        (c = codeN(at + 1, 2)) >= 0) return c;
    while (dot > tvgId && dot[-1] != '.') dot--;
    if (dot > tvgId && (c = codeN(dot, (int)(end - dot))) >= 0) return c;
  }
  return -1;
}

// ------------------------------------------------------------- letters

// One character of UTF-8 to its plain letters; how many bytes it took. Small capitals and
// raised letters, which lists like for "HD", come out as plain ones too.
static int plainChar(const unsigned char *s, char out[3]) {
  static const char L1[] = "aaaaaaaceeeeiiiidnooooo ouuuuyts";   // U+00C0..U+00DF
  unsigned c;
  out[0] = out[1] = out[2] = 0;
  if (s[0] < 0x80) { out[0] = (char)tolower(s[0]); return 1; }
  if (s[0] >= 0xC2 && s[0] < 0xE0 && (s[1] & 0xC0) == 0x80) {
    c = ((s[0] & 31u) << 6) | (s[1] & 63u);
    if (c >= 0xC0 && c <= 0xFF) {
      if (c == 0xD7 || c == 0xF7) out[0] = ' ';
      else if (c == 0xDF) { out[0] = 's'; out[1] = 's'; }
      else if (c == 0xFF) out[0] = 'y';
      else out[0] = L1[(c >= 0xE0 ? c - 0xE0 : c - 0xC0)];
    } else if (c >= 0x100 && c < 0x180) {
      static const char EXT[] =
        "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
        "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
      unsigned k = c - 0x100;
      out[0] = k < sizeof EXT - 1 ? EXT[k] : ' ';
    } else if (c == 0xB2 || c == 0xB3) out[0] = c == 0xB2 ? '2' : '3';
    else if (c == 0x2B0) out[0] = 'h';
    else if (c < 0xC0) out[0] = ' ';
    else out[0] = '?';                       // Greek, Cyrillic: one by one, kept apart below
    return 2;
  }
  if (s[0] >= 0xE0 && s[0] < 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
    c = ((s[0] & 15u) << 12) | ((s[1] & 63u) << 6) | (s[2] & 63u);
    switch (c) {
      case 0x1D34: case 0x029C: out[0] = 'h'; break;
      case 0x1D30: case 0x1D05: out[0] = 'd'; break;
      case 0x1D41: out[0] = 'u'; break;
      case 0x2074: out[0] = '4'; break;
      case 0x1D37: case 0x1D0B: out[0] = 'k'; break;
      case 0x1D3F: out[0] = 'r'; break;
      case 0x1D2C: out[0] = 'a'; break;
      case 0x1D42: out[0] = 'w'; break;
      default: out[0] = ' ';
    }
    return 3;
  }
  if (s[0] >= 0xF0 && s[1] && s[2] && s[3]) { out[0] = ' '; return 4; }
  out[0] = ' ';
  return 1;
}
// Letters this table does not know stay as they are, or two Greek channels would be one.
static int plainInto(const unsigned char *s, char *dst, int room) {
  char o[3];
  int n = plainChar(s, o), w = 0;
  if (o[0] == '?' && n > 1) { if (n <= room) for (; w < n; w++) dst[w] = (char)s[w]; return n | (w << 8); }
  for (; o[w] && w < room; w++) dst[w] = o[w];
  return n | (w << 8);
}

void live_plain(const char *s, char *dst, unsigned size) {
  int w = 0;
  if (!size) return;
  for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; ) {
    char o[4];
    int r = plainInto(p, o, 4), got = r >> 8;
    p += r & 255;
    for (int i = 0; i < got && w < (int)size - 1; i++) {
      int good = isalnum((unsigned char)o[i]) || (unsigned char)o[i] >= 0x80;
      if (good) dst[w++] = o[i];
      else if (w && dst[w - 1] != ' ') dst[w++] = ' ';
    }
  }
  while (w && dst[w - 1] == ' ') w--;
  dst[w] = 0;
}

// ------------------------------------------------------------- names

static int qualityWord(const char *w, int n) {
  static const struct { const char *w; int q; } Q[] = {
    { "4k", 5 }, { "uhd", 5 }, { "2160p", 5 }, { "8k", 5 }, { "fhd", 4 }, { "1080p", 4 }, { "1080i", 4 }, { "1080", 4 },
    { "fullhd", 4 }, { "hd", 3 }, { "720p", 3 }, { "720", 3 }, { "hq", 3 }, { "sd", 1 }, { "576p", 1 }, { "576i", 1 }, { "540p", 1 },
    { "480p", 1 }, { "480i", 1 }, { "404p", 0 }, { "360p", 0 }, { "240p", 0 }, { "lq", 0 }, { "low", 0 },
    // Words that say nothing about the picture, and are not the name either.
    { "hevc", -1 }, { "h265", -1 }, { "h264", -1 }, { "x265", -1 }, { "raw", -1 }, { "vip", -1 }, { "backup", -1 }, { "50fps", -1 },
    { "60fps", -1 }, { "hdr", -1 }, { "fps", -1 }, { "50", -2 }, { "60", -2 }, { "hd+", 3 },
  };
  for (unsigned i = 0; i < sizeof Q / sizeof Q[0]; i++)
    if ((int)strlen(Q[i].w) == n && !strncasecmp(Q[i].w, w, (size_t)n)) return Q[i].q;
  // Lists count the lines they found: "(396p)", "(1306p)". No channel is called that.
  if ((n == 4 || n == 5) && (w[n - 1] | 32) == 'p') {
    int lines = 0, i = 0;
    while (i < n - 1 && isdigit((unsigned char)w[i])) lines = lines * 10 + w[i++] - '0';
    if (i == n - 1 && lines >= 120) return lines >= 2000 ? 5 : lines >= 1000 ? 4 : lines >= 650 ? 3 : lines >= 450 ? 1 : 0;
  }
  return -9;
}

static void trim(char *s) {
  int n = (int)strlen(s), a = 0;
  while (n && ((unsigned char)s[n - 1] <= ' ' || strchr("|-:_*.,", s[n - 1]))) s[--n] = 0;
  while (s[a] && ((unsigned char)s[a] <= ' ' || strchr("|-:_*", s[a]))) a++;
  if (a) memmove(s, s + a, (size_t)(n - a + 1));
}

int live_name_clean(const char *raw, char *dst, unsigned size, int *quality) {
  char t[256];
  int q = 2, worse = 0, w = 0, letters = 0, len = 0;
  if (!size) return 0;
  dst[0] = 0;
  if (!raw) return 0;
  while (*raw == ' ' || *raw == '\t') raw++;
  // Rulers between the groups of a list.
  if (!strncmp(raw, "##", 2) || !strncmp(raw, "==", 2) || !strncmp(raw, "--", 2) || !strncmp(raw, "**", 2) ||
      !strncmp(raw, "\xe2\x96\xac", 3) || !strncmp(raw, "\xe2\x95\x90", 3)) return 0;
  if (codeInFront(raw, &len) >= 0 && raw[len]) raw += len;
  // Raised letters become plain: "TV4 \u1d34\u1d30" is TV4 HD.
  for (const unsigned char *p = (const unsigned char *)raw; *p && w < (int)sizeof t - 5; ) {
    if (p[0] == 0xE1 || (p[0] == 0xCA && p[1] == 0xB0) || p[0] == 0xE2) {
      char o[3];
      int n = plainChar(p, o);
      t[w++] = o[0] == ' ' ? ' ' : (char)toupper((unsigned char)o[0]);
      p += n;
    } else if (p[0] >= 0xF0) { p += p[1] && p[2] && p[3] ? 4 : 1; }   // pictures
    else t[w++] = (char)*p++;
  }
  t[w] = 0;
  // What stands in brackets is about the stream, unless it is a place or a number: "(1080p)",
  // "[Geo-blocked]" go, "Auction Hunters (Sweden)" loses it too: the country is known.
  for (char *b = t; (b = strpbrk(b, "[(")); ) {
    char end = *b == '[' ? ']' : ')', *e = strchr(b, end);
    int n, k;
    if (!e) break;
    n = (int)(e - b - 1);
    k = n > 0 ? qualityWord(b + 1, n) : -1;
    { char in[40]; snprintf(in, sizeof in, "%.*s", n, b + 1); if (k == -9 && n < 36 && countryInText(in) >= 0) k = -1; }
    if (k >= 0) q = k;
    if (n >= 3 && !strncasecmp(b + 1, "not", 3)) worse = 1;
    if (k > -9 || *b == '[') memmove(b, e + 1, strlen(e + 1) + 1);
    else b = e + 1;
  }
  { char *o = t; for (char *i = t; *i; i++) if (*i != ' ' || i[1] != ' ') *o++ = *i; *o = 0; }    // never two spaces
  trim(t);
  // The words at the end that only speak of quality, as long as a name is left.
  for (;;) {
    char *s = strrchr(t, ' ');
    int k;
    if (!s || s == t) break;
    k = qualityWord(s + 1, (int)strlen(s + 1));
    if (k <= -2) break;
    if (k >= 0) q = k;
    *s = 0;
    trim(t);
  }
  for (const char *p = t; *p; p++) if (isalnum((unsigned char)*p) || (unsigned char)*p >= 0x80) letters++;
  if (quality) *quality = q > 0 && worse ? q - 1 : q;
  snprintf(dst, size, "%s", t);
  // Never half a letter at the end.
  { int n = (int)strlen(dst);
    while (n && ((unsigned char)dst[n - 1] & 0xC0) == 0x80 && n > (int)size - 5) n--;
    if (n && n < (int)strlen(dst) && (unsigned char)dst[n - 1] >= 0xC0) dst[n - 1] = 0; }
  return letters > 0;
}

void live_name_key(const char *name, char *dst, unsigned size) {
  char c[200], p[200];
  unsigned w = 0;
  if (!size) return;
  if (!live_name_clean(name, c, sizeof c, NULL)) snprintf(c, sizeof c, "%s", name ? name : "");
  live_plain(c, p, sizeof p);
  for (const char *s = p; *s && w < size - 1; s++) if (*s != ' ') dst[w++] = *s;
  dst[w] = 0;
}

// ------------------------------------------------------------- kinds

static int has(const char *plain, const char *words) {
  char w[40];
  for (const char *p = words; *p; ) {
    const char *e = strchr(p, ' ');
    int l = e ? (int)(e - p) : (int)strlen(p), whole = p[0] == '=';
    snprintf(w, sizeof w, "%.*s", l - whole, p + whole);
    for (const char *h = plain; (h = strstr(h, w)); h++) {
      int start = h == plain || h[-1] == ' ', stop = !h[strlen(w)] || h[strlen(w)] == ' ';
      if (start && (!whole || stop)) return 1;
    }
    p += l; while (*p == ' ') p++;
  }
  return 0;
}
static int kindOfText(const char *p) {
  if (has(p, "kids child barn kinder junior =jr cartoon nickelodeon nicktoon disney enfant infantil bambini lasten")) return LK_KIDS;
  if (has(p, "sport football fotball futbol soccer hockey golf tennis motor racing eurosport espn =f1 =nfl =nba =nhl =ufc boxing cricket snooker bein")) return LK_SPORT;
  if (has(p, "news nyhet noticias nachrichten nieuws uutiset =cnn =cnbc bloomberg svt24")) return LK_NEWS;
  if (has(p, "movie film cinema cine kino")) return LK_FILM;
  if (has(p, "series =serie serier sitcom drama")) return LK_SERIES;
  return LK_OTHER;
}
int live_kind(const char *groupTitle, const char *name) {
  char p[200];
  int k;
  live_plain(groupTitle, p, sizeof p);
  if ((k = kindOfText(p))) return k;
  live_plain(name, p, sizeof p);
  return kindOfText(p);
}

static const struct { const char *name, *word, *words; } TOPIC[LT_N] = {
  { "Everything else", "other", "" },
  { "News", "news", "news nyhet noticias nachrichten nieuws uutiset =cnn =cnbc bloomberg svt24 business weather legislative parliament" },
  { "Sports", "sports", "sport football fotball futbol soccer hockey golf tennis racing eurosport espn =f1 =nfl =nba =nhl =ufc boxing cricket snooker bein =atg" },
  { "Films", "films", "movie film cinema cine kino" },
  { "Series", "series", "series =serie serier sitcom drama telenovela" },
  { "Entertainment", "shows", "entertainment comedy reality classic underhallning general-entertainment show =mtv game" },
  { "Kids", "kids", "kids child barn kinder junior =jr cartoon nickelodeon nicktoon disney enfant infantil bambini lasten animation family" },
  { "Music", "music", "music musik musique musica =hits radio =pop =rock" },
  { "Documentaries", "docs", "documentary dokumentar documentaire documental docu education science culture nature history discovery" },
  { "Home and travel", "life", "lifestyle cooking travel outdoor =auto motor relax food home garden" },
  { "Religion", "faith", "religious religion religio christian church bible gospel quran islam catholic" },
  { "Shopping", "shop", "shop shopping teleshopping" },
};
// The surest first: "Animation;Religious" is religion, "Classic;Series" is a series.
static const unsigned char TOPIC_ORDER[] = { LT_FAITH, LT_SHOP, LT_KIDS, LT_NEWS, LT_SPORTS, LT_MUSIC, LT_FILMS, LT_SERIES, LT_DOCS, LT_LIFE, LT_SHOWS };
static int topicOfText(const char *plain) {
  for (unsigned i = 0; i < sizeof TOPIC_ORDER; i++) if (has(plain, TOPIC[TOPIC_ORDER[i]].words)) return TOPIC_ORDER[i];
  return LT_OTHER;
}
int live_topic(const char *groupTitle, const char *name) {
  char p[200];
  int t;
  live_plain(groupTitle, p, sizeof p);
  if ((t = topicOfText(p))) return t;
  live_plain(name, p, sizeof p);
  return topicOfText(p);
}
const char *live_topic_name(int t) { return t >= 0 && t < LT_N ? TOPIC[t].name : ""; }
const char *live_topic_word(int t) { return t >= 0 && t < LT_N ? TOPIC[t].word : ""; }
int live_topic_of_word(const char *w) { for (int t = 0; t < LT_N; t++) if (!strcmp(TOPIC[t].word, w)) return t; return -1; }

enum { C_NEWS = 1, C_SPORT = 2, C_KIDS = 4, C_FILM = 8, C_SERIES = 16, C_STORY = 32, C_TALK = 64, C_TALKSPORT = 128 };
void live_cat_add(LiveCats *c, const char *category) {
  char p[80];
  live_plain(category, p, sizeof p);
  if (has(p, "sports sport =talk") && has(p, "=talk") && has(p, "sports sport")) { c->seen |= C_TALKSPORT; return; }
  if (has(p, "news nyhet noticias nachrichten weather") && !has(p, "=documentary")) c->seen |= C_NEWS;
  if (has(p, "sport football soccer hockey golf =darts tennis motorsport motors cricket rugby boxing fussball skiing baseball basketball")) c->seen |= C_SPORT;
  if (has(p, "children kids =under barn kinder cartoon enfant infantil")) c->seen |= C_KIDS;
  if (has(p, "movie film spielfilm pelicula")) c->seen |= C_FILM;
  if (has(p, "series serie")) c->seen |= C_SERIES;
  if (has(p, "drama sitcom crime detective soap mystery thriller science fantasy action comedy adventure romance horror western miniseries"))
    c->seen |= C_STORY;
  if (has(p, "documentary reality =talk game variety educational entertainment shopping cooking factual lifestyles magazine religio interview house home"))
    c->seen |= C_TALK;
}
int live_cat_kind(const LiveCats *c) {
  unsigned s = c->seen;
  if (s & C_FILM && !(s & C_SERIES)) return s & C_KIDS ? LK_KIDS : LK_FILM;
  if (s & C_KIDS) return LK_KIDS;
  if (s & C_SPORT && !(s & C_SERIES && s & C_STORY)) return LK_SPORT;
  if (s & C_NEWS) return LK_NEWS;
  if (s & C_TALKSPORT) return LK_SPORT;
  if (s & C_STORY && !(s & C_TALK)) return LK_SERIES;
  return LK_OTHER;
}
