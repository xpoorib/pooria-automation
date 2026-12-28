# Development

```sh
make                # build ./pooria-automation
make test           # unit suites and end-to-end tests
make asan           # the same under AddressSanitizer and UBSan
make fmt-check docs # formatting; regenerate docs/API.md
```

## Layout

| Path | Contents |
| --- | --- |
| `cli/main.c` | options, policy, commands |
| `runtime/pa_core.c` | permissions, confirmation, dry-run, history, native operations |
| `runtime/pa_guard.c` | the same rules for the language's file, HTTP and socket functions |
| `runtime/pa_proc.c` | processes on Windows and POSIX |
| `runtime/pa_desktop_*.c` | input, clipboard, screen and windows per system |
| `modules/*.pooria` | the public API, written in POORIA |
| `visual/editor.html` | the workflow editor |
| `third_party/` | pinned checkouts made by `scripts/fetch-pooria.py`; not committed |

The language is linked unmodified. The build renames two of its functions
(`native_find`, `main`) so that this runner can add its own, and embeds `modules/` next
to the standard library. To use a local language checkout, set `POORIA_HOME`. To move to
a newer language version, change the commit in `scripts/fetch-pooria.py`.

Every native operation must go through `pa_guard`, and through `pa_confirm` when it
destroys something. New scripts should not be able to do anything the operator has not
allowed.

## Tests

`tests/unit` holds POORIA test files. `tests/run.py` runs them and then uses the finished
program from the outside, with real processes, a local web server, a real browser and a
real window that reports what it received. Parts whose requirements are missing are
skipped; `PA_REQUIRE=browser,desktop,vision` makes that a failure instead.

```sh
python3 tests/run.py Permissions        # one group
POORIA_WEBDRIVER=... POORIA_BROWSER_BINARY=... python3 tests/run.py BrowserTests
```

## Releasing

Update `VERSION` and `CHANGELOG.md`, then push the tag `v<version>`. The release workflow
checks that they match, runs the full CI on all systems, and publishes the archives with
`SHA256SUMS`.
