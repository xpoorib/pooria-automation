# Workflows

```json
{
  "name": "Fetch orders",
  "description": "Optional text.",
  "permissions": ["network=api.example.com", "files.write=out"],
  "vars": { "day": "2026-01-31" },
  "steps": [
    {
      "id": "orders",
      "action": "http.request",
      "with": { "url": "https://api.example.com/orders", "query": { "day": "${vars.day}" } },
      "retry": { "attempts": 4, "delay_ms": 1000 }
    },
    { "action": "json.write", "with": { "path": "out/orders.json", "value": "${steps.orders.json}" } }
  ],
  "on_failure": [{ "action": "log", "with": { "level": "error", "message": "${error.message}" } }]
}
```

`permissions` is documentation shown by `workflow plan`. It grants nothing.

```sh
pooria-automation [options] workflow run flow.json --var day=2026-02-01 [--json]
```

`--var` can only set variables that `vars` declares, and always as text. The exit
code is 1 when the workflow fails.

## Values

`${...}` reads a value: `vars.NAME`, `steps.ID` (the result of a step),
`error.kind`, `error.message`, `error.step`, `env.NAME`. Go deeper with dots:
`${steps.sales.rows.0.region}`; `.count` is the length of a list. A text that is
only one reference keeps the type of the value. Values that are filled in are not
searched again, so data cannot smuggle in references.

## Steps

Every step can have `id` and `note`. It is exactly one of:

| Step | Fields |
| --- | --- |
| Action | `action`, `with`, `when`, `retry`, `on_error` |
| Condition | `if`, `then`, `else` |
| Loop | `for_each`, `as` (default `item`, read as `${vars.item}`), `do`, `when` |
| Error handling | `try`, `rescue`, `finally`, `when` |

- `when`: skip the step unless the condition holds.
- `retry`: `attempts` (3), `delay_ms` (500), `backoff` (2), `max_delay_ms` (30000),
  `on` (error kinds; default: all that may pass).
- `on_error`: `"fail"` (default) or `"continue"`. A step that failed and continued has
  the result `{ "ok": false, "error": ..., "kind": ... }`.
- Missing permissions, refused confirmations and the fail-safe always end the
  workflow, after `finally` and `on_failure`.

## Conditions

A list with an operator first: `["gt", "${steps.sales.rows.count}", 10]`.

`eq` `ne` `lt` `le` `gt` `ge` `contains` `starts_with` `ends_with` `matches`
(wildcard) take two values; `exists` (a path) `empty` and `not` take one; `all` and
`any` take any number of conditions. A plain value holds when it is not empty,
`false`, `0` or null. `eq` treats `1` and `"1"` as equal; `lt`, `le`, `gt` and `ge` need
numbers.

## Actions

| Action | `with` | Result |
| --- | --- | --- |
| `log` | `message`, `level`, `fields` | |
| `set` | any names | sets variables |
| `append` | `list`, `value` | adds to a list variable |
| `wait` | `ms` | |
| `fail` | `message` | |
| `assert` | `that` (condition), `message` | |
| `files.find` | `folder`, `pattern` | list of paths |
| `files.read` | `path` | text |
| `files.write` | `path`, `text`, `append` | path |
| `files.move`, `files.copy` | `from`, `to`, `conflict` | batch report |
| `files.delete` | `paths` | batch report |
| `files.organize` | `folder`, `rules`, `conflict` | batch report |
| `json.read` / `json.write` | `path` / `path`, `value` | value / path |
| `csv.read` | `path` | `columns`, `rows` |
| `csv.write` | `path`, `rows`, `columns` | path |
| `csv.filter` | `rows`, `column`, `op`, `value` | rows |
| `csv.summarize` | `rows`, `by`, `value` | rows with `count`, `sum` |
| `http.request` | `method`, `url` and the options of `Rest.request` | `status`, `body`, `json`, ... |
| `process.run` | `program`, `args` and the options of `Proc.run` | `exit_code`, `stdout`, ... |
| `app.launch`, `app.open` | `program`, `args` / `target` | |
| `window.wait`, `window.focus` | `title`, `timeout_ms` | window id |
| `input.type`, `input.press`, `input.click` | `text` / `keys` / `x`, `y` | |
| `clipboard.read`, `clipboard.write` | / `text` | text |
| `screen.capture` | `path` | path |
| `vision.find` | `template`, `image` (default: the screen), `min_score` | `found`, `x`, `y`, `score` |
| `ai.ask` | `model`, `instructions`, `data`, `provider`, `base_url` | text |
| `ai.classify` | `model`, `text`, `labels`, `provider`, `base_url` | one label |
| `browser.open` | `url` and the options of `Browser.open` | |
| `browser.go`, `browser.click`, `browser.wait` | `url` / `selector` / `selector`, `timeout_ms` | |
| `browser.fill` | `form`, `fields`, `submit` | |
| `browser.text`, `browser.texts` | `selector` | text / list |
| `browser.screenshot`, `browser.close` | `path` / | |

`http.request` fails on a status of 400 or more, and `process.run` on a non-zero exit
code, unless `with` has `"check": false`.

Your own actions, from a script:

```pooria
use Workflow.
Workflow.action("shout", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return to_text(p["text"]) + "!".
end).
let result be Workflow.run(Workflow.load("flow.json"), {}).
```

## Visual editor

`workflow visual flow.json --out flow.html` writes one offline web page that shows
the workflow and edits it: add, move, copy and delete steps, change settings, undo.
**Download JSON** saves the result; check it with `workflow validate`. The empty
editor is [`visual/editor.html`](../visual/editor.html). Without `--out`, the command
prints a [Mermaid](https://mermaid.js.org) diagram.

## Scheduling

```sh
pooria-automation --allow files.write=out schedule install orders --cron "0 7 * * 1-5" flow.json
pooria-automation schedule list
pooria-automation schedule remove orders
```

This registers the task with Task Scheduler on Windows and with crontab elsewhere.
The task keeps the grants, denials and confirmations of the `install` command, runs
in the folder where it was installed, never prompts, and shows up in `history`.
Installing again under the same name replaces it. Task Scheduler cannot express
every cron line; one that does not fit is refused rather than approximated.

`Schedule.run` runs a timetable inside a script instead, without registering
anything.
