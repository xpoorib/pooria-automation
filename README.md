# POORIA Automation

Automate files, programs, the desktop, browsers and web APIs with
[POORIA](https://github.com/xpoorib/pooria-language) scripts or JSON workflows,
on Windows, Linux and macOS.

It is one program, `pooria-automation`: the POORIA compiler and virtual machine
plus native automation functions and a set of POORIA modules. It runs locally,
needs no account or paid service, and does nothing sensitive until you allow it.

```pooria
use Batch.
use Browser.

let plan be Batch.organize("Downloads", { "Images": ["*.png"], "Papers": ["*.pdf"] }).
print(Batch.describe(plan)).
Batch.apply(plan, { "conflict": "number" }).

Browser.with({}, function(page as Map[Any, Any]) as Any
  Browser.go(page, "https://example.com").
  print(Browser.text(page, "h1")).
  return nil.
end).
```

```console
$ pooria-automation --dry-run run tidy.pooria
[dry-run] files.write: /home/me/Downloads/cat.png
...
[dry-run] a real run needs these grants:
  --allow "files.write=/home/me/Downloads/Images"
  --allow "files.write=/home/me/Downloads/cat.png"
  --allow "browser=example.com:443"

$ pooria-automation --allow files.write=Downloads --allow browser=example.com run tidy.pooria
```

## What it can do

| Area | Modules |
| --- | --- |
| Files and folders, batches with preview and undo | `Folders`, `Batch` |
| Starting programs, output, timeouts, process list | `Proc` |
| Keyboard, mouse, clipboard, screenshots, windows | `Input`, `Clipboard`, `Screen`, `Window` |
| Chrome, Edge, Firefox and Safari through WebDriver, forms | `Browser` |
| CSV sheets, JSON, HTTP APIs with safe retries | `CSV`, `JSON`, `Rest` |
| Timetables, in the script or through the operating system | `Schedule` |
| Conditions, loops, retries, error handling | `Workflow`, `Retry` |
| Log messages and a history of every run | `Log`, `History` |
| Local or hosted language models, image matching, OCR | `Assistant`, `Vision` |

## Build

There are no published binaries yet; build from source. You need a C compiler,
`make`, Python 3 and git. The build fetches pinned commits of the language and of
POORIA AI.

```sh
git clone https://github.com/xpoorib/pooria-automation
cd pooria-automation
make
./pooria-automation doctor     # shows what works on this computer
```

On Windows, run `make PYTHON=python` in an
[MSYS2](https://www.msys2.org) UCRT64 shell with `make`,
`mingw-w64-ucrt-x86_64-gcc`, `mingw-w64-ucrt-x86_64-python` and `git`. The
resulting `pooria-automation.exe` runs from any terminal.
See [Platforms](docs/PLATFORMS.md) for what each system needs.

## Safety

- **Nothing sensitive without permission.** Writing, deleting, starting programs,
  input, clipboard, screen, windows, browser, network and scheduling each need a
  grant from the person who runs the script. In a terminal you are asked;
  otherwise the action fails. A script cannot grant itself anything.
- **Destructive steps are confirmed.** Overwriting, deleting, stopping other
  programs, closing windows and registering unattended tasks ask first, or need
  `--yes`.
- **`--dry-run`** shows what would happen and which grants a real run needs.
- **Fail-safe:** move the pointer into the top-left corner to stop input.
- **By design, there is no** hidden recording, password or cookie reading, CAPTCHA
  solving, or disguising of browser automation.

These rules cover the language's own `Files`, `HTTP` and `Net` functions as well.
They are not a sandbox for programs you allow a script to start.
Details: [Permissions](docs/PERMISSIONS.md).

## Workflows

A workflow is a JSON file, so it can be reviewed, versioned and edited visually:

```sh
pooria-automation workflow plan   examples/spreadsheet/large-orders.json
pooria-automation --allow files.write=out workflow run examples/spreadsheet/large-orders.json
pooria-automation --allow files.write=edit.html workflow visual examples/spreadsheet/large-orders.json --out edit.html
pooria-automation --allow files.write=out schedule install orders --cron "0 7 * * 1-5" \
    examples/spreadsheet/large-orders.json
pooria-automation history
```

`edit.html` is an offline editor for that workflow. See [Workflows](docs/WORKFLOWS.md).

## Examples

| Example | Shows |
| --- | --- |
| [`files/organize.pooria`](examples/files/organize.pooria) | Sorting a folder by file type |
| [`spreadsheet/report.pooria`](examples/spreadsheet/report.pooria), [`large-orders.json`](examples/spreadsheet/large-orders.json) | Totals and filters on a CSV sheet |
| [`testing/signup_test.pooria`](examples/testing/signup_test.pooria) | An automated test of a web page |
| [`browser/signup-batch.json`](examples/browser/signup-batch.json) | Filling a web form from a CSV list |
| [`desktop/note.pooria`](examples/desktop/note.pooria) | Driving Notepad: windows, typing, clipboard, screenshot |
| [`ai/triage.pooria`](examples/ai/triage.pooria) | Filing notes by topic with a local model |
| [`vision/click_image.pooria`](examples/vision/click_image.pooria) | Clicking a button by its picture |

## Documentation

[API reference](docs/API.md) ·
[Permissions](docs/PERMISSIONS.md) ·
[Workflows](docs/WORKFLOWS.md) ·
[Browser](docs/BROWSER.md) ·
[AI and Vision](docs/INTEGRATIONS.md) ·
[Platforms](docs/PLATFORMS.md) ·
[Development](docs/DEVELOPMENT.md)

MIT licensed; see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md).
