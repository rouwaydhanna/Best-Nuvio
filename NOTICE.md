# Attribution

Roroflix, called Best Nuvio until 2.0.0, is built on
[Better Nuvio](https://github.com/alenkpedro/Better-Nuvio) by
[alenkpedro](https://github.com/alenkpedro), distributed under GPL-3.0. The
modifications made here are under the same license. What follows is Better
Nuvio's own attribution, which applies to Roroflix too.

Better Nuvio incorporates native TV code from
[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy), created by
[iqui27](https://github.com/iqui27) and distributed under GPL-3.0. Special thanks
to iqui27 and the project's contributors for their work on the native TV client.

Better Nuvio combines that work with its own interface, integrations, platform
adaptations, build configuration and distribution channel. The original
copyright notices in source files and the full [GPL-3.0 license](LICENSE)
remain applicable to the incorporated code and its modifications.

Credit also goes to [NuvioMedia](https://github.com/NuvioMedia) for Nuvio and its
original ecosystem. Better Nuvio is an independent, unofficial project.

The embedded Matroska text subtitle extractor in
`plugin-service/runtime/nuvio/embedded-subtitles.cjs` is copied from
[NuvioTVSmart](https://github.com/NuvioMedia/NuvioTVSmart),
`services/webos/src/bitmapSubtitles.js`, revision
`48a94b347837965e2e052f82707820c0dd7c8028`, copyright its contributors,
distributed under GPL-3.0. The upstream license and source provenance accompany
that file.

The HTTP transport signature in that extractor is adapted for webOS Node
0.12/8. The packaged service includes core-js 3.50.0 polyfills and Babel 7
generated helpers under MIT. Their copyright notices and full license texts
are included as `runtime/core-js.LICENSE` and `runtime/babel.LICENSE` alongside
the compiled service in the IPK.

The way Dolby TrueHD reaches a soundbar unchanged (`src/truehd_out.c`) is derived in
part from [Native Jelly](https://github.com/sostk/native-jelly/pull/86), copyright
2026 sostk, based on PlxNative, copyright 2026 Gleb Linnik and contributors, under
GPL-3.0-or-later, and through it from [Kodi](https://github.com/xbmc/xbmc/pull/30556)'s
`AudioBypassWebOS.cpp`, copyright 2026 Team Kodi, under GPL-2.0-or-later. The clip it
plays is made by `tools/truehd/make-clip.py`.

The player inside the app (`src/starfish.c`, `src/dolby_out.c`, `src/film_out.c`,
`src/film_sound.c`) is derived in part from the same Native Jelly and from Kodi's
[MediaPipelineWebOS.cpp](https://github.com/xbmc/xbmc), copyright (C) 2026 Team Kodi,
GPL-2.0-or-later. The clip it plays is made by `tools/dolby/make-clip.py`, whose Dolby
Vision data comes from the [dolby_vision](https://github.com/quietvoid/dovi_tool) library
(MIT), which is not part of the app.

Films played by it: how two-layer Dolby Vision data becomes one-layer data
(`src/film_rpu.c`) follows the same dovi_tool, copyright 2026 quietvoid, under the MIT
license, written anew in C. How TrueHD is packed for HDMI (`src/film_mat.c`) is derived from
[FFmpeg](https://ffmpeg.org)'s `libavformat/spdifenc.c`, copyright Bartlomiej
Wolowiec, Anssi Hannula and Carl Eugen Hoyos, under LGPL-2.1-or-later.

The two models that find and compare faces come from
[OpenCV Zoo](https://github.com/opencv/opencv_zoo): YuNet
(`face_detection_yunet_2023mar.onnx`), copyright 2020 Shiqi Yu, under the MIT
license, and SFace (`face_recognition_sface_2021dec.onnx`) under the Apache License
2.0. `tools/faces/make-model.py` changed both files: another format, normalization
folded into the layers, most weights rounded to one byte. They are in
`deploy/app/art/faces` with their licenses.

The word lists in `src/sub_case_words.h` are made by `tools/subtitles/make-words.py`
from the English Hunspell dictionary (`en_US`, 2020.12.07) of
[SCOWL](http://wordlist.sourceforge.net), copyright 2000-2018 Kevin Atkinson:
"Permission to use, copy, modify, distribute and sell these word lists, the associated
scripts, the output created from the scripts, and its documentation for any purpose is
hereby granted without fee, provided that the above copyright notice appears in all
copies and that both that copyright notice and this permission notice appear in
supporting documentation. Kevin Atkinson makes no representations about the suitability
of this array for any purpose. It is provided "as is" without express or implied
warranty."
