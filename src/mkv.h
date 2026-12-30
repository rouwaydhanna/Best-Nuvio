// Reading a Matroska HEADER, only to find out the language of the tracks.
//
// WHY THIS EXISTS. The LG pipeline returns, in sourceInfo, the language of
// each AUDIO track ("en", "es", "fr", "it") and NO subtitle language:
// measured on an owner's file with 43 subtitles, all with
// "language":"(null)", and the only fields of subtitleTrackInfo are trackNum,
// language, type and periodStart. There is no other field to read — the information
// simply does not come out of the pipeline.
//
// The web app shows the languages because the BROWSER demuxes the file on its
// own and exposes textTracks. This module does the same thing in small: it downloads
// the first megabytes by Range and reads the EBML Tracks element.
//
// IT IS NOT A DEMUXER. It decodes nothing, does not follow Cues, does not read Clusters. It walks
// the element tree up to Segment > Tracks and stops. Anything that does not
// match what is expected makes the read give up silently — the caller continues
// with "Legenda N", which is what there was before.
#ifndef NV_MKV_H
#define NV_MKV_H

// Includes video and audio, besides the 128 subtitles the panel holds.
#define MKV_MAX_TRACKS 256
#define MKV_HEAD (320L * 1024)   // the part of the file that has them

typedef struct {
  int  number;        // TrackNumber (NOT the LG's `trackNum`: see mkv_match_subtitles)
  int  kind;          // 1 video, 2 audio, 17 subtitle (Matroska TrackType)
  char lang[8];     // "por", "eng"...; "eng" too when the file says nothing, which
                    // is what Matroska means by leaving the element out; "und" as written
  int  assumed;     // `lang` is that default: the file never named a language
  int  forced;      // FlagForced: only the signs and the lines in another language
  int  original;    // FlagOriginal: in the language the title was made in
  char name_str[48];      // Name, when present ("Forced", "SDH", "Full")
  char codec[24];     // CodecID ("S_TEXT/UTF8", "S_HDMV/PGS")
} MkvTrack;

#define MKV_MAX_CAPS 64

// CHAPTER. It exists for post-playback: without a marker, "when do the
// credits start" becomes a guess, and a guess is off by minutes. Many releases bring
// a final chapter called "End Credits"/"Creditos" — when it is there, it is the
// exact answer, for free, in the header we already downloaded for the tracks.
typedef struct {
  double start;      // seconds since the start of the file
  char   name_str[64];    // ChapterString, when the file names it
} MkvCap;

// Reads the header of `url` and fills in `saida`. Returns how many tracks it found, 0
// when it could not (not MKV, server without Range, header larger than the chunk).
// BLOCKS: call from its own thread.
int mkv_tracks(const char *url, MkvTrack *out2, int max);

// The same read, in ONE round trip, also returning the chapters. `caps` may be
// NULL. The number of chapters comes out through `nCaps`.
//
// ONE ROUND TRIP IS THE POINT: the note at the top of mkv.c records that this read
// happens with the video ALREADY PLAYING, over the same connection — a second pull of
// 320 KB to fetch chapters would cost exactly the stutter that note
// describes.
int mkv_tracks_e_caps(const char *url, MkvTrack *out2, int max,
                      MkvCap *caps, int maxCaps, int *nCaps);

// The SAME read over a chunk that is already in memory (the start of the file
// that the mkvass prefetch read before the video, #92 v1.4.7). No network. Returns
// 0 when the chunk does not bring the WHOLE Tracks — then the caller goes to the network. The
// chapters only come if they fit in the chunk.
int mkv_tracks_of_span(const unsigned char *buf, long n, MkvTrack *out2, int max,
                         MkvCap *caps, int maxCaps, int *nCaps);

// Second of the chapter that IDENTIFIES itself as credits by name, or 0. Does not
// guess by position: whoever knows the movie's duration is the caller, and without it
// "last chapter" does not distinguish credits from a final scene.
double mkv_credits_named(const MkvCap *caps, int n);

// MATCHES the audio tracks the TV lists (their codecs and languages) with the file's:
// `idx[i]` = the index in `fx` of the TV's track i. By the file's order when codecs and
// languages agree with it, else each with the first one that fits. 0 = the TV lists another
// number of them, or they are not the same tracks; nothing is matched then.
int mkv_match_audio(const MkvTrack *fx, int n, const char *const *codec, const char *const *lang, int nTv, int *idx);
// THE ONE SOUND LG HAS NO DECODER FOR: the TV leaves these tracks out of its list, and what
// comes behind them moves up (Roro's C4, 2026-12-26: 11 tracks of 12).
int mkv_truehd(const MkvTrack *f);
// Somebody talking about the film, or describing it, and not its own sound.
int mkv_name_aside(const char *name);
// "Original", "Original (Eng)", "Оригинал": a release with a dub in front calls the film's
// own sound that, whatever else it forgets to write down.
int mkv_name_original(const char *name);

// MATCHES the subtitles the TV lists with the file's subtitle TrackEntry (#92).
//
// The LG's subtitleTrackInfo `trackNum` is NOT Matroska's TrackNumber. It is the
// ORDINAL of the track among the file's subtitles, counted from 0 in the order of the
// TrackEntry — the same thing Samsung's AVPlay calls track_num. MEASURED on the
// C9 (webOS 4.5) on 22/09/2026, on an Erai-raws One Piece with 8 ASS subtitles:
// sourceInfo with trackNum 0..7, and the file's subtitles with TrackNumber
// 3..10 (1 is video, 2 is audio). TrackNumber 0 does not even exist in the format. Matching
// by TrackNumber, as video.c did, gave subtitle 0 to nobody, 1 to the
// VIDEO, 2 to the AUDIO and from 3 on the subtitle THREE positions earlier — it was
// the "Italian" of #92 showing English lines, and the "English" without the ASS
// badge falling to the TV's drawing, which flickers and eats half the lines.
//
// `tvNum[i]` is the trackNum of the TV's i-th subtitle; `idxFx[i]` receives the index
// in `fx` of the corresponding TrackEntry, or -1. Returns the mode used:
//   MKV_MATCH_ORDINAL  all trackNums fit in [0, file's subtitles) and the
//                     two counts match — the measured case;
//   MKV_MATCH_NUMBER   every trackNum is the TrackNumber of a subtitle in the file
//                     (the old read; stays as a second attempt, never
//                     mixed with the first);
//   MKV_MATCH_NOTHING     neither closes: nothing is matched. A wrong language is
//                     worse than no language, and a wrong codec sends the wrong track
//                     to the overlay.
//   MKV_MATCH_NO_IMAGE the TV hid the file's IMAGE subtitles (PGS/VobSub: LG's
//                     pipeline does not list them, measured by Nuvio Legacy
//                     on every BD remux). Without them the counts match:
//                     first by ordinal over the whole file, then renumbered
//                     0..k-1 among the text tracks. Only when EVERY TV track
//                     lands on a text track, so an ordinal never points at an image.
enum { MKV_MATCH_NOTHING = 0, MKV_MATCH_ORDINAL = 1, MKV_MATCH_NUMBER = 2, MKV_MATCH_NO_IMAGE = 3 };

// Image subtitle (Blu-ray PGS, DVD VobSub, DVB): the TV never lists these.
int mkv_subtitle_image(const MkvTrack *f);
int mkv_match_subtitles(const MkvTrack *fx, int n, const int *tvNum, int nTv,
                       int *idxFx);

#endif
