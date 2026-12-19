/* mjpegd - USB webcam MJPEG HTTP server for OctoPrint.
 * This kernel was built with CONFIG_MEDIA_USB_SUPPORT unset, so there is no
 * /dev/videoN for the webcam.  libuvc drives it from userspace instead.
 * Serves several clients at once from one shared frame buffer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <libuvc/libuvc.h>

#define PORT 8080
#define WIDTH 640
#define HEIGHT 480
#define FPS 15

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cond = PTHREAD_COND_INITIALIZER;
static unsigned char *g_frame = NULL;
static size_t g_len = 0;
static unsigned long g_seq = 0;
static time_t g_last = 0;

static void on_frame(uvc_frame_t *f, void *p) {
  (void)p;
  unsigned char *d = f->data;
  size_t n = f->data_bytes, k;
  int soi = -1, eoi = -1;
  for (k = 0; k + 1 < n; k++) if (d[k] == 0xff && d[k+1] == 0xd8) { soi = (int)k; break; }
  if (soi < 0) return;
  for (k = n - 1; k > (size_t)soi; k--) if (d[k-1] == 0xff && d[k] == 0xd9) { eoi = (int)(k - 1); break; }
  if (eoi <= soi) return;
  size_t flen = (size_t)(eoi + 2 - soi);

  pthread_mutex_lock(&lock);
  unsigned char *nb = realloc(g_frame, flen);
  if (nb) {
    memcpy(nb, d + soi, flen);
    g_frame = nb; g_len = flen; g_seq++; g_last = time(NULL);
    pthread_cond_broadcast(&cond);
  }
  pthread_mutex_unlock(&lock);
}

static int send_all(int fd, const void *buf, size_t len) {
  const char *p = buf;
  while (len) {
    ssize_t w = send(fd, p, len, MSG_NOSIGNAL);
    if (w <= 0) return -1;
    p += w; len -= (size_t)w;
  }
  return 0;
}

typedef struct { int fd; } client_t;

static void *client_main(void *arg) {
  int fd = ((client_t *)arg)->fd;
  free(arg);

  char req[2048];
  ssize_t n = recv(fd, req, sizeof req - 1, 0);
  if (n <= 0) { close(fd); return NULL; }
  req[n] = 0;

  char path[512] = "/";
  if (sscanf(req, "%*s %511s", path) != 1) { close(fd); return NULL; }

  if (strncmp(path, "/snapshot", 9) == 0) {
    pthread_mutex_lock(&lock);
    size_t len = g_len;
    unsigned char *tmp = len ? malloc(len) : NULL;
    if (tmp) memcpy(tmp, g_frame, len);
    pthread_mutex_unlock(&lock);
    if (!tmp) {
      const char *e = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 11\r\nConnection: close\r\n\r\nno frames\r\n";
      send_all(fd, e, strlen(e)); close(fd); return NULL;
    }
    char hdr[256];
    int hl = snprintf(hdr, sizeof hdr,
      "HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n"
      "Cache-Control: no-store, no-cache, must-revalidate\r\nConnection: close\r\n\r\n", len);
    send_all(fd, hdr, (size_t)hl);
    send_all(fd, tmp, len);
    free(tmp);
    close(fd);
    return NULL;
  }

  if (strncmp(path, "/stream", 7) == 0) {
    const char *hdr =
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: multipart/x-mixed-replace; boundary=frameboundary\r\n"
      "Cache-Control: no-store, no-cache, must-revalidate, max-age=0\r\n"
      "Pragma: no-cache\r\n"
      "Connection: close\r\n\r\n";
    if (send_all(fd, hdr, strlen(hdr)) < 0) { close(fd); return NULL; }
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

    unsigned long seen = 0;
    while (1) {
      pthread_mutex_lock(&lock);
      /* wait for a frame newer than the last one we sent */
      while (g_seq == seen) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += 5;
        if (pthread_cond_timedwait(&cond, &lock, &ts) != 0) break;
      }
      unsigned char *tmp = NULL;
      size_t len = 0;
      if (g_seq != seen && g_len) {
        tmp = malloc(g_len);
        if (tmp) { memcpy(tmp, g_frame, g_len); len = g_len; seen = g_seq; }
      }
      pthread_mutex_unlock(&lock);
      if (!tmp) {
        if (seen != 0) { /* stalled camera: drop the client rather than hang */ }
        continue;
      }
      char ph[160];
      int pl = snprintf(ph, sizeof ph,
        "--frameboundary\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n", len);
      if (send_all(fd, ph, (size_t)pl) < 0 || send_all(fd, tmp, len) < 0 ||
          send_all(fd, "\r\n", 2) < 0) { free(tmp); break; }
      free(tmp);
    }
    close(fd);
    return NULL;
  }

  if (strncmp(path, "/status", 7) == 0) {
    char body[256];
    pthread_mutex_lock(&lock);
    int bl = snprintf(body, sizeof body,
      "{\"frames\":%lu,\"last_frame_age_s\":%ld,\"bytes\":%zu,\"online\":%s}\n",
      g_seq, (long)(g_last ? time(NULL) - g_last : -1), g_len,
      (g_last && time(NULL) - g_last < 5) ? "true" : "false");
    pthread_mutex_unlock(&lock);
    char hdr[256];
    int hl = snprintf(hdr, sizeof hdr,
      "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", bl);
    send_all(fd, hdr, (size_t)hl); send_all(fd, body, (size_t)bl); close(fd); return NULL;
  }

  const char *page =
    "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
    "<html><body style='margin:0;background:#111'>"
    "<img src='/stream' style='width:100%'>"
    "<p style='color:#ccc;font-family:sans-serif;padding:6px'>"
    "Orca 4.1 camera &mdash; /stream &nbsp; /snapshot &nbsp; /status</p></body></html>";
  send_all(fd, page, strlen(page));
  close(fd);
  return NULL;
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);

  uvc_context_t *ctx; uvc_device_t *dev; uvc_device_handle_t *devh;
  uvc_stream_ctrl_t ctrl; uvc_error_t res;

  res = uvc_init(&ctx, NULL);
  if (res < 0) { fprintf(stderr, "uvc_init: %s\n", uvc_strerror(res)); return 1; }
  res = uvc_find_device(ctx, &dev, 0x05a9, 0x2643, NULL);
  if (res < 0) { fprintf(stderr, "camera not found: %s\n", uvc_strerror(res)); return 2; }
  res = uvc_open(dev, &devh);
  if (res < 0) { fprintf(stderr, "uvc_open: %s\n", uvc_strerror(res)); return 3; }
  res = uvc_get_stream_ctrl_format_size(devh, &ctrl, UVC_FRAME_FORMAT_MJPEG, WIDTH, HEIGHT, FPS);
  if (res < 0) { fprintf(stderr, "ctrl: %s\n", uvc_strerror(res)); return 4; }
  res = uvc_start_streaming(devh, &ctrl, on_frame, NULL, 0);
  if (res < 0) { fprintf(stderr, "streaming: %s\n", uvc_strerror(res)); return 5; }
  fprintf(stderr, "camera streaming %dx%d@%d\n", WIDTH, HEIGHT, FPS);

  int srv = socket(AF_INET, SOCK_STREAM, 0);
  if (srv < 0) { perror("socket"); return 6; }
  int one = 1;
  setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET; a.sin_port = htons(PORT);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (bind(srv, (struct sockaddr *)&a, sizeof a) < 0) { perror("bind"); return 7; }
  if (listen(srv, 32) < 0) { perror("listen"); return 8; }
  fprintf(stderr, "listening on 127.0.0.1:%d\n", PORT);

  while (1) {
    int fd = accept(srv, NULL, NULL);
    if (fd < 0) { if (errno == EINTR) continue; break; }
    client_t *c = malloc(sizeof *c);
    if (!c) { close(fd); continue; }
    c->fd = fd;
    pthread_t th;
    if (pthread_create(&th, NULL, client_main, c) != 0) { free(c); close(fd); continue; }
    pthread_detach(th);
  }
  return 0;
}
