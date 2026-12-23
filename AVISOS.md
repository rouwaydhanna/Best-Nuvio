# Notices channel (`avisos.json`)

Roroflix reads `avisos.json` from this repository (rouwaydhanna/Best-Nuvio,
branch `main`, via raw.githubusercontent.com) every 30 minutes while the app is
open and shows each entry in the notification center (the bell in the top bar,
a toast, and BLUE on LG / CH+ on Samsung). Before December 2026 the app read
upstream Better Nuvio's file instead; the file was emptied when it switched.
It is for announcing a known defect while it is not fixed yet, or anything else
worth telling whoever is in front of the TV.

```json
[
  {
    "id": "2026-09-19-guia-lento",
    "desde": "2026-09-19",
    "ate": "2026-10-01",
    "plataforma": "todas",
    "ate_versao": "1.3.1",
    "titulo": "Guia de TV demorando",
    "titulo_en": "TV Guide slow to open",
    "texto": "Na 1.3.1 o guia espera a rede a cada abertura. A 1.3.2 corrige.",
    "texto_en": "On 1.3.1 the guide waits for the network on every open. 1.3.2 fixes it."
  }
]
```

- `id`: unique and stable. It is the "already seen" marker: changing the id makes
  the notice reappear for everyone.
- `desde` / `ate` (from / until): ISO dates; outside that range the notice does
  not appear. Either may be omitted.
- `plataforma` (platform): `todas` (all), `lg` or `tizen`.
- `ate_versao` (up to version): only shown to people on that version or an older
  one. May be omitted.
- `titulo` / `texto`: the Portuguese title and text.
- `titulo_en` / `texto_en`: optional; without them the English interface shows
  the Portuguese.

A notice removed from the file disappears from the list on the next read.
