/* Process execution without a shell. Children run in their own process group
 * (POSIX) or job object (Windows), so a timeout stops the whole tree. */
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
#include <limits.h>
#include <time.h>

typedef struct {
  int64_t pid;
  int detached, exited, code;
#ifdef _WIN32
  void *h, *job;
#endif
} Child;
static Child kids[256];
static int n_kids;

static Child *kid(int64_t pid) {
  for (int i = n_kids - 1; i >= 0; i--) if (kids[i].pid == pid) return &kids[i];
  return NULL;
}
int pa_is_child(int64_t pid) { Child *c = kid(pid); return c && !c->exited; }
static Child *kid_slot(void) {
  for (int i = 0; i < n_kids; i++) if (kids[i].exited) { kids[i] = kids[--n_kids]; break; }
  return n_kids < 256 ? &kids[n_kids] : NULL;
}
void pa_run_free(PaRunRes *r) { buf_free(&r->out); buf_free(&r->err); }
void pa_proc_list_free(PaProc *ps, int n) { for (int i = 0; i < n; i++) free(ps[i].name); free(ps); }
static void add_proc(PaProc **ps, int *n, int *cap, int64_t pid, int64_t ppid, const char *name) {
  if (*n == *cap) { *cap = *cap ? *cap * 2 : 128; *ps = por_realloc(*ps, (size_t)*cap * sizeof **ps); }
  (*ps)[(*n)++] = (PaProc){pid, ppid, por_strdup(name)};
}
static void take(Buf *b, const char *d, size_t n, size_t max, int *trunc) {
  if (max && b->len + n > max) { n = max > b->len ? max - b->len : 0; *trunc = 1; }
  if (n) buf_write(b, d, n);
}

#ifndef _WIN32
/* ================================ POSIX ==================================== */
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#include <mach-o/dyld.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#endif

int64_t pa_now_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
void pa_sleep_ms(long ms) { struct timespec t = {ms / 1000, (ms % 1000) * 1000000L}; while (nanosleep(&t, &t) != 0 && errno == EINTR) {} }
static int64_t mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }

/* Ctrl-C reaches only our own process group, so pass it on. */
static void on_signal(int s) {
  for (int i = 0; i < n_kids; i++) if (!kids[i].exited && !kids[i].detached) kill(-(pid_t)kids[i].pid, SIGTERM);
  signal(s, SIG_DFL);
  raise(s);
}

char *pa_which(const char *name) {
  static char *path;
  if (!path) {
    const char *p = getenv("PATH");
    path = por_strdup(p && *p ? p : "/usr/local/bin:/usr/bin:/bin");
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal);
  }
  if (!*name) return NULL;
  char full[PATH_MAX];
  struct stat st;
  if (strchr(name, '/')) {
    if (access(name, X_OK) || stat(name, &st) || !S_ISREG(st.st_mode)) return NULL;
    return pa_abspath(name, 1);
  }
  for (const char *p = path; *p;) {
    size_t n = strcspn(p, ":");
    if (n && p[0] == '/' && snprintf(full, sizeof full, "%.*s/%s", (int)n, p, name) < (int)sizeof full && access(full, X_OK) == 0 &&
        stat(full, &st) == 0 && S_ISREG(st.st_mode))
      return por_strdup(full); /* keep argv[0]: busybox-style links depend on it */
    p += n + (p[n] == ':');
  }
  return NULL;
}
char *pa_self_path(void) {
  char b[PATH_MAX];
#ifdef __APPLE__
  uint32_t n = sizeof b;
  return _NSGetExecutablePath(b, &n) == 0 ? pa_abspath(b, 1) : NULL;
#else
  ssize_t n = readlink("/proc/self/exe", b, sizeof b - 1);
  if (n <= 0) return NULL;
  b[n] = 0;
  return por_strdup(b);
#endif
}

static int cloexec_pipe(int p[2]) {
  if (pipe(p) != 0) return -1;
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  fcntl(p[1], F_SETFD, FD_CLOEXEC);
  return 0;
}
/* fds: stdin/stdout/stderr for the child; -1 = /dev/null, -2 = inherit */
static pid_t launch(const PaRunReq *q, const int fds[3], int detached, char *err, size_t n) {
  int ex[2];
  if (cloexec_pipe(ex)) { snprintf(err, n, "pipe: %s", strerror(errno)); return -1; }
  fflush(stdout);
  fflush(stderr);
  pid_t parent = getpid(), pid = fork();
  if (pid < 0) { snprintf(err, n, "fork: %s", strerror(errno)); close(ex[0]); close(ex[1]); return -1; }
  if (pid == 0) {
    if (detached) setsid();
    else {
      setpgid(0, 0);
#ifdef __linux__
      prctl(PR_SET_PDEATHSIG, SIGTERM);
      if (getppid() != parent) _exit(127);
#endif
    }
    (void)parent;
    int nul = open("/dev/null", O_RDWR);
    for (int i = 0; i < 3; i++) if (fds[i] != -2) dup2(fds[i] == -1 ? nul : fds[i], i);
    if (nul > 2) close(nul);
    for (int i = 3; i < 256; i++) if (i != ex[1]) close(i);
    signal(SIGPIPE, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    for (char **e = q->env; e && *e; e++) putenv(*e);
    if (!q->cwd || chdir(q->cwd) == 0) execv(q->argv[0], q->argv);
    int c = errno;
    ssize_t w = write(ex[1], &c, sizeof c);
    (void)w;
    _exit(127);
  }
  close(ex[1]);
  if (!detached) setpgid(pid, pid);
  int c = 0;
  ssize_t got;
  while ((got = read(ex[0], &c, sizeof c)) < 0 && errno == EINTR) {}
  close(ex[0]);
  if (got > 0) {
    waitpid(pid, NULL, 0);
    snprintf(err, n, "cannot start '%s'%s%s: %s", q->argv[0], q->cwd ? " in " : "", q->cwd ? q->cwd : "", strerror(c));
    return -1;
  }
  return pid;
}
static int decode(int st) { return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? 128 + WTERMSIG(st) : -1; }
static void stop_group(pid_t pid) {
  kill(-pid, SIGTERM);
  for (int i = 0; i < 25; i++) {
    if (kill(-pid, 0) != 0) return;
    if (waitpid(pid, NULL, WNOHANG) != 0) break;
    pa_sleep_ms(20);
  }
  kill(-pid, SIGKILL);
}

int pa_run(const PaRunReq *q, PaRunRes *r, char *err, size_t n) {
  memset(r, 0, sizeof *r);
  buf_init(&r->out);
  buf_init(&r->err);
  int in[2] = {-1, -1}, out[2], er[2];
  if ((q->in_len && cloexec_pipe(in)) || cloexec_pipe(out) || cloexec_pipe(er)) { snprintf(err, n, "pipe: %s", strerror(errno)); return -1; }
  int fds[3] = {in[0], out[1], er[1]};
  int64_t t0 = mono();
  pid_t pid = launch(q, fds, 0, err, n);
  if (in[0] >= 0) close(in[0]);
  close(out[1]);
  close(er[1]);
  if (pid < 0) { if (in[1] >= 0) close(in[1]); close(out[0]); close(er[0]); return -1; }
  Child *slot = kid_slot(); /* visible to the signal handler */
  if (slot) { *slot = (Child){.pid = pid}; n_kids++; }
  if (in[1] >= 0) fcntl(in[1], F_SETFL, O_NONBLOCK);
  size_t sent = 0;
  int st = 0, done = 0, of = out[0], ef = er[0], inf = in[1];
  int64_t done_at = 0;
  char b[65536];
  while (of >= 0 || ef >= 0 || !done) {
    struct pollfd pf[3] = {{of, POLLIN, 0}, {ef, POLLIN, 0}, {inf, POLLOUT, 0}};
    int64_t el = mono() - t0;
    if (q->timeout_ms > 0 && el >= q->timeout_ms && !done) { r->timed_out = 1; break; }
    poll(pf, 3, done ? 20 : 25);
    for (int k = 0; k < 2; k++) {
      int *fd = k ? &ef : &of;
      if (*fd < 0 || !(pf[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
      ssize_t m = read(*fd, b, sizeof b);
      if (m > 0) take(k ? &r->err : &r->out, b, (size_t)m, q->max_output, &r->truncated);
      else if (m == 0 || errno != EINTR) { close(*fd); *fd = -1; }
    }
    if (inf >= 0 && pf[2].revents) {
      ssize_t m = write(inf, q->in + sent, q->in_len - sent);
      if (m > 0) sent += (size_t)m;
      if (sent == q->in_len || (m < 0 && errno != EAGAIN && errno != EINTR)) { close(inf); inf = -1; }
    }
    if (!done && waitpid(pid, &st, WNOHANG) == pid) { done = 1; done_at = mono(); }
    /* a background grandchild may keep the pipes open; do not wait for it */
    if (done && mono() - done_at > 300) break;
  }
  if (r->timed_out) { stop_group(pid); waitpid(pid, &st, 0); }
  if (of >= 0) close(of);
  if (ef >= 0) close(ef);
  if (inf >= 0) close(inf);
  r->exit_code = r->timed_out ? 124 : decode(st);
  r->ms = (long)(mono() - t0);
  Child *c = kid(pid);
  if (c) c->exited = 1;
  return 0;
}

int pa_spawn(const PaRunReq *q, int detached, int64_t *pid, char *err, size_t n) {
  Child *c = kid_slot();
  if (!c) { snprintf(err, n, "too many running child processes"); return -1; }
  const int fds[3] = {-1, -1, -1};
  pid_t p = launch(q, fds, detached, err, n);
  if (p < 0) return -1;
  *c = (Child){.pid = p, .detached = detached};
  n_kids++;
  *pid = p;
  return 0;
}
int pa_wait(int64_t pid, long timeout_ms, int *exited, int *code, char *err, size_t n) {
  Child *c = kid(pid);
  if (!c) { snprintf(err, n, "process %lld was not started by this run", (long long)pid); return -1; }
  int64_t end = mono() + timeout_ms;
  while (!c->exited) {
    int st;
    pid_t r = waitpid((pid_t)pid, &st, WNOHANG);
    if (r == pid) { c->exited = 1; c->code = decode(st); break; }
    if (r < 0 && errno == ECHILD) { c->exited = 1; c->code = -1; break; }
    if (mono() >= end) break;
    pa_sleep_ms(10);
  }
  *exited = c->exited;
  *code = c->code;
  return 0;
}
int pa_kill(int64_t pid, int force, char *err, size_t n) {
  Child *c = kid(pid);
  if (c && c->exited) return 0;
  if (kill(c ? -(pid_t)pid : (pid_t)pid, force ? SIGKILL : SIGTERM) != 0) { snprintf(err, n, "cannot stop process %lld: %s", (long long)pid, strerror(errno)); return -1; }
  return 0;
}
void pa_kill_children(void) {
  for (int i = 0; i < n_kids; i++)
    if (!kids[i].exited && !kids[i].detached && waitpid((pid_t)kids[i].pid, NULL, WNOHANG) == 0) { stop_group((pid_t)kids[i].pid); waitpid((pid_t)kids[i].pid, NULL, WNOHANG); }
  n_kids = 0;
}

int pa_proc_list(PaProc **out, int *n, char *err, size_t en) {
  PaProc *ps = NULL;
  int cap = 0;
  *n = 0;
#ifdef __APPLE__
  int cnt = proc_listallpids(NULL, 0) + 64;
  pid_t *ids = por_alloc((size_t)cnt * sizeof *ids);
  cnt = proc_listallpids(ids, cnt * (int)sizeof *ids);
  for (int i = 0; i < cnt; i++) {
    struct proc_bsdinfo bi;
    if (proc_pidinfo(ids[i], PROC_PIDTBSDINFO, 0, &bi, sizeof bi) == (int)sizeof bi)
      add_proc(&ps, n, &cap, ids[i], bi.pbi_ppid, bi.pbi_name[0] ? bi.pbi_name : bi.pbi_comm);
  }
  free(ids);
#else
  DIR *d = opendir("/proc");
  if (!d) { snprintf(err, en, "cannot read /proc"); return -1; }
  for (struct dirent *e; (e = readdir(d));) {
    if (!isdigit((unsigned char)e->d_name[0])) continue;
    char p[300], b[1024];
    snprintf(p, sizeof p, "/proc/%s/stat", e->d_name);
    FILE *f = fopen(p, "r");
    if (!f) continue;
    size_t m = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[m] = 0;
    char *l = strchr(b, '('), *r = strrchr(b, ')');
    char state;
    long pp = 0;
    if (!l || !r || sscanf(r + 1, " %c %ld", &state, &pp) != 2) continue;
    *r = 0;
    add_proc(&ps, n, &cap, atoll(e->d_name), pp, l + 1);
  }
  closedir(d);
#endif
  (void)err;
  (void)en;
  *out = ps;
  return 0;
}
int pa_open_target(const char *t, char *err, size_t n) {
#ifdef __APPLE__
  char *exe = por_strdup("/usr/bin/open");
#else
  char *exe = pa_which("xdg-open");
  if (!exe) { snprintf(err, n, "xdg-open is not installed"); return -1; }
#endif
  char *argv[] = {exe, (char *)t, NULL};
  PaRunReq q;
  memset(&q, 0, sizeof q);
  q.argv = argv;
  int64_t pid;
  int rc = pa_spawn(&q, 1, &pid, err, n);
  free(exe);
  return rc;
}
/* Prompts use the controlling terminal, so scripts cannot answer them. */
int pa_tty_present(void) {
  int fd = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (fd < 0) return 0;
  int fg = tcgetpgrp(fd) == getpgrp();
  close(fd);
  return fg;
}
int pa_tty_ask(const char *prompt, char *buf, size_t n) {
  int fd = open("/dev/tty", O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (fd < 0) return 0;
  ssize_t w = write(fd, prompt, strlen(prompt));
  (void)w;
  size_t k = 0;
  char c;
  while (read(fd, &c, 1) == 1 && c != '\n') if (k + 1 < n) buf[k++] = c;
  buf[k] = 0;
  close(fd);
  return 1;
}

#else
/* ================================ Windows ================================== */
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#ifndef PROC_THREAD_ATTRIBUTE_HANDLE_LIST
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 0x00020002
#endif

int64_t pa_now_ms(void) { FILETIME f; GetSystemTimeAsFileTime(&f); return (int64_t)((((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime) / 10000) - 11644473600000LL; }
void pa_sleep_ms(long ms) { Sleep((DWORD)(ms > 0 ? ms : 0)); }
static wchar_t *wide(const char *s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  wchar_t *w = por_alloc((size_t)n * sizeof *w);
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}
static char *utf8(const wchar_t *w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
  char *s = por_alloc((size_t)n);
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
  return s;
}
static void last_error(char *err, size_t n, const char *what) {
  wchar_t m[300] = L"";
  DWORD e = GetLastError();
  FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, m, 300, NULL);
  char *u = utf8(m);
  u[strcspn(u, "\r\n")] = 0;
  snprintf(err, n, "%s: %s (%lu)", what, u, (unsigned long)e);
  free(u);
}
char *pa_which(const char *name) {
  static wchar_t *path;
  if (!path) {
    DWORD n = GetEnvironmentVariableW(L"PATH", NULL, 0);
    path = por_calloc((size_t)n + 1, sizeof *path);
    if (n) GetEnvironmentVariableW(L"PATH", path, n);
  }
  if (!*name) return NULL;
  static const wchar_t *EXT[] = {NULL, L".exe", L".com", L".bat", L".cmd"};
  wchar_t *w = wide(name), out[4096], cand[4096];
  int sep = strpbrk(name, "/\\:") != NULL;
  char *r = NULL;
  const char *dot = strrchr(name, '.');
  int has_ext = dot && !strpbrk(dot, "/\\");
  for (int i = has_ext ? 0 : 1; i < 5 && !r; i++) {
    if (sep) {
      _snwprintf(cand, 4096, L"%ls%ls", w, EXT[i] ? EXT[i] : L"");
      DWORD a = GetFileAttributesW(cand);
      if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) { char *u = utf8(cand); r = pa_abspath(u, 1); free(u); }
    } else if (SearchPathW(path, w, EXT[i], 4096, out, NULL)) r = utf8(out);
  }
  free(w);
  return r;
}
char *pa_self_path(void) { wchar_t w[4096]; GetModuleFileNameW(NULL, w, 4096); char *u = utf8(w); for (char *p = u; *p; p++) if (*p == '\\') *p = '/'; return u; }

/* CommandLineToArgvW-compatible quoting. */
static void quote(Buf *b, const char *a) {
  if (b->len) buf_putc(b, ' ');
  if (*a && !strpbrk(a, " \t\n\v\"")) { buf_puts(b, a); return; }
  buf_putc(b, '"');
  for (;; a++) {
    int bs = 0;
    while (*a == '\\') { a++; bs++; }
    if (!*a) { while (bs--) buf_puts(b, "\\\\"); break; }
    if (*a == '"') { while (bs--) buf_puts(b, "\\\\"); buf_puts(b, "\\\""); }
    else { while (bs--) buf_putc(b, '\\'); buf_putc(b, *a); }
  }
  buf_putc(b, '"');
}
static int is_batch(const char *p) {
  size_t n = strlen(p);
  return n > 4 && (!_stricmp(p + n - 4, ".bat") || !_stricmp(p + n - 4, ".cmd"));
}
static wchar_t *env_block(char **add) {
  LPWCH cur = GetEnvironmentStringsW();
  size_t cap = 0;
  for (LPWCH p = cur; *p; p += wcslen(p) + 1) cap += wcslen(p) + 1;
  size_t extra = 2;
  for (char **e = add; *e; e++) extra += strlen(*e) + 1;
  wchar_t *out = por_calloc(cap + extra, sizeof *out), *o = out;
  for (LPWCH p = cur; *p; p += wcslen(p) + 1) {
    int skip = 0;
    for (char **e = add; *e && !skip; e++) {
      wchar_t *w = wide(*e);
      size_t k = wcscspn(w, L"=");
      skip = p[0] != L'=' && wcslen(p) > k && p[k] == L'=' && _wcsnicmp(p, w, k) == 0;
      free(w);
    }
    if (!skip) { wcscpy(o, p); o += wcslen(p) + 1; }
  }
  for (char **e = add; *e; e++) { wchar_t *w = wide(*e); wcscpy(o, w); o += wcslen(w) + 1; free(w); }
  FreeEnvironmentStringsW(cur);
  return out;
}
static int launch(const PaRunReq *q, HANDLE io[3], int detached, PROCESS_INFORMATION *pi, HANDLE *job, char *err, size_t n) {
  Buf cl;
  buf_init(&cl);
  if (q->raw_cmdline) buf_puts(&cl, q->raw_cmdline);
  else {
    int batch = is_batch(q->argv[0]);
    for (char **a = q->argv; *a; a++) {
      /* batch files re-parse their command line with cmd.exe rules */
      if (batch && strpbrk(*a, "\"%&|<>^!\r\n")) { snprintf(err, n, "argument is not safe to pass to a batch file: %s", *a); buf_free(&cl); return -1; }
      quote(&cl, *a);
    }
  }
  wchar_t *exe = wide(q->argv[0]), *cmd = wide(cl.data), *cwd = q->cwd ? wide(q->cwd) : NULL, *env = q->env && q->env[0] ? env_block(q->env) : NULL;
  for (wchar_t *p = exe; *p; p++) if (*p == L'/') *p = L'\\';
  buf_free(&cl);
  STARTUPINFOEXW si;
  memset(&si, 0, sizeof si);
  si.StartupInfo.cb = sizeof si;
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  HANDLE inh[3];
  DWORD ni = 0;
  for (int i = 0; i < 3; i++) if (io[i]) inh[ni++] = io[i];
  si.StartupInfo.hStdInput = io[0];
  si.StartupInfo.hStdOutput = io[1];
  si.StartupInfo.hStdError = io[2];
  SIZE_T sz = 0;
  InitializeProcThreadAttributeList(NULL, 1, 0, &sz);
  si.lpAttributeList = por_alloc(sz);
  InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &sz);
  UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inh, ni * sizeof(HANDLE), NULL, NULL);
  DWORD fl = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | (detached ? DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP : CREATE_NO_WINDOW);
  int ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, fl, env, cwd, &si.StartupInfo, pi);
  if (!ok) { char w[600]; snprintf(w, sizeof w, "cannot start '%.500s'", q->argv[0]); last_error(err, n, w); }
  DeleteProcThreadAttributeList(si.lpAttributeList);
  free(si.lpAttributeList);
  free(exe); free(cmd); free(cwd); free(env);
  if (!ok) return -1;
  *job = NULL;
  if (!detached && (*job = CreateJobObjectW(NULL, NULL)) != NULL) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    memset(&li, 0, sizeof li);
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(*job, JobObjectExtendedLimitInformation, &li, sizeof li);
    AssignProcessToJobObject(*job, pi->hProcess);
  }
  ResumeThread(pi->hThread);
  CloseHandle(pi->hThread);
  return 0;
}
static HANDLE nul_handle(void) {
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
  return CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
}
typedef struct { HANDLE h; Buf *b; size_t max; int trunc; const char *in; size_t len; } Io;
static DWORD WINAPI reader(LPVOID p) {
  Io *io = p;
  char b[32768];
  DWORD m;
  while (ReadFile(io->h, b, sizeof b, &m, NULL) && m) take(io->b, b, m, io->max, &io->trunc);
  return 0;
}
static DWORD WINAPI writer(LPVOID p) {
  Io *io = p;
  DWORD m;
  for (size_t s = 0; s < io->len; s += m) {
    DWORD want = io->len - s > 65536 ? 65536 : (DWORD)(io->len - s);
    if (!WriteFile(io->h, io->in + s, want, &m, NULL) || !m) break;
  }
  CloseHandle(io->h);
  return 0;
}
int pa_run(const PaRunReq *q, PaRunRes *r, char *err, size_t n) {
  memset(r, 0, sizeof *r);
  buf_init(&r->out);
  buf_init(&r->err);
  SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
  HANDLE ir = NULL, iw = NULL, or_, ow, er, ew, job, th[3];
  if (q->in_len) { CreatePipe(&ir, &iw, &sa, 0); SetHandleInformation(iw, HANDLE_FLAG_INHERIT, 0); }
  else ir = nul_handle();
  CreatePipe(&or_, &ow, &sa, 0);
  CreatePipe(&er, &ew, &sa, 0);
  SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(er, HANDLE_FLAG_INHERIT, 0);
  HANDLE io[3] = {ir, ow, ew};
  PROCESS_INFORMATION pi;
  DWORD t0 = GetTickCount();
  int rc = launch(q, io, 0, &pi, &job, err, n);
  CloseHandle(ir);
  CloseHandle(ow);
  CloseHandle(ew);
  if (rc) { if (iw) CloseHandle(iw); CloseHandle(or_); CloseHandle(er); return -1; }
  Io a = {or_, &r->out, q->max_output, 0, NULL, 0}, b = {er, &r->err, q->max_output, 0, NULL, 0}, w = {iw, NULL, 0, 0, q->in, q->in_len};
  int nt = 0;
  th[nt++] = CreateThread(NULL, 0, reader, &a, 0, NULL);
  th[nt++] = CreateThread(NULL, 0, reader, &b, 0, NULL);
  if (iw) th[nt++] = CreateThread(NULL, 0, writer, &w, 0, NULL);
  if (WaitForSingleObject(pi.hProcess, q->timeout_ms > 0 ? (DWORD)q->timeout_ms : INFINITE) == WAIT_TIMEOUT) {
    r->timed_out = 1;
    if (!job || !TerminateJobObject(job, 124)) TerminateProcess(pi.hProcess, 124);
    WaitForSingleObject(pi.hProcess, 5000);
  }
  DWORD code = 0;
  GetExitCodeProcess(pi.hProcess, &code);
  if (WaitForMultipleObjects((DWORD)nt, th, TRUE, 1500) == WAIT_TIMEOUT) { /* a grandchild still holds the pipes */
    for (int i = 0; i < nt; i++) CancelSynchronousIo(th[i]);
    if (WaitForMultipleObjects((DWORD)nt, th, TRUE, 500) == WAIT_TIMEOUT && job) TerminateJobObject(job, 1);
    WaitForMultipleObjects((DWORD)nt, th, TRUE, INFINITE);
  }
  for (int i = 0; i < nt; i++) CloseHandle(th[i]);
  CloseHandle(or_);
  CloseHandle(er);
  CloseHandle(pi.hProcess);
  if (job) CloseHandle(job);
  r->exit_code = r->timed_out ? 124 : (int)code;
  r->truncated = a.trunc || b.trunc;
  r->ms = (long)(GetTickCount() - t0);
  return 0;
}
int pa_spawn(const PaRunReq *q, int detached, int64_t *pid, char *err, size_t n) {
  Child *c = kid_slot();
  if (!c) { snprintf(err, n, "too many running child processes"); return -1; }
  HANDLE nul = nul_handle(), io[3] = {nul, NULL, NULL}, job;
  PROCESS_INFORMATION pi;
  io[1] = io[2] = nul;
  /* the handle list must not contain duplicates */
  HANDLE d1, d2;
  DuplicateHandle(GetCurrentProcess(), nul, GetCurrentProcess(), &d1, 0, TRUE, DUPLICATE_SAME_ACCESS);
  DuplicateHandle(GetCurrentProcess(), nul, GetCurrentProcess(), &d2, 0, TRUE, DUPLICATE_SAME_ACCESS);
  io[1] = d1;
  io[2] = d2;
  int rc = launch(q, io, detached, &pi, &job, err, n);
  CloseHandle(nul);
  CloseHandle(d1);
  CloseHandle(d2);
  if (rc) return -1;
  *c = (Child){.pid = pi.dwProcessId, .detached = detached, .h = pi.hProcess, .job = job};
  n_kids++;
  *pid = pi.dwProcessId;
  return 0;
}
int pa_wait(int64_t pid, long timeout_ms, int *exited, int *code, char *err, size_t n) {
  Child *c = kid(pid);
  if (!c) { snprintf(err, n, "process %lld was not started by this run", (long long)pid); return -1; }
  if (!c->exited && WaitForSingleObject(c->h, (DWORD)(timeout_ms > 0 ? timeout_ms : 0)) == WAIT_OBJECT_0) {
    DWORD x = 0;
    GetExitCodeProcess(c->h, &x);
    c->exited = 1;
    c->code = (int)x;
    CloseHandle(c->h);
    if (c->job) CloseHandle(c->job);
  }
  *exited = c->exited;
  *code = c->code;
  return 0;
}
static BOOL CALLBACK close_windows(HWND h, LPARAM p) {
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  if ((int64_t)pid == *(int64_t *)p) PostMessageW(h, WM_CLOSE, 0, 0);
  return TRUE;
}
int pa_kill(int64_t pid, int force, char *err, size_t n) {
  Child *c = kid(pid);
  if (c && c->exited) return 0;
  if (!force && !c) { EnumWindows(close_windows, (LPARAM)&pid); }
  HANDLE h = c ? c->h : OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD)pid);
  if (!h) { last_error(err, n, "cannot stop process"); return -1; }
  int ok = (!force && !c && WaitForSingleObject(h, 3000) == WAIT_OBJECT_0) || (c && c->job && TerminateJobObject(c->job, 1)) || TerminateProcess(h, 1);
  if (!ok) last_error(err, n, "cannot stop process");
  if (!c) CloseHandle(h);
  return ok ? 0 : -1;
}
void pa_kill_children(void) {
  for (int i = 0; i < n_kids; i++) {
    if (kids[i].exited) continue;
    if (!kids[i].detached) { if (!kids[i].job || !TerminateJobObject(kids[i].job, 1)) TerminateProcess(kids[i].h, 1); }
    CloseHandle(kids[i].h);
    if (kids[i].job) CloseHandle(kids[i].job);
  }
  n_kids = 0;
}
int pa_proc_list(PaProc **out, int *n, char *err, size_t en) {
  HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (s == INVALID_HANDLE_VALUE) { last_error(err, en, "cannot list processes"); return -1; }
  PROCESSENTRY32W e;
  e.dwSize = sizeof e;
  PaProc *ps = NULL;
  int cap = 0;
  *n = 0;
  for (BOOL ok = Process32FirstW(s, &e); ok; ok = Process32NextW(s, &e)) {
    char *u = utf8(e.szExeFile);
    add_proc(&ps, n, &cap, e.th32ProcessID, e.th32ParentProcessID, u);
    free(u);
  }
  CloseHandle(s);
  *out = ps;
  return 0;
}
int pa_open_target(const char *t, char *err, size_t n) {
  wchar_t *w = wide(t);
  if (strncmp(t, "http", 4)) for (wchar_t *p = w; *p; p++) if (*p == L'/') *p = L'\\';
  INT_PTR r = (INT_PTR)ShellExecuteW(NULL, L"open", w, NULL, NULL, SW_SHOWNORMAL);
  free(w);
  if (r > 32) return 0;
  snprintf(err, n, "Windows could not open '%s' (code %d)", t, (int)r);
  return -1;
}
int pa_tty_present(void) {
  HANDLE h = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
  if (h == INVALID_HANDLE_VALUE) return 0;
  CloseHandle(h);
  /* a hidden CI console opens CONIN$ but nobody can type into it */
  HWND con = GetConsoleWindow();
  DWORD m;
  return GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &m) && con != NULL;
}
int pa_tty_ask(const char *prompt, char *buf, size_t n) {
  HANDLE i = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
  HANDLE o = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
  if (i == INVALID_HANDLE_VALUE || o == INVALID_HANDLE_VALUE) return 0;
  wchar_t *w = wide(prompt), line[256];
  DWORD m = 0;
  WriteConsoleW(o, w, (DWORD)wcslen(w), &m, NULL);
  free(w);
  int ok = ReadConsoleW(i, line, 255, &m, NULL);
  line[ok ? m : 0] = 0;
  char *u = utf8(line);
  u[strcspn(u, "\r\n")] = 0;
  snprintf(buf, n, "%s", u);
  free(u);
  CloseHandle(i);
  CloseHandle(o);
  return ok;
}
#endif
