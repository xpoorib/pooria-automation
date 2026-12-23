#ifndef PA_H
#define PA_H
/* POORIA Automation native runtime.
 *
 * pa_core.c     policy, confirmation, dry-run, history, op dispatcher
 * pa_guard.c    guarded replacements for the core Files/HTTP/Net/Binary natives
 * pa_proc.c     process execution (POSIX + Win32)
 * pa_desktop_*  input, clipboard, screen and window backends
 */
#include <stddef.h>
#include <stdint.h>

#include "common.h"
#include "json.h"
#include "vm.h"

#ifndef PA_VERSION
#define PA_VERSION "0.0.0-dev"
#endif

/* ---- operator configuration (set by the CLI, never by scripts) --------- */
int pa_policy_allow(const char *spec, char *err, size_t errsz);
int pa_policy_deny(const char *spec, char *err, size_t errsz);
int pa_policy_yes(const char *kinds, char *err, size_t errsz); /* NULL = all */
int pa_policy_file(const char *path, char *err, size_t errsz);
void pa_set_dry_run(int on);
void pa_set_prompt(int on);
void pa_set_state_dir(const char *dir);
void pa_set_script_args(int argc, char **argv);
const char *pa_state_dir(void);

void pa_startup(void);  /* call first: snapshots PATH and driver settings */
void pa_run_begin(const char *command, const char *subject);
void pa_run_end(int code);
void pa_shutdown(void); /* stops managed children; safe to repeat */

/* ---- guard -------------------------------------------------------------- */
enum { PA_DENY = 0, PA_DO = 1, PA_SIM = 2 };

/* Ask whether an action may proceed. PA_DENY: an Error of kind "permission"
 * was raised. PA_SIM: dry-run, the caller must not perform the action. */
int pa_guard(VM *vm, const char *cap, const char *target, int mutating);
int pa_guard_program(VM *vm, const char *name, const char *resolved);
/* Confirm a destructive step. 1 = go ahead; 0 = raised kind "declined". */
int pa_confirm(VM *vm, const char *kind, const char *what, const char *target);

/* Path guards return a canonical malloc'd path through *canon (may be NULL). */
int pa_guard_write(VM *vm, const char *path, int truncates);
int pa_guard_delete(VM *vm, const char *path);
void pa_own_path(const char *path, int temporary);
char *pa_abspath(const char *path, int follow_last);

void pa_history(const char *event, Json *fields); /* takes ownership */

/* ---- strings ------------------------------------------------------------- */
Json *pa_jstr(const char *s, size_t n); /* invalid UTF-8/NUL -> U+FFFD */
char *pa_json_text(const Json *j);
void pa_error(VM *vm, const char *kind, const char *fmt, ...);

/* ---- processes ----------------------------------------------------------- */
typedef struct {
  char **argv;        /* argv[0] = resolved absolute program */
  const char *raw_cmdline; /* Windows only: verbatim command line */
  const char *cwd;
  char **env;         /* NULL-terminated KEY=VALUE additions */
  const char *in;
  size_t in_len;
  long timeout_ms;    /* <= 0: no limit */
  size_t max_output;
} PaRunReq;

typedef struct {
  int exit_code;
  int timed_out, truncated;
  Buf out, err;
  long ms;
} PaRunRes;

typedef struct {
  int64_t pid, ppid;
  char *name;
} PaProc;

char *pa_which(const char *name); /* startup PATH only, never the cwd */
int pa_run(const PaRunReq *q, PaRunRes *r, char *err, size_t errsz);
void pa_run_free(PaRunRes *r);
int pa_spawn(const PaRunReq *q, int detached, int64_t *pid, char *err, size_t errsz);
int pa_is_child(int64_t pid);
int pa_wait(int64_t pid, long timeout_ms, int *exited, int *code, char *err, size_t errsz);
int pa_kill(int64_t pid, int force, char *err, size_t errsz);
int pa_proc_list(PaProc **out, int *n, char *err, size_t errsz);
void pa_proc_list_free(PaProc *ps, int n);
int pa_open_target(const char *target, char *err, size_t errsz);
void pa_kill_children(void);
char *pa_self_path(void);
int64_t pa_now_ms(void);
void pa_sleep_ms(long ms);
/* tty prompt: 1 answered (line in buf), 0 no terminal available */
int pa_tty_ask(const char *prompt, char *buf, size_t n);
int pa_tty_present(void);

/* ---- desktop -------------------------------------------------------------- */
typedef struct {
  int64_t id;
  char *title, *app;
  int pid, x, y, w, h, active, minimized;
} PaWin;

const char *pd_backend(char *note, size_t n); /* "none" when unavailable */
int pd_mouse_pos(int *x, int *y, char *err, size_t n);
int pd_mouse_move(int x, int y, char *err, size_t n);
int pd_mouse_button(int button, int down, char *err, size_t n); /* 1 l 2 m 3 r */
int pd_scroll(int dx, int dy, char *err, size_t n);
int pd_key(const char *name, int down, char *err, size_t n);
int pd_text(const char *utf8, int delay_ms, char *err, size_t n);
int pd_clip_get(char **out, char *err, size_t n);
int pd_clip_set(const char *text, char *err, size_t n);
int pd_screen_bounds(int *x, int *y, int *w, int *h, char *err, size_t n);
int pd_capture_png(const char *path, int x, int y, int w, int h, int64_t win,
                   char *err, size_t n);
int pd_pixel(int x, int y, int rgb[3], char *err, size_t n);
int pd_win_list(PaWin **out, int *count, char *err, size_t n);
void pd_win_free(PaWin *w, int n);
int pd_win_op(int64_t id, const char *op, int x, int y, int w, int h,
              char *err, size_t n);

int pa_png_write(const char *path, int w, int h, const uint8_t *rgb,
                 char *err, size_t n);

/* ---- natives --------------------------------------------------------------- */
const NativeEntry *por_core_native_find(const char *name);
const NativeEntry *pa_guard_find(const char *name);
Value pa_http(VM *vm, const char *method, const char *url, Map *headers,
              const char *body, size_t body_len, long timeout_ms,
              const char *cap, int loopback);
#endif
