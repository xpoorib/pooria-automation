# Auto: the base every automation module builds on.
#
# Permissions come from the operator (command line, policy file or prompt).
# Nothing in this module can widen them.
use Collections.
use Conversion.
use JSON.

native pa_call(op as Text, params as Text) as Text.

# Run a native operation. Raises an Error whose kind is one of permission,
# declined, failsafe, process, desktop, browser, schedule, fault.
function call(op as Text, params as Map[Any, Any]) as Map[Any, Any]
  return Conversion.expect_map(JSON.parse(pa_call(op, JSON.stringify(params)))).
end

# Raise an Error with a chosen kind (plain `raise` always uses "error").
function fail(kind as Text, message as Text) as Void
  call("fail", { "kind": kind, "message": message }).
end

# os, desktop backend, dry_run, state_dir, run_id, executable, args, ...
function info() as Map[Any, Any]
  return call("info", {}).
end

# "windows", "linux" or "macos".
function os() as Text
  return Conversion.expect_text(info()["os"]).
end

# Arguments given after the script name.
function args() as List[Any]
  return Conversion.expect_list(info()["args"]).
end

# Is this a dry run?
function dry_run() as Bool
  return Conversion.expect_bool(info()["dry_run"]).
end

# Turn dry-run on for the rest of the run. It cannot be turned off again.
function enable_dry_run() as Void
  call("dry_run.enable", {}).
end

# Is a grant such as "files.write=out" already in place? Never prompts.
function granted(spec as Text) as Bool
  return Conversion.expect_bool(call("granted", { "spec": spec })["granted"]).
end

# Ask for a permission up front. Returns false in dry-run, meaning "simulate".
function require(permission as Text, target as Text) as Bool
  return not Conversion.expect_bool(call("require", { "cap": permission, "target": target })["simulate"]).
end

# Every permission with name, about, scoped and granted.
function permissions() as List[Any]
  return Conversion.expect_list(call("permissions", {})["permissions"]).
end

# ---- option maps ------------------------------------------------------------
function opt(options as Map[Any, Any], key as Text, fallback as Any) as Any
  if Collections.has(options, key) and type_of(options[key]) != "Nil" then
    return options[key].
  end
  return fallback.
end

# An option as Text; `fallback` when it is missing or nil.
function opt_text(options as Map[Any, Any], key as Text, fallback as Text) as Text
  let v be opt(options, key, fallback).
  if type_of(v) == "Text" then
    return Conversion.expect_text(v).
  end
  return to_text(v).
end

# An option as Int; anything else raises.
function opt_int(options as Map[Any, Any], key as Text, fallback as Int) as Int
  let v be opt(options, key, fallback).
  if type_of(v) != "Int" then
    fail("fault", "option '" + key + "' must be an Int, got " + type_of(v)).
  end
  return Conversion.expect_int(v).
end

# An option as Bool; anything else raises.
function opt_bool(options as Map[Any, Any], key as Text, fallback as Bool) as Bool
  let v be opt(options, key, fallback).
  if type_of(v) != "Bool" then
    fail("fault", "option '" + key + "' must be a Bool, got " + type_of(v)).
  end
  return Conversion.expect_bool(v).
end

# A List option, [] when missing.
function opt_list(options as Map[Any, Any], key as Text) as List[Any]
  return Conversion.expect_list(opt(options, key, [])).
end

# A Map option, {} when missing.
function opt_map(options as Map[Any, Any], key as Text) as Map[Any, Any]
  return Conversion.expect_map(opt(options, key, {})).
end

# Reject misspelled options instead of ignoring them.
function known(options as Map[Any, Any], names as List[Any], what as Text) as Void
  for k in options do
    if not Collections.contains(names, k) then
      fail("fault", what + ": unknown option '" + to_text(k) + "'").
    end
  end
end

# Compare by content. The language compares lists and maps by identity.
function same(a as Any, b as Any) as Bool
  if type_of(a) != type_of(b) then
    return false.
  else if type_of(a) == "List" then
    let x be Conversion.expect_list(a).
    let y be Conversion.expect_list(b).
    if len(x) != len(y) then
      return false.
    end
    for i from 0 to len(x) - 1 do
      if not same(x[i], y[i]) then
        return false.
      end
    end
    return true.
  else if type_of(a) == "Map" then
    let x be Conversion.expect_map(a).
    let y be Conversion.expect_map(b).
    if len(x) != len(y) then
      return false.
    end
    for k in x do
      if not Collections.has(y, k) or not same(x[k], y[k]) then
        return false.
      end
    end
    return true.
  end
  return Collections.eq(a, b).
end
