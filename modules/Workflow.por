# Workflow: declarative automations with conditions, loops, retries and error
# handling. Definitions are plain JSON (see docs/WORKFLOWS.md), so people,
# scripts and the visual editor all work on the same file.
use Assistant.
use Auto.
use Batch.
use Browser.
use CSV.
use Clipboard.
use Collections.
use Conversion.
use Files.
use Folders.
use Input.
use JSON.
use Log.
use Proc.
use Rest.
use Retry.
use Screen.
use Strings.
use Time.
use Vision.
use Window.

let actions as Map[Any, Any] be {}.

# Add an action. `work` receives the step's `with` map (values already filled
# in) and returns the step result.
function action(name as Text, work as Func) as Void
  set actions[name] to work.
end

# Names of all actions, sorted.
function action_names() as List[Any]
  return Collections.sort(Collections.keys(actions)).
end

# ---- values -----------------------------------------------------------------
function lookup(path as Text, state as Map[Any, Any]) as Any
  let at as Any be state.
  let seen be "".
  if Strings.starts_with(path, "env.") then
    return Files.env(Strings.slice(path, 4, Strings.length(path))).
  end
  for part in Strings.split(path, ".") do
    let key be Conversion.expect_text(part).
    set seen to seen + "." + key.
    if type_of(at) == "Map" then
      let m be Conversion.expect_map(at).
      if not Collections.has(m, key) then
        Auto.fail("workflow", "${" + path + "}: there is no '" + Strings.slice(seen, 1, Strings.length(seen)) + "'").
      end
      set at to m[key].
    else if type_of(at) == "List" then
      let xs be Conversion.expect_list(at).
      if key == "count" then
        set at to len(xs).
      else
        let i be to_int(key).
        if i < 0 or i >= len(xs) then
          Auto.fail("workflow", "${" + path + "}: index " + key + " is out of range").
        end
        set at to xs[i].
      end
    else
      Auto.fail("workflow", "${" + path + "}: '" + key + "' cannot be read from a " + type_of(at)).
    end
  end
  return at.
end

# Replace ${...} in a value. A string that is a single ${...} keeps the type
# of the value; anything else becomes text. Filled-in values are not scanned
# again, so data can never inject references.
function fill(value as Any, state as Map[Any, Any]) as Any
  if type_of(value) == "Map" then
    let out as Map[Any, Any] be {}.
    let m be Conversion.expect_map(value).
    for k in m do
      set out[k] to fill(m[k], state).
    end
    return out.
  else if type_of(value) == "List" then
    let out as List[Any] be [].
    for v in Conversion.expect_list(value) do
      Collections.push(out, fill(v, state)).
    end
    return out.
  else if type_of(value) != "Text" then
    return value.
  end
  let parts be Strings.split(Conversion.expect_text(value), "${").
  if len(parts) == 1 then
    return value.
  end
  let result as List[Any] be [parts[0]].
  for i from 1 to len(parts) - 1 do
    let part be Conversion.expect_text(parts[i]).
    let stop be Strings.find(part, "}").
    if stop < 0 then
      Auto.fail("workflow", "missing '}' in " + to_text(value)).
    end
    let found be lookup(Strings.trim(Strings.slice(part, 0, stop)), state).
    let rest be Strings.slice(part, stop + 1, Strings.length(part)).
    if len(parts) == 2 and parts[0] == "" and rest == "" then
      return found.
    end
    if type_of(found) == "Map" or type_of(found) == "List" then
      Collections.push(result, JSON.stringify(found)).
    else
      Collections.push(result, to_text(found)).
    end
    Collections.push(result, rest).
  end
  return Strings.join(result, "").
end

function truthy(v as Any) as Bool
  let t be type_of(v).
  if t == "Bool" then
    return Conversion.expect_bool(v).
  else if t == "Text" then
    return v != "" and v != "false".
  else if t == "Int" then
    return v != 0.
  else if t == "List" then
    return len(Conversion.expect_list(v)) > 0.
  end
  return t != "Nil".
end

function same(a as Any, b as Any) as Bool
  if type_of(a) == type_of(b) then
    return Auto.same(a, b).
  end
  return to_text(a) == to_text(b).
end

function as_number(v as Any) as Num
  if CSV.is_number(to_text(v)) then
    return to_num(to_text(v)).
  end
  Auto.fail("workflow", "'" + to_text(v) + "' is not a number").
  return 0.0.
end

# Conditions are lists: ["gt", "${steps.count.total}", 10]. A plain value is
# tested for being non-empty.
#   eq ne lt le gt ge contains starts_with ends_with matches exists empty
#   not all any
function test(condition as Any, state as Map[Any, Any]) as Bool
  if type_of(condition) != "List" then
    return truthy(fill(condition, state)).
  end
  let c be Conversion.expect_list(condition).
  let op be to_text(c[0]).
  if op == "all" or op == "any" then
    for i from 1 to len(c) - 1 do
      if test(c[i], state) != (op == "all") then
        return op == "any".
      end
    end
    return op == "all".
  else if op == "not" then
    return not test(c[1], state).
  else if op == "exists" then
    return Files.exists(to_text(fill(c[1], state))).
  else if op == "empty" then
    return not truthy(fill(c[1], state)).
  end
  let a be fill(c[1], state).
  let b be fill(c[2], state).
  if op == "eq" then
    return same(a, b).
  else if op == "ne" then
    return not same(a, b).
  else if op == "contains" and type_of(a) == "List" then
    return Collections.contains(Conversion.expect_list(a), b).
  else if op == "contains" then
    return Strings.contains(to_text(a), to_text(b)).
  else if op == "starts_with" then
    return Strings.starts_with(to_text(a), to_text(b)).
  else if op == "ends_with" then
    return Strings.ends_with(to_text(a), to_text(b)).
  else if op == "matches" then
    return Folders.matches(to_text(b), to_text(a)).
  end
  let x be as_number(a).
  let y be as_number(b).
  if op == "lt" then
    return x < y.
  else if op == "le" then
    return x <= y.
  else if op == "gt" then
    return x > y.
  end
  return x >= y.
end

# ---- checking ---------------------------------------------------------------
function condition_problems(c as Any, where as Text, out as List[Any]) as Void
  if type_of(c) == "List" then
    let xs be Conversion.expect_list(c).
    let arity as Map[Any, Any] be { "eq": 3, "ne": 3, "lt": 3, "le": 3, "gt": 3, "ge": 3, "contains": 3, "starts_with": 3, "ends_with": 3, "matches": 3, "exists": 2, "empty": 2, "not": 2, "all": 0, "any": 0 }.
    if len(xs) < 2 or not Collections.has(arity, xs[0]) then
      Collections.push(out, where + ": unknown or incomplete condition " + JSON.stringify(c)).
      return.
    end
    if arity[xs[0]] != 0 and arity[xs[0]] != len(xs) then
      Collections.push(out, where + ": '" + to_text(xs[0]) + "' takes " + to_text(Conversion.expect_int(arity[xs[0]]) - 1) + " value(s)").
    end
    if Collections.contains(["not", "all", "any"], xs[0]) then
      for i from 1 to len(xs) - 1 do
        condition_problems(xs[i], where, out).
      end
    end
  end
end

function step_problems(steps as Any, where as Text, ids as Map[Any, Any], out as List[Any]) as Void
  if type_of(steps) != "List" then
    Collections.push(out, where + ": expected a list of steps").
    return.
  end
  let n be 0.
  for item in Conversion.expect_list(steps) do
    set n to n + 1.
    let here be where + "[" + to_text(n) + "]".
    if type_of(item) != "Map" then
      Collections.push(out, here + ": a step must be an object").
    else
      let s be Conversion.expect_map(item).
      if Collections.has(s, "id") then
        set here to where + "." + to_text(s["id"]).
        if Collections.has(ids, s["id"]) then
          Collections.push(out, here + ": the id is used twice").
        end
        set ids[s["id"]] to true.
      end
      let allowed as List[Any] be ["id", "note", "action", "with", "when", "retry", "on_error"].
      let kinds be 0.
      if Collections.has(s, "action") then
        set kinds to kinds + 1.
        if not Collections.has(actions, s["action"]) then
          Collections.push(out, here + ": unknown action '" + to_text(s["action"]) + "'").
        end
        if Collections.has(s, "with") and type_of(s["with"]) != "Map" then
          Collections.push(out, here + ": 'with' must be an object").
        end
        if Collections.has(s, "on_error") and not Collections.contains(["fail", "continue"], s["on_error"]) then
          Collections.push(out, here + ": on_error must be \"fail\" or \"continue\"").
        end
        if Collections.has(s, "retry") and type_of(s["retry"]) != "Map" then
          Collections.push(out, here + ": 'retry' must be an object").
        else if Collections.has(s, "retry") then
          for k in Conversion.expect_map(s["retry"]) do
            if not Collections.contains(["attempts", "delay_ms", "backoff", "max_delay_ms", "on"], k) then
              Collections.push(out, here + ": unknown retry option '" + to_text(k) + "'").
            end
          end
        end
      end
      if Collections.has(s, "if") then
        set kinds to kinds + 1.
        set allowed to ["id", "note", "if", "then", "else"].
        condition_problems(s["if"], here, out).
        if Collections.has(s, "then") then
          step_problems(s["then"], here + ".then", ids, out).
        else
          Collections.push(out, here + ": 'if' needs 'then'").
        end
        if Collections.has(s, "else") then
          step_problems(s["else"], here + ".else", ids, out).
        end
      end
      if Collections.has(s, "for_each") then
        set kinds to kinds + 1.
        set allowed to ["id", "note", "when", "for_each", "as", "do"].
        if Collections.has(s, "do") then
          step_problems(s["do"], here + ".do", ids, out).
        else
          Collections.push(out, here + ": 'for_each' needs 'do'").
        end
      end
      if Collections.has(s, "try") then
        set kinds to kinds + 1.
        set allowed to ["id", "note", "when", "try", "rescue", "finally"].
        for part in ["try", "rescue", "finally"] do
          if Collections.has(s, part) then
            step_problems(s[part], here + "." + to_text(part), ids, out).
          end
        end
      end
      if Collections.has(s, "when") then
        condition_problems(s["when"], here, out).
      end
      if kinds != 1 then
        Collections.push(out, here + ": a step needs exactly one of action, if, for_each or try").
      else
        for k in s do
          if not Collections.contains(allowed, k) then
            Collections.push(out, here + ": unknown field '" + to_text(k) + "'").
          end
        end
      end
    end
  end
end

# Problems in a definition, as readable text. Empty means it is valid.
function problems(definition as Map[Any, Any]) as List[Any]
  let out as List[Any] be [].
  let ids as Map[Any, Any] be {}.
  for k in definition do
    if not Collections.contains(["name", "description", "vars", "steps", "on_failure", "permissions"], k) then
      Collections.push(out, "unknown field '" + to_text(k) + "'").
    end
  end
  if not Collections.has(definition, "name") or type_of(definition["name"]) != "Text" then
    Collections.push(out, "'name' is missing").
  end
  if Collections.has(definition, "vars") and type_of(definition["vars"]) != "Map" then
    Collections.push(out, "'vars' must be an object").
  end
  if Collections.has(definition, "steps") then
    step_problems(definition["steps"], "steps", ids, out).
  else
    Collections.push(out, "'steps' is missing").
  end
  if Collections.has(definition, "on_failure") then
    step_problems(definition["on_failure"], "on_failure", ids, out).
  end
  return out.
end

# Read and check a definition file.
function load(path as Text) as Map[Any, Any]
  let text be Files.read(path).
  if not JSON.valid(text) then
    Auto.fail("workflow", path + " is not valid JSON").
  end
  let definition be Conversion.expect_map(JSON.parse(text)).
  let found be problems(definition).
  if len(found) > 0 then
    Auto.fail("workflow", path + ":\n  " + Strings.join(found, "\n  ")).
  end
  return definition.
end

# ---- running ----------------------------------------------------------------
function note(state as Map[Any, Any], step as Text, status as Text, started as Int, error as Text) as Void
  let entry as Map[Any, Any] be { "step": step, "status": status, "ms": Time.now() - started }.
  if error != "" then
    set entry["error"] to error.
  end
  Collections.push(Conversion.expect_list(state["log"]), entry).
  let fields as Map[Any, Any] be { "workflow": state["name"], "step": step, "status": status, "ms": entry["ms"] }.
  if error != "" then
    set fields["error"] to error.
  end
  Auto.call("history", { "event": "workflow.step", "fields": fields }).
end

function run_action(s as Map[Any, Any], label as Text, state as Map[Any, Any]) as Void
  let started be Time.now().
  let work be Conversion.expect_func(actions[s["action"]]).
  attempt
    let result as Any be nil.
    let once be function() as Any
      let params be Conversion.expect_map(fill(Auto.opt_map(s, "with"), state)).
        return work(params, state).
        end.
    if Collections.has(s, "retry") then
      set result to Retry.run(once, Conversion.expect_map(s["retry"])).
    else
      set result to once().
    end
    let steps be Conversion.expect_map(state["steps"]).
    if Collections.has(s, "id") then
      set steps[s["id"]] to result.
    end
    note(state, label, "ok", started, "").
  rescue e as Error
    note(state, label, "failed", started, e.kind + ": " + e.message).
    let stop be Auto.opt_text(s, "on_error", "fail") == "fail" or Collections.contains(["permission", "declined", "failsafe"], e.kind).
    if stop then
      raise e.
    end
    set state["error"] to { "step": label, "kind": e.kind, "message": e.message }.
    if Collections.has(s, "id") then
      let steps be Conversion.expect_map(state["steps"]).
      set steps[s["id"]] to { "ok": false, "error": e.message, "kind": e.kind }.
    end
  end
end

function run_steps(steps as List[Any], where as Text, state as Map[Any, Any]) as Void
  let n be 0.
  for item in steps do
    set n to n + 1.
    let s be Conversion.expect_map(item).
    let label be Auto.opt_text(s, "id", where + to_text(n)).
    if Collections.has(s, "when") and not test(s["when"], state) then
      note(state, label, "skipped", Time.now(), "").
    else if Collections.has(s, "action") then
      run_action(s, label, state).
    else if Collections.has(s, "if") then
      if test(s["if"], state) then
        note(state, label, "then", Time.now(), "").
        run_steps(Conversion.expect_list(s["then"]), label + ".then.", state).
      else
        note(state, label, "else", Time.now(), "").
        run_steps(Auto.opt_list(s, "else"), label + ".else.", state).
      end
    else if Collections.has(s, "for_each") then
      let vars be Conversion.expect_map(state["vars"]).
      let name be Auto.opt_text(s, "as", "item").
      let items be fill(s["for_each"], state).
      if type_of(items) != "List" then
        Auto.fail("workflow", label + ": for_each needs a list, got " + type_of(items)).
      end
      for v in Conversion.expect_list(items) do
        set vars[name] to v.
        run_steps(Conversion.expect_list(s["do"]), label + ".do.", state).
      end
    else
      run_try(s, label, state).
    end
  end
end

function run_try(s as Map[Any, Any], label as Text, state as Map[Any, Any]) as Void
  let kind be "".
  let message be "".
  attempt
    run_steps(Conversion.expect_list(s["try"]), label + ".try.", state).
  rescue e as Error
    let fatal be Collections.contains(["permission", "declined", "failsafe"], e.kind).
    set state["error"] to { "step": label, "kind": e.kind, "message": e.message }.
    if fatal or not Collections.has(s, "rescue") then
      set kind to e.kind.
      set message to e.message.
    else
      attempt
        run_steps(Conversion.expect_list(s["rescue"]), label + ".rescue.", state).
      rescue again as Error
        set kind to again.kind.
        set message to again.message.
      end
    end
  end
  run_steps(Auto.opt_list(s, "finally"), label + ".finally.", state).
  if kind != "" then
    Auto.fail(kind, message).
  end
end

# Run a definition. `vars` overrides the definition's own vars. Returns ok,
# steps (results by id), vars, log, error (nil when ok).
function run(definition as Map[Any, Any], vars as Map[Any, Any]) as Map[Any, Any]
  let found be problems(definition).
  if len(found) > 0 then
    Auto.fail("workflow", Strings.join(found, "\n")).
  end
  let state as Map[Any, Any] be { "name": definition["name"], "vars": {}, "steps": {}, "log": [], "error": nil, "browser": nil }.
  let known as Map[Any, Any] be {}.
  set state["vars"] to known.
  let defaults be Auto.opt_map(definition, "vars").
  for k in vars do
    if not Collections.has(defaults, k) then
      Auto.fail("workflow", "the workflow has no variable '" + to_text(k) + "'").
    end
    set known[k] to vars[k].
  end
  for k in defaults do
    if not Collections.has(vars, k) then
      set known[k] to fill(defaults[k], { "vars": vars }).
    end
  end
  let started be Time.now().
  let ok be true.
  attempt
    run_steps(Conversion.expect_list(definition["steps"]), "steps.", state).
  rescue e as Error
    set ok to false.
    set state["error"] to { "step": "", "kind": e.kind, "message": e.message }.
    attempt
      run_steps(Auto.opt_list(definition, "on_failure"), "on_failure.", state).
    rescue again as Error
      Log.error("on_failure also failed: " + again.message).
    end
    set state["error"] to { "step": last_failed(state), "kind": e.kind, "message": e.message }.
  end
  close_browser(state).
  let error as Any be nil.
  if not ok then
    set error to state["error"].
  end
  Auto.call("history", { "event": "workflow.end", "fields": { "workflow": definition["name"], "ok": ok, "ms": Time.now() - started } }).
  return { "ok": ok, "steps": state["steps"], "vars": state["vars"], "log": state["log"], "error": error }.
end

function last_failed(state as Map[Any, Any]) as Text
  let name be "".
  for item in Conversion.expect_list(state["log"]) do
    let entry be Conversion.expect_map(item).
    if entry["status"] == "failed" and name == "" then
      set name to Conversion.expect_text(entry["step"]).
    end
  end
  return name.
end

function close_browser(state as Map[Any, Any]) as Void
  if type_of(state["browser"]) == "Map" then
    Browser.close(Conversion.expect_map(state["browser"])).
    set state["browser"] to nil.
  end
end

# ---- built-in actions -------------------------------------------------------
function need(p as Map[Any, Any], key as Text) as Any
  if not Collections.has(p, key) then
    Auto.fail("workflow", "missing '" + key + "' in 'with'").
  end
  return p[key].
end

# Lists and maps become JSON text.
function need_text(p as Map[Any, Any], key as Text) as Text
  let v be need(p, key).
  if type_of(v) == "List" or type_of(v) == "Map" then
    return JSON.stringify(v).
  end
  return to_text(v).
end

function without(p as Map[Any, Any], names as List[Any]) as Map[Any, Any]
  let out as Map[Any, Any] be {}.
  for k in p do
    if not Collections.contains(names, k) then
      set out[k] to p[k].
    end
  end
  return out.
end

function tab(state as Map[Any, Any]) as Map[Any, Any]
  if type_of(state["browser"]) != "Map" then
    Auto.fail("workflow", "no browser is open; add a browser.open step first").
  end
  return Conversion.expect_map(state["browser"]).
end

function ok_result() as Map[Any, Any]
  return { "ok": true }.
end

action("log", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Log.write(Auto.opt_text(p, "level", "info"), need_text(p, "message"), Auto.opt_map(p, "fields")).
    return ok_result().
    end).
action("set", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let vars be Conversion.expect_map(state["vars"]).
    for k in p do
      set vars[k] to p[k].
    end
        return p.
        end).
action("append", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let vars be Conversion.expect_map(state["vars"]).
    let name be need_text(p, "list").
      if not Collections.has(vars, name) then
        set vars[name] to [].
      end
          let xs as List[Any] be Conversion.expect_list(vars[name]).
            Collections.push(xs, need(p, "value")).
              return xs.
              end).
action("wait", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  if not Auto.dry_run() then
    Time.sleep(Auto.opt_int(p, "ms", 1000)).
  end
      return ok_result().
      end).
action("fail", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Auto.fail("workflow", need_text(p, "message")).
    return nil.
    end).
action("assert", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  if not test(need(p, "that"), state) then
    Auto.fail("assert", Auto.opt_text(p, "message", "assertion failed: " + JSON.stringify(p["that"]))).
  end
      return ok_result().
      end).
action("files.find", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Folders.find(need_text(p, "folder"), Auto.opt_text(p, "pattern", "*")).
  end).
action("files.read", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Files.read(need_text(p, "path")).
  end).
action("files.write", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let path be need_text(p, "path").
    Folders.ensure(Folders.parent(path)).
      if Auto.opt_bool(p, "append", false) then
        Files.append(path, need_text(p, "text")).
      else
        Files.write(path, need_text(p, "text")).
      end
          return path.
          end).
action("files.move", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Batch.apply([Batch.step("move", need_text(p, "from"), need_text(p, "to"))], { "conflict": Auto.opt_text(p, "conflict", "error") }).
  end).
action("files.copy", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Batch.apply([Batch.step("copy", need_text(p, "from"), need_text(p, "to"))], { "conflict": Auto.opt_text(p, "conflict", "error") }).
  end).
action("files.delete", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Batch.apply(Batch.delete_all(Conversion.expect_list(need(p, "paths"))), {}).
  end).
action("files.organize", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Batch.apply(Batch.organize(need_text(p, "folder"), Conversion.expect_map(need(p, "rules"))), { "conflict": Auto.opt_text(p, "conflict", "number") }).
  end).
action("json.read", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return JSON.parse(Files.read(need_text(p, "path"))).
  end).
action("json.write", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let path be need_text(p, "path").
    Folders.ensure(Folders.parent(path)).
      Files.write(path, JSON.stringify_pretty(need(p, "value")) + "\n").
        return path.
        end).
action("csv.read", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return CSV.read(need_text(p, "path")).
  end).
action("csv.write", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let path be need_text(p, "path").
    Folders.ensure(Folders.parent(path)).
      CSV.write(path, Conversion.expect_list(need(p, "rows")), Conversion.expect_list(need(p, "columns"))).
        return path.
        end).
action("csv.summarize", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return CSV.summarize(Conversion.expect_list(need(p, "rows")), need_text(p, "by"), need_text(p, "value")).
  end).
action("csv.filter", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let column be need_text(p, "column").
    let out as List[Any] be [].
      for row in Conversion.expect_list(need(p, "rows")) do
        if test([need(p, "op"), Conversion.expect_map(row)[column], need(p, "value")], {}) then
          Collections.push(out, row).
        end
      end
            return out.
            end).
action("http.request", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let options be without(p, ["method", "url"]).
    if not Collections.has(options, "check") then
      set options["check"] to true.
    end
        return Rest.request(Auto.opt_text(p, "method", "GET"), need_text(p, "url"), options).
        end).
action("process.run", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let options be without(p, ["program", "args"]).
    if not Collections.has(options, "check") then
      set options["check"] to true.
    end
        return Proc.run(need_text(p, "program"), Auto.opt_list(p, "args"), options).
        end).
action("app.launch", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Proc.launch(need_text(p, "program"), Auto.opt_list(p, "args")).
  end).
action("app.open", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Proc.open(need_text(p, "target")).
    return ok_result().
    end).
action("window.wait", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Window.wait_for(need_text(p, "title"), Auto.opt_int(p, "timeout_ms", 10000)).
  end).
action("window.focus", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let id be Window.wait_for(need_text(p, "title"), Auto.opt_int(p, "timeout_ms", 10000)).
    Window.focus(id).
      return id.
      end).
action("input.type", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Input.type_text(need_text(p, "text")).
    return ok_result().
    end).
action("input.press", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Input.press(need_text(p, "keys")).
    return ok_result().
    end).
action("input.click", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Input.click(Conversion.expect_int(need(p, "x")), Conversion.expect_int(need(p, "y"))).
    return ok_result().
    end).
action("clipboard.read", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Clipboard.read().
  end).
action("clipboard.write", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Clipboard.write(need_text(p, "text")).
    return ok_result().
    end).
action("screen.capture", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Screen.capture(need_text(p, "path")).
    return need_text(p, "path").
    end).
action("vision.find", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  let score be as_number(Auto.opt(p, "min_score", 0.9)).
    if Collections.has(p, "image") then
      return Vision.find_in(need_text(p, "image"), need_text(p, "template"), score).
    end
        return Vision.find_on_screen(need_text(p, "template"), score).
        end).
action("ai.ask", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Assistant.ask(without(p, ["instructions", "data"]), need_text(p, "instructions"), need_text(p, "data")).
  end).
action("ai.classify", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Assistant.classify(without(p, ["text", "labels"]), need_text(p, "text"), Conversion.expect_list(need(p, "labels"))).
  end).
action("browser.open", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  close_browser(state).
    set state["browser"] to Browser.open(without(p, ["url"])).
      if Collections.has(p, "url") then
        Browser.go(tab(state), need_text(p, "url")).
      end
          return ok_result().
          end).
action("browser.go", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Browser.go(tab(state), need_text(p, "url")).
    return ok_result().
    end).
action("browser.click", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Browser.click(tab(state), need_text(p, "selector")).
    return ok_result().
    end).
action("browser.fill", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Browser.fill_form(tab(state), Auto.opt_text(p, "form", "form"), Conversion.expect_map(need(p, "fields"))).
    if Auto.opt_bool(p, "submit", false) then
      Browser.submit(tab(state), Auto.opt_text(p, "form", "form")).
    end
        return ok_result().
        end).
action("browser.wait", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Browser.wait_for(tab(state), need_text(p, "selector"), Auto.opt_int(p, "timeout_ms", 10000)).
    return ok_result().
    end).
action("browser.text", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Browser.text(tab(state), need_text(p, "selector")).
  end).
action("browser.texts", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  return Browser.texts(tab(state), need_text(p, "selector")).
  end).
action("browser.screenshot", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  Browser.screenshot(tab(state), need_text(p, "path")).
    return need_text(p, "path").
    end).
action("browser.close", function(p as Map[Any, Any], state as Map[Any, Any]) as Any
  close_browser(state).
    return ok_result().
    end).
