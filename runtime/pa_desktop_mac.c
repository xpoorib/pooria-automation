/* macOS desktop backend: Quartz events, Accessibility API, and the system's
 * own pbcopy/pbpaste/screencapture tools. Input and window control need the
 * user's Accessibility approval; capture needs Screen Recording approval. */
#ifdef __APPLE__
#include "pa.h"

/* Carbon and the language both have a type named Cell. */
#define Cell MacCell
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#undef Cell
#include <dlfcn.h>
#include <ctype.h>
#include <strings.h>
#include <unistd.h>

static char *cfstr(CFTypeRef s) {
  if (!s || CFGetTypeID(s) != CFStringGetTypeID()) return por_strdup("");
  CFIndex n = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
  char *b = por_alloc((size_t)n);
  if (!CFStringGetCString(s, b, n, kCFStringEncodingUTF8)) b[0] = 0;
  return b;
}
static int trusted(char *err, size_t n) {
  if (AXIsProcessTrusted()) return 1;
  snprintf(err, n, "macOS blocks input control until you allow this terminal under System Settings > Privacy & Security > Accessibility");
  return 0;
}
const char *pd_backend(char *note, size_t n) {
  if (!AXIsProcessTrusted()) snprintf(note, n, "Accessibility approval is missing: keyboard, mouse and window control will fail");
  return "quartz";
}
int pd_mouse_pos(int *x, int *y, char *err, size_t n) {
  CGEventRef e = CGEventCreate(NULL);
  if (!e) { snprintf(err, n, "no window server session"); return -1; }
  CGPoint p = CGEventGetLocation(e);
  CFRelease(e);
  *x = (int)p.x;
  *y = (int)p.y;
  return 0;
}
static CGEventType held = kCGEventMouseMoved;
static CGMouseButton held_btn = kCGMouseButtonLeft;
static int post_mouse(CGEventType t, CGPoint p, CGMouseButton b, int clicks, char *err, size_t n) {
  if (!trusted(err, n)) return -1;
  CGEventRef e = CGEventCreateMouseEvent(NULL, t, p, b);
  if (!e) { snprintf(err, n, "cannot create a mouse event"); return -1; }
  if (clicks) CGEventSetIntegerValueField(e, kCGMouseEventClickState, clicks);
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
  usleep(4000);
  return 0;
}
int pd_mouse_move(int x, int y, char *err, size_t n) { return post_mouse(held, CGPointMake(x, y), held_btn, 0, err, n); }
int pd_mouse_button(int b, int down, char *err, size_t n) {
  static int clicks, lx, ly;
  static int64_t last;
  int x, y;
  if (pd_mouse_pos(&x, &y, err, n)) return -1;
  if (down) { int64_t now = pa_now_ms(); clicks = now - last < 350 && x == lx && y == ly ? clicks + 1 : 1; last = now; lx = x; ly = y; }
  CGMouseButton cb = b == 1 ? kCGMouseButtonLeft : b == 3 ? kCGMouseButtonRight : kCGMouseButtonCenter;
  CGEventType t = b == 1 ? (down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp) : b == 3 ? (down ? kCGEventRightMouseDown : kCGEventRightMouseUp) : (down ? kCGEventOtherMouseDown : kCGEventOtherMouseUp);
  held = !down ? kCGEventMouseMoved : b == 1 ? kCGEventLeftMouseDragged : b == 3 ? kCGEventRightMouseDragged : kCGEventOtherMouseDragged;
  held_btn = cb;
  return post_mouse(t, CGPointMake(x, y), cb, clicks, err, n);
}
int pd_scroll(int dx, int dy, char *err, size_t n) {
  if (!trusted(err, n)) return -1;
  CGEventRef e = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitLine, 2, -dy, -dx);
  if (!e) { snprintf(err, n, "cannot create a scroll event"); return -1; }
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
  return 0;
}
static CGEventFlags flags;
int pd_key(const char *k, int down, char *err, size_t n) {
  static const struct { const char *n; int c; CGEventFlags f; } M[] = {
      {"enter", kVK_Return, 0}, {"return", kVK_Return, 0}, {"tab", kVK_Tab, 0}, {"esc", kVK_Escape, 0}, {"escape", kVK_Escape, 0}, {"space", kVK_Space, 0}, {"backspace", kVK_Delete, 0},
      {"delete", kVK_ForwardDelete, 0}, {"insert", kVK_Help, 0}, {"home", kVK_Home, 0}, {"end", kVK_End, 0}, {"pageup", kVK_PageUp, 0}, {"pagedown", kVK_PageDown, 0}, {"up", kVK_UpArrow, 0}, {"down", kVK_DownArrow, 0},
      {"left", kVK_LeftArrow, 0}, {"right", kVK_RightArrow, 0}, {"ctrl", kVK_Control, kCGEventFlagMaskControl}, {"control", kVK_Control, kCGEventFlagMaskControl}, {"alt", kVK_Option, kCGEventFlagMaskAlternate},
      {"shift", kVK_Shift, kCGEventFlagMaskShift}, {"cmd", kVK_Command, kCGEventFlagMaskCommand}, {"meta", kVK_Command, kCGEventFlagMaskCommand}, {"super", kVK_Command, kCGEventFlagMaskCommand}, {"win", kVK_Command, kCGEventFlagMaskCommand},
      {"f1", kVK_F1, 0}, {"f2", kVK_F2, 0}, {"f3", kVK_F3, 0}, {"f4", kVK_F4, 0}, {"f5", kVK_F5, 0}, {"f6", kVK_F6, 0}, {"f7", kVK_F7, 0}, {"f8", kVK_F8, 0}, {"f9", kVK_F9, 0}, {"f10", kVK_F10, 0}, {"f11", kVK_F11, 0}, {"f12", kVK_F12, 0}};
  static const char *ROW = "asdfhgzxcv\0bqweryt123465=97-80]ou[ip\0lj'k;\\,/nm.\0\0`"; /* ANSI key codes 0..50 */
  if (!trusted(err, n)) return -1;
  int code = -1;
  CGEventFlags f = 0;
  for (size_t i = 0; i < sizeof M / sizeof *M; i++) if (!strcasecmp(M[i].n, k)) { code = M[i].c; f = M[i].f; }
  if (code < 0 && k[0] && !k[1]) { char c = (char)tolower((unsigned char)k[0]); for (int i = 0; i <= 50; i++) if (ROW[i] == c && c) code = i; }
  if (code < 0) { snprintf(err, n, "unknown key '%s'", k); return -1; }
  if (f) flags = down ? flags | f : flags & ~f;
  CGEventRef e = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)code, down != 0);
  CGEventSetFlags(e, flags);
  CGEventPost(kCGHIDEventTap, e);
  CFRelease(e);
  usleep(4000);
  return 0;
}
int pd_text(const char *t, int delay, char *err, size_t n) {
  if (!trusted(err, n)) return -1;
  CFStringRef s = CFStringCreateWithCString(NULL, t, kCFStringEncodingUTF8);
  if (!s) { snprintf(err, n, "text is not valid UTF-8"); return -1; }
  CFIndex len = CFStringGetLength(s);
  int rc = 0;
  for (CFIndex i = 0; i < len && !rc; i++) {
    UniChar u[2] = {CFStringGetCharacterAtIndex(s, i), 0};
    int k = 1;
    if (u[0] == '\r') continue;
    if (u[0] == '\n' || u[0] == '\t') { const char *kn = u[0] == '\n' ? "enter" : "tab"; rc = pd_key(kn, 1, err, n) || pd_key(kn, 0, err, n); continue; }
    if (CFStringIsSurrogateHighCharacter(u[0]) && i + 1 < len) { u[1] = CFStringGetCharacterAtIndex(s, ++i); k = 2; }
    for (int d = 1; d >= 0; d--) {
      CGEventRef e = CGEventCreateKeyboardEvent(NULL, 0, d != 0);
      CGEventSetFlags(e, 0);
      CGEventKeyboardSetUnicodeString(e, (UniCharCount)k, u);
      CGEventPost(kCGHIDEventTap, e);
      CFRelease(e);
    }
    usleep((useconds_t)(delay > 0 ? delay : 1) * 1000);
  }
  CFRelease(s);
  return rc ? -1 : 0;
}
static int tool(char *const argv[], const char *in, PaRunRes *r, char *err, size_t n) {
  char *env[] = {(char *)"LC_CTYPE=UTF-8", NULL};
  PaRunReq q;
  memset(&q, 0, sizeof q);
  q.argv = (char **)argv;
  q.env = env;
  q.in = in;
  q.in_len = in ? strlen(in) : 0;
  q.timeout_ms = 20000;
  q.max_output = 32 * 1024 * 1024;
  if (pa_run(&q, r, err, n)) return -1;
  if (r->exit_code == 0) return 0;
  snprintf(err, n, "%s failed: %s", argv[0], r->err.data ? r->err.data : "");
  pa_run_free(r);
  return -1;
}
int pd_clip_get(char **out, char *err, size_t n) {
  char *a[] = {(char *)"/usr/bin/pbpaste", NULL};
  PaRunRes r;
  if (tool(a, NULL, &r, err, n)) return -1;
  *out = por_strndup(r.out.data ? r.out.data : "", r.out.len);
  pa_run_free(&r);
  return 0;
}
int pd_clip_set(const char *t, char *err, size_t n) {
  char *a[] = {(char *)"/usr/bin/pbcopy", NULL};
  PaRunRes r;
  if (tool(a, t, &r, err, n)) return -1;
  pa_run_free(&r);
  return 0;
}
int pd_screen_bounds(int *x, int *y, int *w, int *h, char *err, size_t n) {
  CGDirectDisplayID ids[16];
  uint32_t c = 0;
  if (CGGetActiveDisplayList(16, ids, &c) || !c) { snprintf(err, n, "no active display"); return -1; }
  CGRect r = CGDisplayBounds(ids[0]);
  for (uint32_t i = 1; i < c; i++) r = CGRectUnion(r, CGDisplayBounds(ids[i]));
  *x = (int)r.origin.x;
  *y = (int)r.origin.y;
  *w = (int)r.size.width;
  *h = (int)r.size.height;
  return 0;
}
int pd_capture_png(const char *path, int x, int y, int w, int h, int64_t win, char *err, size_t n) {
  char arg[96];
  char *a[8] = {(char *)"/usr/sbin/screencapture", (char *)"-x", (char *)"-t", (char *)"png"};
  int k = 4;
  if (win) { snprintf(arg, sizeof arg, "-l%lld", (long long)win); a[k++] = arg; }
  else if (w && h) { snprintf(arg, sizeof arg, "-R%d,%d,%d,%d", x, y, w, h); a[k++] = arg; }
  a[k++] = (char *)path;
  a[k] = NULL;
  PaRunRes r;
  if (tool(a, NULL, &r, err, n)) return -1;
  pa_run_free(&r);
  FILE *f = fopen(path, "rb");
  if (!f) { snprintf(err, n, "macOS did not produce a capture; allow Screen Recording for this terminal"); return -1; }
  fclose(f);
  return 0;
}
int pd_pixel(int x, int y, int c[3], char *err, size_t n) {
  /* CGDisplayCreateImageForRect left the SDK headers; resolve it at run time */
  typedef CGImageRef (*Fn)(CGDirectDisplayID, CGRect);
  Fn f = (Fn)dlsym(RTLD_DEFAULT, "CGDisplayCreateImageForRect");
  CGDirectDisplayID d;
  uint32_t k = 0;
  CGPoint p = CGPointMake(x, y);
  if (!f || CGGetDisplaysWithPoint(p, 1, &d, &k) || !k) { snprintf(err, n, "cannot read pixels on this macOS version"); return -1; }
  CGRect b = CGDisplayBounds(d);
  CGImageRef im = f(d, CGRectMake(x - b.origin.x, y - b.origin.y, 1, 1));
  if (!im) { snprintf(err, n, "macOS refused the capture; allow Screen Recording for this terminal"); return -1; }
  uint8_t px[4] = {0};
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  CGContextRef g = CGBitmapContextCreate(px, 1, 1, 8, 4, cs, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
  CGContextDrawImage(g, CGRectMake(0, 0, 1, 1), im);
  CGContextRelease(g);
  CGColorSpaceRelease(cs);
  CGImageRelease(im);
  for (int i = 0; i < 3; i++) c[i] = px[i];
  return 0;
}
static int num(CFDictionaryRef d, CFStringRef k) { int v = 0; CFNumberRef x = CFDictionaryGetValue(d, k); if (x) CFNumberGetValue(x, kCFNumberIntType, &v); return v; }
static int win_list(CGWindowListOption which, PaWin **out, int *count, char *err, size_t n) {
  CFArrayRef a = CGWindowListCopyWindowInfo(which | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
  if (!a) { snprintf(err, n, "no window server session"); return -1; }
  CFIndex k = CFArrayGetCount(a);
  PaWin *ws = por_calloc((size_t)k + 1, sizeof *ws);
  int c = 0;
  pid_t front = 0;
  for (CFIndex i = 0; i < k; i++) {
    CFDictionaryRef d = CFArrayGetValueAtIndex(a, i);
    if (num(d, kCGWindowLayer) != 0) continue;
    PaWin *w = &ws[c++];
    CGRect r = CGRectZero;
    CFDictionaryRef b = CFDictionaryGetValue(d, kCGWindowBounds);
    if (b) CGRectMakeWithDictionaryRepresentation(b, &r);
    w->id = num(d, kCGWindowNumber);
    w->title = cfstr(CFDictionaryGetValue(d, kCGWindowName)); /* empty without Screen Recording approval */
    w->app = cfstr(CFDictionaryGetValue(d, kCGWindowOwnerName));
    w->pid = num(d, kCGWindowOwnerPID);
    w->x = (int)r.origin.x;
    w->y = (int)r.origin.y;
    w->w = (int)r.size.width;
    w->h = (int)r.size.height;
    if (!front) { front = w->pid; w->active = 1; } /* list is front to back */
  }
  CFRelease(a);
  *out = ws;
  *count = c;
  return 0;
}
int pd_win_list(PaWin **out, int *count, char *err, size_t n) { return win_list(kCGWindowListOptionOnScreenOnly, out, count, err, n); }
void pd_win_free(PaWin *w, int n) { for (int i = 0; i < n; i++) { free(w[i].title); free(w[i].app); } free(w); }
/* The public AX API has no window ids: match on owner plus frame. Minimized
   windows count too, or they could not be restored. */
static AXUIElementRef ax_match(int64_t id, pid_t *pid, char *err, size_t n) {
  PaWin *ws = NULL;
  int k = 0;
  AXUIElementRef found = NULL;
  if (win_list(kCGWindowListOptionAll, &ws, &k, err, n)) return NULL;
  for (int i = 0; i < k && !found; i++) {
    if (ws[i].id != id) continue;
    *pid = ws[i].pid;
    AXUIElementRef app = AXUIElementCreateApplication(ws[i].pid);
    CFArrayRef l = NULL;
    AXUIElementCopyAttributeValue(app, kAXWindowsAttribute, (CFTypeRef *)&l);
    for (CFIndex j = 0; l && j < CFArrayGetCount(l) && !found; j++) {
      AXUIElementRef w = (AXUIElementRef)CFArrayGetValueAtIndex(l, j);
      CFTypeRef pv = NULL, sv = NULL;
      CGPoint p = {0, 0};
      CGSize s = {0, 0};
      if (!AXUIElementCopyAttributeValue(w, kAXPositionAttribute, &pv) && pv) AXValueGetValue(pv, kAXValueCGPointType, &p);
      if (!AXUIElementCopyAttributeValue(w, kAXSizeAttribute, &sv) && sv) AXValueGetValue(sv, kAXValueCGSizeType, &s);
      if (pv) CFRelease(pv);
      if (sv) CFRelease(sv);
      if ((int)p.x == ws[i].x && (int)p.y == ws[i].y && (int)s.width == ws[i].w && (int)s.height == ws[i].h) found = (AXUIElementRef)CFRetain(w);
    }
    if (l) CFRelease(l);
    CFRelease(app);
  }
  pd_win_free(ws, k);
  if (!found) snprintf(err, n, "no such window (or it is not accessible)");
  return found;
}
/* Both sides report a move or an animation at slightly different times. */
static AXUIElementRef ax_window(int64_t id, pid_t *pid, char *err, size_t n) {
  AXUIElementRef e = NULL;
  for (int i = 0; i < 20 && !(e = ax_match(id, pid, err, n)); i++) usleep(100000);
  return e;
}
int pd_win_op(int64_t id, const char *op, int x, int y, int w, int h, char *err, size_t n) {
  if (!trusted(err, n)) return -1;
  pid_t pid = 0;
  AXUIElementRef e = ax_window(id, &pid, err, n);
  if (!e) return -1;
  AXError rc = kAXErrorSuccess;
  if (!strcmp(op, "focus") || !strcmp(op, "restore")) {
    AXUIElementSetAttributeValue(e, kAXMinimizedAttribute, kCFBooleanFalse);
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetAttributeValue(app, kAXFrontmostAttribute, kCFBooleanTrue);
    CFRelease(app);
    rc = AXUIElementPerformAction(e, kAXRaiseAction);
  } else if (!strcmp(op, "move")) { CGPoint p = CGPointMake(x, y); AXValueRef v = AXValueCreate(kAXValueCGPointType, &p); rc = AXUIElementSetAttributeValue(e, kAXPositionAttribute, v); CFRelease(v); }
  else if (!strcmp(op, "resize")) { CGSize s = CGSizeMake(w, h); AXValueRef v = AXValueCreate(kAXValueCGSizeType, &s); rc = AXUIElementSetAttributeValue(e, kAXSizeAttribute, v); CFRelease(v); }
  else if (!strcmp(op, "minimize")) rc = AXUIElementSetAttributeValue(e, kAXMinimizedAttribute, kCFBooleanTrue);
  else if (!strcmp(op, "maximize") || !strcmp(op, "close")) {
    AXUIElementRef b = NULL;
    rc = AXUIElementCopyAttributeValue(e, op[0] == 'm' ? kAXZoomButtonAttribute : kAXCloseButtonAttribute, (CFTypeRef *)&b);
    if (!rc && b) rc = AXUIElementPerformAction(b, kAXPressAction);
    if (b) CFRelease(b);
  } else { CFRelease(e); snprintf(err, n, "unknown window operation '%s'", op); return -1; }
  CFRelease(e);
  if (rc) { snprintf(err, n, "macOS rejected '%s' (AX error %d)", op, (int)rc); return -1; }
  return 0;
}
#else
typedef int pa_desktop_mac_unused;
#endif
