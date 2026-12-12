#include <stdio.h>
#include <errno.h>
#include <assert.h>
#include <sys/statvfs.h>
static int crashWrite, crashClose, downloads;
static size_t writeTest(const void *p, size_t a, size_t b, FILE *f) {
  if (crashWrite) { int e = crashWrite; crashWrite = 0; errno = e; return 0; }
  return fwrite(p, a, b, f);
}
static int closeTest(FILE *f) {
  int r = fclose(f);
  if (crashClose) { crashClose = 0; errno = ENOSPC; return EOF; }
  return r;
}
#define fwrite writeTest
#define fclose closeTest
#define net_download_bin netTest
#include "../src/tex_cache.c"
#undef fwrite
#undef fclose
#undef net_download_bin
char *netTest(const char *url, int timeout, long *n) {
  unsigned char *b = calloc(1, 1024);
  (void)url; (void)timeout;
  if (strstr(url, "nao-webp")) {
    memcpy(b, "RIFF", 4); memcpy(b + 8, "NOPE", 4);
  } else { b[0] = 0xff; b[1] = 0xd8; }
  *n = 1024; downloads++; return (char *)b;
}
static void create(const char *dir, const char *name_str, time_t use) {
  char p[1024]; struct utimbuf t = {use, use};
  snprintf(p, sizeof p, "%s/%s", dir, name_str);
  FILE *f = fopen(p, "wb"); assert(f);
  assert(ftruncate(fileno(f), 1024) == 0); assert(!fclose(f)); assert(!utime(p, &t));
}
static int exists(const char *dir, const char *name_str) {
  char p[1024]; snprintf(p, sizeof p, "%s/%s", dir, name_str); return access(p, F_OK) == 0;
}
static int protected(const char *p, void *ctx) { (void)ctx; return strstr(p, "00000000.jpg") != NULL; }
int main(void) {
  char dir[] = "/tmp/nuvio-texdisco-XXXXXX", name_str[32], dst[600], tmp[640];
  long total = 700 * 1024;
  assert(mkdtemp(dir));
  assert(NV_CACHE_DISK_MAX <= 512L * 1024 * 1024);
  for (int i=0; i<700; i++) { snprintf(name_str,sizeof name_str,"%08x.jpg",i); create(dir,name_str,1000+i); }
  create(dir,"ajustes.txt",1); create(dir,"0000ffff.jpg.parcial",1);
  snprintf(tmp,sizeof tmp,"%s/0000eeee.jpg",dir); assert(!symlink("ajustes.txt",tmp));
  assert(nv_cache_prune(dir,&total,0,100*1024,0,0,protected,NULL)==625);
  assert(total==75*1024 && exists(dir,"00000000.jpg") && exists(dir,"000002bb.jpg"));
  assert(!exists(dir,"00000001.jpg") && exists(dir,"ajustes.txt") && exists(dir,"0000ffff.jpg.parcial"));
  struct stat st; assert(!lstat(tmp,&st) && S_ISLNK(st.st_mode));
  puts("ok: more than 512 files, oldest first, protects in use/data/partial/symlinks");
  struct statvfs fs; assert(!statvfs(dir,&fs));
  uint64_t fallback=(uint64_t)fs.f_bavail*fs.f_frsize+4096;
  assert(nv_cache_prune(dir,&total,0,512*1024,fallback,0,protected,NULL)>=4);
  puts("ok: espaco livre dispara poda mesmo abaixo do teto");
  snprintf(dirCache,sizeof dirCache,"%s",dir); cacheDiskBytes=total;
  crashWrite=ENOSPC;
  assert(ensureLocal("https://teste/primeira.jpg",dst,sizeof dst,NULL,NULL));
  assert(downloads==1 && !stat(dst,&st) && st.st_size==1024);
  assert(ensureLocal("https://teste/primeira.jpg",dst,sizeof dst,NULL,NULL) && downloads==1);
  snprintf(tmp,sizeof tmp,"%s.parcial",dst); assert(access(tmp,F_OK)!=0);
  puts("ok: ENOSPC retries without another download; complete file and cache reused");
  crashClose=1;
  assert(ensureLocal("https://teste/segunda.jpg",dst,sizeof dst,NULL,NULL) && downloads==2);
  puts("ok: ENOSPC no fclose tambem recupera");
  crashWrite=EACCES;
  assert(!ensureLocal("https://teste/terceira.jpg",dst,sizeof dst,NULL,NULL) && downloads==3);
  assert(access(dst,F_OK)!=0); snprintf(tmp,sizeof tmp,"%s.parcial",dst); assert(access(tmp,F_OK)!=0);
  puts("ok: permission error doesn't promote the file or erase the cache to retry");
  assert(!ensureLocal("https://teste/nao-webp.bin",dst,sizeof dst,NULL,NULL));
  assert(downloads==4 && access(dst,F_OK)!=0);
  puts("ok: RIFF that doesn't declare WEBP doesn't enter the cache");
  /* Simulates the item delivered for decode: it cannot be pruned in that interval. */
  mtx=SDL_CreateMutex(); assert(mtx); nMax=1;
  snprintf(items[0].path_str,sizeof items[0].path_str,"https://teste/em-uso.jpg");
  items[0].state=PENDING; nameOfCache(items[0].path_str,dst,sizeof dst);
  assert(diskProtected(dst,NULL)); items[0].state=READY; assert(!diskProtected(dst,NULL));
  SDL_DestroyMutex(mtx); mtx=NULL;
  puts("ok: protege arquivos entre rede e decode");
  // The counter is read by the drawing thread on each report. Holding the write
  // queue's lock (discoMtx ceased to exist on 22/09/2026) must still allow
  // reading the last sample.
  cacheDiskBytes = 123456;
  publishCacheDisk();
  assert(pthread_mutex_lock(&gravMtx) == 0);
  assert(tex_cache_disk_bytes() == 123456);
  assert(pthread_mutex_unlock(&gravMtx) == 0);
  puts("ok: cache getter doesn't wait for the write lock");
  DIR *d=opendir(dir); struct dirent *e;
  while ((e=readdir(d))) { if(e->d_name[0]=='.')continue; snprintf(tmp,sizeof tmp,"%s/%s",dir,e->d_name); unlink(tmp); }
  closedir(d); assert(!rmdir(dir));
  return 0;
}
