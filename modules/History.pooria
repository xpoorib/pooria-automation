# History: read what earlier runs did. Scripts cannot change it.
use Auto.
use Collections.
use Conversion.
use Files.
use JSON.
use Strings.

# Where the history file is.
function path() as Text
  return Files.join(Conversion.expect_text(Auto.info()["state_dir"]), "history.jsonl").
end

# All events, oldest first. Damaged lines are skipped.
function events() as List[Any]
  let out as List[Any] be [].
  if not Files.is_file(path()) then
    return out.
  end
  for item in Strings.split(Files.read(path()), "\n") do
    let line be Conversion.expect_text(item).
    if line != "" and JSON.valid(line) then
      Collections.push(out, JSON.parse(line)).
    end
  end
  return out.
end

# Events of one run, oldest first.
function of_run(id as Text) as List[Any]
  return Collections.filter(events(), function(e as Map[Any, Any]) as Bool
    return e["run"] == id.
    end).
end

# The latest runs, newest first: run, ts, command, subject, dry_run, exit
# (nil while running or after a crash), ms, actions, denied.
function runs(limit as Int) as List[Any]
  let order as List[Any] be [].
  let by_id as Map[Any, Any] be {}.
  for item in events() do
    let e be Conversion.expect_map(item).
    let id be e["run"].
    if e["event"] == "run.start" then
      set by_id[id] to { "run": id, "ts": e["ts"], "command": e["command"], "subject": e["subject"], "dry_run": e["dry_run"], "exit": nil, "ms": 0, "actions": 0, "denied": 0 }.
      Collections.push(order, id).
    else if Collections.has(by_id, id) then
      let r be Conversion.expect_map(by_id[id]).
      if e["event"] == "run.end" then
        set r["exit"] to e["exit"].
        set r["ms"] to e["ms"].
      else if e["event"] == "action" and (e["decision"] == "denied" or e["decision"] == "declined") then
        set r["denied"] to Conversion.expect_int(r["denied"]) + 1.
      else if e["event"] == "action" and e["decision"] != "confirmed" then
        set r["actions"] to Conversion.expect_int(r["actions"]) + 1.
      end
    end
  end
  let out as List[Any] be [].
  let i be len(order) - 1.
  while i >= 0 and len(out) < limit do
    Collections.push(out, by_id[order[i]]).
    set i to i - 1.
  end
  return out.
end
