# Permissions and safety

## Granting

```sh
pooria-automation --allow files.write=out --allow network=api.example.com run job.pooria
```

Options come before the command, or anywhere before the script name. Everything
after the script name belongs to the script.

| Permission | Scope | Covers |
| --- | --- | --- |
| `files.write` | file or folder | creating and changing; moving, for both the old and the new place |
| `files.delete` | file or folder | deleting |
| `process.launch` | program name or path | `Proc.run`, `start`, `launch`; `open` as `process.launch=open` |
| `process.shell` | none | `Proc.shell` command lines |
| `process.control` | program name | stopping programs the script did not start |
| `input` | none | keyboard and mouse |
| `clipboard.read`, `clipboard.write` | none | clipboard text |
| `screen` | none | screenshots and pixels |
| `window` | none | listing, moving, focusing and closing windows |
| `browser` | `host`, `host:port`, `*.host`, `file` | acting on pages of that host |
| `network` | `host`, `host:port`, `*.host` | HTTP requests and sockets |
| `schedule` | none | registering tasks with the operating system |

- Leaving out the scope grants everything of that kind.
- Several permissions without scopes can share one option: `--allow input,screen`.
- `--deny` works the same way and always wins.
- Folder scopes include everything inside. Paths are resolved first, so `..` and
  links cannot lead outside.
- Reading files needs no permission. Neither does a script's own temporary
  folder, which is deleted when the script ends.

In a terminal, a missing permission is asked for. With `--no-prompt`, or without a
terminal, the action fails and the error names the option that would allow it.

### Policy file

```json
{
  "allow": ["files.write=reports", "network=api.example.com"],
  "deny": ["files.write=reports/archive"],
  "confirmed": ["files.overwrite"],
  "dry_run": false
}
```

Use it with `--policy policy.json`. Relative paths are relative to the current
folder. Unknown keys are errors.

## Confirming

A grant says *where* a script may act. Confirmation is a second question about
steps that lose data or outlive the script:

`files.delete`, `files.overwrite`, `process.control`, `window.close`, `schedule`

Answer in the terminal, or in advance with `--yes=files.overwrite` (or `--yes` for
all). Files the same run created are not asked about. `Batch.apply` asks once for
the whole batch, before anything changes. File system roots and folders that
contain your home folder are never deleted, even with `--yes`.

## Dry run

`--dry-run` goes through the script but simulates changes, input, program starts
and browser actions, and prints the grants a real run needs. HTTP `GET` and `HEAD`
requests that are allowed are still sent; other methods are not. Simulated steps
return empty results, so a script that depends on them may take another path than
in a real run, and a file that would have been written is not there to be read.

## History

Runs, actions, decisions, workflow steps and log messages are appended to
`history.jsonl` in the state folder (`pooria-automation doctor` shows it). Scripts
can read it but not change it. Typed text, clipboard content, form values, request
headers and bodies are not recorded. Program names, `Proc.shell` lines, paths, host
names, error messages and your own log messages are. At 16 MB the file moves to `history.jsonl.1`, replacing the one
before.

## Errors

| `e.kind` | Meaning |
| --- | --- |
| `permission` | not granted, or denied |
| `declined` | a confirmation was refused or missing |
| `failsafe` | the pointer is in the top-left corner |
| `process`, `desktop`, `browser`, `schedule`, `http`, `csv`, `vision`, `ai`, `workflow` | that part failed |
| `conflict` | a batch would overwrite something |
| `assert` | a workflow `assert` step did not hold |
| `dry-run` | the operation cannot be simulated |
| `io`, `fs`, `json`, `fault`, `error` | raised by the language |

`Retry` and workflow error handling never retry or swallow `permission`,
`declined` and `failsafe`.

## What this does not protect against

- A program you allow runs with your full rights. `process.launch=python` in effect
  allows everything Python can do. `process.shell` allows everything.
- `input` can operate any program that is open.
- `browser` is checked when a script acts, against the page that is open then. The
  pages themselves load whatever they load.
- Scripts can read any file you can read. With a `network` grant they could send
  it to that host. Read scripts from others before you run them.
