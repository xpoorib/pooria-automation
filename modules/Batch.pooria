# Batch: plan file work, look at it, apply it once, undo it if needed.
#
#   let plan be Batch.organize("Downloads", { "Images": ["*.png", "*.jpg"] }).
#   print(Batch.describe(plan)).
#   let report be Batch.apply(plan, { "conflict": "number" }).
use Auto.
use Collections.
use Conversion.
use Files.
use Folders.
use Strings.

# One plan entry. op is "move", "copy" or "delete".
function step(op as Text, from_path as Text, to_path as Text) as Map[Any, Any]
  return { "op": op, "from": from_path, "to": to_path }.
end

# Sort files at the top level of a folder into subfolders. `rules` maps a
# folder name to wildcards; rules are tried in alphabetical order of name.
function organize(folder as Text, rules as Map[Any, Any]) as List[Any]
  let plan as List[Any] be [].
  let names be Collections.sort(Collections.keys(rules)).
  for item in Files.list(folder) do
    let file be Conversion.expect_text(item).
    let path be Files.join(folder, file).
    if Files.is_file(path) then
      for n in names do
        let dest be Conversion.expect_text(n).
        let hit be false.
        for pattern in Conversion.expect_list(rules[dest]) do
          if Folders.matches(Conversion.expect_text(pattern), file) then
            set hit to true.
          end
        end
        if hit then
          Collections.push(plan, step("move", path, Files.join(Files.join(folder, dest), file))).
          break.
        end
      end
    end
  end
  return plan.
end

# Move, copy or delete every given file; `target` is the destination folder.
function move_all(files as List[Any], target as Text) as List[Any]
  let plan as List[Any] be [].
  for f in files do
    Collections.push(plan, step("move", Conversion.expect_text(f), Files.join(target, Folders.name(Conversion.expect_text(f))))).
  end
  return plan.
end

# Copy every given file into the folder `target`.
function copy_all(files as List[Any], target as Text) as List[Any]
  let plan as List[Any] be [].
  for f in files do
    Collections.push(plan, step("copy", Conversion.expect_text(f), Files.join(target, Folders.name(Conversion.expect_text(f))))).
  end
  return plan.
end

# Delete the given files or folders.
function delete_all(files as List[Any]) as List[Any]
  let plan as List[Any] be [].
  for f in files do
    Collections.push(plan, step("delete", Conversion.expect_text(f), "")).
  end
  return plan.
end

# Rename in place. {name}, {ext} and {n} (001, 002, ...) are filled in.
function rename_all(files as List[Any], template as Text) as List[Any]
  let plan as List[Any] be [].
  let i be 0.
  for f in files do
    set i to i + 1.
    let path be Conversion.expect_text(f).
    let number be to_text(i).
    while Strings.length(number) < 3 do
      set number to "0" + number.
    end
    let ext be Strings.slice(Folders.name(path), Strings.length(Folders.stem(path)), Strings.length(Folders.name(path))).
    let renamed as List[Any] be [].
    for piece in Strings.split(template, "{name}") do
      Collections.push(renamed, Strings.replace(Strings.replace(Conversion.expect_text(piece), "{ext}", ext), "{n}", number)).
    end
    let result be Strings.join(renamed, Folders.stem(path)).
    if result == "" or Strings.contains(result, "/") or Strings.contains(result, "\\") then
      Auto.fail("fault", "rename template produced an invalid name: '" + result + "'").
    end
    let dest be Files.join(Folders.parent(path), result).
    if dest != path then
      Collections.push(plan, step("move", path, dest)).
    end
  end
  return plan.
end

# A plan as readable text, one line per step.
function describe(plan as List[Any]) as Text
  let lines as List[Any] be [].
  for item in plan do
    let s be Conversion.expect_map(item).
    let line be to_text(s["op"]) + "  " + to_text(s["from"]).
    if to_text(s["to"]) != "" then
      set line to line + "  ->  " + to_text(s["to"]).
    end
    Collections.push(lines, line).
  end
  return Strings.join(lines, "\n").
end

# Carry out a plan. Options:
#   conflict       "error" (default) | "skip" | "number" | "overwrite"
#   stop_on_error  true (default): stop at the first failure
# Overwrites and deletes are confirmed once for the whole batch, before
# anything changes. Returns done, skipped, failed and undo lists.
function apply(plan as List[Any], options as Map[Any, Any]) as Map[Any, Any]
  Auto.known(options, ["conflict", "stop_on_error"], "Batch.apply").
  let conflict be Auto.opt_text(options, "conflict", "error").
  let stop be Auto.opt_bool(options, "stop_on_error", true).
  if not Collections.contains(["error", "skip", "number", "overwrite"], conflict) then
    Auto.fail("fault", "Batch.apply: conflict must be error, skip, number or overwrite").
  end
  let taken as Map[Any, Any] be {}.
  let ready as List[Any] be [].
  let skipped as List[Any] be [].
  let deletes as List[Any] be [].
  let overwrites as List[Any] be [].
  for item in plan do
    let s be Conversion.expect_map(item).
    let op be Conversion.expect_text(s["op"]).
    let source be Conversion.expect_text(s["from"]).
    let dest be Conversion.expect_text(s["to"]).
    if not Collections.contains(["move", "copy", "delete"], op) then
      Auto.fail("fault", "Batch.apply: unknown operation '" + op + "'").
    end
    let skip be false.
    let replaced be false.
    if op == "delete" then
      Collections.push(deletes, source).
    else if source == dest then
      set skip to true.
    else if Files.exists(dest) or Collections.has(taken, dest) then
      if conflict == "skip" then
        set skip to true.
      else if conflict == "number" then
        set dest to Folders.unused(dest, taken).
      else if conflict == "overwrite" and not Collections.has(taken, dest) then
        Collections.push(overwrites, dest).
        set replaced to true.
      else
        Auto.fail("conflict", "Batch.apply: '" + dest + "' already exists or is used twice; nothing was changed").
      end
    end
    if skip then
      Collections.push(skipped, s).
    else
      Collections.push(ready, { "op": op, "from": source, "to": dest, "replaced": replaced }).
      set taken[dest] to true.
    end
  end
  Auto.call("confirm.batch", { "kind": "files.delete", "paths": deletes }).
  Auto.call("confirm.batch", { "kind": "files.overwrite", "paths": overwrites }).
  let finished as List[Any] be [].
  let failed as List[Any] be [].
  let undo_steps as List[Any] be [].
  for item in ready do
    let s be Conversion.expect_map(item).
    let source be Conversion.expect_text(s["from"]).
    let dest be Conversion.expect_text(s["to"]).
    attempt
      if s["op"] == "delete" then
        if Files.is_dir(source) then
          Files.remove_all(source).
        else
          Files.remove(source).
        end
      else
        Folders.ensure(Folders.parent(dest)).
        if s["op"] == "move" then
          Files.move(source, dest).
        else
          Files.copy(source, dest).
        end
      end
      Collections.push(finished, s).
      if s["op"] == "move" and s["replaced"] == false then
        Collections.push(undo_steps, step("move", dest, source)).
      end
    rescue e as Error
      if stop or e.kind == "permission" or e.kind == "declined" then
        raise e.
      end
      Collections.push(failed, { "step": s, "error": e.message }).
    end
  end
  return { "done": finished, "skipped": skipped, "failed": failed, "undo": Collections.reverse(undo_steps) }.
end

# Put moved files back. Deletes and overwrites cannot be undone; copies are
# left in place.
function undo(report as Map[Any, Any]) as Map[Any, Any]
  return apply(Conversion.expect_list(report["undo"]), { "conflict": "error" }).
end

# Run `work(path)` for each file; one bad file does not stop the others.
function each(files as List[Any], work as Func) as Map[Any, Any]
  let results as List[Any] be [].
  let failed as List[Any] be [].
  for f in files do
    attempt
      Collections.push(results, { "file": f, "result": work(f) }).
    rescue e as Error
      if e.kind == "permission" or e.kind == "declined" or e.kind == "failsafe" then
        raise e.
      end
      Collections.push(failed, { "file": f, "error": e.message, "kind": e.kind }).
    end
  end
  return { "done": results, "failed": failed }.
end
