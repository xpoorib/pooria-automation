/* Linux desktop backend: X11 + XTEST, loaded with dlopen so that the binary
 * runs (without desktop features) on machines that have no X libraries.
 * Declarations below mirror the stable Xlib ABI; no X headers are needed. */
#if !defined(_WIN32) && !defined(__APPLE__)
#define _GNU_SOURCE
#include "pa.h"

#include <dlfcn.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

typedef unsigned long XID;
typedef struct _XDisplay Display;
typedef struct { int type; Display *display; XID resourceid; unsigned long serial; unsigned char error_code, request_code, minor_code; } XErrorEvent;
typedef struct { int x, y, width, height, border_width, depth; void *visual; XID root; int klass, bit_gravity, win_gravity, backing_store; unsigned long bp, bpx; int save_under; XID colormap; int map_installed, map_state; long all, your, dont; int override_redirect; void *screen; } XWindowAttributes;
typedef struct { int type; unsigned long serial; int send_event; Display *display; XID window; XID message_type; int format; long l[5]; } XClientMessageEvent;
typedef struct { int type; unsigned long serial; int send_event; Display *display; XID owner, requestor; XID selection, target, property; unsigned long time; } XSelectionRequestEvent;
typedef struct { int type; unsigned long serial; int send_event; Display *display; XID requestor, selection, target, property; unsigned long time; } XSelectionEvent;
typedef union { int type; XClientMessageEvent xclient; XSelectionRequestEvent xsr; XSelectionEvent xsel; long pad[24]; } XEvent;
typedef struct _XImage XImage;

enum { SelectionClear = 29, SelectionRequest = 30, SelectionNotify = 31, ClientMessage = 33 };
#define ZPixmap 2
#define AllPlanes (~0UL)

#define FNS(X) \
  X(Display *, XOpenDisplay, (const char *)) X(int, XCloseDisplay, (Display *)) X(XID, XDefaultRootWindow, (Display *)) \
  X(int, XFlush, (Display *)) X(int, XSync, (Display *, int)) X(void *, XSetErrorHandler, (int (*)(Display *, XErrorEvent *))) \
  X(int, XQueryPointer, (Display *, XID, XID *, XID *, int *, int *, int *, int *, unsigned *)) \
  X(unsigned long, XStringToKeysym, (const char *)) X(unsigned char, XKeysymToKeycode, (Display *, unsigned long)) \
  X(unsigned long *, XGetKeyboardMapping, (Display *, unsigned char, int, int *)) \
  X(int, XChangeKeyboardMapping, (Display *, int, int, unsigned long *, int)) X(int, XDisplayKeycodes, (Display *, int *, int *)) \
  X(int, XFree, (void *)) X(XID, XInternAtom, (Display *, const char *, int)) \
  X(int, XGetWindowProperty, (Display *, XID, XID, long, long, int, XID, XID *, int *, unsigned long *, unsigned long *, unsigned char **)) \
  X(int, XChangeProperty, (Display *, XID, XID, XID, int, int, const unsigned char *, int)) X(int, XDeleteProperty, (Display *, XID, XID)) \
  X(int, XGetWindowAttributes, (Display *, XID, XWindowAttributes *)) \
  X(int, XTranslateCoordinates, (Display *, XID, XID, int, int, int *, int *, XID *)) \
  X(int, XQueryTree, (Display *, XID, XID *, XID *, XID **, unsigned *)) X(int, XSendEvent, (Display *, XID, int, long, XEvent *)) \
  X(int, XRaiseWindow, (Display *, XID)) X(int, XMapWindow, (Display *, XID)) X(int, XSetInputFocus, (Display *, XID, int, unsigned long)) \
  X(int, XGetInputFocus, (Display *, XID *, int *)) X(int, XMoveWindow, (Display *, XID, int, int)) \
  X(int, XResizeWindow, (Display *, XID, unsigned, unsigned)) X(int, XIconifyWindow, (Display *, XID, int)) X(int, XDefaultScreen, (Display *)) \
  X(XImage *, XGetImage, (Display *, XID, int, int, unsigned, unsigned, unsigned long, int)) X(unsigned long, XGetPixel, (XImage *, int, int)) \
  X(int, XDestroyImage, (XImage *)) X(XID, XCreateSimpleWindow, (Display *, XID, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long)) \
  X(int, XSetSelectionOwner, (Display *, XID, XID, unsigned long)) X(XID, XGetSelectionOwner, (Display *, XID)) \
  X(int, XConvertSelection, (Display *, XID, XID, XID, XID, unsigned long)) X(int, XPending, (Display *)) X(int, XNextEvent, (Display *, XEvent *)) \
  X(int, XConnectionNumber, (Display *))
#define DECL(r, name, args) static r(*p##name) args;
FNS(DECL)
static int (*pFakeKey)(Display *, unsigned, int, unsigned long);
static int (*pFakeButton)(Display *, unsigned, int, unsigned long);
static int (*pFakeMotion)(Display *, int, int, int, unsigned long);

static Display *dpy;
static XID root;
static int x_error;
static char why[256];
static int on_error(Display *d, XErrorEvent *e) { (void)d; x_error = e->error_code; return 0; }

static int sym(void *lib, const char *name, void *slot) {
  void *s = dlsym(lib, name);
  memcpy(slot, &s, sizeof s);
  if (!s) snprintf(why, sizeof why, "X library lacks %s", name);
  return s != NULL;
}
static int open_x(void) {
  static int state;
  if (state) return state > 0;
  state = -1;
  if (!getenv("DISPLAY") || !*getenv("DISPLAY")) {
    snprintf(why, sizeof why, "%s", getenv("WAYLAND_DISPLAY") ? "a pure Wayland session does not let programs control the desktop; use an X11 session"
                                                               : "no graphical session (DISPLAY is not set)");
    return 0;
  }
  void *x = dlopen("libX11.so.6", RTLD_NOW), *t = dlopen("libXtst.so.6", RTLD_NOW);
  if (!x || !t) { snprintf(why, sizeof why, "install %s to use desktop automation", !x ? "libX11 (libx11-6)" : "libXtst (libxtst6)"); return 0; }
#define LOAD(r, name, args) if (!sym(x, #name, &p##name)) return 0;
  FNS(LOAD)
  if (!sym(t, "XTestFakeKeyEvent", &pFakeKey) || !sym(t, "XTestFakeButtonEvent", &pFakeButton) || !sym(t, "XTestFakeMotionEvent", &pFakeMotion)) return 0;
  dpy = pXOpenDisplay(NULL);
  if (!dpy) { snprintf(why, sizeof why, "cannot connect to X display '%s'", getenv("DISPLAY")); return 0; }
  root = pXDefaultRootWindow(dpy);
  pXSetErrorHandler(on_error);
  state = 1;
  return 1;
}
#define NEED_X do { if (!open_x()) { snprintf(err, n, "%s", why); return -1; } x_error = 0; } while (0)

const char *pd_backend(char *note, size_t n) {
  if (!open_x()) { snprintf(note, n, "%s", why); return "none"; }
  if (getenv("WAYLAND_DISPLAY")) snprintf(note, n, "Wayland session: only XWayland windows are reachable");
  return "x11";
}
int pd_mouse_pos(int *x, int *y, char *err, size_t n) {
  NEED_X;
  XID r, c;
  int wx, wy;
  unsigned m;
  if (!pXQueryPointer(dpy, root, &r, &c, x, y, &wx, &wy, &m)) { snprintf(err, n, "cannot read the pointer"); return -1; }
  return 0;
}
int pd_screen_bounds(int *x, int *y, int *w, int *h, char *err, size_t n) {
  NEED_X;
  XWindowAttributes a;
  pXGetWindowAttributes(dpy, root, &a);
  *x = *y = 0;
  *w = a.width;
  *h = a.height;
  return 0;
}
int pd_mouse_move(int x, int y, char *err, size_t n) {
  int sx, sy, w, h;
  if (pd_screen_bounds(&sx, &sy, &w, &h, err, n)) return -1;
  if (x < 0 || y < 0 || x >= w || y >= h) { snprintf(err, n, "point %d,%d is outside the %dx%d screen", x, y, w, h); return -1; }
  pFakeMotion(dpy, -1, x, y, 0);
  pXSync(dpy, 0);
  return 0;
}
int pd_mouse_button(int b, int down, char *err, size_t n) {
  NEED_X;
  pFakeButton(dpy, (unsigned)b, down, 0);
  pXSync(dpy, 0);
  return 0;
}
int pd_scroll(int dx, int dy, char *err, size_t n) {
  NEED_X;
  for (int k = 0; k < 2; k++) {
    int v = k ? dx : dy;
    unsigned b = k ? (v < 0 ? 6u : 7u) : (v < 0 ? 4u : 5u);
    for (int i = 0; i < (v < 0 ? -v : v) && i < 200; i++) { pFakeButton(dpy, b, 1, 0); pFakeButton(dpy, b, 0, 0); }
  }
  pXSync(dpy, 0);
  return 0;
}
static unsigned long keysym(const char *k) {
  static const char *M[][2] = {{"enter", "Return"}, {"return", "Return"}, {"tab", "Tab"}, {"esc", "Escape"}, {"escape", "Escape"}, {"space", "space"}, {"backspace", "BackSpace"},
      {"delete", "Delete"}, {"insert", "Insert"}, {"home", "Home"}, {"end", "End"}, {"pageup", "Prior"}, {"pagedown", "Next"}, {"up", "Up"}, {"down", "Down"}, {"left", "Left"},
      {"right", "Right"}, {"ctrl", "Control_L"}, {"control", "Control_L"}, {"alt", "Alt_L"}, {"shift", "Shift_L"}, {"win", "Super_L"}, {"super", "Super_L"}, {"meta", "Super_L"}, {"cmd", "Super_L"}};
  char l[24];
  size_t i = 0;
  for (; k[i] && i < sizeof l - 1; i++) l[i] = (char)(k[i] >= 'A' && k[i] <= 'Z' ? k[i] + 32 : k[i]);
  l[i] = 0;
  if (i == 1) return (unsigned char)l[0]; /* Latin-1 keysyms equal their code */
  for (size_t m = 0; m < sizeof M / sizeof *M; m++) if (!strcmp(M[m][0], l)) return pXStringToKeysym(M[m][1]);
  if (l[0] == 'f' && l[1] >= '1' && l[1] <= '9') { l[0] = 'F'; return pXStringToKeysym(l); }
  return 0;
}
int pd_key(const char *name, int down, char *err, size_t n) {
  NEED_X;
  unsigned long s = keysym(name);
  unsigned char c = s ? pXKeysymToKeycode(dpy, s) : 0;
  if (!c) { snprintf(err, n, "unknown key '%s'", name); return -1; }
  pFakeKey(dpy, c, down, 0);
  pXSync(dpy, 0);
  return 0;
}
static uint32_t next_cp(const char **p) {
  const unsigned char *s = (const unsigned char *)*p;
  int k = *s < 0x80 ? 1 : *s < 0xE0 ? 2 : *s < 0xF0 ? 3 : 4;
  uint32_t c = k == 1 ? *s : *s & (0xffu >> (k + 1));
  for (int i = 1; i < k; i++) c = c << 6 | (s[i] & 0x3f);
  *p += k;
  return c;
}
int pd_text(const char *t, int delay, char *err, size_t n) {
  NEED_X;
  int lo, hi, per;
  pXDisplayKeycodes(dpy, &lo, &hi);
  unsigned long *map = pXGetKeyboardMapping(dpy, (unsigned char)lo, hi - lo + 1, &per);
  int spare = 0; /* an unused keycode, borrowed for characters the layout lacks */
  for (int c = hi; c >= lo && !spare; c--) {
    int empty = 1;
    for (int k = 0; k < per; k++) empty &= map[(c - lo) * per + k] == 0;
    if (empty) spare = c;
  }
  unsigned char shift = pXKeysymToKeycode(dpy, pXStringToKeysym("Shift_L"));
  int rc = 0, borrowed = 0;
  while (*t && !rc) {
    uint32_t cp = next_cp(&t);
    if (cp == '\r') continue;
    unsigned long s = cp == '\n' ? pXStringToKeysym("Return") : cp == '\t' ? pXStringToKeysym("Tab") : cp < 0x100 ? cp : (0x01000000UL | cp);
    int code = 0, need_shift = 0;
    for (int c = lo; c <= hi && !code; c++)
      for (int k = 0; k < 2 && k < per; k++)
        if (c != spare && map[(c - lo) * per + k] == s) { code = c; need_shift = k; break; }
    if (!code) {
      if (!spare) { snprintf(err, n, "cannot type U+%04X with this keyboard layout", cp); rc = -1; break; }
      unsigned long two[2] = {s, s};
      pXChangeKeyboardMapping(dpy, spare, 2, two, 1);
      pXSync(dpy, 0);
      usleep(30000); /* let clients pick up the new mapping */
      code = spare;
      borrowed = 1;
    }
    if (need_shift) pFakeKey(dpy, shift, 1, 0);
    pFakeKey(dpy, (unsigned)code, 1, 0);
    pFakeKey(dpy, (unsigned)code, 0, 0);
    if (need_shift) pFakeKey(dpy, shift, 0, 0);
    pXSync(dpy, 0);
    if (code == spare) usleep(30000);
    if (delay > 0) usleep((unsigned)delay * 1000);
  }
  if (borrowed) { unsigned long z[2] = {0, 0}; pXChangeKeyboardMapping(dpy, spare, 2, z, 1); pXSync(dpy, 0); }
  pXFree(map);
  return rc;
}

/* ---- clipboard ---------------------------------------------------------------- */
int pd_clip_get(char **out, char *err, size_t n) {
  NEED_X;
  XID clip = pXInternAtom(dpy, "CLIPBOARD", 0), utf = pXInternAtom(dpy, "UTF8_STRING", 0), prop = pXInternAtom(dpy, "POORIA_CLIP", 0);
  if (!pXGetSelectionOwner(dpy, clip)) { *out = por_strdup(""); return 0; }
  static XID w;
  if (!w) w = pXCreateSimpleWindow(dpy, root, 0, 0, 1, 1, 0, 0, 0);
  pXDeleteProperty(dpy, w, prop);
  pXConvertSelection(dpy, clip, utf, prop, w, 0);
  pXFlush(dpy);
  for (int i = 0; i < 200; i++) {
    while (pXPending(dpy)) {
      XEvent e;
      pXNextEvent(dpy, &e);
      if (e.type != SelectionNotify || e.xsel.requestor != w) continue;
      if (!e.xsel.property) { *out = por_strdup(""); return 0; } /* owner has no text */
      XID type;
      int fmt;
      unsigned long items, left;
      unsigned char *d = NULL;
      pXGetWindowProperty(dpy, w, prop, 0, 16 * 1024 * 1024, 1, 0, &type, &fmt, &items, &left, &d);
      if (type == pXInternAtom(dpy, "INCR", 0)) { if (d) pXFree(d); snprintf(err, n, "clipboard text is too large"); return -1; }
      *out = por_strndup(d && fmt == 8 ? (char *)d : "", d && fmt == 8 ? items : 0);
      if (d) pXFree(d);
      return 0;
    }
    pa_sleep_ms(10);
  }
  snprintf(err, n, "the clipboard owner did not answer");
  return -1;
}
/* X11 has no central clipboard: whoever copied must answer paste requests.
 * A small helper process does that until something else is copied. */
static void serve_clipboard(const char *text, int ready) {
  Display *d = pXOpenDisplay(NULL);
  if (!d) _exit(1);
  XID w = pXCreateSimpleWindow(d, pXDefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0);
  XID clip = pXInternAtom(d, "CLIPBOARD", 0), utf = pXInternAtom(d, "UTF8_STRING", 0), targets = pXInternAtom(d, "TARGETS", 0), str = 31, atom = 4;
  pXSetSelectionOwner(d, clip, w, 0);
  pXSync(d, 0);
  char ok = pXGetSelectionOwner(d, clip) == w;
  ssize_t z = write(ready, &ok, 1);
  (void)z;
  close(ready);
  if (!ok) _exit(1);
  for (;;) {
    XEvent e, r;
    pXNextEvent(d, &e);
    if (e.type == SelectionClear) _exit(0);
    if (e.type != SelectionRequest) continue;
    XSelectionRequestEvent *q = &e.xsr;
    XID prop = q->property ? q->property : q->target;
    memset(&r, 0, sizeof r);
    r.xsel = (XSelectionEvent){.type = SelectionNotify, .display = d, .requestor = q->requestor, .selection = q->selection, .target = q->target, .property = prop, .time = q->time};
    if (q->target == targets) {
      XID l[3] = {targets, utf, str};
      pXChangeProperty(d, q->requestor, prop, atom, 32, 0, (unsigned char *)l, 3);
    } else if (q->target == utf || q->target == str) pXChangeProperty(d, q->requestor, prop, q->target, 8, 0, (const unsigned char *)text, (int)strlen(text));
    else r.xsel.property = 0;
    pXSendEvent(d, q->requestor, 0, 0, &r);
    pXFlush(d);
  }
}
int pd_clip_set(const char *text, char *err, size_t n) {
  NEED_X;
  if (strlen(text) > 200 * 1024) { snprintf(err, n, "clipboard text is limited to 200 KB on X11"); return -1; }
  int p[2];
  if (pipe(p)) { snprintf(err, n, "pipe failed"); return -1; }
  fflush(stdout);
  pid_t pid = fork();
  if (pid == 0) {
    if (fork()) _exit(0); /* reparented: no zombie, outlives this run */
    setsid();
    for (int i = 0; i < 256; i++) if (i != p[1]) close(i);
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGHUP, SIG_IGN);
    serve_clipboard(text, p[1]);
  }
  close(p[1]);
  if (pid > 0) waitpid(pid, NULL, 0);
  char ok = 0;
  ssize_t r = read(p[0], &ok, 1);
  close(p[0]);
  if (pid < 0 || r != 1 || !ok) { snprintf(err, n, "could not take ownership of the clipboard"); return -1; }
  return 0;
}

/* ---- capture -------------------------------------------------------------------- */
int pd_capture_png(const char *path, int x, int y, int w, int h, int64_t win, char *err, size_t n) {
  int sx, sy, sw, sh;
  if (pd_screen_bounds(&sx, &sy, &sw, &sh, err, n)) return -1;
  if (win) { /* read the window's area from the root so decorations and overlap are honest */
    XWindowAttributes a;
    XID c;
    if (!pXGetWindowAttributes(dpy, (XID)win, &a) || x_error) { snprintf(err, n, "no such window"); return -1; }
    pXTranslateCoordinates(dpy, (XID)win, root, 0, 0, &x, &y, &c);
    w = a.width;
    h = a.height;
  } else if (!w || !h) { x = y = 0; w = sw; h = sh; }
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > sw) w = sw - x;
  if (y + h > sh) h = sh - y;
  if (w <= 0 || h <= 0) { snprintf(err, n, "capture area is off screen"); return -1; }
  XImage *im = pXGetImage(dpy, root, x, y, (unsigned)w, (unsigned)h, AllPlanes, ZPixmap);
  if (!im) { snprintf(err, n, "the X server refused the capture"); return -1; }
  uint8_t *rgb = por_alloc((size_t)w * (size_t)h * 3), *o = rgb;
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) { unsigned long p = pXGetPixel(im, i, j); *o++ = p >> 16 & 255; *o++ = p >> 8 & 255; *o++ = p & 255; }
  pXDestroyImage(im);
  int rc = pa_png_write(path, w, h, rgb, err, n);
  free(rgb);
  return rc;
}
int pd_pixel(int x, int y, int c[3], char *err, size_t n) {
  int sx, sy, w, h;
  if (pd_screen_bounds(&sx, &sy, &w, &h, err, n)) return -1;
  XImage *im = x >= 0 && y >= 0 && x < w && y < h ? pXGetImage(dpy, root, x, y, 1, 1, AllPlanes, ZPixmap) : NULL;
  if (!im) { snprintf(err, n, "cannot read pixel %d,%d", x, y); return -1; }
  unsigned long p = pXGetPixel(im, 0, 0);
  pXDestroyImage(im);
  c[0] = p >> 16 & 255;
  c[1] = p >> 8 & 255;
  c[2] = p & 255;
  return 0;
}

/* ---- windows ----------------------------------------------------------------------- */
static unsigned char *prop(XID w, const char *name, unsigned long *items) {
  XID type;
  int fmt;
  unsigned long left;
  unsigned char *d = NULL;
  *items = 0;
  if (pXGetWindowProperty(dpy, w, pXInternAtom(dpy, name, 0), 0, 65536, 0, 0, &type, &fmt, items, &left, &d) != 0) return NULL;
  return d;
}
static char *text_prop(XID w, const char *a, const char *b) {
  unsigned long n;
  unsigned char *d = prop(w, a, &n);
  if ((!d || !n) && b) { if (d) pXFree(d); d = prop(w, b, &n); }
  char *s = por_strndup(d ? (char *)d : "", d ? n : 0);
  if (d) pXFree(d);
  return s;
}
static int wm_present(void) {
  unsigned long n;
  unsigned char *d = prop(root, "_NET_SUPPORTING_WM_CHECK", &n);
  if (d) pXFree(d);
  return n > 0;
}
static XID active_window(void) {
  unsigned long n;
  unsigned char *d = prop(root, "_NET_ACTIVE_WINDOW", &n);
  XID a = d && n ? *(XID *)d : 0;
  if (d) pXFree(d);
  if (!a) { int rv; pXGetInputFocus(dpy, &a, &rv); }
  return a;
}
int pd_win_list(PaWin **out, int *count, char *err, size_t n) {
  NEED_X;
  unsigned long k = 0;
  XID *ids = (XID *)prop(root, "_NET_CLIENT_LIST", &k), r, p, *kids = NULL;
  unsigned nk = 0;
  if (!ids || !k) { /* no window manager: top-level mapped windows */
    if (ids) pXFree(ids);
    ids = NULL;
    pXQueryTree(dpy, root, &r, &p, &kids, &nk);
    k = nk;
  }
  XID *l = ids ? ids : kids, act = active_window();
  PaWin *ws = por_calloc(k ? k : 1, sizeof *ws);
  int c = 0;
  for (unsigned long i = 0; i < k; i++) {
    XWindowAttributes a;
    x_error = 0;
    if (!pXGetWindowAttributes(dpy, l[i], &a) || x_error) continue;
    if (!ids && (a.map_state != 2 || a.override_redirect)) continue;
    PaWin *w = &ws[c++];
    XID ch;
    unsigned long m;
    w->id = (int64_t)l[i];
    w->title = text_prop(l[i], "_NET_WM_NAME", "WM_NAME");
    char *cls = text_prop(l[i], "WM_CLASS", NULL);
    w->app = cls; /* instance name; the class follows its NUL */
    unsigned char *pid = prop(l[i], "_NET_WM_PID", &m);
    w->pid = pid && m ? (int)*(long *)pid : 0;
    if (pid) pXFree(pid);
    pXTranslateCoordinates(dpy, l[i], root, 0, 0, &w->x, &w->y, &ch);
    w->w = a.width;
    w->h = a.height;
    w->active = l[i] == act;
    unsigned char *st = prop(l[i], "WM_STATE", &m);
    w->minimized = st && m && *(long *)st == 3;
    if (st) pXFree(st);
  }
  if (l) pXFree(l);
  *out = ws;
  *count = c;
  return 0;
}
void pd_win_free(PaWin *w, int n) { for (int i = 0; i < n; i++) { free(w[i].title); free(w[i].app); } free(w); }
static void client_msg(XID w, XID to, const char *type, long a, long b, long c, long d, long mask) {
  XEvent e;
  memset(&e, 0, sizeof e);
  e.xclient = (XClientMessageEvent){.type = ClientMessage, .display = dpy, .window = w, .message_type = pXInternAtom(dpy, type, 0), .format = 32, .l = {a, b, c, d, 0}};
  pXSendEvent(dpy, to, 0, mask, &e);
}
int pd_win_op(int64_t id, const char *op, int x, int y, int w, int h, char *err, size_t n) {
  NEED_X;
  XID win = (XID)id;
  XWindowAttributes a;
  long mask = (1L << 20) | (1L << 19); /* SubstructureRedirect | SubstructureNotify */
  if (!pXGetWindowAttributes(dpy, win, &a) || x_error) { snprintf(err, n, "no such window"); return -1; }
  int wm = wm_present();
  if (!strcmp(op, "focus") || !strcmp(op, "restore")) {
    pXMapWindow(dpy, win);
    if (wm) {
      if (op[0] == 'r') client_msg(win, root, "_NET_WM_STATE", 0, (long)pXInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", 0), (long)pXInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", 0), 2, mask);
      client_msg(win, root, "_NET_ACTIVE_WINDOW", 2, 0, 0, 0, mask);
    } else { pXRaiseWindow(dpy, win); pXSync(dpy, 0); pXSetInputFocus(dpy, win, 2, 0); }
    if (op[0] == 'f') {
      for (int i = 0; i < 50; i++) { pXSync(dpy, 0); if (active_window() == win) return 0; pa_sleep_ms(20); }
      snprintf(err, n, "the window manager did not focus the window");
      return -1;
    }
  } else if (!strcmp(op, "move")) pXMoveWindow(dpy, win, x, y);
  else if (!strcmp(op, "resize")) { if (w < 1 || h < 1) { snprintf(err, n, "bad size"); return -1; } pXResizeWindow(dpy, win, (unsigned)w, (unsigned)h); }
  else if (!strcmp(op, "minimize")) { if (!wm) { snprintf(err, n, "minimizing needs a window manager"); return -1; } pXIconifyWindow(dpy, win, pXDefaultScreen(dpy)); }
  else if (!strcmp(op, "maximize")) {
    if (!wm) { snprintf(err, n, "maximizing needs a window manager"); return -1; }
    client_msg(win, root, "_NET_WM_STATE", 1, (long)pXInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", 0), (long)pXInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", 0), 2, mask);
  } else if (!strcmp(op, "close")) {
    if (wm) client_msg(win, root, "_NET_CLOSE_WINDOW", 0, 2, 0, 0, mask);
    else client_msg(win, win, "WM_PROTOCOLS", (long)pXInternAtom(dpy, "WM_DELETE_WINDOW", 0), 0, 0, 0, 0);
  } else { snprintf(err, n, "unknown window operation '%s'", op); return -1; }
  pXSync(dpy, 0);
  if (x_error) { snprintf(err, n, "the X server rejected the request (error %d)", x_error); return -1; }
  pa_sleep_ms(60); /* window managers apply requests asynchronously */
  return 0;
}
#else
typedef int pa_desktop_x11_unused;
#endif
