use Auto.
use Collections.
use Conversion.
use Files.
use Log.
use Rest.
use Retry.
use Schedule.
use Strings.
use Visual.
use Workflow.
use "check.por".

# ---- retry ----
let state as Map[Any, Any] be { "n": 0 }.
let flaky be function() as Any
  set state["n"] to Conversion.expect_int(state["n"]) + 1.
    if Conversion.expect_int(state["n"]) < 3 then
      Auto.fail("http", "try again").
    end
        return state["n"].
        end.
check.equal("retry succeeds", Retry.run(flaky, { "delay_ms": 1 }), 3).
set state["n"] to 0.
check.raises("retry gives up", "http", "try again", function() as Any
  return Retry.run(flaky, { "attempts": 2, "delay_ms": 1 }).
  end).
set state["n"] to 0.
check.raises("other kinds are not retried", "http", "try again", function() as Any
  return Retry.run(flaky, { "delay_ms": 1, "on": ["browser"] }).
  end).
check.equal("one try only", state["n"], 1).
set state["n"] to 0.
check.raises("permission is never retried", "permission", "no", function() as Any
  return Retry.run(function() as Any
    set state["n"] to Conversion.expect_int(state["n"]) + 1.
      Auto.fail("permission", "no").
        return nil.
        end, { "delay_ms": 1 }).
        end).
check.equal("permission tried once", state["n"], 1).
check.equal("until", Retry.until(function() as Bool
  return true.
  end, 10, 1), true).

# ---- schedule ----
function date(minute as Int, hour as Int, day as Int, month as Int, weekday as Int) as Map[Any, Any]
  return { "minute": minute, "hour": hour, "day": day, "month": month, "weekday": weekday }.
end

check.equal("every minute", Schedule.due("* * * * *", date(7, 3, 9, 2, 4)), true).
check.equal("step", Schedule.due("*/15 * * * *", date(45, 3, 9, 2, 4)), true).
check.equal("step miss", Schedule.due("*/15 * * * *", date(46, 3, 9, 2, 4)), false).
check.equal("range and list", Schedule.due("0 9-17 * * 1-5,0", date(0, 17, 9, 2, 0)), true).
check.equal("range miss", Schedule.due("0 9-17 * * 1-5", date(0, 18, 9, 2, 1)), false).
check.equal("sunday as 7", Schedule.due("0 0 * * 7", date(0, 0, 9, 2, 0)), true).
check.equal("day or weekday", Schedule.due("0 0 13 * 5", date(0, 0, 13, 2, 1)), true).
check.equal("neither day nor weekday", Schedule.due("0 0 13 * 5", date(0, 0, 12, 2, 1)), false).
check.equal("daily", Schedule.due("@daily", date(0, 0, 12, 2, 1)), true).
for bad in ["", "* * * *", "60 * * * *", "* 24 * * *", "* * 0 * *", "*/0 * * * *", "a * * * *", "5-1 * * * *", "1/2/3 * * * *"] do
  check.raises("bad schedule " + to_text(bad), "schedule", "bad schedule", function() as Any
    return Schedule.parse(to_text(bad)).
    end).
end
check.equal("windows daily", Schedule.windows_trigger("30 7 * * *"), ["/SC", "DAILY", "/ST", "07:30"]).
check.equal("windows weekly", Schedule.windows_trigger("0 9 * * 1-3"), ["/SC", "WEEKLY", "/D", "MON,TUE,WED", "/ST", "09:00"]).
check.equal("windows monthly", Schedule.windows_trigger("0 9 15 * *"), ["/SC", "MONTHLY", "/D", "15", "/ST", "09:00"]).
check.equal("windows hourly", Schedule.windows_trigger("5 * * * *"), ["/SC", "HOURLY", "/ST", "00:05"]).
check.equal("windows minutes", Schedule.windows_trigger("*/10 * * * *"), ["/SC", "MINUTE", "/MO", "10", "/ST", "00:00"]).
for hard in ["*/7 * * * *", "0 9 1 1 *", "0,30 9 * * *", "0 0 13 * 5"] do
  check.raises("windows cannot express " + to_text(hard), "schedule", "cannot express", function() as Any
    return Schedule.windows_trigger(to_text(hard)).
    end).
end
let ticks as Map[Any, Any] be { "n": 0 }.
let ran be Schedule.run([Schedule.every(5, function() as Any
  set ticks["n"] to Conversion.expect_int(ticks["n"]) + 1.
    if ticks["n"] == 2 then
      raise "second run fails".
    end
        return nil.
        end)], 3, 5000).
check.equal("in-process runs", ran["runs"], 3).
check.equal("a failure does not stop the loop", len(Conversion.expect_list(ran["failures"])), 1).
# ---- workflow ----
Workflow.action("double", function(p as Map[Any, Any], s as Map[Any, Any]) as Any
  return Conversion.expect_int(p["n"]) * 2.
  end).
set state["calls"] to 0.
Workflow.action("flaky", function(p as Map[Any, Any], s as Map[Any, Any]) as Any
  set state["calls"] to Conversion.expect_int(state["calls"]) + 1.
    if Conversion.expect_int(state["calls"]) < 3 then
      raise "not yet".
    end
        return "done".
        end).
let flow as Map[Any, Any] be { "name": "unit", "vars": { "n": 4, "tag": "x" }, "steps": [{ "id": "d", "action": "double", "with": { "n": "${vars.n}" } }, { "id": "r", "action": "flaky", "retry": { "attempts": 3, "delay_ms": 1 } }, { "action": "set", "with": { "msg": "${vars.tag}=${steps.d}" } }, { "id": "no", "action": "fail", "when": ["gt", "${steps.d}", 100], "with": { "message": "unreachable" } }] }.
let result be Workflow.run(flow, {}).
check.equal("workflow ok", result["ok"], true).
let steps be Conversion.expect_map(result["steps"]).
check.equal("a lone reference keeps its type", steps["d"], 8).
check.equal("step retry", steps["r"], "done").
check.equal("interpolation", Conversion.expect_map(result["vars"])["msg"], "x=8").
check.equal("skipped step", Conversion.expect_map(Conversion.expect_list(result["log"])[3])["status"], "skipped").
# Data that looks like a reference stays data.
let sly be Workflow.run(flow, { "tag": "${env.HOME}" }).
check.equal("no injection", Conversion.expect_map(sly["vars"])["msg"], "${env.HOME}=8").
check.raises("unknown variable", "workflow", "no variable 'nope'", function() as Any
  return Workflow.run(flow, { "nope": 1 }).
  end).
# finally runs, the first error wins, on_failure sees it
let failing be Workflow.run({ "name": "f", "steps": [{ "id": "t", "try": [{ "action": "fail", "with": { "message": "boom" } }], "finally": [{ "action": "set", "with": { "cleaned": true } }] }, { "action": "set", "with": { "after": true } }], "on_failure": [{ "action": "set", "with": { "why": "${error.message}" } }] }, {}).
check.equal("workflow fails", failing["ok"], false).
let vars be Conversion.expect_map(failing["vars"]).
check.equal("finally ran", vars["cleaned"], true).
check.equal("later steps did not", Collections.has(vars, "after"), false).
check.equal("on_failure", vars["why"], "boom").
for c in [["eq", 1, "1"], ["ne", 1, 2], ["lt", "2", 10], ["contains", [1, 2], 2], ["contains", "abc", "b"], ["starts_with", "abc", "a"], ["matches", "a.csv", "*.csv"], ["not", ["empty", "x"]], ["empty", ""], ["all", true, ["ge", 2, 2]], ["any", false, "yes"], "text"] do
  check.equal("condition " + to_text(type_of(c)), Workflow.test(c, {}), true).
end
check.equal("all is false", Workflow.test(["all", true, false], {}), false).
check.equal("any is false", Workflow.test(["any", false, ""], {}), false).
let bad be Workflow.problems({ "name": "b", "stepz": [], "steps": [{ "id": "a", "action": "nope" }, { "id": "a", "action": "log", "whit": {} }, { "if": ["equals", 1, 2] }, { "for_each": [] }, {}] }).
let listing be Strings.join(bad, "\n").
for part in ["unknown field 'stepz'", "unknown action 'nope'", "used twice", "unknown field 'whit'", "unknown or incomplete condition", "'if' needs 'then'", "'for_each' needs 'do'", "exactly one of"] do
  check.equal("reports " + to_text(part), Strings.contains(listing, Conversion.expect_text(part)), true).
end
let picture be Visual.mermaid({ "name": "v", "steps": [{ "if": true, "then": [{ "action": "log" }] }, { "action": "wait" }] }).
check.equal("diagram branches", Strings.contains(picture, "n1 -->|yes| n2") and Strings.contains(picture, "n1 -->|no| n3") and Strings.contains(picture, "n2 --> n3"), true).
let page be Visual.page({ "name": "</script><script>alert(1)", "steps": [] }, []).
check.equal("page escapes data", Strings.contains(page, "</script><script>alert"), false).
# ---- small helpers ----
check.equal("redaction", Log.redact({ "api_Token": "abc", "user": "u" }), { "api_Token": "***", "user": "u" }).
check.equal("url encoding", Rest.url_encode("a b&ü/~"), "a%20b%26%C3%BC%2F~").
check.equal("query", Rest.with_query("http://h/p?x=1", { "b": 2, "a": "q" }), "http://h/p?x=1&a=q&b=2").
check.raises("scripts cannot fake history", "fault", "reserved", function() as Any
  return Auto.call("history", { "event": "run.end", "fields": {} }).
  end).
check.raises("no grants by default", "permission", "files.write", function() as Any
  Files.write("should-not-exist.txt", "x").
    return nil.
    end).
# ---- which step failed ----
let blame be Workflow.run({ "name": "blame", "vars": { "seen": "" }, "steps": [{ "try": [{ "id": "first", "action": "fail", "with": { "message": "one" } }], "rescue": [{ "action": "set", "with": { "seen": "${error.step}" } }] }, { "try": [{ "id": "second", "action": "fail", "with": { "message": "two" } }], "finally": [{ "id": "tidy", "action": "wait", "with": { "ms": 0 } }] }], "on_failure": [{ "action": "set", "with": { "seen": "${vars.seen} ${error.step}" } }] }, {}).
check.equal("rescue and on_failure know the failed step", Conversion.expect_map(blame["vars"])["seen"], "first second").
check.equal("a rescued failure is not blamed later", Conversion.expect_map(blame["error"])["step"], "second").
