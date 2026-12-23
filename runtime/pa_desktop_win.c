/* Windows desktop backend: SendInput, clipboard, GDI capture, HWND control. */
#ifdef _WIN32
#include "pa.h"

#include <ctype.h>
#include <windows.h>
#include <psapi.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 2
#endif
#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((HANDLE)-4)
#endif

static void werr(char *err, size_t n, const char *what) { snprintf(err, n, "%s failed (Windows error %lu)", what, (unsigned long)GetLastError()); }
static char *utf8(const wchar_t *w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  char *s = por_alloc((size_t)(n > 0 ? n : 1));
  s[0] = 0;
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
  return s;
}
static void init(void) {
  static int done;
  if (done) return;
  done = 1; /* real pixels, not DPI-virtualised ones */
  typedef BOOL(WINAPI * Fn)(HANDLE);
  FARPROC raw = GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
  Fn f;
  memcpy(&f, &raw, sizeof f);
  if (!f || !f((HANDLE)DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) SetProcessDPIAware();
}
const char *pd_backend(char *note, size_t n) {
  init();
  POINT p;
  if (!GetCursorPos(&p)) { snprintf(note, n, "no interactive desktop session"); return "none"; }
  snprintf(note, n, "windows running as administrator ignore input from normal programs");
  return "win32";
}
int pd_mouse_pos(int *x, int *y, char *err, size_t n) {
  init();
  POINT p;
  if (!GetCursorPos(&p)) { werr(err, n, "reading the pointer"); return -1; }
  *x = p.x;
  *y = p.y;
  return 0;
}
static int send_inputs(INPUT *in, UINT k, char *err, size_t n) {
  if (SendInput(k, in, sizeof *in) == k) return 0;
  snprintf(err, n, "Windows blocked the input (locked desktop, or an elevated window has focus)");
  return -1;
}
int pd_mouse_move(int x, int y, char *err, size_t n) {
  init();
  int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
  int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (x < vx || y < vy || x >= vx + vw || y >= vy + vh) { snprintf(err, n, "point %d,%d is outside the screen", x, y); return -1; }
  INPUT i;
  memset(&i, 0, sizeof i);
  i.type = INPUT_MOUSE;
  i.mi.dx = (LONG)(((int64_t)(x - vx) * 65536 + 32768) / vw);
  i.mi.dy = (LONG)(((int64_t)(y - vy) * 65536 + 32768) / vh);
  i.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
  if (send_inputs(&i, 1, err, n)) return -1;
  POINT p;
  if (GetCursorPos(&p) && (p.x != x || p.y != y)) SetCursorPos(x, y); /* undo rounding */
  return 0;
}
int pd_mouse_button(int b, int down, char *err, size_t n) {
  static const DWORD F[4][2] = {{0, 0}, {MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN}, {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}, {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN}};
  INPUT i;
  memset(&i, 0, sizeof i);
  i.type = INPUT_MOUSE;
  i.mi.dwFlags = F[b][down ? 1 : 0];
  return send_inputs(&i, 1, err, n);
}
int pd_scroll(int dx, int dy, char *err, size_t n) {
  INPUT i[2];
  memset(i, 0, sizeof i);
  UINT k = 0;
  if (dy) { i[k].type = INPUT_MOUSE; i[k].mi.dwFlags = MOUSEEVENTF_WHEEL; i[k++].mi.mouseData = (DWORD)(-dy * WHEEL_DELTA); }
  if (dx) { i[k].type = INPUT_MOUSE; i[k].mi.dwFlags = MOUSEEVENTF_HWHEEL; i[k++].mi.mouseData = (DWORD)(dx * WHEEL_DELTA); }
  return k ? send_inputs(i, k, err, n) : 0;
}
static WORD vk(const char *k, int *ext) {
  static const struct { const char *n; WORD v; int e; } M[] = {
      {"enter", VK_RETURN, 0}, {"return", VK_RETURN, 0}, {"tab", VK_TAB, 0}, {"esc", VK_ESCAPE, 0}, {"escape", VK_ESCAPE, 0}, {"space", VK_SPACE, 0},
      {"backspace", VK_BACK, 0}, {"delete", VK_DELETE, 1}, {"insert", VK_INSERT, 1}, {"home", VK_HOME, 1}, {"end", VK_END, 1}, {"pageup", VK_PRIOR, 1},
      {"pagedown", VK_NEXT, 1}, {"up", VK_UP, 1}, {"down", VK_DOWN, 1}, {"left", VK_LEFT, 1}, {"right", VK_RIGHT, 1}, {"ctrl", VK_CONTROL, 0},
      {"control", VK_CONTROL, 0}, {"alt", VK_MENU, 0}, {"shift", VK_SHIFT, 0}, {"win", VK_LWIN, 1}, {"super", VK_LWIN, 1}, {"meta", VK_LWIN, 1}, {"cmd", VK_LWIN, 1}};
  *ext = 0;
  for (size_t i = 0; i < sizeof M / sizeof *M; i++) if (!_stricmp(M[i].n, k)) { *ext = M[i].e; return M[i].v; }
  if ((k[0] == 'f' || k[0] == 'F') && isdigit((unsigned char)k[1])) { int f = atoi(k + 1); if (f >= 1 && f <= 24) return (WORD)(VK_F1 + f - 1); }
  if (k[0] && !k[1]) { SHORT s = VkKeyScanW((wchar_t)tolower((unsigned char)k[0])); if (s != -1) return (WORD)(s & 0xff); }
  return 0;
}
int pd_key(const char *name, int down, char *err, size_t n) {
  int ext;
  WORD v = vk(name, &ext);
  if (!v) { snprintf(err, n, "unknown key '%s'", name); return -1; }
  INPUT i;
  memset(&i, 0, sizeof i);
  i.type = INPUT_KEYBOARD;
  i.ki.wVk = v;
  i.ki.wScan = (WORD)MapVirtualKeyW(v, MAPVK_VK_TO_VSC);
  i.ki.dwFlags = (ext ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
  return send_inputs(&i, 1, err, n);
}
int pd_text(const char *t, int delay, char *err, size_t n) {
  int m = MultiByteToWideChar(CP_UTF8, 0, t, -1, NULL, 0);
  wchar_t *w = por_alloc((size_t)m * sizeof *w);
  MultiByteToWideChar(CP_UTF8, 0, t, -1, w, m);
  int rc = 0;
  for (wchar_t *p = w; *p && !rc; p++) {
    if (*p == L'\r') continue;
    if (*p == L'\n' || *p == L'\t') {
      const char *k = *p == L'\n' ? "enter" : "tab";
      rc = pd_key(k, 1, err, n) || pd_key(k, 0, err, n);
    } else {
      INPUT i[2];
      memset(i, 0, sizeof i);
      i[0].type = i[1].type = INPUT_KEYBOARD;
      i[0].ki.wScan = i[1].ki.wScan = *p;
      i[0].ki.dwFlags = KEYEVENTF_UNICODE;
      i[1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
      rc = send_inputs(i, 2, err, n);
    }
    if (delay > 0) Sleep((DWORD)delay);
  }
  free(w);
  return rc ? -1 : 0;
}
static int clip_open(char *err, size_t n) {
  for (int i = 0; i < 40; i++) { if (OpenClipboard(NULL)) return 1; Sleep(25); }
  werr(err, n, "opening the clipboard");
  return 0;
}
int pd_clip_get(char **out, char *err, size_t n) {
  if (!clip_open(err, n)) return -1;
  HANDLE h = GetClipboardData(CF_UNICODETEXT);
  wchar_t *w = h ? GlobalLock(h) : NULL;
  *out = w ? utf8(w) : por_strdup("");
  if (w) GlobalUnlock(h);
  CloseClipboard();
  char *d = *out; /* CRLF -> LF */
  for (char *s = *out; *s; s++) if (!(s[0] == '\r' && s[1] == '\n')) *d++ = *s;
  *d = 0;
  return 0;
}
int pd_clip_set(const char *t, char *err, size_t n) {
  int m = MultiByteToWideChar(CP_UTF8, 0, t, -1, NULL, 0);
  wchar_t *w = por_alloc((size_t)m * sizeof *w);
  MultiByteToWideChar(CP_UTF8, 0, t, -1, w, m);
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (size_t)m * 2 * sizeof(wchar_t));
  wchar_t *d = GlobalLock(h);
  for (wchar_t *s = w; *s; s++) { if (*s == L'\n' && (s == w || s[-1] != L'\r')) *d++ = L'\r'; *d++ = *s; }
  *d = 0;
  GlobalUnlock(h);
  free(w);
  if (!clip_open(err, n)) { GlobalFree(h); return -1; }
  EmptyClipboard();
  int ok = SetClipboardData(CF_UNICODETEXT, h) != NULL;
  if (!ok) { werr(err, n, "setting the clipboard"); GlobalFree(h); }
  CloseClipboard();
  return ok ? 0 : -1;
}
int pd_screen_bounds(int *x, int *y, int *w, int *h, char *err, size_t n) {
  init();
  *x = GetSystemMetrics(SM_XVIRTUALSCREEN);
  *y = GetSystemMetrics(SM_YVIRTUALSCREEN);
  *w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  *h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
  if (*w <= 0) { snprintf(err, n, "no screen"); return -1; }
  return 0;
}
static uint8_t *grab(HWND win, int x, int y, int w, int h, char *err, size_t n) {
  HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
  BITMAPINFO bi;
  memset(&bi, 0, sizeof bi);
  bi.bmiHeader.biSize = sizeof bi.bmiHeader;
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  uint8_t *px = NULL, *rgb = NULL;
  HBITMAP bm = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
  if (bm) {
    HGDIOBJ old = SelectObject(mem, bm);
    BOOL ok = win ? PrintWindow(win, mem, PW_RENDERFULLCONTENT) : BitBlt(mem, 0, 0, w, h, scr, x, y, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    if (ok) {
      rgb = por_alloc((size_t)w * (size_t)h * 3);
      for (size_t i = 0; i < (size_t)w * (size_t)h; i++) { rgb[i * 3] = px[i * 4 + 2]; rgb[i * 3 + 1] = px[i * 4 + 1]; rgb[i * 3 + 2] = px[i * 4]; }
    } else werr(err, n, "screen capture");
    SelectObject(mem, old);
    DeleteObject(bm);
  } else werr(err, n, "screen capture");
  DeleteDC(mem);
  ReleaseDC(NULL, scr);
  return rgb;
}
int pd_capture_png(const char *path, int x, int y, int w, int h, int64_t win, char *err, size_t n) {
  int sx, sy, sw, sh;
  if (pd_screen_bounds(&sx, &sy, &sw, &sh, err, n)) return -1;
  HWND hw = (HWND)(intptr_t)win;
  if (win) {
    RECT r;
    if (!GetWindowRect(hw, &r)) { snprintf(err, n, "no such window"); return -1; }
    w = r.right - r.left;
    h = r.bottom - r.top;
  } else if (!w || !h) { x = sx; y = sy; w = sw; h = sh; }
  if (w <= 0 || h <= 0 || w > 32768 || h > 32768) { snprintf(err, n, "bad capture area"); return -1; }
  uint8_t *rgb = grab(win ? hw : NULL, x, y, w, h, err, n);
  if (!rgb) return -1;
  int rc = pa_png_write(path, w, h, rgb, err, n);
  free(rgb);
  return rc;
}
int pd_pixel(int x, int y, int c[3], char *err, size_t n) {
  init();
  uint8_t *p = grab(NULL, x, y, 1, 1, err, n);
  if (!p) return -1;
  for (int i = 0; i < 3; i++) c[i] = p[i];
  free(p);
  return 0;
}
typedef struct { PaWin *w; int n, cap; } WL;
static BOOL CALLBACK each(HWND h, LPARAM lp) {
  WL *l = (WL *)lp;
  wchar_t t[512];
  int cloaked = 0;
  if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || !GetWindowTextW(h, t, 512)) return TRUE;
  if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
  /* suspended store apps are "visible" but cloaked */
  typedef HRESULT(WINAPI * Dwm)(HWND, DWORD, PVOID, DWORD);
  static Dwm f;
  static int tried;
  if (!tried) { tried = 1; HMODULE m = LoadLibraryW(L"dwmapi.dll"); FARPROC r = m ? GetProcAddress(m, "DwmGetWindowAttribute") : NULL; memcpy(&f, &r, sizeof f); }
  if (f && f(h, 14, &cloaked, sizeof cloaked) == 0 && cloaked) return TRUE;
  if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 32; l->w = por_realloc(l->w, (size_t)l->cap * sizeof *l->w); }
  PaWin *w = &l->w[l->n++];
  memset(w, 0, sizeof *w);
  RECT r = {0, 0, 0, 0};
  GetWindowRect(h, &r);
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  w->id = (int64_t)(intptr_t)h;
  w->title = utf8(t);
  w->pid = (int)pid;
  w->x = r.left;
  w->y = r.top;
  w->w = r.right - r.left;
  w->h = r.bottom - r.top;
  w->active = GetForegroundWindow() == h;
  w->minimized = IsIconic(h) != 0;
  wchar_t exe[MAX_PATH] = L"";
  DWORD m = MAX_PATH;
  HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (p) { if (!QueryFullProcessImageNameW(p, 0, exe, &m)) exe[0] = 0; CloseHandle(p); }
  wchar_t *base = wcsrchr(exe, L'\\');
  w->app = utf8(base ? base + 1 : exe);
  return TRUE;
}
int pd_win_list(PaWin **out, int *count, char *err, size_t n) {
  (void)err; (void)n;
  init();
  WL l = {NULL, 0, 0};
  EnumWindows(each, (LPARAM)&l);
  *out = l.w;
  *count = l.n;
  return 0;
}
void pd_win_free(PaWin *w, int n) { for (int i = 0; i < n; i++) { free(w[i].title); free(w[i].app); } free(w); }
int pd_win_op(int64_t id, const char *op, int x, int y, int w, int h, char *err, size_t n) {
  init();
  HWND hw = (HWND)(intptr_t)id;
  if (!IsWindow(hw)) { snprintf(err, n, "no such window"); return -1; }
  BOOL ok = TRUE;
  if (!strcmp(op, "focus")) {
    if (IsIconic(hw)) ShowWindow(hw, SW_RESTORE);
    if (GetForegroundWindow() != hw && !SetForegroundWindow(hw)) {
      /* Windows only yields the foreground to a thread attached to it */
      DWORD me = GetCurrentThreadId(), fg = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
      AttachThreadInput(me, fg, TRUE);
      BringWindowToTop(hw);
      SetForegroundWindow(hw);
      AttachThreadInput(me, fg, FALSE);
    }
    for (int i = 0; i < 25 && GetForegroundWindow() != hw; i++) Sleep(20);
    if (GetForegroundWindow() != hw) { snprintf(err, n, "Windows refused to bring the window to the foreground"); return -1; }
  } else if (!strcmp(op, "move")) ok = SetWindowPos(hw, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  else if (!strcmp(op, "resize")) ok = SetWindowPos(hw, NULL, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  else if (!strcmp(op, "minimize")) ShowWindow(hw, SW_MINIMIZE);
  else if (!strcmp(op, "maximize")) ShowWindow(hw, SW_MAXIMIZE);
  else if (!strcmp(op, "restore")) ShowWindow(hw, SW_RESTORE);
  else if (!strcmp(op, "close")) ok = PostMessageW(hw, WM_CLOSE, 0, 0);
  else { snprintf(err, n, "unknown window operation '%s'", op); return -1; }
  if (!ok) { werr(err, n, op); return -1; }
  return 0;
}
#else
typedef int pa_desktop_win_unused;
#endif
