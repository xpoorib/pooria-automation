# Log: leveled messages on stderr, kept in the execution history as well.
#
# Field values whose name looks like a secret are replaced by "***".
use Auto.
use Collections.
use Conversion.
use Files.
use JSON.
use Strings.
use Time.

let settings as Map[Any, Any] be { "level": 1, "file": "" }.
let names as List[Any] be ["debug", "info", "warn", "error"].

# Lowest level to show: "debug", "info" (default), "warn" or "error".
function level(name as Text) as Void
  let at be Collections.index_of(names, name).
  if at < 0 then
    Auto.fail("fault", "Log.level: use debug, info, warn or error").
  end
  set settings["level"] to at.
end

# Also append every message to a file (needs files.write).
function to_file(path as Text) as Void
  set settings["file"] to path.
end

function two(n as Any) as Text
  let t be to_text(n).
  if Strings.length(t) < 2 then
    return "0" + t.
  end
  return t.
end

# Local time as 2026-01-31 08:05:09.
function stamp() as Text
  let d be Time.date().
  return to_text(d["year"]) + "-" + two(d["month"]) + "-" + two(d["day"]) + " " + two(d["hour"]) + ":" + two(d["minute"]) + ":" + two(d["second"]).
end

function redact(fields as Map[Any, Any]) as Map[Any, Any]
  let out as Map[Any, Any] be {}.
  for k in fields do
    let key be Strings.lower(to_text(k)).
    set out[k] to fields[k].
    for word in ["password", "passwd", "secret", "token", "authorization", "api_key", "apikey", "cookie"] do
      if Strings.contains(key, Conversion.expect_text(word)) then
        set out[k] to "***".
      end
    end
  end
  return out.
end

# Log with extra fields: write("info", "saved", { "rows": 3 }).
function write(name as Text, message as Text, fields as Map[Any, Any]) as Void
  let at be Collections.index_of(names, name).
  if at < Conversion.expect_int(settings["level"]) then
    return.
  end
  let clean be redact(fields).
  let line be stamp() + " " + Strings.upper(name) + " " + message.
  for k in Collections.sort(Collections.keys(clean)) do
    set line to line + " " + to_text(k) + "=" + JSON.stringify(clean[k]).
  end
  Auto.call("console", { "line": line }).
  Auto.call("history", { "event": "log", "fields": { "level": name, "message": message, "fields": clean } }).
  let file be Conversion.expect_text(settings["file"]).
  if file != "" then
    Files.append(file, line + "\n").
  end
end

# Log a debug message.
function debug(message as Text) as Void
  write("debug", message, {}).
end

# Log an informational message.
function info(message as Text) as Void
  write("info", message, {}).
end

# Log a warning.
function warn(message as Text) as Void
  write("warn", message, {}).
end

# Log an error. The script carries on.
function error(message as Text) as Void
  write("error", message, {}).
end
