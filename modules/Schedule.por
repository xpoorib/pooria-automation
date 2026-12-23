# Schedule: run work on a timetable, inside this process or through the
# operating system (Task Scheduler on Windows, crontab elsewhere).
use Auto.
use Collections.
use Conversion.
use Files.
use JSON.
use Strings.
use Time.

function number_in(t as Text, low as Int, high as Int, expr as Text) as Int
  let n be -1.
  attempt
    set n to to_int(t).
  rescue e as Error
    set n to -1.
  end
  if n < low or n > high then
    Auto.fail("schedule", "bad schedule '" + expr + "': '" + t + "' is not between " + to_text(low) + " and " + to_text(high)).
  end
  return n.
end

# Values allowed by one cron field, or [] for "*".
function field(spec as Text, low as Int, high as Int, expr as Text) as List[Any]
  let out as List[Any] be [].
  if spec == "*" then
    return out.
  end
  for item in Strings.split(spec, ",") do
    let halves be Strings.split(Conversion.expect_text(item), "/").
    let step be 1.
    if len(halves) == 2 then
      set step to number_in(Conversion.expect_text(halves[1]), 1, high, expr).
    else if len(halves) > 2 then
      Auto.fail("schedule", "bad schedule '" + expr + "'").
    end
    let base be Conversion.expect_text(halves[0]).
    let first be low.
    let last be high.
    if base != "*" then
      let ends be Strings.split(base, "-").
      set first to number_in(Conversion.expect_text(ends[0]), low, high, expr).
      if len(ends) == 2 then
        set last to number_in(Conversion.expect_text(ends[1]), first, high, expr).
      else if len(ends) > 2 then
        Auto.fail("schedule", "bad schedule '" + expr + "'").
      else if len(halves) == 1 then
        set last to first.
      end
    end
    let v be first.
    while v <= last do
      if not Collections.contains(out, v) then
        Collections.push(out, v).
      end
      set v to v + step.
    end
  end
  return out.
end

# Read "minute hour day month weekday". Supports *, lists, ranges and steps;
# weekday 0 and 7 are Sunday. Also @hourly, @daily, @weekly, @monthly.
function parse(expr as Text) as Map[Any, Any]
  let text be Strings.trim(expr).
  let short as Map[Any, Any] be { "@hourly": "0 * * * *", "@daily": "0 0 * * *", "@weekly": "0 0 * * 0", "@monthly": "0 0 1 * *" }.
  if Collections.has(short, text) then
    set text to Conversion.expect_text(short[text]).
  end
  let parts be Collections.filter(Strings.split(text, " "), function(p as Text) as Bool
    return p != "".
    end).
  if len(parts) != 5 then
    Auto.fail("schedule", "bad schedule '" + expr + "': expected 5 fields: minute hour day month weekday").
  end
  let weekdays as List[Any] be [].
  for d in field(Conversion.expect_text(parts[4]), 0, 7, expr) do
    let day be Conversion.expect_int(d) % 7.
    if not Collections.contains(weekdays, day) then
      Collections.push(weekdays, day).
    end
  end
  return { "text": Strings.join(parts, " "), "minute": field(Conversion.expect_text(parts[0]), 0, 59, expr), "hour": field(Conversion.expect_text(parts[1]), 0, 23, expr), "day": field(Conversion.expect_text(parts[2]), 1, 31, expr), "month": field(Conversion.expect_text(parts[3]), 1, 12, expr), "weekday": weekdays }.
end

function allows(values as Any, now as Any) as Bool
  let list be Conversion.expect_list(values).
  return len(list) == 0 or Collections.contains(list, now).
end

# Is a schedule due at a date (as returned by Time.date())? As in cron, when
# both day and weekday are restricted either one is enough.
function due(expr as Text, date as Map[Any, Any]) as Bool
  let s be parse(expr).
  let day_ok be allows(s["day"], date["day"]).
  let weekday_ok be allows(s["weekday"], date["weekday"]).
  let either be len(Conversion.expect_list(s["day"])) > 0 and len(Conversion.expect_list(s["weekday"])) > 0.
  let date_ok be day_ok and weekday_ok or either and (day_ok or weekday_ok).
  return date_ok and allows(s["minute"], date["minute"]) and allows(s["hour"], date["hour"]) and allows(s["month"], date["month"]).
end

# Run `work` every `ms` milliseconds.
function every(ms as Int, work as Func) as Map[Any, Any]
  if ms < 1 then
    Auto.fail("schedule", "Schedule.every: the interval must be positive").
  end
  return { "every": ms, "cron": "", "work": work, "next": Time.now() + ms, "last": "" }.
end

# Run `work` whenever a cron schedule is due, checked once per minute.
function at(expr as Text, work as Func) as Map[Any, Any]
  parse(expr).
  return { "every": 0, "cron": expr, "work": work, "next": 0, "last": "" }.
end

# Run tasks in this process until max_runs tasks have run or for_ms has
# passed (0 = no limit for either). A failing task is recorded and the others
# carry on. Tasks run one after another; missed intervals are not repeated.
# Returns runs and failures.
function run(tasks as List[Any], max_runs as Int, for_ms as Int) as Map[Any, Any]
  let started be Time.now().
  let runs be 0.
  let failures as List[Any] be [].
  while (max_runs == 0 or runs < max_runs) and (for_ms == 0 or Time.now() - started < for_ms) do
    for item in tasks do
      let t be Conversion.expect_map(item).
      let go be false.
      if t["cron"] == "" then
        if Time.now() >= Conversion.expect_int(t["next"]) then
          set t["next"] to Time.now() + Conversion.expect_int(t["every"]).
          set go to true.
        end
      else
        let now be Time.date().
        let minute be to_text(now["year"]) + "-" + to_text(now["month"]) + "-" + to_text(now["day"]) + "-" + to_text(now["hour"]) + "-" + to_text(now["minute"]).
        set go to t["last"] != minute and due(Conversion.expect_text(t["cron"]), now).
        if go then
          set t["last"] to minute.
        end
      end
      if go and (max_runs == 0 or runs < max_runs) then
        set runs to runs + 1.
        let work be Conversion.expect_func(t["work"]).
        attempt
          work().
        rescue e as Error
          if e.kind == "failsafe" then
            raise e.
          end
          Collections.push(failures, { "kind": e.kind, "message": e.message }).
          Auto.call("history", { "event": "schedule.failed", "fields": { "kind": e.kind, "message": e.message } }).
        end
      end
    end
    Time.sleep(25).
  end
  return { "runs": runs, "failures": failures }.
end

# ---- operating system scheduler ---------------------------------------------
function two(n as Any) as Text
  let t be to_text(n).
  if Strings.length(t) == 1 then
    return "0" + t.
  end
  return t.
end

# The schtasks arguments for a schedule. Task Scheduler cannot express every cron
# line; those it cannot raise an Error instead of running at the wrong time.
function windows_trigger(expr as Text) as List[Any]
  let s be parse(expr).
  let f be Strings.split(Conversion.expect_text(s["text"]), " ").
  let m be Conversion.expect_list(s["minute"]).
  let h be Conversion.expect_list(s["hour"]).
  let d be Conversion.expect_list(s["day"]).
  let w be Conversion.expect_list(s["weekday"]).
  let any_date be len(d) == 0 and len(w) == 0.
  if len(Conversion.expect_list(s["month"])) == 0 then
    if any_date and len(h) == 0 then
      if f[0] == "*" then
        return ["/SC", "MINUTE", "/MO", "1"].
      end
      let every_n be Strings.split(Conversion.expect_text(f[0]), "/").
      if len(every_n) == 2 and every_n[0] == "*" and 60 % to_int(Conversion.expect_text(every_n[1])) == 0 then
        return ["/SC", "MINUTE", "/MO", every_n[1], "/ST", "00:00"].
      end
      if len(m) == 1 then
        return ["/SC", "HOURLY", "/ST", "00:" + two(m[0])].
      end
    else if len(m) == 1 and len(h) == 1 then
      let start be two(h[0]) + ":" + two(m[0]).
      if any_date then
        return ["/SC", "DAILY", "/ST", start].
      end
      if len(d) == 0 then
        let names as List[Any] be ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"].
        let days as List[Any] be [].
        for day in w do
          Collections.push(days, names[Conversion.expect_int(day)]).
        end
        return ["/SC", "WEEKLY", "/D", Strings.join(days, ","), "/ST", start].
      end
      if len(w) == 0 and len(d) == 1 then
        return ["/SC", "MONTHLY", "/D", to_text(d[0]), "/ST", start].
      end
    end
  end
  Auto.fail("schedule", "Windows Task Scheduler cannot express '" + expr + "'; split it into simpler schedules or use Schedule.run").
  return [].
end

function shell_quote(t as Text) as Text
  return "'" + Strings.replace(t, "'", "'\\''") + "'".
end

function tool(args as List[Any], input as Text) as Map[Any, Any]
  return Auto.call("schedule.tool", { "args": args, "stdin": input }).
end

# The user's crontab without the line that belongs to `name`.
function crontab_without(name as Text) as Text
  let r be tool(["-l"], "").
  if r["exit_code"] != 0 and not Strings.contains(Strings.lower(to_text(r["stderr"])), "no crontab") then
    Auto.fail("schedule", "cannot read the crontab: " + to_text(r["stderr"])).
  end
  if r["exit_code"] != 0 then
    return "".
  end
  let keep as List[Any] be [].
  for line in Strings.split(Conversion.expect_text(r["stdout"]), "\n") do
    if not Strings.ends_with(Conversion.expect_text(line), "# pooria-automation:" + name) then
      Collections.push(keep, line).
    end
  end
  return Strings.join(keep, "\n").
end

# Register a command with the operating system. `argv` is what follows
# "pooria-automation", for example ["run", "report.por"]. `allow` and
# `confirmed` list the grants the task gets; they cannot exceed the grants of
# this run. The task runs in the current folder and never prompts.
function install(name as Text, expr as Text, argv as List[Any], allow as List[Any], confirmed as List[Any]) as Void
  let windows be Auto.os() == "windows".
  let trigger as List[Any] be [].
  let parsed be parse(expr).
  if windows then
    set trigger to windows_trigger(expr).
  end
  let info be Auto.info().
  let saved be Auto.call("schedule.save", { "name": name, "job": { "name": name, "cron": expr, "cwd": Files.cwd(), "argv": argv, "allow": allow, "confirmed": confirmed } }).
  if saved["simulate"] == true then
    return.
  end
  let r as Map[Any, Any] be {}.
  attempt
    if windows then
      let command be "\"" + Strings.replace(to_text(info["executable"]), "/", "\\") + "\" --state-dir \"" + to_text(info["state_dir"]) + "\" schedule exec " + name.
      let args be Collections.concat(["/Create", "/F", "/TN", "POORIA\\" + name, "/TR", command], trigger).
      set r to tool(args, "").
    else
      let command be shell_quote(to_text(info["executable"])) + " --state-dir " + shell_quote(to_text(info["state_dir"])) + " schedule exec " + name.
      let table be crontab_without(name).
      if table != "" and not Strings.ends_with(table, "\n") then
        set table to table + "\n".
      end
      set r to tool(["-"], table + to_text(parsed["text"]) + " " + Strings.replace(command, "%", "\\%") + " # pooria-automation:" + name + "\n").
    end
    if r["exit_code"] != 0 then
      Auto.fail("schedule", "the scheduler refused the task: " + to_text(r["stderr"]) + to_text(r["stdout"])).
    end
  rescue e as Error
    Auto.call("schedule.drop", { "name": name }).
    raise e.
  end
end

# Remove a task registered with install().
function remove(name as Text) as Void
  let known be false.
  for item in installed() do
    if Conversion.expect_map(item)["name"] == name then
      set known to true.
    end
  end
  if not known then
    Auto.fail("schedule", "no scheduled task named '" + name + "'").
  end
  if Auto.call("schedule.drop", { "name": name })["simulate"] == true then
    return.
  end
  let r as Map[Any, Any] be {}.
  if Auto.os() == "windows" then
    set r to tool(["/Delete", "/F", "/TN", "POORIA\\" + name], "").
  else
    set r to tool(["-"], crontab_without(name)).
  end
  if r["exit_code"] != 0 then
    Auto.fail("schedule", "the scheduler reported: " + to_text(r["stderr"])).
  end
end

# Tasks registered through install().
function installed() as List[Any]
  let out as List[Any] be [].
  let folder be Files.join(Conversion.expect_text(Auto.info()["state_dir"]), "schedules").
  if not Files.is_dir(folder) then
    return out.
  end
  for file in Files.list(folder) do
    if Strings.ends_with(Conversion.expect_text(file), ".json") then
      Collections.push(out, JSON.parse(Files.read(Files.join(folder, Conversion.expect_text(file))))).
    end
  end
  return out.
end
