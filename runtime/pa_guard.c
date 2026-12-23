/* Guarded versions of the core natives that change the machine or use the
 * network. native_find() resolves these before the upstream table, so plain
 * Files/HTTP/Net/Binary/DB calls obey the same policy as POORIA Automation
 * modules. Reading files is not gated. */
#include "pa.h"

#include <ctype.h>
#include <unistd.h>

#include "fs.h"

int pa_url_target(const char *url, char *out, size_t n);
int pa_driver_port(int port, int add);

static Value core(VM *vm, const char *name, Value *args, int argc) {
  const NativeEntry *e = por_core_native_find(name);
  if (!e) { pa_error(vm, "fault", "native '%s' is missing from the language runtime", name); return val_nil(); }
  return e->fn(vm, args, argc);
}
static const char *text(VM *vm, Value v, const char *fn) {
  if (is_obj(v, OBJ_STR)) return ((Str *)v.o)->bytes;
  pa_error(vm, "fault", "%s: argument must be Text", fn);
  return NULL;
}

/* Run a core native that creates `path`; remember it as ours if it was new. */
static Value creating(VM *vm, const char *name, Value *args, int argc, const char *path) {
  int existed = fs_exists(path);
  char *keep = por_strdup(path);
  Value v = core(vm, name, args, argc);
  if (!vm->has_error && !existed) pa_own_path(keep, 0);
  free(keep);
  return v;
}

static Value g_write(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "write_file");
  return p && pa_guard_write(vm, p, 1) == PA_DO ? creating(vm, "write_file", a, n, p) : val_nil();
}
static Value g_append(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "append_file");
  return p && pa_guard_write(vm, p, 0) == PA_DO ? creating(vm, "append_file", a, n, p) : val_nil();
}
static Value g_mkdir(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "fs_mkdir");
  if (!p) return val_nil();
  if (fs_is_dir(p)) return core(vm, "fs_mkdir", a, n);
  return pa_guard_write(vm, p, 0) == PA_DO ? core(vm, "fs_mkdir", a, n) : val_nil();
}
static Value g_copy(VM *vm, Value *a, int n) {
  const char *s = text(vm, a[0], "fs_copy"), *d = s ? text(vm, a[1], "fs_copy") : NULL;
  return d && pa_guard_write(vm, d, 1) == PA_DO ? creating(vm, "fs_copy", a, n, d) : val_nil();
}
static Value g_move(VM *vm, Value *a, int n) {
  const char *s = text(vm, a[0], "fs_move"), *d = s ? text(vm, a[1], "fs_move") : NULL;
  if (!d) return val_nil();
  /* moving also changes the source folder; the content itself survives */
  int g = pa_guard_write(vm, s, 0);
  if (g == PA_DENY) return val_nil();
  int h = pa_guard_write(vm, d, 1);
  return g == PA_DO && h == PA_DO ? creating(vm, "fs_move", a, n, d) : val_nil();
}
static Value g_remove(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "fs_remove");
  return p && pa_guard_delete(vm, p) == PA_DO ? core(vm, "fs_remove", a, n) : val_nil();
}
static Value g_remove_all(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "fs_remove_all");
  return p && pa_guard_delete(vm, p) == PA_DO ? core(vm, "fs_remove_all", a, n) : val_nil();
}
static Value g_rmdir(VM *vm, Value *a, int n) { /* only ever removes an empty folder */
  const char *p = text(vm, a[0], "fs_rmdir");
  if (!p) return val_nil();
  char *c = pa_abspath(p, 0);
  int g = pa_guard(vm, "files.delete", c, 1);
  free(c);
  return g == PA_DO ? core(vm, "fs_rmdir", a, n) : val_nil();
}
static Value temp_value(VM *vm, const char *name, Value *a, int n) {
  Value v = core(vm, name, a, n);
  if (!vm->has_error && is_obj(v, OBJ_STR)) pa_own_path(((Str *)v.o)->bytes, 1);
  return v;
}
static Value g_temp_file(VM *vm, Value *a, int n) { return temp_value(vm, "fs_temp_file", a, n); }
static Value g_temp_dir(VM *vm, Value *a, int n) { return temp_value(vm, "fs_temp_dir", a, n); }
static Value g_lock(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "fs_lock");
  if (!p) return val_nil();
  int g = pa_guard_write(vm, p, 0);
  return g == PA_DO ? creating(vm, "fs_lock", a, n, p) : val_bool(g == PA_SIM);
}
static Value g_bin_open(VM *vm, Value *a, int n) {
  const char *p = text(vm, a[0], "bin_open"), *m = p ? text(vm, a[1], "bin_open") : NULL;
  if (!m) return val_nil();
  if (!strcmp(m, "read")) return core(vm, "bin_open", a, n);
  int g = pa_guard_write(vm, p, !strcmp(m, "write"));
  if (g == PA_SIM) pa_error(vm, "dry-run", "binary writes to '%s' cannot be simulated in dry-run mode", p);
  return g == PA_DO ? creating(vm, "bin_open", a, n, p) : val_nil();
}
static Value g_tcp(VM *vm, const char *name, Value *a, int n) {
  const char *h = text(vm, a[0], name);
  char t[320];
  if (!h) return val_nil();
  snprintf(t, sizeof t, "%.255s:%lld", h, a[1].tag == VAL_INT ? (long long)a[1].i : 0);
  int g = pa_guard(vm, "network", t, 1);
  if (g == PA_SIM) pa_error(vm, "dry-run", "socket traffic with %s cannot be simulated in dry-run mode", t);
  return g == PA_DO ? core(vm, name, a, n) : val_nil();
}
static Value g_listen(VM *vm, Value *a, int n) { return g_tcp(vm, "tcp_listen", a, n); }
static Value g_connect(VM *vm, Value *a, int n) { return g_tcp(vm, "tcp_connect", a, n); }

/* ---- HTTP ------------------------------------------------------------------- *
 * curl does the transfer, configured through stdin so that URLs, headers and
 * bodies never appear in the process list. Redirects are followed here, one
 * hop at a time, so every host is checked against the policy. */
static void cfg(Buf *b, const char *key, const char *v, size_t n) {
  buf_printf(b, "%s = \"", key);
  for (size_t i = 0; i < n; i++) {
    char c = v[i];
    if (c == '"' || c == '\\') { buf_putc(b, '\\'); buf_putc(b, c); }
    else if (c == '\n') buf_puts(b, "\\n");
    else if (c == '\r') buf_puts(b, "\\r");
    else if (c == '\t') buf_puts(b, "\\t");
    else buf_putc(b, c);
  }
  buf_puts(b, "\"\n");
}
static int has_ctl(const char *s) {
  for (; *s; s++) if ((unsigned char)*s < 0x20) return 1;
  return 0;
}
static int name_is(const char *a, const char *b) {
  for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
  return *a == *b;
}
static void put(VM *vm, Value map, const char *k, Value v) { /* roots both while inserting */
  vm_push(vm, v);
  Value kv = val_obj(str_new(vm, k, (int)strlen(k)));
  vm_push(vm, kv);
  map_set(vm, (Map *)map.o, kv, v);
  vm_pop(vm);
  vm_pop(vm);
}
static Value response(VM *vm, int status, const char *hd, size_t hn, const char *body, size_t bn) {
  Value r = val_obj(map_new(vm, 4));
  vm_push(vm, r);
  put(vm, r, "status", val_int(status));
  Json *clean = pa_jstr(body, bn);
  put(vm, r, "body", val_obj(str_new(vm, clean->u.str, (int)strlen(clean->u.str))));
  json_free(clean);
  Value hm = val_obj(map_new(vm, 8));
  put(vm, r, "headers", hm);
  /* only the final header block counts (1xx blocks come first) */
  size_t at = 0;
  for (size_t i = 0; i + 5 < hn; i++)
    if ((i == 0 || hd[i - 1] == '\n') && !strncmp(hd + i, "HTTP/", 5)) at = i;
  while (at < hn) {
    const char *l = hd + at, *nl = memchr(l, '\n', hn - at);
    size_t ln = nl ? (size_t)(nl - l) : hn - at;
    at += ln + 1;
    while (ln && (l[ln - 1] == '\r' || l[ln - 1] == ' ')) ln--;
    const char *c = memchr(l, ':', ln);
    if (!c || c == l || (size_t)(c - l) >= 128) continue;
    char k[128];
    size_t kn = (size_t)(c - l);
    for (size_t i = 0; i < kn; i++) k[i] = (char)tolower((unsigned char)l[i]);
    k[kn] = 0;
    const char *v = c + 1;
    while (v < l + ln && (*v == ' ' || *v == '\t')) v++;
    Json *cv = pa_jstr(v, (size_t)(l + ln - v));
    put(vm, hm, k, val_obj(str_new(vm, cv->u.str, (int)strlen(cv->u.str))));
    json_free(cv);
  }
  vm_pop(vm);
  return r;
}

int pa_driver_port(int port, int add) {
  static int ports[32], n;
  if (add) { if (n < 32) ports[n++] = port; else ports[31] = port; return 1; }
  for (int i = 0; i < n; i++) if (ports[i] == port) return 1;
  return 0;
}

Value pa_http(VM *vm, const char *method, const char *url0, Map *hm, const char *body, size_t bn, long timeout_ms,
              const char *cap, int loopback) {
  char *curl = pa_which("curl");
  if (!curl) { pa_error(vm, "http", "curl was not found on PATH"); return val_nil(); }
  char *url = por_strdup(url0), meth[24], first[320] = "";
  snprintf(meth, sizeof meth, "%s", *method ? method : "GET");
  for (char *c = meth; *c; c++) if (!isalpha((unsigned char)*c)) { free(curl); free(url); pa_error(vm, "http", "bad HTTP method"); return val_nil(); }
  Value out = val_nil();
  for (int hop = 0;; hop++) {
    char target[320];
    if (hop > 10) { pa_error(vm, "http", "too many redirects"); break; }
    if (has_ctl(url) || !pa_url_target(url, target, sizeof target) || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) {
      pa_error(vm, "http", "unsupported URL (use http:// or https://)");
      break;
    }
    int safe = name_is(meth, "GET") || name_is(meth, "HEAD");
    if (loopback) {
      int port = 0;
      if (sscanf(url, "http://127.0.0.1:%d/", &port) != 1 || !pa_driver_port(port, 0)) {
        pa_error(vm, "permission", "not a WebDriver session started by this run");
        break;
      }
    } else {
      int g = pa_guard(vm, cap, target, !safe);
      if (g == PA_DENY) break;
      if (g == PA_SIM) { out = response(vm, 0, "", 0, "", 0); break; }
    }
    if (!hop) snprintf(first, sizeof first, "%s", target);
    int same_host = !strcmp(first, target);

    Buf c;
    buf_init(&c);
    char t[64];
    snprintf(t, sizeof t, "%.3f", (timeout_ms > 0 ? (double)timeout_ms : 30000.0) / 1000.0);
    buf_puts(&c, "silent\nshow-error\ngloboff\ninclude\nsuppress-connect-headers\n");
    cfg(&c, "max-time", t, strlen(t));
    cfg(&c, "proto", "=http,https", 11);
    if (loopback) cfg(&c, "noproxy", "*", 1);
    if (name_is(meth, "HEAD")) buf_puts(&c, "head\n");
    else cfg(&c, "request", meth, strlen(meth));
    int bad = 0;
    for (int i = 0; hm && i < hm->cap; i++) {
      if (hm->state[i] != 1) continue;
      if (!is_obj(hm->keys[i], OBJ_STR) || !is_obj(hm->vals[i], OBJ_STR)) { bad = 1; break; }
      const char *k = ((Str *)hm->keys[i].o)->bytes, *v = ((Str *)hm->vals[i].o)->bytes;
      if (!*k || has_ctl(k) || strchr(k, ':') || has_ctl(v)) { bad = 1; break; }
      if (!same_host && (name_is(k, "authorization") || name_is(k, "cookie") || name_is(k, "proxy-authorization") || name_is(k, "x-api-key"))) continue;
      Buf h;
      buf_init(&h);
      if (*v) buf_printf(&h, "%s: %s", k, v);
      else buf_printf(&h, "%s;", k);
      cfg(&c, "header", h.data, h.len);
      buf_free(&h);
    }
    if (loopback) cfg(&c, "header", "Content-Type: application/json; charset=utf-8", 45);
    if (bn && !safe) {
      if (memchr(body, 0, bn)) bad = 1;
      cfg(&c, "data-raw", body, bn);
    }
    cfg(&c, "url", url, strlen(url));
    buf_puts(&c, "write-out = \"\\n%{http_code} %{size_header} %{redirect_url}\"\n");
    if (bad) { buf_free(&c); pa_error(vm, "http", "headers must be single-line Text and bodies must not contain NUL"); break; }

    char *argv[] = {curl, (char *)"-q", (char *)"--config", (char *)"-", NULL};
    PaRunReq q;
    memset(&q, 0, sizeof q);
    q.argv = argv;
    q.in = c.data;
    q.in_len = c.len;
    q.timeout_ms = (timeout_ms > 0 ? timeout_ms : 30000) + 5000;
    q.max_output = 64u * 1024 * 1024;
    PaRunRes r;
    char e[512] = "";
    int rc = pa_run(&q, &r, e, sizeof e);
    buf_free(&c);
    if (rc != 0) { pa_error(vm, "http", "%s", e); break; }
    if (r.exit_code != 0 || r.timed_out || r.truncated) {
      char *m = r.err.data ? r.err.data : (char *)"";
      m[strcspn(m, "\r\n")] = 0;
      pa_error(vm, "http", "request to %s failed: %s", target, r.truncated ? "response larger than 64 MB" : r.timed_out ? "timed out" : *m ? m : "transfer error");
      pa_run_free(&r);
      break;
    }
    size_t end = r.out.len;
    while (end && r.out.data[end - 1] != '\n') end--;
    int status = 0;
    unsigned long hs = 0;
    int used = 0;
    if (!end || sscanf(r.out.data + end, "%d %lu %n", &status, &hs, &used) < 2 || hs > end - 1) {
      pa_error(vm, "http", "malformed response from %s", target);
      pa_run_free(&r);
      break;
    }
    const char *next = used ? r.out.data + end + used : "";
    if (*next && status >= 300 && status < 400 && !loopback) {
      free(url);
      url = por_strdup(next);
      if (status == 303 || ((status == 301 || status == 302) && name_is(meth, "POST"))) { snprintf(meth, sizeof meth, "GET"); bn = 0; }
      pa_run_free(&r);
      continue;
    }
    out = response(vm, status, r.out.data, hs, r.out.data + hs, end - 1 - hs);
    pa_run_free(&r);
    break;
  }
  free(url);
  free(curl);
  return out;
}

static Value g_http(VM *vm, Value *a, int n) {
  const char *m = text(vm, a[0], "http_request"), *u = m ? text(vm, a[1], "http_request") : NULL;
  if (!u) return val_nil();
  if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8)) return core(vm, "http_request", a, n); /* file:// and paths */
  if (!is_obj(a[2], OBJ_MAP) || !is_obj(a[3], OBJ_STR) || a[4].tag != VAL_INT || a[4].i < 0) {
    pa_error(vm, "fault", "http_request: expected (Text, Text, Map, Text, Int >= 0)");
    return val_nil();
  }
  Str *b = (Str *)a[3].o;
  return pa_http(vm, m, u, (Map *)a[2].o, b->bytes, (size_t)b->len, (long)a[4].i, "network", 0);
}

static const NativeEntry TABLE[] = {
    {"write_file", g_write, 2}, {"append_file", g_append, 2}, {"fs_mkdir", g_mkdir, 1}, {"fs_copy", g_copy, 2},
    {"fs_move", g_move, 2}, {"fs_remove", g_remove, 1}, {"fs_remove_all", g_remove_all, 1}, {"fs_rmdir", g_rmdir, 1},
    {"fs_temp_file", g_temp_file, 0}, {"fs_temp_dir", g_temp_dir, 0}, {"fs_lock", g_lock, 2}, {"bin_open", g_bin_open, 2},
    {"tcp_listen", g_listen, 3}, {"tcp_connect", g_connect, 3}, {"http_request", g_http, 5}, {NULL, NULL, 0}};

const NativeEntry *pa_guard_find(const char *name) {
  for (int i = 0; TABLE[i].name; i++) if (!strcmp(TABLE[i].name, name)) return &TABLE[i];
  return NULL;
}
