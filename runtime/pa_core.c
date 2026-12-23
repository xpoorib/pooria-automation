/* Policy, confirmation, dry-run, history and the pa_call dispatcher.
 *
 * Everything a script can do to the machine funnels through pa_guard() and
 * pa_confirm(). Grants come from the operator (command line, policy file or
 * an interactive prompt); no native lets a script grant itself anything. */
#ifndef _WIN32
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#endif
#include "pa.h"

#include <ctype.h>
#include <errno.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "fs.h"
#include "net.h"
#include "portable.h"

/* ---- state ---------------------------------------------------------------- */
typedef struct { char *cap, *scope; } Rule;

static struct {
  Vec allow, deny, need;       /* Rule* */
  Vec yes;                     /* char* confirmation kinds */
  int yes_all, dry_run, prompt;
  char *state_dir;
  FILE *hist;
  char run_id[40];
  int64_t t0;
  int began, sim_count;
  int argc;
  char **argv;
  char **owned;                /* open-addressed set of run-created paths */
  int owned_cap, owned_len;
  Vec temp;                    /* char* run-owned temp roots */
  Vec preconfirmed;            /* char* canonical paths */
  char *env_driver, *env_browser, *env_vision;
} G = {.prompt = 1};

static const struct { const char *name; int scoped; const char *what; } CAPS[] = {
    {"files.write", 1, "create or change files"},
    {"files.delete", 1, "delete files or folders"},
    {"process.launch", 1, "start programs"},
    {"process.shell", 0, "run shell command lines"},
    {"process.control", 1, "stop programs it did not start"},
    {"input", 0, "control the keyboard and mouse"},
    {"clipboard.read", 0, "read the clipboard"},
    {"clipboard.write", 0, "replace the clipboard"},
    {"screen", 0, "capture the screen"},
    {"window", 0, "see and control windows"},
    {"browser", 1, "control a web browser"},
    {"network", 1, "use the network"},
    {"schedule", 0, "register scheduled tasks"},
};
#define N_CAPS ((int)(sizeof CAPS / sizeof *CAPS))
static const char *KINDS[] = {"files.delete", "files.overwrite", "process.control", "window.close", "schedule"};
#define N_KINDS ((int)(sizeof KINDS / sizeof *KINDS))

static int cap_index(const char *c) {
  for (int i = 0; i < N_CAPS; i++) if (strcmp(CAPS[i].name, c) == 0) return i;
  return -1;
}
static int is_path_cap(const char *c) { return strncmp(c, "files.", 6) == 0; }
static int is_host_cap(const char *c) { return !strcmp(c, "network") || !strcmp(c, "browser"); }
static int is_prog_cap(const char *c) { return !strcmp(c, "process.launch") || !strcmp(c, "process.control"); }
static int has_sep(const char *s) { return strchr(s, '/') || strchr(s, '\\'); }

static int ieq(const char *a, const char *b) {
  for (; *a && *b; a++, b++)
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
  return *a == *b;
}
static int path_eq_n(const char *a, const char *b, size_t n) {
#ifdef _WIN32
  for (size_t i = 0; i < n; i++)
    if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
  return 1;
#else
  return strncmp(a, b, n) == 0;
#endif
}
static int path_under(const char *path, const char *root) {
  size_t n = strlen(root);
  while (n > 1 && root[n - 1] == '/') n--;
  if (strlen(path) < n || !path_eq_n(path, root, n)) return 0;
  return path[n] == 0 || path[n] == '/' || root[n - 1] == '/';
}

/* ---- text helpers ---------------------------------------------------------- */
Json *pa_jstr(const char *s, size_t n) {
  Buf b;
  buf_init(&b);
  buf_puts(&b, "");
  for (size_t i = 0; i < n;) {
    unsigned char c = (unsigned char)s[i];
    int len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    int ok = len && c && i + (size_t)len <= n;
    for (int k = 1; ok && k < len; k++) ok = ((unsigned char)s[i + (size_t)k] & 0xC0) == 0x80;
    if (ok && len == 3) {
      unsigned char d = (unsigned char)s[i + 1];
      ok = !(c == 0xE0 && d < 0xA0) && !(c == 0xED && d >= 0xA0);
    } else if (ok && len == 4) {
      unsigned char d = (unsigned char)s[i + 1];
      ok = !(c == 0xF0 && d < 0x90) && !(c == 0xF4 && d >= 0x90);
    }
    if (ok) { buf_write(&b, s + i, (size_t)len); i += (size_t)len; }
    else { buf_puts(&b, "\xEF\xBF\xBD"); i++; }
  }
  Json *j = json_str(b.data ? b.data : "");
  buf_free(&b);
  return j;
}

static void dump(Buf *b, const Json *j) {
  char t[48];
  switch (j->kind) {
    case JSON_NULL: buf_puts(b, "null"); break;
    case JSON_BOOL: buf_puts(b, j->u.b ? "true" : "false"); break;
    case JSON_NUM:
      if (j->u.num == (double)(int64_t)j->u.num) snprintf(t, sizeof t, "%lld", (long long)j->u.num);
      else snprintf(t, sizeof t, "%.17g", j->u.num);
      buf_puts(b, t);
      break;
    case JSON_STR:
      buf_putc(b, '"');
      for (const unsigned char *p = (const unsigned char *)j->u.str; p && *p; p++) {
        if (*p == '"' || *p == '\\') { buf_putc(b, '\\'); buf_putc(b, (char)*p); }
        else if (*p < 0x20) { snprintf(t, sizeof t, "\\u%04x", *p); buf_puts(b, t); }
        else buf_putc(b, (char)*p);
      }
      buf_putc(b, '"');
      break;
    case JSON_ARR:
      buf_putc(b, '[');
      for (int i = 0; i < j->u.arr.len; i++) { if (i) buf_putc(b, ','); dump(b, j->u.arr.items[i]); }
      buf_putc(b, ']');
      break;
    case JSON_OBJ:
      buf_putc(b, '{');
      for (int i = 0; i < j->u.obj.len; i++) {
        if (i) buf_putc(b, ',');
        Json k = {.kind = JSON_STR};
        k.u.str = j->u.obj.keys[i];
        dump(b, &k);
        buf_putc(b, ':');
        dump(b, j->u.obj.vals[i]);
      }
      buf_putc(b, '}');
      break;
  }
}
char *pa_json_text(const Json *j) {
  Buf b;
  buf_init(&b);
  dump(&b, j);
  return buf_take(&b);
}

void pa_error(VM *vm, const char *kind, const char *fmt, ...) {
  char m[2048];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(m, sizeof m, fmt, ap);
  va_end(ap);
  vm_raise_msg(vm, kind, "%s", m);
}

/* Terminal output and prompts must not carry control sequences chosen by a
 * script or a web page. */
static void clean_line(const char *s, char *out, size_t n) {
  size_t k = 0;
  for (; s && *s && k + 1 < n; s++) out[k++] = ((unsigned char)*s < 0x20 || *s == 0x7f) ? '?' : *s;
  out[k] = 0;
}

/* ---- canonical paths --------------------------------------------------------- */
static char *canon_existing(const char *p) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_UTF8, 0, p, -1, NULL, 0);
  wchar_t *w = por_alloc((size_t)n * sizeof *w);
  MultiByteToWideChar(CP_UTF8, 0, p, -1, w, n);
  HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS, NULL);
  free(w);
  if (h == INVALID_HANDLE_VALUE) return NULL;
  wchar_t f[4096];
  DWORD m = GetFinalPathNameByHandleW(h, f, 4096, FILE_NAME_NORMALIZED);
  CloseHandle(h);
  if (!m || m >= 4096) return NULL;
  const wchar_t *s = f;
  int unc = wcsncmp(s, L"\\\\?\\UNC\\", 8) == 0;
  if (unc) s += 8;
  else if (wcsncmp(s, L"\\\\?\\", 4) == 0) s += 4;
  char out[8192];
  WideCharToMultiByte(CP_UTF8, 0, s, -1, out, sizeof out, NULL, NULL);
  for (char *q = out; *q; q++) if (*q == '\\') *q = '/';
  if (!unc) return por_strdup(out);
  char *r = por_alloc(strlen(out) + 3);
  sprintf(r, "//%s", out);
  return r;
#else
  char *r = realpath(p, NULL);
  if (!r) return NULL;
  char *d = por_strdup(r);
  free(r);
  return d;
#endif
}
static int is_absolute(const char *p) {
#ifdef _WIN32
  return (isalpha((unsigned char)p[0]) && p[1] == ':') || p[0] == '/' || p[0] == '\\';
#else
  return p[0] == '/';
#endif
}

static char *abspath_depth(const char *path, int follow_last, int depth) {
  Buf b;
  buf_init(&b);
#ifdef _WIN32
  wchar_t w[4096], full[4096];
  if (MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 4096) && GetFullPathNameW(w, 4096, full, NULL)) {
    char u[8192];
    WideCharToMultiByte(CP_UTF8, 0, full, -1, u, sizeof u, NULL, NULL);
    for (char *q = u; *q; q++) if (*q == '\\') *q = '/';
    buf_puts(&b, u);
  } else buf_puts(&b, path);
#else
  if (!is_absolute(path)) {
    char *cwd = fs_cwd();
    buf_puts(&b, cwd ? cwd : "/");
    free(cwd);
    buf_putc(&b, '/');
  }
  buf_puts(&b, path);
#endif
  char *cur = buf_take(&b);
  size_t n = strlen(cur);
  while (n > 1 && cur[n - 1] == '/' && cur[n - 2] != ':') cur[--n] = 0;

  /* peel components until something exists, then re-append what is left */
  Vec tail;
  vec_init(&tail);
  char *base = NULL;
  int first = 1;
  for (;;) {
    char *slash = strrchr(cur, '/');
    const char *last = slash ? slash + 1 : cur;
    int may_resolve = !(first && !follow_last && strcmp(last, "..") && strcmp(last, "."));
    if (may_resolve && (base = canon_existing(cur)) != NULL) break;
#ifndef _WIN32
    if (may_resolve && depth < 8) { /* a dangling link still redirects writes */
      char lk[PATH_MAX];
      ssize_t m = readlink(cur, lk, sizeof lk - 1);
      if (m > 0) {
        lk[m] = 0;
        Buf t;
        buf_init(&t);
        if (lk[0] != '/' && slash) { buf_write(&t, cur, (size_t)(slash - cur)); buf_putc(&t, '/'); }
        buf_puts(&t, lk);
        char *next = buf_take(&t);
        base = abspath_depth(next, 1, depth + 1);
        free(next);
        break;
      }
    }
#endif
    first = 0;
    if (!slash || slash == cur) {
      if (slash && *last) vec_push(&tail, por_strdup(last));
      base = por_strdup(slash ? "/" : cur);
      break;
    }
    vec_push(&tail, por_strdup(last));
    *slash = 0;
#ifdef _WIN32
    if (strlen(cur) == 2 && cur[1] == ':') { base = por_strdup(cur); break; }
#endif
  }
  free(cur);
  buf_init(&b);
  buf_puts(&b, base);
  free(base);
  while (tail.len) {
    char *c = vec_pop(&tail);
    if (!strcmp(c, "..")) {
      char *s = b.data ? strrchr(b.data, '/') : NULL;
      if (s) { b.len = (size_t)(s == b.data ? 1 : s - b.data); b.data[b.len] = 0; }
    } else if (*c && strcmp(c, ".")) {
      if (!b.len || b.data[b.len - 1] != '/') buf_putc(&b, '/');
      buf_puts(&b, c);
    }
    free(c);
  }
  vec_free(&tail);
  return buf_take(&b);
}
char *pa_abspath(const char *path, int follow_last) { return abspath_depth(path, follow_last, 0); }

/* ---- run-owned paths ----------------------------------------------------------- */
static uint32_t hash(const char *s) {
  uint32_t h = 2166136261u;
  for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
  return h;
}
static void own_insert(char *p) {
  if ((G.owned_len + 1) * 2 > G.owned_cap) {
    char **old = G.owned;
    int oc = G.owned_cap;
    G.owned_cap = oc ? oc * 2 : 256;
    G.owned = por_calloc((size_t)G.owned_cap, sizeof(char *));
    G.owned_len = 0;
    for (int i = 0; i < oc; i++) if (old[i]) own_insert(old[i]);
    free(old);
  }
  uint32_t i = hash(p) & (uint32_t)(G.owned_cap - 1);
  while (G.owned[i]) {
    if (!strcmp(G.owned[i], p)) { free(p); return; }
    i = (i + 1) & (uint32_t)(G.owned_cap - 1);
  }
  G.owned[i] = p;
  G.owned_len++;
}
static int owned(const char *p) {
  if (!G.owned_cap) return 0;
  for (uint32_t i = hash(p) & (uint32_t)(G.owned_cap - 1); G.owned[i]; i = (i + 1) & (uint32_t)(G.owned_cap - 1))
    if (!strcmp(G.owned[i], p)) return 1;
  return 0;
}
static int in_temp(const char *p) {
  for (int i = 0; i < G.temp.len; i++) if (path_under(p, G.temp.items[i])) return 1;
  return 0;
}
void pa_own_path(const char *path, int temporary) {
  char *p = pa_abspath(path, 1);
  if (temporary) vec_push(&G.temp, p);
  else own_insert(p);
}

/* ---- rules ------------------------------------------------------------------------ */
static int add_rule(Vec *v, const char *spec, char *err, size_t n) {
  const char *eq = strchr(spec, '=');
  if (!eq && strchr(spec, ',')) {
    char *copy = por_strdup(spec), *save = copy, *c;
    int rc = 0;
    while (!rc && (c = strchr(copy, ',')) != NULL) { *c = 0; rc = add_rule(v, copy, err, n); copy = c + 1; }
    if (!rc) rc = add_rule(v, copy, err, n);
    free(save);
    return rc;
  }
  char *cap = eq ? por_strndup(spec, (size_t)(eq - spec)) : por_strdup(spec);
  int ci = cap_index(cap);
  if (ci < 0) {
    snprintf(err, n, "unknown permission '%s' (see: pooria-automation permissions)", cap);
    free(cap);
    return -1;
  }
  if (eq && (!CAPS[ci].scoped || !eq[1])) {
    snprintf(err, n, "permission '%s' %s", cap, eq[1] ? "does not take a scope" : "has an empty scope");
    free(cap);
    return -1;
  }
  Rule *r = por_calloc(1, sizeof *r);
  r->cap = cap;
  if (eq) {
    int path = is_path_cap(cap) || (is_prog_cap(cap) && has_sep(eq + 1));
    r->scope = path ? pa_abspath(eq + 1, 1) : por_strdup(eq + 1);
  }
  vec_push(v, r);
  return 0;
}
int pa_policy_allow(const char *s, char *err, size_t n) { return add_rule(&G.allow, s, err, n); }
int pa_policy_deny(const char *s, char *err, size_t n) { return add_rule(&G.deny, s, err, n); }
int pa_policy_yes(const char *kinds, char *err, size_t n) {
  if (!kinds) { G.yes_all = 1; return 0; }
  char *copy = por_strdup(kinds);
  for (char *t = strtok(copy, ","); t; t = strtok(NULL, ",")) {
    int ok = 0;
    for (int i = 0; i < N_KINDS; i++) ok |= !strcmp(KINDS[i], t);
    if (!ok) { snprintf(err, n, "unknown confirmation kind '%s'", t); free(copy); return -1; }
    vec_push(&G.yes, por_strdup(t));
  }
  free(copy);
  return 0;
}
int pa_policy_file(const char *path, char *err, size_t n) {
  char *text = NULL, *why = NULL;
  size_t len = 0;
  text = fs_read_file_max(path, 1 << 20, &len, &why);
  if (!text) { snprintf(err, n, "cannot read policy '%s'", path); free(why); return -1; }
  char je[256];
  Json *j = json_parse(text, len, je, sizeof je);
  free(text);
  if (!j || j->kind != JSON_OBJ) { snprintf(err, n, "policy '%s' is not a JSON object", path); json_free(j); return -1; }
  int rc = 0;
  for (int i = 0; i < j->u.obj.len && !rc; i++) {
    const char *k = j->u.obj.keys[i];
    Json *v = j->u.obj.vals[i];
    int which = !strcmp(k, "allow") ? 0 : !strcmp(k, "deny") ? 1 : !strcmp(k, "confirmed") ? 2 : -1;
    if (which >= 0 && v->kind == JSON_ARR) {
      for (int m = 0; m < v->u.arr.len && !rc; m++) {
        Json *s = v->u.arr.items[m];
        if (s->kind != JSON_STR) { snprintf(err, n, "policy '%s': '%s' must contain strings", path, k); rc = -1; }
        else if (which == 2) rc = pa_policy_yes(s->u.str, err, n);
        else rc = add_rule(which ? &G.deny : &G.allow, s->u.str, err, n);
      }
    } else if (!strcmp(k, "dry_run") && v->kind == JSON_BOOL) {
      if (v->u.b) G.dry_run = 1;
    } else { /* a typo in a security file must not pass silently */
      snprintf(err, n, "policy '%s': unknown or malformed key '%s'", path, k);
      rc = -1;
    }
  }
  json_free(j);
  return rc;
}
void pa_set_dry_run(int on) { if (on) G.dry_run = 1; }
void pa_set_prompt(int on) { G.prompt = on; }
void pa_set_script_args(int argc, char **argv) { G.argc = argc; G.argv = argv; }

static int host_match(const char *scope, const char *target) {
  /* scope: host | *.host | host:port ; target: host:port or a scheme word */
  const char *sp = strrchr(scope, ':'), *tp = strrchr(target, ':');
  if (sp && strchr(scope, ']') && sp < strchr(scope, ']')) sp = NULL;
  if (tp && strchr(target, ']') && tp < strchr(target, ']')) tp = NULL;
  size_t sl = sp ? (size_t)(sp - scope) : strlen(scope), tl = tp ? (size_t)(tp - target) : strlen(target);
  if (sp && (!tp || strcmp(sp, tp))) return 0;
  char s[300], t[300];
  if (sl >= sizeof s || tl >= sizeof t) return 0;
  memcpy(s, scope, sl); s[sl] = 0;
  memcpy(t, target, tl); t[tl] = 0;
  if (s[0] == '*' && s[1] == '.') return tl > sl - 1 && ieq(t + tl - (sl - 1), s + 1);
  return ieq(s, t);
}
static int prog_match(const char *scope, const char *name, const char *resolved) {
  if (has_sep(scope)) return resolved && strlen(resolved) == strlen(scope) && path_eq_n(resolved, scope, strlen(scope));
  if (!name || has_sep(name)) return 0;
  size_t n = strlen(name), m = strlen(scope);
#ifdef _WIN32
  if (n > 4 && ieq(name + n - 4, ".exe")) n -= 4;
  if (m > 4 && ieq(scope + m - 4, ".exe")) m -= 4;
  return n == m && path_eq_n(name, scope, n);
#else
  return n == m && !strcmp(name, scope);
#endif
}
static int matches(const Vec *v, const char *cap, const char *target, const char *resolved) {
  for (int i = 0; i < v->len; i++) {
    const Rule *r = v->items[i];
    if (strcmp(r->cap, cap)) continue;
    if (!r->scope) return 1;
    if (is_path_cap(cap) ? path_under(target, r->scope)
        : is_host_cap(cap) ? host_match(r->scope, target)
                           : prog_match(r->scope, target, resolved)) return 1;
  }
  return 0;
}

/* ---- history ------------------------------------------------------------------------- */
const char *pa_state_dir(void) {
  if (G.state_dir) return G.state_dir;
  Buf b;
  buf_init(&b);
  const char *e = getenv("POORIA_AUTOMATION_HOME"), *h = getenv("HOME");
  if (e && *e) buf_puts(&b, e);
#ifdef _WIN32
  else if ((e = getenv("LOCALAPPDATA")) && *e) buf_printf(&b, "%s/POORIA/automation", e);
#elif defined(__APPLE__)
  else if (h && *h) buf_printf(&b, "%s/Library/Application Support/pooria-automation", h);
#else
  else if ((e = getenv("XDG_STATE_HOME")) && *e) buf_printf(&b, "%s/pooria-automation", e);
  else if (h && *h) buf_printf(&b, "%s/.local/state/pooria-automation", h);
#endif
  else buf_puts(&b, ".pooria-automation");
  char *raw = buf_take(&b);
  (void)h;
  G.state_dir = pa_abspath(raw, 1);
  free(raw);
  return G.state_dir;
}
void pa_set_state_dir(const char *d) { char *p = pa_abspath(d, 1); free(G.state_dir); G.state_dir = p; }

static FILE *history_file(void) {
  if (G.hist) return G.hist;
  if (fs_mkdir_p(pa_state_dir()) != 0) return NULL;
  char p[PATH_MAX + 32], old[PATH_MAX + 40];
  snprintf(p, sizeof p, "%s/history.jsonl", pa_state_dir());
  if (fs_file_size(p) > 16 * 1024 * 1024) {
    snprintf(old, sizeof old, "%s.1", p);
    remove(old);
    rename(p, old);
  }
#ifndef _WIN32
  mode_t m = umask(077);
#endif
  G.hist = fopen(p, "ab");
#ifndef _WIN32
  umask(m);
#endif
  return G.hist;
}
void pa_history(const char *event, Json *fields) {
  FILE *f = G.began ? history_file() : NULL;
  if (f) {
    Json *o = json_obj();
    char ts[40];
    time_t now = time(NULL);
    strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", gmtime(&now));
    json_obj_set(o, "ts", json_str(ts));
    json_obj_set(o, "run", json_str(G.run_id));
    json_obj_set(o, "event", json_str(event));
    for (int i = 0; fields && i < fields->u.obj.len; i++) {
      json_obj_set(o, fields->u.obj.keys[i], fields->u.obj.vals[i]);
      fields->u.obj.vals[i] = json_new(JSON_NULL);
    }
    char *s = pa_json_text(o);
    fprintf(f, "%s\n", s);
    fflush(f);
    free(s);
    json_free(o);
  }
  json_free(fields);
}
static void audit(const char *cap, const char *target, const char *decision) {
  Json *f = json_obj();
  json_obj_set(f, "cap", json_str(cap));
  json_obj_set(f, "target", pa_jstr(target ? target : "", target ? strlen(target) : 0));
  json_obj_set(f, "decision", json_str(decision));
  pa_history("action", f);
}
static void sim_note(const char *cap, const char *target) {
  char t[1024];
  clean_line(target ? target : "", t, sizeof t);
  fprintf(stderr, "[dry-run] %s%s%s\n", cap, *t ? ": " : "", t);
  G.sim_count++;
  audit(cap, target, "simulated");
}

/* ---- guard ------------------------------------------------------------------------------ */
static void remember_need(const char *cap, const char *target) {
  for (int i = 0; i < G.need.len; i++) {
    Rule *r = G.need.items[i];
    if (!strcmp(r->cap, cap) && !strcmp(r->scope ? r->scope : "", target ? target : "")) return;
  }
  if (G.need.len >= 200) return;
  Rule *r = por_calloc(1, sizeof *r);
  r->cap = por_strdup(cap);
  r->scope = target ? por_strdup(target) : NULL;
  vec_push(&G.need, r);
}

static int guard2(VM *vm, const char *cap, const char *target, const char *resolved, int mutating) {
  int ci = cap_index(cap);
  if (ci < 0) { pa_error(vm, "fault", "unknown permission '%s'", cap); return PA_DENY; }
  const char *shown = target ? target : "";
  if (matches(&G.deny, cap, target ? target : "", resolved)) {
    audit(cap, shown, "denied");
    pa_error(vm, "permission", "permission denied: %s%s%s is blocked by policy", cap, *shown ? " " : "", shown);
    return PA_DENY;
  }
  int ok = matches(&G.allow, cap, target ? target : "", resolved);
  if (G.dry_run) {
    if (!ok) remember_need(cap, CAPS[ci].scoped && *shown ? shown : NULL);
    if (mutating || !ok) { sim_note(cap, shown); return PA_SIM; }
    return PA_DO;
  }
  if (!ok && G.prompt && pa_tty_present()) {
    char t[512], q[900], a[16];
    clean_line(shown, t, sizeof t);
    snprintf(q, sizeof q, "\nPermission request: this automation wants to %s\n  %s%s%s\nAllow? [y]es once, [a]lways this run, [N]o: ",
             CAPS[ci].what, cap, *t ? " -> " : "", t);
    if (pa_tty_ask(q, a, sizeof a)) {
      char c = (char)tolower((unsigned char)a[0]);
      if (c == 'a') {
        Rule *r = por_calloc(1, sizeof *r);
        r->cap = por_strdup(cap);
        vec_push(&G.allow, r);
      }
      ok = c == 'y' || c == 'a';
    }
  }
  if (!ok) {
    audit(cap, shown, "denied");
    pa_error(vm, "permission", "permission denied: %s%s%s (grant it with --allow %s%s%s)", cap, *shown ? " " : "", shown,
             cap, CAPS[ci].scoped && *shown ? "=" : "", CAPS[ci].scoped ? shown : "");
    return PA_DENY;
  }
  if (mutating) audit(cap, shown, "allowed");
  return PA_DO;
}
int pa_guard(VM *vm, const char *cap, const char *target, int mutating) { return guard2(vm, cap, target, NULL, mutating); }
int pa_guard_program(VM *vm, const char *name, const char *resolved) {
  return guard2(vm, "process.launch", has_sep(name) ? resolved : name, resolved, 1);
}

int pa_confirm(VM *vm, const char *kind, const char *what, const char *target) {
  int ok = G.yes_all || G.dry_run;
  for (int i = 0; i < G.yes.len; i++) ok |= !strcmp(G.yes.items[i], kind);
  if (ok) return 1;
  int asked = 0;
  if (G.prompt && pa_tty_present()) {
    char t[700], q[900], a[16];
    clean_line(target, t, sizeof t);
    snprintf(q, sizeof q, "\nConfirm: %s\n  %s\nProceed? [y]es, [a]ll like this, [N]o: ", what, t);
    asked = pa_tty_ask(q, a, sizeof a);
    if (asked) {
      char c = (char)tolower((unsigned char)a[0]);
      if (c == 'a') vec_push(&G.yes, por_strdup(kind));
      ok = c == 'y' || c == 'a';
    }
  }
  audit(kind, target, ok ? "confirmed" : "declined");
  if (!ok)
    pa_error(vm, "declined", asked ? "declined: %s %s" : "confirmation required: %s %s (re-run with --yes=%s, or in a terminal)", what,
             target, kind);
  return ok;
}

static int state_dir_blocked(VM *vm, const char *cap, const char *p) {
  if (!path_under(p, pa_state_dir()) && !path_under(pa_state_dir(), p)) return 0;
  if (!path_under(p, pa_state_dir()) && strcmp(cap, "files.delete")) return 0;
  audit(cap, p, "denied");
  pa_error(vm, "permission", "permission denied: the automation history and schedule store is read-only for scripts");
  return 1;
}
static int preconfirmed(const char *p) {
  for (int i = 0; i < G.preconfirmed.len; i++) if (!strcmp(G.preconfirmed.items[i], p)) return 1;
  return 0;
}
int pa_guard_write(VM *vm, const char *path, int truncates) {
  char *p = pa_abspath(path, 1);
  int rc = PA_DO;
  if (!in_temp(p)) {
    if (state_dir_blocked(vm, "files.write", p)) rc = PA_DENY;
    else rc = pa_guard(vm, "files.write", p, 1);
    if (rc == PA_DO && truncates && fs_is_file(p) && !owned(p) && !preconfirmed(p) &&
        !pa_confirm(vm, "files.overwrite", "overwrite an existing file", p)) rc = PA_DENY;
  }
  free(p);
  return rc;
}
int pa_guard_delete(VM *vm, const char *path) {
  char *p = pa_abspath(path, 0);
  int rc = PA_DO;
  if (!in_temp(p)) {
    char *home = getenv("HOME") ? pa_abspath(getenv("HOME"), 1) : NULL;
    size_t n = strlen(p);
    if (n <= 1 || (n <= 3 && p[1] == ':') || (home && path_under(home, p))) {
      audit("files.delete", p, "denied");
      pa_error(vm, "permission", "refusing to delete '%s': it is a filesystem root or contains the home directory", p);
      rc = PA_DENY;
    } else if (state_dir_blocked(vm, "files.delete", p)) rc = PA_DENY;
    else rc = pa_guard(vm, "files.delete", p, 1);
    free(home);
    if (rc == PA_DO && !owned(p) && !preconfirmed(p) &&
        !pa_confirm(vm, "files.delete", fs_is_dir(p) ? "permanently delete a folder and its contents" : "permanently delete a file", p))
      rc = PA_DENY;
  }
  free(p);
  return rc;
}

/* ---- lifecycle ------------------------------------------------------------------------------ */
static char *env_copy(const char *n) { const char *v = getenv(n); return por_strdup(v ? v : ""); }
void pa_startup(void) {
  free(pa_which("")); /* snapshot PATH before any script can change it */
  G.env_driver = env_copy("POORIA_WEBDRIVER");
  G.env_browser = env_copy("POORIA_BROWSER_BINARY");
  G.env_vision = env_copy("POORIA_VISION_BIN");
}
void pa_run_begin(const char *command, const char *subject) {
  G.t0 = pa_now_ms();
  snprintf(G.run_id, sizeof G.run_id, "%llx-%x", (unsigned long long)G.t0, (unsigned)getpid() & 0xffffu);
  G.began = 1;
  Json *f = json_obj();
  json_obj_set(f, "command", json_str(command));
  json_obj_set(f, "subject", pa_jstr(subject, strlen(subject)));
  json_obj_set(f, "dry_run", json_bool(G.dry_run));
  pa_history("run.start", f);
}
void pa_run_end(int code) {
  if (!G.began) return;
  if (G.dry_run) {
    fprintf(stderr, "[dry-run] %d action(s) simulated; nothing was changed.\n", G.sim_count);
    if (G.need.len) fprintf(stderr, "[dry-run] a real run needs these grants:\n");
    for (int i = 0; i < G.need.len; i++) {
      Rule *r = G.need.items[i];
      int covered = 0; /* list the narrowest set: skip what another line implies */
      for (int k = 0; k < G.need.len && !covered; k++) {
        Rule *q = G.need.items[k];
        if (k == i || strcmp(q->cap, r->cap) || !q->scope) continue;
        covered = !r->scope || (is_path_cap(r->cap) && strcmp(q->scope, r->scope) && path_under(r->scope, q->scope));
      }
      if (covered) continue;
      char t[700];
      clean_line(r->scope ? r->scope : "", t, sizeof t);
      fprintf(stderr, "  --allow \"%s%s%s\"\n", r->cap, *t ? "=" : "", t);
    }
  }
  Json *f = json_obj();
  json_obj_set(f, "exit", json_num(code));
  json_obj_set(f, "ms", json_num((double)(pa_now_ms() - G.t0)));
  pa_history("run.end", f);
  G.began = 0;
}
void pa_shutdown(void) {
  pa_kill_children();
  for (int i = 0; i < G.temp.len; i++) { fs_rm_rf(G.temp.items[i]); free(G.temp.items[i]); }
  G.temp.len = 0;
  if (G.hist) { fclose(G.hist); G.hist = NULL; }
}

/* ---- op helpers -------------------------------------------------------------------------------- */
#define OP(name) static void name(VM *vm, const Json *p, Json *o)
#define UNUSED (void)vm, (void)p, (void)o
#define STR(k) json_get_str(p, k, "")
#define INT(k, d) ((int)json_get_num(p, k, d))
static const char *BLANK = "";

static void set_text(Json *o, const char *k, const Buf *b) { json_obj_set(o, k, pa_jstr(b->data ? b->data : BLANK, b->len)); }
static void desk_error(VM *vm, const char *e) { pa_error(vm, "desktop", "%s", e); }

OP(op_info) {
  UNUSED;
  char note[256] = "";
  json_obj_set(o, "version", json_str(PA_VERSION));
  json_obj_set(o, "language", json_str(POR_VERSION));
#ifdef _WIN32
  json_obj_set(o, "os", json_str("windows"));
#elif defined(__APPLE__)
  json_obj_set(o, "os", json_str("macos"));
#else
  json_obj_set(o, "os", json_str("linux"));
#endif
  json_obj_set(o, "desktop", json_str(pd_backend(note, sizeof note)));
  json_obj_set(o, "desktop_note", json_str(note));
  json_obj_set(o, "dry_run", json_bool(G.dry_run));
  json_obj_set(o, "state_dir", json_str(pa_state_dir()));
  json_obj_set(o, "run_id", json_str(G.run_id));
  json_obj_set(o, "webdriver", json_str(G.env_driver));
  json_obj_set(o, "browser_binary", json_str(G.env_browser));
  json_obj_set(o, "vision_binary", json_str(G.env_vision));
  char *self = pa_self_path();
  json_obj_set(o, "executable", json_str(self ? self : ""));
  free(self);
  Json *a = json_arr();
  for (int i = 0; i < G.argc; i++) json_arr_push(a, pa_jstr(G.argv[i], strlen(G.argv[i])));
  json_obj_set(o, "args", a);
}
OP(op_dry_on) { UNUSED; G.dry_run = 1; }
OP(op_caps) {
  UNUSED;
  Json *a = json_arr();
  for (int i = 0; i < N_CAPS; i++) {
    Json *c = json_obj();
    json_obj_set(c, "name", json_str(CAPS[i].name));
    json_obj_set(c, "about", json_str(CAPS[i].what));
    json_obj_set(c, "scoped", json_bool(CAPS[i].scoped));
    Json *g = json_arr();
    for (int k = 0; k < G.allow.len; k++) {
      Rule *r = G.allow.items[k];
      if (!strcmp(r->cap, CAPS[i].name)) json_arr_push(g, json_str(r->scope ? r->scope : "*"));
    }
    json_obj_set(c, "granted", g);
    json_arr_push(a, c);
  }
  json_obj_set(o, "permissions", a);
  Json *y = json_arr();
  for (int i = 0; i < N_KINDS; i++) {
    int ok = G.yes_all;
    for (int k = 0; k < G.yes.len; k++) ok |= !strcmp(G.yes.items[k], KINDS[i]);
    if (ok) json_arr_push(y, json_str(KINDS[i]));
  }
  json_obj_set(o, "confirmed", y);
}
/* Does the current policy cover a grant spec? Never prompts, never raises. */
static int spec_granted(const char *spec) {
  Vec one;
  vec_init(&one);
  char e[200];
  if (add_rule(&one, spec, e, sizeof e) != 0) return 0;
  int ok = one.len > 0;
  for (int i = 0; i < one.len; i++) {
    Rule *r = one.items[i];
    if (r->scope) ok &= matches(&G.allow, r->cap, r->scope, r->scope) && !matches(&G.deny, r->cap, r->scope, r->scope);
    else {
      int any = 0;
      for (int k = 0; k < G.allow.len; k++) any |= !strcmp(((Rule *)G.allow.items[k])->cap, r->cap) && !((Rule *)G.allow.items[k])->scope;
      for (int k = 0; k < G.deny.len; k++) any &= strcmp(((Rule *)G.deny.items[k])->cap, r->cap) != 0;
      ok &= any;
    }
  }
  return ok;
}
/* Raise an Error with a chosen kind, which plain `raise "text"` cannot do. */
OP(op_fail) {
  UNUSED;
  const char *k = STR("kind");
  pa_error(vm, *k ? k : "error", "%s", STR("message"));
}
OP(op_console) {
  UNUSED;
  fflush(stdout);
  fprintf(stderr, "%s\n", STR("line"));
}
OP(op_granted) { UNUSED; json_obj_set(o, "granted", json_bool(spec_granted(STR("spec")))); }
OP(op_require) {
  const char *cap = STR("cap"), *t = STR("target");
  char *c = is_path_cap(cap) ? pa_abspath(t, 1) : por_strdup(t);
  int g = pa_guard(vm, cap, c, 1);
  free(c);
  json_obj_set(o, "simulate", json_bool(g == PA_SIM));
}
OP(op_confirm) {
  UNUSED;
  pa_confirm(vm, STR("kind"), STR("what"), STR("target"));
}
/* One prompt for a whole batch: lists the first entries and the total, then
 * treats exactly those paths as confirmed. */
OP(op_confirm_batch) {
  UNUSED;
  Json *a = json_obj_get(p, "paths");
  const char *kind = STR("kind");
  int del = !strcmp(kind, "files.delete");
  if (!a || a->kind != JSON_ARR || !a->u.arr.len) return;
  Vec ask; /* what this run did not create itself */
  vec_init(&ask);
  Buf b;
  buf_init(&b);
  for (int i = 0; i < a->u.arr.len; i++) {
    if (a->u.arr.items[i]->kind != JSON_STR) continue;
    char *c = pa_abspath(a->u.arr.items[i]->u.str, !del);
    if (in_temp(c) || owned(c)) { free(c); continue; }
    if (ask.len < 8) buf_printf(&b, "%s%s", ask.len ? " | " : "", c);
    vec_push(&ask, c);
  }
  if (ask.len > 8) buf_printf(&b, " | ... %d more", ask.len - 8);
  char w[80];
  snprintf(w, sizeof w, "%s %d item(s):", del ? "permanently delete" : "overwrite", ask.len);
  int ok = !ask.len || pa_confirm(vm, kind, w, b.data ? b.data : "");
  for (int i = 0; i < ask.len; i++) {
    if (ok) vec_push(&G.preconfirmed, ask.items[i]);
    else free(ask.items[i]);
  }
  vec_free(&ask);
  buf_free(&b);
}
OP(op_history) {
  UNUSED;
  const char *ev = STR("event");
  if (strncmp(ev, "workflow", 8) && strncmp(ev, "log", 3) && strncmp(ev, "schedule", 8) && strncmp(ev, "retry", 5)) {
    pa_error(vm, "fault", "history event '%s' is reserved", ev);
    return;
  }
  Json *f = json_obj_get(p, "fields"), *c = json_obj();
  for (int i = 0; f && f->kind == JSON_OBJ && i < f->u.obj.len; i++) {
    const char *k = f->u.obj.keys[i];
    if (!strcmp(k, "ts") || !strcmp(k, "run") || !strcmp(k, "event")) continue;
    char *t = pa_json_text(f->u.obj.vals[i]);
    json_obj_set(c, k, json_parse(t, strlen(t), NULL, 0));
    free(t);
  }
  pa_history(ev, c);
}

/* ---- process ops ---------------------------------------------------------------------------------- */
static char **str_list(const Json *a, const char *first) {
  int n = a && a->kind == JSON_ARR ? a->u.arr.len : 0, k = 0;
  char **v = por_calloc((size_t)n + 2, sizeof *v);
  if (first) v[k++] = por_strdup(first);
  for (int i = 0; i < n; i++)
    if (a->u.arr.items[i]->kind == JSON_STR) v[k++] = por_strdup(a->u.arr.items[i]->u.str);
  return v;
}
static char **env_list(const Json *e) {
  int n = e && e->kind == JSON_OBJ ? e->u.obj.len : 0, k = 0;
  char **v = por_calloc((size_t)n + 1, sizeof *v);
  for (int i = 0; i < n; i++) {
    const char *key = e->u.obj.keys[i];
    if (e->u.obj.vals[i]->kind != JSON_STR || !*key || strchr(key, '=')) continue;
    size_t z = strlen(key) + strlen(e->u.obj.vals[i]->u.str) + 2;
    v[k] = por_alloc(z);
    snprintf(v[k++], z, "%s=%s", key, e->u.obj.vals[i]->u.str);
  }
  return v;
}
static void free_list(char **v) { for (int i = 0; v && v[i]; i++) free(v[i]); free(v); }

static void run_result(VM *vm, Json *o, const PaRunReq *q) {
  PaRunRes r;
  char e[512] = "";
  if (pa_run(q, &r, e, sizeof e) != 0) { pa_error(vm, "process", "%s", e); return; }
  json_obj_set(o, "exit_code", json_num(r.exit_code));
  json_obj_set(o, "timed_out", json_bool(r.timed_out));
  json_obj_set(o, "truncated", json_bool(r.truncated));
  json_obj_set(o, "ms", json_num((double)r.ms));
  set_text(o, "stdout", &r.out);
  set_text(o, "stderr", &r.err);
  pa_run_free(&r);
}
static void sim_run(Json *o) {
  json_obj_set(o, "exit_code", json_num(0));
  json_obj_set(o, "timed_out", json_bool(0));
  json_obj_set(o, "truncated", json_bool(0));
  json_obj_set(o, "ms", json_num(0));
  json_obj_set(o, "stdout", json_str(""));
  json_obj_set(o, "stderr", json_str(""));
  json_obj_set(o, "simulated", json_bool(1));
}
static void proc_start(VM *vm, const Json *p, Json *o, int spawn) {
  const char *cmd = STR("cmd");
  char *exe = pa_which(cmd);
  if (!exe) { pa_error(vm, "process", "program not found: '%s'", cmd); return; }
  int g = pa_guard_program(vm, cmd, exe);
  PaRunReq q;
  memset(&q, 0, sizeof q);
  q.argv = str_list(json_obj_get(p, "args"), exe);
  q.env = env_list(json_obj_get(p, "env"));
  const char *cwd = STR("cwd");
  q.cwd = *cwd ? cwd : NULL;
  q.in = STR("stdin");
  q.in_len = strlen(q.in);
  q.timeout_ms = (long)json_get_num(p, "timeout_ms", 60000);
  q.max_output = (size_t)json_get_num(p, "max_output", 16 * 1024 * 1024);
  if (g == PA_SIM) {
    if (spawn) json_obj_set(o, "pid", json_num(0)), json_obj_set(o, "simulated", json_bool(1));
    else sim_run(o);
  } else if (g == PA_DO) {
    if (!spawn) run_result(vm, o, &q);
    else {
      int64_t pid = 0;
      char e[512] = "";
      if (pa_spawn(&q, json_get_bool(p, "detached", 0), &pid, e, sizeof e) != 0) pa_error(vm, "process", "%s", e);
      json_obj_set(o, "pid", json_num((double)pid));
    }
  }
  free_list(q.argv);
  free_list(q.env);
  free(exe);
}
OP(op_run) { proc_start(vm, p, o, 0); }
OP(op_spawn) { proc_start(vm, p, o, 1); }
OP(op_which) {
  UNUSED;
  char *e = pa_which(STR("cmd"));
  json_obj_set(o, "path", json_str(e ? e : ""));
  free(e);
}
OP(op_shell) {
  const char *line = STR("line");
  int g = pa_guard(vm, "process.shell", line, 1);
  if (g == PA_SIM) { sim_run(o); return; }
  if (g != PA_DO) return;
  PaRunReq q;
  memset(&q, 0, sizeof q);
  const char *cwd = STR("cwd");
  q.cwd = *cwd ? cwd : NULL;
  q.timeout_ms = (long)json_get_num(p, "timeout_ms", 60000);
  q.max_output = 16 * 1024 * 1024;
#ifdef _WIN32
  char *exe = pa_which("cmd.exe");
  Buf b;
  buf_init(&b);
  buf_printf(&b, "cmd.exe /d /s /c \"%s\"", line);
  char *argv[] = {exe, NULL};
  q.raw_cmdline = b.data;
#else
  char *exe = por_strdup("/bin/sh");
  char *argv[] = {exe, (char *)"-c", (char *)line, NULL};
#endif
  q.argv = argv;
  if (exe) run_result(vm, o, &q);
#ifdef _WIN32
  buf_free(&b);
#endif
  free(exe);
}
OP(op_wait) {
  int ex = 0, code = 0;
  char e[256] = "";
  int64_t pid = (int64_t)json_get_num(p, "pid", 0);
  if (!pid && G.dry_run) { json_obj_set(o, "exited", json_bool(1)); json_obj_set(o, "exit_code", json_num(0)); return; }
  if (pa_wait(pid, (long)json_get_num(p, "timeout_ms", 0), &ex, &code, e, sizeof e) != 0) { pa_error(vm, "process", "%s", e); return; }
  json_obj_set(o, "exited", json_bool(ex));
  json_obj_set(o, "exit_code", json_num(ex ? code : -1));
}
OP(op_kill) {
  UNUSED;
  int64_t pid = (int64_t)json_get_num(p, "pid", 0);
  char e[256] = "";
  if (!pid && G.dry_run) { sim_note("process.control", "stop started process"); return; }
  if (pid <= 1 || pid == (int64_t)getpid()) { pa_error(vm, "process", "refusing to stop process %lld", (long long)pid); return; }
  if (!pa_is_child(pid)) {
    PaProc *ps = NULL;
    int n = 0;
    const char *name = NULL;
    pa_proc_list(&ps, &n, e, sizeof e);
    for (int i = 0; i < n; i++) if (ps[i].pid == pid) name = ps[i].name;
    if (!name) { pa_proc_list_free(ps, n); pa_error(vm, "process", "no such process: %lld", (long long)pid); return; }
    int g = guard2(vm, "process.control", name, NULL, 1);
    char what[64];
    snprintf(what, sizeof what, "stop process %lld", (long long)pid);
    int go = g == PA_DO && pa_confirm(vm, "process.control", what, name);
    pa_proc_list_free(ps, n);
    if (!go) return;
  } else if (G.dry_run) { sim_note("process.control", "stop started process"); return; }
  if (pa_kill(pid, json_get_bool(p, "force", 0), e, sizeof e) != 0) pa_error(vm, "process", "%s", e);
}
OP(op_ps) {
  UNUSED;
  PaProc *ps = NULL;
  int n = 0;
  char e[256] = "";
  if (pa_proc_list(&ps, &n, e, sizeof e) != 0) { pa_error(vm, "process", "%s", e); return; }
  Json *a = json_arr();
  for (int i = 0; i < n; i++) {
    Json *x = json_obj();
    json_obj_set(x, "pid", json_num((double)ps[i].pid));
    json_obj_set(x, "parent", json_num((double)ps[i].ppid));
    json_obj_set(x, "name", pa_jstr(ps[i].name, strlen(ps[i].name)));
    json_arr_push(a, x);
  }
  json_obj_set(o, "processes", a);
  pa_proc_list_free(ps, n);
}
OP(op_open) {
  UNUSED;
  const char *t = STR("target");
  int web = !strncmp(t, "http://", 7) || !strncmp(t, "https://", 8);
  if (!web && !fs_exists(t)) { pa_error(vm, "process", "cannot open '%s': not a file, folder or http(s) URL", t); return; }
  /* opening a program or script would run it: that needs Proc.run and its own grant */
  static const char *EXEC[] = {".exe", ".com", ".bat", ".cmd", ".ps1", ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh", ".msi", ".msc", ".scr",
                               ".lnk", ".url", ".hta", ".cpl", ".reg", ".jar", ".pif", ".application", ".desktop", ".app", ".command", ".sh", ".workflow", NULL};
  const char *dot = strrchr(t, '.');
  for (int i = 0; !web && dot && EXEC[i]; i++) {
    char ext[16];
    snprintf(ext, sizeof ext, "%s", dot);
    for (size_t k = strlen(ext); k && (ext[k - 1] == '/' || ext[k - 1] == ' ' || ext[k - 1] == '.'); k--) ext[k - 1] = 0;
    if (ieq(ext, EXEC[i])) { pa_error(vm, "permission", "'%s' is executable; start it with Proc.run or Proc.launch instead", t); return; }
  }
  int g = guard2(vm, "process.launch", "open", NULL, 1);
  char e[256] = "";
  char *abs = web ? por_strdup(t) : pa_abspath(t, 1);
  if (g == PA_DO && pa_open_target(abs, e, sizeof e) != 0) pa_error(vm, "process", "%s", e);
  free(abs);
}

/* ---- desktop ops ------------------------------------------------------------------------------------- */
#define DESK(call) do { if ((call) != 0) { desk_error(vm, e); return; } } while (0)
/* Moving the pointer into the top-left corner aborts input automation. */
static int input_ready(VM *vm, const char *what) {
  int g = pa_guard(vm, "input", what, 1);
  if (g != PA_DO) return g;
  int x = 1, y = 1;
  char e[256] = "";
  if (pd_mouse_pos(&x, &y, e, sizeof e) != 0) { desk_error(vm, e); return PA_DENY; }
  if (x <= 0 && y <= 0) {
    audit("input", what, "failsafe");
    pa_error(vm, "failsafe", "input stopped: the pointer is in the top-left corner (fail-safe)");
    return PA_DENY;
  }
  return PA_DO;
}
OP(op_mpos) {
  int x, y;
  char e[256] = "";
  int g = pa_guard(vm, "input", "pointer position", 0);
  if (g == PA_DENY) return;
  if (g == PA_SIM) x = y = 0;
  else if (pd_mouse_pos(&x, &y, e, sizeof e) != 0) { desk_error(vm, e); return; }
  (void)p;
  json_obj_set(o, "x", json_num(x));
  json_obj_set(o, "y", json_num(y));
}
OP(op_mmove) {
  UNUSED;
  char e[256] = "", w[64];
  int x = INT("x", 0), y = INT("y", 0), ms = INT("ms", 0), x0, y0;
  snprintf(w, sizeof w, "move pointer to %d,%d", x, y);
  if (input_ready(vm, w) != PA_DO) return;
  DESK(pd_mouse_pos(&x0, &y0, e, sizeof e));
  int steps = ms / 15;
  for (int i = 1; i < steps; i++) {
    DESK(pd_mouse_move(x0 + (x - x0) * i / steps, y0 + (y - y0) * i / steps, e, sizeof e));
    pa_sleep_ms(15);
  }
  DESK(pd_mouse_move(x, y, e, sizeof e));
}
OP(op_mbutton) {
  UNUSED;
  char e[256] = "", w[64];
  const char *b = STR("button"), *act = STR("action");
  int bn = !strcmp(b, "left") ? 1 : !strcmp(b, "middle") ? 2 : !strcmp(b, "right") ? 3 : 0;
  if (!bn) { pa_error(vm, "fault", "unknown mouse button '%s'", b); return; }
  snprintf(w, sizeof w, "%s button %s", b, act);
  int count = INT("count", 1);
  if (input_ready(vm, w) != PA_DO) return;
  if (!strcmp(act, "down")) DESK(pd_mouse_button(bn, 1, e, sizeof e));
  else if (!strcmp(act, "up")) DESK(pd_mouse_button(bn, 0, e, sizeof e));
  else for (int i = 0; i < count && i < 10; i++) {
    if (i) pa_sleep_ms(40);
    DESK(pd_mouse_button(bn, 1, e, sizeof e));
    pa_sleep_ms(15);
    DESK(pd_mouse_button(bn, 0, e, sizeof e));
  }
}
OP(op_scroll) {
  UNUSED;
  char e[256] = "";
  if (input_ready(vm, "scroll") != PA_DO) return;
  DESK(pd_scroll(INT("dx", 0), INT("dy", 0), e, sizeof e));
}
OP(op_keys) {
  UNUSED;
  Json *a = json_obj_get(p, "keys");
  char e[256] = "", first[256] = "";
  if (!a || a->kind != JSON_ARR || !a->u.arr.len || a->u.arr.len > 8) { pa_error(vm, "fault", "expected 1 to 8 keys"); return; }
  for (int i = 0; i < a->u.arr.len; i++) if (a->u.arr.items[i]->kind != JSON_STR) { pa_error(vm, "fault", "keys must be Text"); return; }
  if (input_ready(vm, a->u.arr.len > 1 ? "key combination" : "key press") != PA_DO) return;
  int held = 0;
  for (; held < a->u.arr.len; held++) {
    if (pd_key(a->u.arr.items[held]->u.str, 1, first, sizeof first) != 0) break;
    pa_sleep_ms(8);
  }
  while (held-- > 0) pd_key(a->u.arr.items[held]->u.str, 0, e, sizeof e); /* never leave keys held */
  if (*first) desk_error(vm, first);
}
OP(op_text) {
  UNUSED;
  const char *t = STR("text");
  char e[256] = "", w[64];
  snprintf(w, sizeof w, "type %d byte(s) of text", (int)strlen(t)); /* content is never logged */
  if (input_ready(vm, w) != PA_DO) return;
  DESK(pd_text(t, INT("delay_ms", 5), e, sizeof e));
}
OP(op_clip_get) {
  UNUSED;
  char *t = NULL, e[256] = "";
  int g = pa_guard(vm, "clipboard.read", "", 0);
  if (g == PA_DENY) return;
  if (g == PA_DO) {
    audit("clipboard.read", "", "allowed");
    if (pd_clip_get(&t, e, sizeof e) != 0) { desk_error(vm, e); return; }
  }
  json_obj_set(o, "text", pa_jstr(t ? t : "", t ? strlen(t) : 0));
  free(t);
}
OP(op_clip_set) {
  UNUSED;
  char e[256] = "";
  if (pa_guard(vm, "clipboard.write", "", 1) == PA_DO) DESK(pd_clip_set(STR("text"), e, sizeof e));
}
OP(op_scr_size) {
  UNUSED;
  int x, y, w, h;
  char e[256] = "";
  DESK(pd_screen_bounds(&x, &y, &w, &h, e, sizeof e));
  json_obj_set(o, "x", json_num(x));
  json_obj_set(o, "y", json_num(y));
  json_obj_set(o, "width", json_num(w));
  json_obj_set(o, "height", json_num(h));
}
OP(op_scr_cap) {
  UNUSED;
  const char *path = STR("path");
  char e[256] = "";
  int g = pa_guard(vm, "screen", "capture", 1);
  if (g == PA_DENY) return;
  int w = pa_guard_write(vm, path, 1);
  if (w != PA_DO || g != PA_DO) return;
  int fresh = !fs_exists(path);
  DESK(pd_capture_png(path, INT("x", 0), INT("y", 0), INT("width", 0), INT("height", 0), (int64_t)json_get_num(p, "window", 0), e, sizeof e));
  if (fresh) pa_own_path(path, 0);
}
OP(op_scr_px) {
  UNUSED;
  int c[3] = {0, 0, 0};
  char e[256] = "";
  int g = pa_guard(vm, "screen", "read pixel", 0);
  if (g == PA_DENY) return;
  if (g == PA_DO) DESK(pd_pixel(INT("x", 0), INT("y", 0), c, e, sizeof e));
  json_obj_set(o, "red", json_num(c[0]));
  json_obj_set(o, "green", json_num(c[1]));
  json_obj_set(o, "blue", json_num(c[2]));
}
OP(op_win_list) {
  UNUSED;
  PaWin *ws = NULL;
  int n = 0;
  char e[256] = "";
  int g = pa_guard(vm, "window", "list windows", 0);
  if (g == PA_DENY) return;
  if (g == PA_DO && pd_win_list(&ws, &n, e, sizeof e) != 0) { desk_error(vm, e); return; }
  Json *a = json_arr();
  for (int i = 0; i < n; i++) {
    Json *x = json_obj();
    json_obj_set(x, "id", json_num((double)ws[i].id));
    json_obj_set(x, "title", pa_jstr(ws[i].title, strlen(ws[i].title)));
    json_obj_set(x, "app", pa_jstr(ws[i].app, strlen(ws[i].app)));
    json_obj_set(x, "pid", json_num(ws[i].pid));
    json_obj_set(x, "x", json_num(ws[i].x));
    json_obj_set(x, "y", json_num(ws[i].y));
    json_obj_set(x, "width", json_num(ws[i].w));
    json_obj_set(x, "height", json_num(ws[i].h));
    json_obj_set(x, "active", json_bool(ws[i].active));
    json_obj_set(x, "minimized", json_bool(ws[i].minimized));
    json_arr_push(a, x);
  }
  pd_win_free(ws, n);
  json_obj_set(o, "windows", a);
}
OP(op_win_do) {
  UNUSED;
  const char *op = STR("op");
  char e[256] = "", w[96];
  int64_t id = (int64_t)json_get_num(p, "id", 0);
  snprintf(w, sizeof w, "%s window %lld", op, (long long)id);
  if (pa_guard(vm, "window", w, 1) != PA_DO) return;
  if (!strcmp(op, "close") && !pa_confirm(vm, "window.close", "close a window (unsaved work may be lost)", w)) return;
  DESK(pd_win_op(id, op, INT("x", 0), INT("y", 0), INT("width", 0), INT("height", 0), e, sizeof e));
}

/* ---- browser ops ---------------------------------------------------------------------------------------- */
static int url_target(const char *url, char *out, size_t n) {
  const char *s = strstr(url, "://");
  if (!strncmp(url, "about:", 6)) { snprintf(out, n, "about"); return 1; }
  if (!strncmp(url, "data:", 5)) { snprintf(out, n, "data"); return 1; }
  if (!strncmp(url, "file:", 5)) { snprintf(out, n, "file"); return 1; }
  if (!s || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return 0;
  const char *h = s + 3, *end = h + strcspn(h, "/?#\\"), *at = NULL;
  for (const char *q = h; q < end; q++) if (*q == '@') at = q;
  if (at) h = at + 1;
  size_t len = (size_t)(end - h);
  if (!len || len >= n - 8) return 0;
  memcpy(out, h, len);
  out[len] = 0;
  char *colon = strrchr(out, ':');
  if (!colon || (strchr(out, ']') && colon < strchr(out, ']'))) strcat(out, url[4] == 's' ? ":443" : ":80");
  return 1;
}
int pa_url_target(const char *url, char *out, size_t n);
int pa_driver_port(int port, int add);
int pa_url_target(const char *url, char *out, size_t n) { return url_target(url, out, n); }

/* May the automation act on this page? about:blank is always fine. */
OP(op_br_page) {
  char t[300];
  const char *url = STR("url");
  if (!url_target(url, t, sizeof t)) { pa_error(vm, "browser", "unsupported URL '%s'", url); return; }
  if (!strcmp(t, "about")) { json_obj_set(o, "simulate", json_bool(G.dry_run)); return; }
  json_obj_set(o, "simulate", json_bool(pa_guard(vm, "browser", t, json_get_bool(p, "mutating", 1)) == PA_SIM));
}
OP(op_br_driver) {
  static const char *KNOWN[] = {"chromedriver", "msedgedriver", "geckodriver", "safaridriver", NULL};
  const char *name = STR("name");
  int known = 0;
  for (int i = 0; KNOWN[i]; i++) known |= !strcmp(name, KNOWN[i]);
  int env = *G.env_driver && !strcmp(name, G.env_driver);
  if (!known && !env) { pa_error(vm, "browser", "'%s' is not a known WebDriver; set POORIA_WEBDRIVER instead", name); return; }
  int any = 0;
  for (int i = 0; i < G.allow.len; i++) any |= !strcmp(((Rule *)G.allow.items[i])->cap, "browser");
  int g = any ? (G.dry_run ? PA_SIM : PA_DO) : pa_guard(vm, "browser", "", 1);
  if (g == PA_SIM) { json_obj_set(o, "simulate", json_bool(1)); return; }
  if (g != PA_DO) return;
  char *exe = pa_which(name), e[512] = "";
  if (!exe) { pa_error(vm, "browser", "WebDriver '%s' was not found on PATH (see docs/BROWSER.md)", name); return; }
  int s = por_tcp_listen("127.0.0.1", 0, 1, e, sizeof e);
  int port = s < 0 ? -1 : por_tcp_local_port(s, e, sizeof e);
  if (s >= 0) por_tcp_close(s, e, sizeof e);
  if (port <= 0) { free(exe); pa_error(vm, "browser", "no free port: %s", e); return; }
  char arg[40], pn[16];
  snprintf(arg, sizeof arg, "--port=%d", port);
  snprintf(pn, sizeof pn, "%d", port);
  int gecko = strstr(exe, "gecko") != NULL || strstr(exe, "safari") != NULL;
  char *argv[] = {exe, gecko ? (char *)"--port" : arg, gecko ? pn : NULL, NULL};
  PaRunReq q;
  memset(&q, 0, sizeof q);
  q.argv = argv;
  int64_t pid = 0;
  if (pa_spawn(&q, 0, &pid, e, sizeof e) != 0) pa_error(vm, "browser", "%s", e);
  else pa_driver_port(port, 1);
  audit("browser", exe, "started driver");
  json_obj_set(o, "simulate", json_bool(0));
  json_obj_set(o, "pid", json_num((double)pid));
  json_obj_set(o, "port", json_num(port));
  free(exe);
}

/* ---- schedule ops ------------------------------------------------------------------------------------------ */
static int good_name(const char *s) {
  size_t n = strlen(s);
  if (!n || n > 48) return 0;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '-' && *s != '_') return 0;
  return 1;
}
static void job_path(char *b, size_t n, const char *name) { snprintf(b, n, "%s/schedules/%s.json", pa_state_dir(), name); }

/* Store a job. A job may only carry grants the installing run already holds. */
OP(op_sch_save) {
  const char *name = STR("name");
  Json *job = json_obj_get(p, "job"), *al = job ? json_obj_get(job, "allow") : NULL, *ys = job ? json_obj_get(job, "confirmed") : NULL;
  if (!good_name(name) || !job || job->kind != JSON_OBJ) { pa_error(vm, "schedule", "schedule names use letters, digits, '-' and '_' (max 48)"); return; }
  for (int i = 0; al && al->kind == JSON_ARR && i < al->u.arr.len; i++)
    if (al->u.arr.items[i]->kind != JSON_STR || !spec_granted(al->u.arr.items[i]->u.str)) {
      pa_error(vm, "permission", "a scheduled task cannot hold more permissions than this run: %s",
               al->u.arr.items[i]->kind == JSON_STR ? al->u.arr.items[i]->u.str : "?");
      return;
    }
  for (int i = 0; ys && ys->kind == JSON_ARR && i < ys->u.arr.len; i++) {
    int ok = G.yes_all;
    for (int k = 0; k < G.yes.len; k++) ok |= ys->u.arr.items[i]->kind == JSON_STR && !strcmp(G.yes.items[k], ys->u.arr.items[i]->u.str);
    if (!ok) { pa_error(vm, "permission", "a scheduled task cannot pre-confirm more than this run"); return; }
  }
  Json *av = json_obj_get(job, "argv");
  const char *verb = av && av->kind == JSON_ARR && av->u.arr.len > 1 && av->u.arr.items[0]->kind == JSON_STR ? av->u.arr.items[0]->u.str : "";
  if (strcmp(verb, "run") && strcmp(verb, "workflow")) { pa_error(vm, "schedule", "only 'run' and 'workflow' commands can be scheduled"); return; }
  Json *dn = json_arr();
  for (int i = 0; i < G.deny.len; i++) {
    Rule *r = G.deny.items[i];
    Buf d;
    buf_init(&d);
    buf_printf(&d, r->scope ? "%s=%s" : "%s", r->cap, r->scope ? r->scope : "");
    json_arr_push(dn, json_str(d.data));
    buf_free(&d);
  }
  json_obj_set(job, "deny", dn);
  int g = pa_guard(vm, "schedule", name, 1);
  json_obj_set(o, "simulate", json_bool(g == PA_SIM));
  if (g != PA_DO || !pa_confirm(vm, "schedule", "register a task that runs unattended", name)) return;
  char path[PATH_MAX + 80], *why = NULL;
  snprintf(path, sizeof path, "%s/schedules", pa_state_dir());
  fs_mkdir_p(path);
  job_path(path, sizeof path, name);
  char *t = pa_json_text(job);
  if (fs_write_file_atomic(path, t, strlen(t), &why) != 0) pa_error(vm, "schedule", "cannot store the job: %s", why ? why : path);
  free(why);
  free(t);
}
OP(op_sch_drop) {
  const char *name = STR("name");
  if (!good_name(name)) { pa_error(vm, "schedule", "bad schedule name"); return; }
  int g = pa_guard(vm, "schedule", name, 1);
  json_obj_set(o, "simulate", json_bool(g == PA_SIM));
  if (g != PA_DO || !pa_confirm(vm, "schedule", "remove the scheduled task", name)) return;
  char path[PATH_MAX + 80];
  job_path(path, sizeof path, name);
  remove(path);
}
/* The OS scheduler tools, and only those, with the argument shapes we use. */
OP(op_sch_tool) {
#ifdef _WIN32
  const char *tool = "schtasks.exe";
#else
  const char *tool = "crontab";
#endif
  Json *a = json_obj_get(p, "args");
  const char *first = a && a->kind == JSON_ARR && a->u.arr.len && a->u.arr.items[0]->kind == JSON_STR ? a->u.arr.items[0]->u.str : "";
  int reading = !strcmp(first, "-l") || !strcmp(first, "/Query");
  int g = pa_guard(vm, "schedule", first, !reading);
  if (g == PA_SIM) { sim_run(o); return; }
  if (g != PA_DO) return;
  char *exe = pa_which(tool);
  if (!exe) { pa_error(vm, "schedule", "'%s' is not installed; use Schedule.run in-process instead", tool); return; }
  PaRunReq q;
  memset(&q, 0, sizeof q);
  q.argv = str_list(a, exe);
  q.in = STR("stdin");
  q.in_len = strlen(q.in);
  q.timeout_ms = 30000;
  q.max_output = 4 * 1024 * 1024;
  run_result(vm, o, &q);
  free_list(q.argv);
  free(exe);
}

typedef void (*OpFn)(VM *, const Json *, Json *);
static const struct { const char *name; OpFn fn; } OPS[] = {
    {"info", op_info}, {"dry_run.enable", op_dry_on}, {"permissions", op_caps}, {"granted", op_granted},
    {"fail", op_fail}, {"console", op_console}, {"require", op_require}, {"confirm", op_confirm}, {"confirm.batch", op_confirm_batch}, {"history", op_history},
    {"proc.run", op_run}, {"proc.spawn", op_spawn}, {"proc.which", op_which}, {"proc.shell", op_shell},
    {"proc.wait", op_wait}, {"proc.kill", op_kill}, {"proc.list", op_ps}, {"proc.open", op_open},
    {"mouse.position", op_mpos}, {"mouse.move", op_mmove}, {"mouse.button", op_mbutton}, {"mouse.scroll", op_scroll},
    {"keyboard.keys", op_keys}, {"keyboard.text", op_text}, {"clipboard.get", op_clip_get}, {"clipboard.set", op_clip_set},
    {"screen.size", op_scr_size}, {"screen.capture", op_scr_cap}, {"screen.pixel", op_scr_px},
    {"window.list", op_win_list}, {"window.do", op_win_do}, {"browser.page", op_br_page}, {"browser.driver", op_br_driver},
    {"schedule.save", op_sch_save}, {"schedule.drop", op_sch_drop}, {"schedule.tool", op_sch_tool},
};

static Value n_pa_call(VM *vm, Value *args, int argc) {
  (void)argc;
  if (!is_obj(args[0], OBJ_STR) || !is_obj(args[1], OBJ_STR)) { pa_error(vm, "fault", "pa_call: expected (Text, Text)"); return val_nil(); }
  const char *name = ((Str *)args[0].o)->bytes;
  Str *ps = (Str *)args[1].o;
  char e[256] = "";
  Json *p = json_parse(ps->bytes, (size_t)ps->len, e, sizeof e);
  if (!p || p->kind != JSON_OBJ) { json_free(p); pa_error(vm, "fault", "pa_call: parameters must be a JSON object %s", e); return val_nil(); }
  Value out = val_nil();
  for (size_t i = 0; i < sizeof OPS / sizeof *OPS; i++) {
    if (strcmp(OPS[i].name, name)) continue;
    Json *o = json_obj();
    OPS[i].fn(vm, p, o);
    if (!vm->has_error) {
      char *t = pa_json_text(o);
      out = val_obj(str_new(vm, t, (int)strlen(t)));
      free(t);
    }
    json_free(o);
    json_free(p);
    return out;
  }
  json_free(p);
  pa_error(vm, "fault", "pa_call: unknown operation '%s'", name);
  return out;
}
/* WebDriver traffic: loopback only, covered by the browser grant. */
static Value n_pa_webdriver(VM *vm, Value *args, int argc) {
  (void)argc;
  if (!is_obj(args[0], OBJ_STR) || !is_obj(args[1], OBJ_STR) || !is_obj(args[2], OBJ_STR) || args[3].tag != VAL_INT) {
    pa_error(vm, "fault", "pa_webdriver: expected (Text, Text, Text, Int)");
    return val_nil();
  }
  Str *b = (Str *)args[2].o;
  return pa_http(vm, ((Str *)args[0].o)->bytes, ((Str *)args[1].o)->bytes, NULL, b->bytes, (size_t)b->len, (long)args[3].i, "browser", 1);
}

static const NativeEntry TABLE[] = {{"pa_call", n_pa_call, 2}, {"pa_webdriver", n_pa_webdriver, 4}, {NULL, NULL, 0}};

const NativeEntry *native_find(const char *name) {
  for (int i = 0; TABLE[i].name; i++) if (!strcmp(TABLE[i].name, name)) return &TABLE[i];
  const NativeEntry *g = pa_guard_find(name);
  return g ? g : por_core_native_find(name);
}
