// See phone_link.sh. This thread is the app (take, answer); the phones are sockets.
#define _GNU_SOURCE
#include "phone_link.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
static const PhoneWords WORDS = { "A <title>", "How & why", "place", "Send", "Refused", "Saved", "Bye", "Gone" };
static char host[64], path[32], got[16384];
static int port;

static void nap(int ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; nanosleep(&t, NULL); }
static int dial(void) {
  struct sockaddr_in a; struct timeval t = { 5, 0 }; int fd = socket(AF_INET, SOCK_STREAM, 0);
  memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port);
  inet_pton(AF_INET, host, &a.sin_addr);
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
  return fd;
}
static void says(int fd, const char *s) { CHECK(send(fd, s, strlen(s), MSG_NOSIGNAL) == (ssize_t)strlen(s)); }
static const char *hears(int fd) {
  size_t n = 0; ssize_t k;
  while (n < sizeof got - 1 && (k = recv(fd, got + n, sizeof got - 1 - n, 0)) > 0) n += (size_t)k;
  got[n] = 0; close(fd);
  return got;
}
static const char *asks(const char *method, const char *at) {
  char r[600]; int fd = dial(); CHECK(fd >= 0);
  snprintf(r, sizeof r, "%s %s HTTP/1.1\r\nHost: tv\r\nUser-Agent: phone\r\n\r\n", method, at);
  says(fd, r);
  return hears(fd);
}
static int sends(const char *body) {
  char r[8000]; int fd = dial(); CHECK(fd >= 0);
  snprintf(r, sizeof r, "POST /%s HTTP/1.1\r\nHost: tv\r\ncontent-length: %zu\r\n\r\n%s", path, strlen(body), body);
  says(fd, r);
  return fd;
}
static void takes(const char *expected, int accepted) {
  char t[PHONE_TEXT_MAX]; int i;
  for (i = 0; i < 300 && !phone_link_take(t, sizeof t); i++) nap(10);
  CHECK(i < 300);
  if (strcmp(t, expected)) { printf("got \"%s\", expected \"%s\"\n", t, expected); exit(1); }
  CHECK(!phone_link_take(t, sizeof t));          // once
  phone_link_answer(accepted);
}
static void opens(void) {
  CHECK(phone_link_start(&WORDS));
  CHECK(sscanf(phone_link_address(), "http://%63[0-9.]:%d/%31s", host, &port, path) == 3);
  CHECK(strlen(path) == 8);
}

int main(void) {
  char at[64], was[32], big[6600]; int a, b, quietOnes[12];
  CHECK(!strcmp(phone_link_address(), ""));
  opens(); snprintf(at, sizeof at, "/%s", path);
  // The page, with the words as words and not as markup.
  CHECK(!phone_link_visited());
  CHECK(!strncmp(asks("HEAD", at), "HTTP/1.1 200", 12) && !strstr(got, "<form")); CHECK(!phone_link_visited());
  CHECK(!strncmp(asks("GET", at), "HTTP/1.1 200", 12));
  CHECK(strstr(got, "A &lt;title>") && strstr(got, "How &amp; why") && strstr(got, "<form") && strstr(got, "</html>"));
  CHECK(strstr(got, "no-store")); CHECK(phone_link_visited());
  // Any other address is nobody's, also one that begins like it.
  CHECK(!strncmp(asks("GET", "/"), "HTTP/1.1 404", 12) && strstr(got, "Gone") && !strstr(got, path));
  CHECK(!strncmp(asks("GET", "/favicon.ico"), "HTTP/1.1 404", 12));
  { char more[80]; snprintf(more, sizeof more, "%sx", at); CHECK(!strncmp(asks("GET", more), "HTTP/1.1 404", 12)); }
  CHECK(!strncmp(asks("DELETE", at), "HTTP/1.1 404", 12));
  // A text: refused, then accepted. The phone hears which, and never its own text.
  a = sends("k=first+try%21"); takes("first try!", 0);
  CHECK(strstr(hears(a), "422") && strstr(got, "Refused") && strstr(got, "<form") && !strstr(got, "first"));
  a = sends("x=1&k=caf%C3%A9%0D%0A%3Cb%3E&y=2"); takes("caf\xc3\xa9  <b>", 1);
  CHECK(strstr(hears(a), "200 OK") && strstr(got, "Saved") && !strstr(got, "<form") && !strstr(got, "One more"));
  a = sends("nothing=here"); takes("", 0); hears(a);
  a = sends("k=100%"); takes("100%", 1); hears(a);
  // In pieces, as a slow network brings it.
  a = dial(); says(a, "POST /"); nap(30); says(a, path); says(a, " HTTP/1.1\r\nContent-Le"); nap(30);
  says(a, "ngth: 7\r\n\r\nk=sl"); nap(30); says(a, "owx"); takes("slowx", 1); CHECK(strstr(hears(a), "Saved"));
  // Two phones at once: one after the other, each with its own answer.
  a = sends("k=one"); nap(60); b = sends("k=two"); takes("one", 0); takes("two", 1);
  CHECK(strstr(hears(a), "Refused")); CHECK(strstr(hears(b), "Saved"));
  // A phone that left before its answer does not block the next one.
  a = sends("k=gone"); nap(60); close(a); nap(60);
  a = sends("k=next"); { char t[64]; int i; for (i = 0; i < 300 && !(phone_link_take(t, sizeof t) && !strcmp(t, "next")); i++) { phone_link_answer(0); nap(10); } CHECK(i < 300); }
  phone_link_answer(1); CHECK(strstr(hears(a), "Saved"));
  // Longer than a text may be: cut, not written past the end. Longer than a request may be: hung up on.
  memset(big, 'z', sizeof big); memcpy(big, "k=", 2); big[6000] = 0;
  a = sends(big);
  { char t[PHONE_TEXT_MAX]; int i; for (i = 0; i < 300 && !phone_link_take(t, sizeof t); i++) nap(10);
    CHECK(strlen(t) == PHONE_TEXT_MAX - 1); phone_link_answer(0); hears(a); }
  a = dial(); snprintf(big, sizeof big, "POST %s HTTP/1.1\r\nContent-Length: 99999999999999999999\r\n\r\nk=1", at); says(a, big); CHECK(!*hears(a));
  a = dial(); snprintf(big, sizeof big, "POST %s HTTP/1.1\r\nContent-Length: -5\r\n\r\nk=1", at); says(a, big); CHECK(!*hears(a));
  // Browsers open spare connections and say nothing on them: more than fit, and the page still answers.
  for (int i = 0; i < 12; i++) quietOnes[i] = dial();
  CHECK(!strncmp(asks("GET", at), "HTTP/1.1 200", 12));
  // Closed: nobody listens, and the address is gone. The next one is another.
  snprintf(was, sizeof was, "%s", path);
  phone_link_stop(); phone_link_stop();
  for (int i = 0; i < 12; i++) if (quietOnes[i] >= 0) close(quietOnes[i]);
  CHECK(!*phone_link_address()); CHECK(dial() < 0);
  opens(); CHECK(strcmp(was, path)); snprintf(at, sizeof at, "/%s", was);
  CHECK(!phone_link_visited());
  CHECK(!strncmp(asks("GET", at), "HTTP/1.1 404", 12));
  a = sends("k=bye"); nap(60);                   // closed with a text nobody took
  phone_link_stop(); hears(a);
  // Where several texts are welcome, the page after one that was taken leads back to the box.
  { PhoneWords more = WORDS; more.again = "One more"; CHECK(phone_link_start(&more)); }
  CHECK(sscanf(phone_link_address(), "http://%63[0-9.]:%d/%31s", host, &port, path) == 3);
  a = sends("k=first"); takes("first", 1); hears(a);
  CHECK(strstr(got, "Saved") && strstr(got, "One more") && strstr(got, "href=\"?\""));
  snprintf(at, sizeof at, "/%s?", path);
  CHECK(!strncmp(asks("GET", at), "HTTP/1.1 200", 12) && strstr(got, "<form"));
  phone_link_stop();
  // More than a form: parts under the address, and what is posted to them, however long.
  { PhoneWords more = WORDS; char *b = NULL, *c, whole[80]; size_t n = 300000;
    more.next = "pick"; CHECK(phone_link_start(&more));
    CHECK(sscanf(phone_link_address(), "http://%63[0-9.]:%d/%31s", host, &port, path) == 3);
    snprintf(whole, sizeof whole, "/%s/pick", path);
    CHECK(!strncmp(asks("GET", whole), "HTTP/1.1 404", 12)); CHECK(!phone_link_near());
    phone_link_part("pick", "text/html", strdup("<p>one"), 6); phone_link_part("pick", "text/html", strdup("<p>two"), 6);
    CHECK(!strncmp(asks("GET", whole), "HTTP/1.1 200", 12) && strstr(got, "text/html") && strstr(got, "<p>two") && strstr(got, "script-src 'self'")); CHECK(phone_link_near());
    CHECK(!strncmp(asks("HEAD", whole), "HTTP/1.1 200", 12) && !strstr(got, "<p>"));
    snprintf(whole, sizeof whole, "/%s/pic", path); CHECK(!strncmp(asks("GET", whole), "HTTP/1.1 404", 12));
    snprintf(whole, sizeof whole, "/%s/", path); CHECK(!strncmp(asks("GET", whole), "HTTP/1.1 404", 12));
    a = sends("k=first"); takes("first", 1);
    snprintf(whole, sizeof whole, "Location: /%s/pick\r\n", path); CHECK(strstr(hears(a), "303 See Other") && strstr(got, whole));
    CHECK(!phone_link_sent(&b));
    c = malloc(n + 200); a = dial();
    for (int round = 0; round < 2; round++) {            // the newest one counts
      int h = snprintf(c, 200, "POST /%s/f HTTP/1.1\r\nContent-Length: %zu\r\n\r\n", path, n), k;
      memset(c + h, round ? 'b' : 'a', n); c[(size_t)h + n] = 0;
      if (round) a = dial();
      for (size_t at_ = 0, all = (size_t)h + n; at_ < all; at_ += (size_t)k) { k = (int)send(a, c + at_, all - at_, MSG_NOSIGNAL); CHECK(k > 0); }
      CHECK(!strncmp(hears(a), "HTTP/1.1 204", 12)); }
    CHECK(phone_link_sent(&b) && strlen(b) == n && b[0] == 'b' && b[n - 1] == 'b'); free(b); CHECK(!phone_link_sent(&b));
    a = dial(); snprintf(c, 200, "POST /%s/f HTTP/1.1\r\nContent-Length: 9000000\r\n\r\nx", path); says(a, c); CHECK(!*hears(a));
    a = dial(); snprintf(c, 200, "POST /%s HTTP/1.1\r\nContent-Length: 300000\r\n\r\nk=x", path); says(a, c); CHECK(!*hears(a));
    free(c); phone_link_stop(); CHECK(!phone_link_near()); }
  puts("phone link: ok");
  return 0;
}
