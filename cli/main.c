/* pooria-automation: the POORIA compiler and VM with automation natives.
 *
 * Global options are the operator's policy and are parsed here, before any
 * script runs. Core language commands (run, check, test, fmt, build, ...) go
 * to the upstream CLI unchanged; automation commands are written in POORIA
 * (modules/AutomationCli.por). */
#include <signal.h>
#include <unistd.h>

#include "../runtime/pa.h"
#include "compile.h"
#include "fs.h"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <windows.h>
#include <shellapi.h>
#endif

int por_cli_main(int argc, char **argv);

static const char *USAGE =
    "POORIA Automation " PA_VERSION "\n"
    "\n"
    "usage: pooria-automation [options] <command> [arguments]\n"
    "\n"
    "automation\n"
    "  run <file.por> [args...]      run an automation script\n"
    "  workflow run <file.json>      run a workflow definition (--var name=value)\n"
    "  workflow validate|plan <file> check a definition / show its steps\n"
    "  workflow visual <file>        write a diagram (--out page.html or page.mmd)\n"
    "  workflow actions              list built-in workflow actions\n"
    "  schedule install <name> --cron \"m h dom mon dow\" <file> [args...]\n"
    "  schedule list|remove <name>   manage tasks registered with the OS\n"
    "  history [--limit N] [--run ID] [--json]\n"
    "  permissions                   list permissions and current grants\n"
    "  doctor                        show what works on this machine\n"
    "\n"
    "language: check, test, fmt, lint, build, dis, repl, init, install, ...\n"
    "\n"
    "options\n"
    "  --allow PERM[=SCOPE]   grant a permission (repeatable; comma list without scopes)\n"
    "  --deny PERM[=SCOPE]    block a permission, overriding every grant\n"
    "  --policy FILE          read grants from a JSON policy file\n"
    "  --dry-run              show what would happen; change nothing\n"
    "  --yes[=KIND,...]       confirm destructive steps in advance\n"
    "  --no-prompt            never ask; missing grants and confirmations fail\n"
    "  --state-dir DIR        where history and schedules are kept\n";

static int run_source(const char *src) {
  CompileSession cs;
  cs_init(&cs);
  char *err = NULL;
  int code = 1;
  Image *im = cs_compile_snippet(&cs, src, &err);
  if (!im) {
    diags_print(&cs.errs, stderr);
    if (!cs.errs.len) fprintf(stderr, "pooria-automation: %s\n", err ? err : "internal compile error");
  } else {
    char *e = NULL;
    VM *vm = vm_create(im, &e);
    if (vm) {
      vm->no_trace = 1;
      int rc = vm_run_program(vm, &e);
      code = vm->exit_requested ? vm->exit_code : rc ? 1 : 0;
      if (rc && !vm->exit_requested) fprintf(stderr, "pooria-automation: %s\n", e ? e : "failed");
      vm_destroy(vm);
    }
    free(e);
  }
  free(err);
  cs_free(&cs);
  return code;
}

static int fail(const char *m) { fprintf(stderr, "pooria-automation: %s\n", m); return 2; }

static int is_core(const char *c) {
  static const char *K[] = {"check", "build", "dis", "init", "install", "remove", "update", "list", "search", "info", "verify", "publish", "validate",
                            "test", "fmt", "lint", "doc", "clean", "repl", NULL};
  for (int i = 0; K[i]; i++) if (!strcmp(K[i], c)) return 1;
  return 0;
}

static int real_main(int argc, char **argv);

/* schedule exec <name>: what the OS scheduler calls. The stored job supplies
 * the working directory and the exact argument vector. */
static int exec_job(const char *name) {
  char path[4200], e[256];
  size_t len = 0;
  char *why = NULL;
  if (!*name || strpbrk(name, "/\\.")) return fail("bad schedule name");
  snprintf(path, sizeof path, "%s/schedules/%s.json", pa_state_dir(), name);
  char *t = fs_read_file_max(path, 1 << 20, &len, &why);
  free(why);
  if (!t) return fail("no such scheduled task");
  Json *j = json_parse(t, len, e, sizeof e);
  free(t);
  Json *a = j ? json_obj_get(j, "argv") : NULL;
  if (!a || a->kind != JSON_ARR) { json_free(j); return fail("damaged schedule file"); }
  if (chdir(json_get_str(j, "cwd", ".")) != 0) { json_free(j); return fail("the task's working directory is gone"); }
  char **v = por_calloc((size_t)a->u.arr.len + 6, sizeof *v);
  int n = 0;
  v[n++] = (char *)"pooria-automation";
  v[n++] = (char *)"--no-prompt";
  v[n++] = (char *)"--state-dir";
  v[n++] = (char *)pa_state_dir();
  static const struct { const char *key; int (*fn)(const char *, char *, size_t); } F[] = {
      {"allow", pa_policy_allow}, {"deny", pa_policy_deny}, {"confirmed", pa_policy_yes}};
  for (int f = 0; f < 3; f++) {
    Json *l = json_obj_get(j, F[f].key);
    for (int i = 0; l && l->kind == JSON_ARR && i < l->u.arr.len; i++)
      if (l->u.arr.items[i]->kind == JSON_STR && F[f].fn(l->u.arr.items[i]->u.str, e, sizeof e) != 0) { json_free(j); return fail(e); }
  }
  v[n++] = (char *)"--"; /* nothing in the stored command is an option of ours */
  for (int i = 0; i < a->u.arr.len; i++) if (a->u.arr.items[i]->kind == JSON_STR) v[n++] = a->u.arr.items[i]->u.str;
  int rc = real_main(n, v);
  free(v);
  json_free(j);
  return rc;
}

static int real_main(int argc, char **argv) {
  char err[512] = "";
  char **pos = por_calloc((size_t)argc + 1, sizeof *pos);
  int n = 0;
  for (int i = 1; i < argc; i++) {
    char *a = argv[i];
    /* everything after the script (or after --) belongs to the script */
    if (n >= 2 && !strcmp(pos[0], "run")) { pos[n++] = a; continue; }
    if (!strcmp(a, "--")) { while (++i < argc) pos[n++] = argv[i]; break; }
    const char *val = NULL;
    static const char *TAKES[] = {"--allow", "--deny", "--policy", "--state-dir", NULL};
    int opt = -1;
    for (int k = 0; TAKES[k]; k++) {
      size_t l = strlen(TAKES[k]);
      if (!strcmp(a, TAKES[k])) { opt = k; if (++i >= argc) { free(pos); snprintf(err, sizeof err, "%s needs a value", a); return fail(err); } val = argv[i]; }
      else if (!strncmp(a, TAKES[k], l) && a[l] == '=') { opt = k; val = a + l + 1; }
    }
    int rc = 0;
    if (opt == 0) rc = pa_policy_allow(val, err, sizeof err);
    else if (opt == 1) rc = pa_policy_deny(val, err, sizeof err);
    else if (opt == 2) rc = pa_policy_file(val, err, sizeof err);
    else if (opt == 3) pa_set_state_dir(val);
    else if (!strcmp(a, "--dry-run")) pa_set_dry_run(1);
    else if (!strcmp(a, "--no-prompt")) pa_set_prompt(0);
    else if (!strcmp(a, "--yes")) rc = pa_policy_yes(NULL, err, sizeof err);
    else if (!strncmp(a, "--yes=", 6)) rc = pa_policy_yes(a + 6, err, sizeof err);
    else if (n == 0 && (!strcmp(a, "-h") || !strcmp(a, "--help"))) pos[n++] = (char *)"help";
    else if (n == 0 && (!strcmp(a, "-v") || !strcmp(a, "--version"))) pos[n++] = (char *)"version";
    else if (n == 0 && a[0] == '-') { snprintf(err, sizeof err, "unknown option '%s'", a); rc = -1; }
    else pos[n++] = a;
    if (rc) { free(pos); return fail(err); }
  }
  int code;
  const char *cmd = n ? pos[0] : "help";
  if (!strcmp(cmd, "help")) { fputs(USAGE, stdout); code = 0; }
  else if (!strcmp(cmd, "version")) { printf("pooria-automation %s (pooria %s)\n", PA_VERSION, POR_VERSION); code = 0; }
  else if (!strcmp(cmd, "run")) {
    if (n < 2) { free(pos); return fail("run: missing file"); }
    pa_set_script_args(n - 2, pos + 2);
    pa_run_begin("run", pos[1]);
    char *v[] = {argv[0], (char *)"run", pos[1], NULL};
    code = por_cli_main(3, v);
    pa_run_end(code);
  } else if (!strcmp(cmd, "schedule") && n == 3 && !strcmp(pos[1], "exec")) {
    char *name = pos[2];
    free(pos);
    return exec_job(name);
  } else if (!strcmp(cmd, "workflow") || !strcmp(cmd, "schedule") || !strcmp(cmd, "history") || !strcmp(cmd, "permissions") || !strcmp(cmd, "doctor")) {
    int mutates = n > 1 && ((!strcmp(cmd, "workflow") && !strcmp(pos[1], "run")) || !strcmp(cmd, "schedule"));
    /* typing these commands is the operator's consent to what they name;
     * registering an unattended task still asks for confirmation */
    if (!strcmp(cmd, "schedule")) pa_policy_allow("schedule", err, sizeof err);
    if (n > 1 && !strcmp(cmd, "workflow") && !strcmp(pos[1], "visual"))
      for (int i = 2; i + 1 < n; i++)
        if (!strcmp(pos[i], "--out")) { Buf b; buf_init(&b); buf_printf(&b, "files.write=%s", pos[i + 1]); pa_policy_allow(b.data, err, sizeof err); buf_free(&b); }
    pa_set_script_args(n, pos);
    if (mutates) pa_run_begin(cmd, n > 2 ? pos[2] : pos[1]);
    code = run_source("use AutomationCli.\nAutomationCli.main().\n");
    pa_run_end(code);
  } else if (is_core(cmd)) {
    char **v = por_calloc((size_t)n + 2, sizeof *v);
    v[0] = argv[0];
    for (int i = 0; i < n; i++) v[i + 1] = pos[i];
    code = por_cli_main(n + 1, v);
    free(v);
  } else {
    snprintf(err, sizeof err, "unknown command '%s' (see --help)", cmd);
    code = fail(err);
  }
  free(pos);
  return code;
}

int main(int argc, char **argv) {
#ifdef _WIN32
  /* UTF-8 everywhere: arguments, file names and console output */
  setlocale(LC_CTYPE, ".UTF-8");
  SetConsoleOutputCP(CP_UTF8);
  if (!_isatty(_fileno(stdout))) _setmode(_fileno(stdout), _O_BINARY);
  if (!_isatty(_fileno(stderr))) _setmode(_fileno(stderr), _O_BINARY);
  int wc = 0;
  LPWSTR *wv = CommandLineToArgvW(GetCommandLineW(), &wc);
  if (wv) {
    argc = wc;
    argv = por_calloc((size_t)wc + 1, sizeof *argv);
    for (int i = 0; i < wc; i++) {
      int m = WideCharToMultiByte(CP_UTF8, 0, wv[i], -1, NULL, 0, NULL, NULL);
      argv[i] = por_alloc((size_t)m);
      WideCharToMultiByte(CP_UTF8, 0, wv[i], -1, argv[i], m, NULL, NULL);
    }
    LocalFree(wv);
  }
#endif
  pa_startup();
  int rc = real_main(argc, argv);
  pa_shutdown();
  return rc;
}
