# AutomationCli: the workflow, schedule, history, permissions and doctor
# commands of the pooria-automation program.
use Auto.
use Collections.
use Conversion.
use Files.
use History.
use IO.
use JSON.
use Proc.
use Schedule.
use Strings.
use Vision.
use Visual.
use Workflow.

function usage(text as Text) as Void
  Auto.call("console", { "line": "pooria-automation: " + text + " (see --help)" }).
  IO.exit(2).
end

function word(args as List[Any], at as Int) as Text
  if at < len(args) then
    return Conversion.expect_text(args[at]).
  end
  return "".
end

# Pull "--name value" out of an argument list; "" when absent.
function take(args as List[Any], name as Text) as Text
  let at be Collections.index_of(args, name).
  if at < 0 then
    return "".
  end
  if at + 1 >= len(args) then
    usage(name + " needs a value").
  end
  Collections.remove_at(args, at).
  return Conversion.expect_text(Collections.remove_at(args, at)).
end

function take_flag(args as List[Any], name as Text) as Bool
  let at be Collections.index_of(args, name).
  if at >= 0 then
    Collections.remove_at(args, at).
    return true.
  end
  return false.
end

function no_more(args as List[Any], limit as Int) as Void
  if len(args) > limit then
    usage("unexpected argument '" + word(args, limit) + "'").
  end
end

function table(rows as List[Any]) as Void
  let widths as List[Any] be [].
  for row in rows do
    let cells be Conversion.expect_list(row).
    for i from 0 to len(cells) - 1 do
      if i >= len(widths) then
        Collections.push(widths, 0).
      end
      let size be Strings.length(to_text(cells[i])).
      if size > Conversion.expect_int(widths[i]) then
        set widths[i] to size.
      end
    end
  end
  for row in rows do
    let cells be Conversion.expect_list(row).
    let line be "".
    for i from 0 to len(cells) - 1 do
      let c be to_text(cells[i]).
      set line to line + c + Strings.repeat(" ", Conversion.expect_int(widths[i]) - Strings.length(c) + 2).
    end
    print(Strings.trim(line)).
  end
end

# ---- workflow ---------------------------------------------------------------
function outline(steps as List[Any], indent as Text) as Void
  for item in steps do
    let s be Conversion.expect_map(item).
    print(indent + "- " + Strings.replace(Strings.replace(Strings.replace(Strings.replace(Visual.label_of(s), "&quot;", "\""), "&lt;", "<"), "&gt;", ">"), "&amp;", "&")).
    for part in ["then", "else", "do", "try", "rescue", "finally"] do
      if Collections.has(s, part) then
        if part != "do" and part != "then" then
          print(indent + "  " + to_text(part) + ":").
        end
        outline(Conversion.expect_list(s[part]), indent + "    ").
      end
    end
  end
end

function workflow(args as List[Any]) as Void
  let verb be word(args, 1).
  if verb == "actions" then
    for name in Workflow.action_names() do
      print(name).
    end
    return.
  end
  if not Collections.contains(["run", "validate", "plan", "visual"], verb) or len(args) < 3 then
    usage("workflow: use run, validate, plan or visual with a file, or actions").
  end
  let definition be Workflow.load(word(args, 2)).
  if verb == "validate" then
    print(word(args, 2) + ": OK").
  else if verb == "plan" then
    print(to_text(definition["name"])).
    outline(Conversion.expect_list(definition["steps"]), "  ").
    for p in Auto.opt_list(definition, "permissions") do
      print("needs --allow " + to_text(p)).
    end
  else if verb == "visual" then
    let out be take(args, "--out").
    no_more(args, 3).
    if out == "" then
      print(Strings.trim(Visual.mermaid(definition))).
    else if Strings.ends_with(out, ".mmd") then
      Files.write(out, Visual.mermaid(definition)).
    else
      Files.write(out, Visual.page(definition, Workflow.action_names())).
    end
  else
    let vars as Map[Any, Any] be {}.
    while Collections.contains(args, "--var") do
      let given be take(args, "--var").
      let cut be Strings.find(given, "=").
      if cut < 1 then
        usage("--var expects name=value").
      end
      set vars[Strings.slice(given, 0, cut)] to Strings.slice(given, cut + 1, Strings.length(given)).
    end
    let as_json be take_flag(args, "--json").
    no_more(args, 3).
    let result be Workflow.run(definition, vars).
    if as_json then
      print(JSON.stringify_pretty(result)).
    else
      for item in Conversion.expect_list(result["log"]) do
        let e be Conversion.expect_map(item).
        let line be "  " + to_text(e["status"]) + "  " + to_text(e["step"]) + "  (" + to_text(e["ms"]) + " ms)".
        if Collections.has(e, "error") then
          set line to line + "  " + to_text(e["error"]).
        end
        print(line).
      end
    end
    if result["ok"] == false then
      let error be Conversion.expect_map(result["error"]).
      Auto.call("console", { "line": "workflow failed at " + to_text(error["step"]) + ": " + to_text(error["message"]) }).
      IO.exit(1).
    end
  end
end

# ---- schedule ---------------------------------------------------------------
function schedule(args as List[Any]) as Void
  let verb be word(args, 1).
  if verb == "list" then
    let rows as List[Any] be [["NAME", "SCHEDULE", "COMMAND"]].
    for item in Schedule.installed() do
      let j be Conversion.expect_map(item).
      Collections.push(rows, [j["name"], j["cron"], Strings.join(Conversion.expect_list(j["argv"]), " ")]).
    end
    table(rows).
  else if verb == "remove" and len(args) == 3 then
    Schedule.remove(word(args, 2)).
    print("removed " + word(args, 2)).
  else if verb == "install" then
    let cron be take(args, "--cron").
    if cron == "" or len(args) < 4 then
      usage("schedule install <name> --cron \"m h dom mon dow\" <file> [args...]").
    end
    let name be word(args, 2).
    let file be word(args, 3).
    if not Files.is_file(file) then
      usage("no such file: " + file).
    end
    let argv as List[Any] be ["run", file].
    if Strings.ends_with(file, ".json") then
      Workflow.load(file).
      set argv to ["workflow", "run", file].
    end
    for i from 4 to len(args) - 1 do
      Collections.push(argv, args[i]).
    end
    let state be Auto.call("permissions", {}).
    let allow as List[Any] be [].
    for item in Conversion.expect_list(state["permissions"]) do
      let p be Conversion.expect_map(item).
      for scope in Conversion.expect_list(p["granted"]) do
        if p["name"] != "schedule" then
          if scope == "*" then
            Collections.push(allow, p["name"]).
          else
            Collections.push(allow, to_text(p["name"]) + "=" + to_text(scope)).
          end
        end
      end
    end
    Schedule.install(name, cron, argv, allow, Conversion.expect_list(state["confirmed"])).
    print("scheduled " + name + " (" + cron + ")").
    if len(allow) == 0 then
      print("note: the task has no permissions; add --allow options if it needs any").
    end
  else
    usage("schedule: use install, list or remove <name>").
  end
end

# ---- history and status -----------------------------------------------------
function history(args as List[Any]) as Void
  let as_json be take_flag(args, "--json").
  let id be take(args, "--run").
  let limit_text be take(args, "--limit").
  let limit be 20.
  if limit_text != "" then
    set limit to to_int(limit_text).
  end
  no_more(args, 1).
  if id != "" then
    for e in History.of_run(id) do
      print(JSON.stringify(e)).
    end
    return.
  end
  let runs be History.runs(limit).
  if as_json then
    print(JSON.stringify_pretty(runs)).
    return.
  end
  let rows as List[Any] be [["RUN", "STARTED", "EXIT", "MS", "ACTIONS", "DENIED", "WHAT"]].
  for item in runs do
    let r be Conversion.expect_map(item).
    let code be "-".
    if type_of(r["exit"]) != "Nil" then
      set code to to_text(r["exit"]).
    end
    let what be to_text(r["command"]) + " " + to_text(r["subject"]).
    if r["dry_run"] == true then
      set what to what + " (dry run)".
    end
    Collections.push(rows, [r["run"], r["ts"], code, r["ms"], r["actions"], r["denied"], what]).
  end
  table(rows).
end

function permissions() as Void
  let rows as List[Any] be [["PERMISSION", "LETS A SCRIPT", "GRANTED"]].
  for item in Auto.permissions() do
    let p be Conversion.expect_map(item).
    let granted be Strings.join(Conversion.expect_list(p["granted"]), ", ").
    if granted == "" then
      set granted to "-".
    end
    Collections.push(rows, [p["name"], p["about"], granted]).
  end
  table(rows).
end

function found(name as Text) as Text
  let p be Proc.which(name).
  if p == "" then
    return "not found".
  end
  return p.
end

function doctor() as Void
  let i be Auto.info().
  let desktop be to_text(i["desktop"]).
  if to_text(i["desktop_note"]) != "" then
    set desktop to desktop + " (" + to_text(i["desktop_note"]) + ")".
  end
  let rows as List[Any] be [["version", i["version"]], ["language", i["language"]], ["system", i["os"]], ["desktop backend", desktop], ["state folder", i["state_dir"]], ["curl (HTTP)", found("curl")]].
  for d in ["chromedriver", "msedgedriver", "geckodriver"] do
    Collections.push(rows, [d, found(to_text(d))]).
  end
  if to_text(i["webdriver"]) != "" then
    Collections.push(rows, ["POORIA_WEBDRIVER", found(to_text(i["webdriver"]))]).
  end
  if i["os"] != "windows" then
    Collections.push(rows, ["crontab", found("crontab")]).
  end
  Collections.push(rows, ["POORIA Vision", found(Vision.program())]).
  table(rows).
end

function main() as Void
  let args be Auto.args().
  let command be word(args, 0).
  attempt
    if command == "workflow" then
      workflow(args).
    else if command == "schedule" then
      schedule(args).
    else if command == "history" then
      history(args).
    else if command == "permissions" then
      permissions().
    else
      doctor().
    end
  rescue e as Error
    Auto.call("console", { "line": "pooria-automation: " + e.message }).
    IO.exit(1).
  end
end
