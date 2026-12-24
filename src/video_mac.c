// FFmpeg decodes on the worker thread; only the drawing thread touches OpenGL.
// This backend is exclusive to the Mac interactive build (NV_MAC_VIDEO). The UI
// tests and the webOS package continue without depending on the Homebrew libraries.
#if defined(NV_MAC_VIDEO)   // macOS preview, and the Linux desktop preview used for screenshots
#include "video_mac.h"
#include "gfx.h"
#include <SDL2/SDL.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/codec_desc.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

typedef struct { int x, y, w, h; } Rect;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t thread;
static int threadLive;
static atomic_int stopThread;
static char address[4096], cabs[4096];
static int active, ready, failed, finished, paused, width, height_px;
static double duration, baseSec;
static Uint64 baseMs;
static int seekPending;
static double seekSec;
static unsigned char *frame_;
static int frameW, frameH;
static unsigned long frameSeq, frameSent;
static Rect dest = {0, 0, 1920, 1080}, crop;
static GLuint texture;
static int texW, texH;
static unsigned char *upload;
static size_t uploadSize;
static SDL_AudioDeviceID audioDev;
static atomic_int volumePct = 100;
static VideoTrack audioTracks[NV_TRACK_MAX];
static int audioStreams[NV_TRACK_MAX], nAudio, audioCurrent=-1;
static atomic_int audioRequest=-1, audioApplied=-1;
static char audioPreferred[16];
static VideoTrack subTracks[NV_TRACK_MAX];
static int subStreams[NV_TRACK_MAX], nSub, subCurrent = -1;
static atomic_int subStreamSelected = -1;
typedef struct { double start, end_pos; char text[768]; } SubCueMac;
static SubCueMac subCues[32];
static int subNCues;

static void listSubtitles(const AVFormatContext *fmt) {
  VideoTrack tracks[NV_TRACK_MAX] = {{0}};
  int streams[NV_TRACK_MAX], n = 0;
  for (unsigned i = 0; i < fmt->nb_streams && n < NV_TRACK_MAX; i++) {
    const AVStream *s = fmt->streams[i];
    const AVCodecDescriptor *d;
    AVDictionaryEntry *lang;
    if (s->codecpar->codec_type != AVMEDIA_TYPE_SUBTITLE) continue;
    d = avcodec_descriptor_get(s->codecpar->codec_id);
    // PGS is listed like LG lists it after the Matroska read (video.c): the
    // app decodes and draws it, so the preview shows the same path.
    if (!d || (!(d->props & AV_CODEC_PROP_TEXT_SUB) &&
               s->codecpar->codec_id != AV_CODEC_ID_HDMV_PGS_SUBTITLE)) continue;
    lang = av_dict_get(s->metadata, "language", NULL, 0);
    snprintf(tracks[n].lang, sizeof tracks[n].lang, "%s",
             lang && lang->value ? lang->value : "und");
    { AVDictionaryEntry *title = av_dict_get(s->metadata, "title", NULL, 0);
      snprintf(tracks[n].label2, sizeof tracks[n].label2, "Subtitle %d · %.8s%s%.12s", n + 1, tracks[n].lang,
               title ? " · " : "", title ? title->value : ""); }
    tracks[n].forced = (s->disposition & AV_DISPOSITION_FORCED) != 0;
    tracks[n].number = (int)i;
    tracks[n].ordinalMkv = fmt->iformat && strstr(fmt->iformat->name,"matroska") ? n : -1;
    snprintf(tracks[n].codec,sizeof tracks[n].codec,"%s",
      s->codecpar->codec_id==AV_CODEC_ID_ASS?"S_TEXT/ASS":
      s->codecpar->codec_id==AV_CODEC_ID_SSA?"S_TEXT/SSA":
      s->codecpar->codec_id==AV_CODEC_ID_SUBRIP?"S_TEXT/UTF8":
      s->codecpar->codec_id==AV_CODEC_ID_HDMV_PGS_SUBTITLE?"S_HDMV/PGS":"native");
    // libavformat does not expose the Matroska TrackNumber. Files muxed by
    // ffmpeg/mkvmerge number tracks 1..n in stream order, which is what the
    // preview's fixtures are; LG reads the real number from the header.
    if (tracks[n].ordinalMkv >= 0) tracks[n].numberMkv = s->id > 0 ? s->id : (int)i + 1;
    streams[n++] = (int)i;
  }
  pthread_mutex_lock(&mu);
  memcpy(subTracks, tracks, (size_t)n * sizeof tracks[0]);
  memcpy(subStreams, streams, (size_t)n * sizeof streams[0]);
  nSub = n;
  pthread_mutex_unlock(&mu);
}

static const char *audioFamily(const char *lang) {
  static const struct {const char *code,*family;} aliases[]={
    {"por","pt"},{"pob","pt"},{"eng","en"},{"spa","es"},{"fra","fr"},{"fre","fr"},
    {"deu","de"},{"ger","de"},{"ita","it"},{"jpn","ja"},{"kor","ko"},{"zho","zh"},
    {"chi","zh"},{"rus","ru"},{"ara","ar"},{"hin","hi"},{"nld","nl"},{"dut","nl"},
    {"swe","sv"},{"nor","no"},{"dan","da"},{"fin","fi"},{"pol","pl"},{"tur","tr"},
    {"heb","he"},{"tha","th"},{"ces","cs"},{"cze","cs"},{"ell","el"},{"gre","el"},
    {"hun","hu"},{"ron","ro"},{"rum","ro"},{"ukr","uk"},{"vie","vi"},{"ind","id"}
  };
  for(size_t i=0;i<sizeof aliases/sizeof *aliases;i++)if(!strcasecmp(lang,aliases[i].code))return aliases[i].family;
  static _Thread_local char families[2][16];static _Thread_local unsigned turn;
  char *out=families[turn++&1];snprintf(out,16,"%s",lang);char *sep=strpbrk(out,"-_");if(sep)*sep=0;return out;
}
static int listAudio(const AVFormatContext *fmt,int best) {
  VideoTrack tracks[NV_TRACK_MAX]={{0}};int streams[NV_TRACK_MAX],n=0,selected=-1,preferred=-1;
  for(unsigned i=0;i<fmt->nb_streams && n<NV_TRACK_MAX;i++) {
    const AVStream *s=fmt->streams[i];
    if(s->codecpar->codec_type!=AVMEDIA_TYPE_AUDIO)continue;
    AVDictionaryEntry *lang=av_dict_get(s->metadata,"language",NULL,0);
    AVDictionaryEntry *title=av_dict_get(s->metadata,"title",NULL,0);
    snprintf(tracks[n].lang,sizeof tracks[n].lang,"%s",lang?lang->value:"und");
    snprintf(tracks[n].label2,sizeof tracks[n].label2,"%s",title?title->value:"");
    if(!tracks[n].label2[0])snprintf(tracks[n].label2,sizeof tracks[n].label2,"Audio %d",n+1);
    snprintf(tracks[n].codec,sizeof tracks[n].codec,"%s",avcodec_get_name(s->codecpar->codec_id));
    tracks[n].number=(int)i;streams[n]=(int)i;
    if((int)i==best)selected=n;
    if(preferred<0 && audioPreferred[0] && !strcasecmp(audioFamily(audioPreferred),audioFamily(tracks[n].lang)))preferred=n;
    n++;
  }
  if(preferred>=0)selected=preferred;
  if(selected<0 && n)selected=0;
  pthread_mutex_lock(&mu);
  memcpy(audioTracks,tracks,(size_t)n*sizeof tracks[0]);memcpy(audioStreams,streams,(size_t)n*sizeof streams[0]);
  nAudio=n;audioCurrent=-1;
  pthread_mutex_unlock(&mu);
  return selected>=0?streams[selected]:-1;
}
static SwrContext *convertAudio(AVCodecContext *ac) {
  SwrContext *swr=NULL;AVChannelLayout stereo;
  av_channel_layout_default(&stereo,2);
  int rc=swr_alloc_set_opts2(&swr,&stereo,AV_SAMPLE_FMT_S16,48000,
                            &ac->ch_layout,ac->sample_fmt,ac->sample_rate,0,NULL);
  av_channel_layout_uninit(&stereo);
  if(rc<0 || swr_init(swr)<0)swr_free(&swr);
  return swr;
}
static void audioConfirm(int stream) {
  pthread_mutex_lock(&mu);audioCurrent=-1;
  for(int i=0;i<nAudio;i++)if(audioStreams[i]==stream){audioCurrent=i;break;}
  pthread_mutex_unlock(&mu);atomic_store(&audioApplied,stream);
}

// The spoken line of an ASS event. Old FFmpeg writes "Dialogue: ..." with the two
// times in it (9 commas before the text); newer ones write "ReadOrder,Layer,..."
// without them (8).
static const char *textAss(const char *s) {
  int commas = 0, before = strncmp(s, "Dialogue:", 9) ? 8 : 9;
  for (const char *c = s; *c; c++) if (*c == ',' && ++commas == before) return c + 1;
  return s;
}

static void publishSubtitle(const AVSubtitle *sub, const AVPacket *pkt,
                            const AVStream *stream, int idx_) {
  SubCueMac cue = {0};
  int64_t ts = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
  double start = sub->pts != AV_NOPTS_VALUE
                ? sub->pts / (double)AV_TIME_BASE
                : ts != AV_NOPTS_VALUE ? ts * av_q2d(stream->time_base) : -1.0;
  if (start < 0) return;
  if (stream->start_time != AV_NOPTS_VALUE)
    start -= stream->start_time * av_q2d(stream->time_base);
  cue.start = start + sub->start_display_time / 1000.0;
  cue.end_pos = start + sub->end_display_time / 1000.0;
  if (cue.end_pos <= cue.start) cue.end_pos = cue.start + 3.0;
  for (unsigned i = 0; i < sub->num_rects; i++) {
    const AVSubtitleRect *r = sub->rects[i];
    const char *part = r->text ? r->text : r->ass ? textAss(r->ass) : NULL;
    size_t used = strlen(cue.text);
    if (!part || !*part || used + 2 >= sizeof cue.text) continue;
    if (used) cue.text[used++] = '\n';
    snprintf(cue.text + used, sizeof cue.text - used, "%s", part);
  }
  if (!cue.text[0] || atomic_load(&subStreamSelected) != idx_) return;
  pthread_mutex_lock(&mu);
  if (subNCues == (int)(sizeof subCues / sizeof subCues[0])) {
    memmove(subCues, subCues + 1, (size_t)(subNCues - 1) * sizeof subCues[0]);
    subNCues--;
  }
  subCues[subNCues++] = cue;
  pthread_mutex_unlock(&mu);
}

static double clock_(void) {
  double t = baseSec;
  if (width > 0 && !paused && !finished)
    t += (double)(SDL_GetTicks64() - baseMs) / 1000.0;
  if (duration > 0 && t > duration) t = duration;
  return t;
}

static int interrupt(void *u) { (void)u; return atomic_load(&stopThread); }

static void error(const char *stage, int code) {
  char msg[128];
  av_strerror(code, msg, sizeof msg);
  fprintf(stderr, "[video Mac] %s: %s\n", stage, msg);
  pthread_mutex_lock(&mu);
  if (!atomic_load(&stopThread)) failed = 1;
  pthread_mutex_unlock(&mu);
}

static void headersFfmpeg(AVDictionary **options) {
  char lines[8192];
  size_t n = 0;
  const char *p = cabs;
  while (*p && n + 4 < sizeof lines) {
    if (*p == '\r') { p++; continue; }
    if (*p == '\n') { lines[n++] = '\r'; lines[n++] = '\n'; p++; continue; }
    lines[n++] = *p++;
  }
  if (n && (n < 2 || lines[n-2] != '\r' || lines[n-1] != '\n')) {
    lines[n++] = '\r'; lines[n++] = '\n';
  }
  lines[n] = 0;
  if (n) av_dict_set(options, "headers", lines, 0);
}

static AVCodecContext *openCodec(const AVStream *s) {
  const AVCodec *codec = avcodec_find_decoder(s->codecpar->codec_id);
  AVCodecContext *ctx;
  if (!codec) return NULL;
  ctx = avcodec_alloc_context3(codec);
  if (!ctx) return NULL;
  if (avcodec_parameters_to_context(ctx, s->codecpar) < 0 ||
      avcodec_open2(ctx, codec, NULL) < 0) {
    avcodec_free_context(&ctx);
    return NULL;
  }
  return ctx;
}

static int control(void) {
  int p, seek;
  pthread_mutex_lock(&mu);
  p = paused;
  seek = seekPending;
  pthread_mutex_unlock(&mu);
  if (audioDev) SDL_PauseAudioDevice(audioDev, p);
  return seek || atomic_load(&stopThread) || atomic_load(&audioRequest)!=atomic_load(&audioApplied) ? 1 : p ? 2 : 0;
}

static double instantFrame(const AVFrame *f, const AVStream *s) {
  int64_t ts = f->best_effort_timestamp;
  if (ts == AV_NOPTS_VALUE) return -1.0;
  if (s->start_time != AV_NOPTS_VALUE) ts -= s->start_time;
  return ts * av_q2d(s->time_base);
}

static void publishFrame(const AVFrame *f, const AVStream *s,
                           struct SwsContext *sws, unsigned char *rgba,
                           int w, int h) {
  double pts = instantFrame(f, s);
  if (pts < 0) pts = 0;
  for (;;) {
    int state = control();
    double now;
    if (state == 1) return;
    if (state == 2 && ready) { SDL_Delay(10); continue; }
    if (state == 2) break;      // held at the start (video_hold): it stands on its first frame
    pthread_mutex_lock(&mu);
    now = clock_();
    pthread_mutex_unlock(&mu);
    if (pts <= now + 0.025) break;
    SDL_Delay((Uint32)fmin(10.0, (pts - now) * 1000.0));
  }
  // When decode can't keep up with the clock, it drops the late frame instead
  // of freezing the UI. The audio continues to be delivered normally.
  pthread_mutex_lock(&mu);
  int late = pts + 0.35 < clock_();
  pthread_mutex_unlock(&mu);
  if (late) return;
  uint8_t *dst[4] = { rgba, NULL, NULL, NULL };
  int step[4] = { w * 4, 0, 0, 0 };
  sws_scale(sws, (const uint8_t *const *)f->data, f->linesize,
            0, f->height, dst, step);
  pthread_mutex_lock(&mu);
  memcpy(frame_, rgba, (size_t)w * h * 4);
  frameSeq++;
  ready = 1;
  pthread_mutex_unlock(&mu);
}

static void sendAudio(const AVFrame *f, SwrContext *swr) {
  if (!swr || !audioDev) return;
  int n = (int)av_rescale_rnd(swr_get_delay(swr, f->sample_rate) + f->nb_samples,
                               48000, f->sample_rate, AV_ROUND_UP);
  if (n < 1 || n > 48000 * 2) return;
  uint8_t *pcm = av_malloc((size_t)n * 4);
  if (!pcm) return;
  uint8_t *out2[1] = { pcm };
  int made_it = swr_convert(swr, out2, n, (const uint8_t **)f->extended_data,
                         f->nb_samples);
  if (made_it > 0) {
    int volume = atomic_load(&volumePct);
    if (volume < 100) {
      int16_t *samples = (int16_t *)pcm;
      for (int i = 0; i < made_it * 2; i++)
        samples[i] = (int16_t)((int)samples[i] * volume / 100);
    }
    while (!atomic_load(&stopThread) && SDL_GetQueuedAudioSize(audioDev) > 48000 * 4 / 2) {
      int state = control();
      if (state == 1 || (state == 2 && !ready)) break;
      SDL_Delay(10);
    }
    if (control() != 1 && !atomic_load(&stopThread))
      SDL_QueueAudio(audioDev, pcm, (Uint32)made_it * 4);
  }
  av_free(pcm);
}

static void *decode(void *u) {
  (void)u;
  AVFormatContext *fmt = avformat_alloc_context();
  AVCodecContext *vc = NULL, *ac = NULL, *sc = NULL;
  AVFrame *frame = NULL;
  AVPacket *pkt = NULL;
  struct SwsContext *sws = NULL;
  SwrContext *swr = NULL;
  unsigned char *rgba = NULL;
  int vi = -1, ai = -1, si = -1, ow = 0, oh = 0, rc;
  double discardBefore = 0.0;
  AVDictionary *options = NULL;
  if (!fmt) { error("alocar", AVERROR(ENOMEM)); goto end_pos; }
  fmt->interrupt_callback.callback = interrupt;
  av_dict_set(&options, "rw_timeout", "10000000", 0);
  headersFfmpeg(&options);
  rc = avformat_open_input(&fmt, address, NULL, &options);
  av_dict_free(&options);
  if (rc < 0) { error("abrir fonte", rc); goto end_pos; }
  rc = avformat_find_stream_info(fmt, NULL);
  if (rc < 0) { error("ler faixas", rc); goto end_pos; }
  listSubtitles(fmt);
  vi = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  if (vi < 0 || !(vc = openCodec(fmt->streams[vi]))) {
    error("video indisponivel", vi < 0 ? vi : AVERROR_DECODER_NOT_FOUND);
    goto end_pos;
  }
  ai = listAudio(fmt,av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0));
  if (ai >= 0) ac = openCodec(fmt->streams[ai]);
  if(!ac)ai=-1;
  atomic_store(&audioRequest,ai);audioConfirm(ai);
  ow = vc->width; oh = vc->height;
  if (ow < 1 || oh < 1) { error("dimensoes", AVERROR_INVALIDDATA); goto end_pos; }
  // Left halfway through opening: the format is still unknown, and
  // sws_getContext aborts the whole program on it.
  if (vc->pix_fmt == AV_PIX_FMT_NONE) { error("pix_fmt", AVERROR_INVALIDDATA); goto end_pos; }
  double scale = fmin(1.0, fmin(1920.0 / ow, 1080.0 / oh));
  int rw = (int)(ow * scale), rh = (int)(oh * scale);
  if (rw < 1) rw = 1;
  if (rh < 1) rh = 1;
  sws = sws_getContext(ow, oh, vc->pix_fmt, rw, rh, AV_PIX_FMT_RGBA,
                       SWS_BILINEAR, NULL, NULL, NULL);
  rgba = av_malloc((size_t)rw * rh * 4);
  frame = av_frame_alloc(); pkt = av_packet_alloc();
  if (!sws || !rgba || !frame || !pkt) { error("buffers", AVERROR(ENOMEM)); goto end_pos; }
  if (ac) {
    SDL_AudioSpec want = {0};
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2;
    want.samples = 4096;
    audioDev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (audioDev) {
      swr=convertAudio(ac);
      SDL_PauseAudioDevice(audioDev, 0);
    }
  }
  pthread_mutex_lock(&mu);
  frame_ = malloc((size_t)rw * rh * 4);
  frameW = rw; frameH = rh;
  width = ow; height_px = oh;
  duration = fmt->duration > 0 ? (double)fmt->duration / AV_TIME_BASE : 0;
  baseMs = SDL_GetTicks64();
  pthread_mutex_unlock(&mu);
  if (!frame_) { error("quadro", AVERROR(ENOMEM)); goto end_pos; }

  while (!atomic_load(&stopThread)) {
    int wanted=atomic_load(&audioRequest);
    if(wanted!=ai) {
      AVCodecContext *next=wanted>=0 && wanted<(int)fmt->nb_streams?openCodec(fmt->streams[wanted]):NULL;
      SwrContext *resampler=next?convertAudio(next):NULL;
      if(next && resampler) {
        avcodec_free_context(&ac);swr_free(&swr);ac=next;swr=resampler;ai=wanted;
        if(audioDev)SDL_ClearQueuedAudio(audioDev);
        audioConfirm(ai);
      } else {avcodec_free_context(&next);swr_free(&resampler);atomic_store(&audioRequest,ai);}
    }
    int doesSeek = 0; double target = 0;
    pthread_mutex_lock(&mu);
    if (seekPending) {
      doesSeek = 1; target = seekSec; seekPending = 0;
    }
    pthread_mutex_unlock(&mu);
    if (doesSeek) {
      int64_t ts = (int64_t)(target / av_q2d(fmt->streams[vi]->time_base));
      if (fmt->streams[vi]->start_time != AV_NOPTS_VALUE)
        ts += fmt->streams[vi]->start_time;
      if (av_seek_frame(fmt, vi, ts, AVSEEK_FLAG_BACKWARD) >= 0) {
        avcodec_flush_buffers(vc);
        if (ac) avcodec_flush_buffers(ac);
        if (sc) avcodec_flush_buffers(sc);
        if (audioDev) SDL_ClearQueuedAudio(audioDev);
        discardBefore = target - 0.03;
        pthread_mutex_lock(&mu);
        subNCues = 0;
        pthread_mutex_unlock(&mu);
      }
      continue;
    }
    if (control() == 2 && ready) { SDL_Delay(10); continue; }
    rc = av_read_frame(fmt, pkt);
    if (rc < 0) {
      if (rc == AVERROR(EAGAIN)) { SDL_Delay(10); continue; }
      if (rc != AVERROR_EOF && !atomic_load(&stopThread)) error("ler fluxo", rc);
      else if (!atomic_load(&stopThread)) {
        while (audioDev && SDL_GetQueuedAudioSize(audioDev) && !atomic_load(&stopThread))
          SDL_Delay(20);
        pthread_mutex_lock(&mu);
        finished = 1;
        if (duration > 0) baseSec = duration;
        pthread_mutex_unlock(&mu);
      }
      break;
    }
    { int chosen = atomic_load(&subStreamSelected);
      if (chosen != si) {
        avcodec_free_context(&sc);
        si = chosen;
        if (si >= 0 && si < (int)fmt->nb_streams) sc = openCodec(fmt->streams[si]);
      }
    }
    if (pkt->stream_index == si && sc) {
      AVSubtitle sub = {0};
      int received = 0;
      if (avcodec_decode_subtitle2(sc, &sub, &received, pkt) >= 0 && received)
        publishSubtitle(&sub, pkt, fmt->streams[si], si);
      avsubtitle_free(&sub);
      av_packet_unref(pkt);
      continue;
    }
    AVCodecContext *ctx = pkt->stream_index == vi ? vc :
                          pkt->stream_index == ai ? ac : NULL;
    if (ctx && avcodec_send_packet(ctx, pkt) >= 0) {
      while (!atomic_load(&stopThread) && avcodec_receive_frame(ctx, frame) == 0) {
        double pts = instantFrame(frame, fmt->streams[pkt->stream_index]);
        if (pts >= 0 && pts + (ctx == ac && frame->sample_rate > 0
                                  ? (double)frame->nb_samples / frame->sample_rate : 0)
                        < discardBefore) {
          av_frame_unref(frame);
          continue;
        }
        if (ctx == vc)
          publishFrame(frame, fmt->streams[vi], sws, rgba, rw, rh);
        else sendAudio(frame, swr);
        av_frame_unref(frame);
        if (control() == 1) break;
      }
    }
    av_packet_unref(pkt);
  }
end_pos:
  if (audioDev) { SDL_CloseAudioDevice(audioDev); audioDev = 0; }
  swr_free(&swr);
  sws_freeContext(sws);
  av_free(rgba);
  av_frame_free(&frame);
  av_packet_free(&pkt);
  avcodec_free_context(&vc);
  avcodec_free_context(&ac);
  avcodec_free_context(&sc);
  avformat_close_input(&fmt);
  return NULL;
}

int mac_video_start(void) {
  if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) &&
      SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
    fprintf(stderr, "[video Mac] audio: %s\n", SDL_GetError());
  return 1;
}

void mac_video_stop(void) {
  atomic_store(&stopThread, 1);
  if (threadLive) { pthread_join(thread, NULL); threadLive = 0; }
  pthread_mutex_lock(&mu);
  active = ready = failed = finished = paused = 0;
  width = height_px = frameW = frameH = 0;
  duration = baseSec = 0;
  frameSeq = frameSent = 0;
  seekPending = 0;
  nSub = subNCues = nAudio = 0; subCurrent = audioCurrent = -1;
  atomic_store(&audioRequest,-1);atomic_store(&audioApplied,-1);
  atomic_store(&subStreamSelected, -1);
  free(frame_); frame_ = NULL;
  pthread_mutex_unlock(&mu);
  if (texture && SDL_GL_GetCurrentContext()) {
    gfx_tex_forget(texture);
    glDeleteTextures(1, &texture);
  }
  texture = 0; texW = texH = 0;
  free(upload); upload = NULL; uploadSize = 0;
}

int mac_video_play(const char *url, const char *headers) {
  mac_video_stop();
  if (!url || !*url) return 0;
  mac_video_start();
  snprintf(address, sizeof address, "%s", url);
  snprintf(cabs, sizeof cabs, "%s", headers ? headers : "");
  atomic_store(&stopThread, 0);
  pthread_mutex_lock(&mu);
  active = 1;
  dest = (Rect){0, 0, 1920, 1080};
  crop = (Rect){0, 0, 0, 0};
  pthread_mutex_unlock(&mu);
  if (pthread_create(&thread, NULL, decode, NULL) != 0) {
    pthread_mutex_lock(&mu); active = 0; failed = 1; pthread_mutex_unlock(&mu);
    return 0;
  }
  threadLive = 1;
  return 1;
}

void mac_video_pump(void) {}
void mac_video_pause(int p) {
  pthread_mutex_lock(&mu);
  if (!!p != paused) {
    if (p) baseSec = clock_();
    else baseMs = SDL_GetTicks64();
    paused = !!p;
  }
  pthread_mutex_unlock(&mu);
}
void mac_video_volume(int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  atomic_store(&volumePct, pct);
}

void mac_video_prefer_audio(const char *language) {
  snprintf(audioPreferred,sizeof audioPreferred,"%s",language?language:"");
}
int mac_video_n_audio(void) {pthread_mutex_lock(&mu);int n=nAudio;pthread_mutex_unlock(&mu);return n;}
const VideoTrack *mac_video_audio(int i) {
  static _Thread_local VideoTrack copy;const VideoTrack *r=NULL;
  pthread_mutex_lock(&mu);if(i>=0 && i<nAudio){copy=audioTracks[i];r=&copy;}pthread_mutex_unlock(&mu);return r;
}
int mac_video_audio_current(void) {pthread_mutex_lock(&mu);int i=audioCurrent;pthread_mutex_unlock(&mu);return i;}
void mac_video_choose_audio(int i) {
  pthread_mutex_lock(&mu);
  if(i>=0 && i<nAudio && audioCurrent!=i) {
    seekSec=clock_();seekPending=1;
    /* Switching decoders seeks to the same media position, including paused
     * playback, rather than continuing at the demuxer's lookahead position. */
    atomic_store(&audioRequest,audioStreams[i]);
  }
  pthread_mutex_unlock(&mu);
}

int mac_video_n_subtitle(void) {
  pthread_mutex_lock(&mu);
  int n = nSub;
  pthread_mutex_unlock(&mu);
  return n;
}

const VideoTrack *mac_video_subtitle(int i) {
  pthread_mutex_lock(&mu);
  const VideoTrack *f = i >= 0 && i < nSub ? &subTracks[i] : NULL;
  pthread_mutex_unlock(&mu);
  return f;
}

int mac_video_subtitle_current(void) {
  pthread_mutex_lock(&mu);
  int i = subCurrent;
  pthread_mutex_unlock(&mu);
  return i;
}

void mac_video_choose_subtitle(int i) {
  pthread_mutex_lock(&mu);
  if (i < 0 || i >= nSub) i = -1;
  subCurrent = i;
  subNCues = 0;
  atomic_store(&subStreamSelected, i < 0 ? -1 : subStreams[i]);
  pthread_mutex_unlock(&mu);
}

int mac_video_subtitle_native(char *dst, int size) {
  size_t n = 0;
  if (!dst || size < 2) return 0;
  dst[0] = 0;
  pthread_mutex_lock(&mu);
  if (subCurrent >= 0 && active) {
    double now = clock_();
    for (int i = 0; i < subNCues; i++) {
      const SubCueMac *c = &subCues[i];
      if (now < c->start || now >= c->end_pos) continue;
      if (n && n + 1 < (size_t)size) dst[n++] = '\n';
      if (n + 1 >= (size_t)size) break;
      snprintf(dst + n, (size_t)size - n, "%s", c->text);
      n = strlen(dst);
    }
  }
  pthread_mutex_unlock(&mu);
  return n > 0;
}
void mac_video_fetch(double s) {
  pthread_mutex_lock(&mu);
  if (s < 0) s = 0;
  if (duration > 0 && s > duration) s = duration;
  seekSec = s; seekPending = 1;
  baseSec = s; baseMs = SDL_GetTicks64(); finished = 0;
  pthread_mutex_unlock(&mu);
}
void mac_video_window(int x, int y, int w, int h) {
  pthread_mutex_lock(&mu);
  dest = (Rect){x,y,w,h}; crop = (Rect){0,0,0,0};
  frameSent = 0;
  pthread_mutex_unlock(&mu);
}
void mac_video_window_source(int sx, int sy, int sw, int sh,
                            int dx, int dy, int dw, int dh) {
  pthread_mutex_lock(&mu);
  dest = (Rect){dx,dy,dw,dh}; crop = (Rect){sx,sy,sw,sh};
  frameSent = 0;
  pthread_mutex_unlock(&mu);
}

// SDL's OpenGL lives on the main thread. Cropping here allows reusing
// GFX_SNAP and the same aspect/zoom rectangles sent by the TV's player.
void mac_video_draw(void) { mac_video_draw_alpha(1.0f); }
void mac_video_draw_alpha(float a) {
  Rect d, c;
  int fw, fh, x, y, w, h, changed;
  pthread_mutex_lock(&mu);
  if (!frame_ || !ready) { pthread_mutex_unlock(&mu); return; }
  d = dest; c = crop; fw = frameW; fh = frameH;
  if (c.w > 0 && c.h > 0 && width > 0 && height_px > 0) {
    x = (int)((double)c.x * fw / width);
    y = (int)((double)c.y * fh / height_px);
    w = (int)((double)c.w * fw / width);
    h = (int)((double)c.h * fh / height_px);
  } else { x = y = 0; w = fw; h = fh; }
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x >= fw) x = fw - 1;
  if (y >= fh) y = fh - 1;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (x + w > fw) w = fw - x;
  if (y + h > fh) h = fh - y;
  changed = frameSent != frameSeq || texW != w || texH != h;
  if (changed) {
    size_t size = (size_t)w * h * 4;
    if (uploadSize < size) {
      unsigned char *new_one = realloc(upload, size);
      if (!new_one) { pthread_mutex_unlock(&mu); return; }
      upload = new_one; uploadSize = size;
    }
    for (int line = 0; line < h; line++)
      memcpy(upload + (size_t)line * w * 4,
             frame_ + ((size_t)(y + line) * fw + x) * 4, (size_t)w * 4);
    frameSent = frameSeq;
  }
  pthread_mutex_unlock(&mu);
  if (d.w <= 0 || d.h <= 0) return;
  if (!texture) {
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    gfx_tex_forget(0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  if (changed) {
    glBindTexture(GL_TEXTURE_2D, texture);
    gfx_tex_forget(0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (texW != w || texH != h) {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA,
                   GL_UNSIGNED_BYTE, upload);
      texW = w; texH = h;
    } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h,
                           GL_RGBA, GL_UNSIGNED_BYTE, upload);
  }
  gfx_rect((GfxRect){d.x,d.y,d.w,d.h}, texture, GFX_SNAP,
           0, 0, 0, 0, 0, 0, 0, a);
}

// tools/walk: the source dies in the middle, as when the TV gives the decoder to another app.
void mac_video_break(void) {
  pthread_mutex_lock(&mu);
  if (active) { baseSec = clock_(); paused = 1; failed = 1; }
  pthread_mutex_unlock(&mu);
}
double mac_video_pos(void) { pthread_mutex_lock(&mu); double v=clock_(); pthread_mutex_unlock(&mu); return v; }
double mac_video_duration(void) { pthread_mutex_lock(&mu); double v=duration; pthread_mutex_unlock(&mu); return v; }
int mac_video_playing(void) { pthread_mutex_lock(&mu); int v=ready&&!paused&&!failed&&!finished; pthread_mutex_unlock(&mu); return v; }
int mac_video_ready(void) { pthread_mutex_lock(&mu); int v=ready; pthread_mutex_unlock(&mu); return v; }
int mac_video_active(void) { pthread_mutex_lock(&mu); int v=active&&!failed; pthread_mutex_unlock(&mu); return v; }
int mac_video_failed(void) { pthread_mutex_lock(&mu); int v=failed; pthread_mutex_unlock(&mu); return v; }
int mac_video_finished(void) { pthread_mutex_lock(&mu); int v=finished; pthread_mutex_unlock(&mu); return v; }
int mac_video_width(void) { pthread_mutex_lock(&mu); int v=width; pthread_mutex_unlock(&mu); return v; }
int mac_video_height(void) { pthread_mutex_lock(&mu); int v=height_px; pthread_mutex_unlock(&mu); return v; }

#endif
