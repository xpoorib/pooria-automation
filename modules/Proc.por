# Proc: start, watch and stop programs. Permission: process.launch=<program>.
use Auto.
use Collections.
use Conversion.

# Run a program and wait for it. Arguments are passed as they are; no shell
# is involved. Options: cwd, env (Map), stdin, timeout_ms (60000, 0 = none),
# check (true raises when the exit code is not 0).
# Returns ok, exit_code, stdout, stderr, timed_out, truncated, ms.
function run(command as Text, args as List[Any], options as Map[Any, Any]) as Map[Any, Any]
  Auto.known(options, ["cwd", "env", "stdin", "timeout_ms", "check"], "Proc.run").
  let result be Auto.call("proc.run", { "cmd": command, "args": args, "cwd": Auto.opt_text(options, "cwd", ""), "env": Auto.opt_map(options, "env"), "stdin": Auto.opt_text(options, "stdin", ""), "timeout_ms": Auto.opt_int(options, "timeout_ms", 60000) }).
  set result["ok"] to result["exit_code"] == 0 and result["timed_out"] == false.
  if Auto.opt_bool(options, "check", false) and result["exit_code"] != 0 then
    Auto.fail("process", command + " exited with code " + to_text(result["exit_code"]) + ": " + to_text(result["stderr"])).
  end
  return result.
end

# Standard output of a program that must succeed.
function output(command as Text, args as List[Any]) as Text
  return Conversion.expect_text(run(command, args, { "check": true })["stdout"]).
end

# Run a shell command line (sh or cmd.exe). Needs process.shell. Prefer run():
# a shell line built from outside data is a command-injection risk.
function shell(line as Text, timeout_ms as Int) as Map[Any, Any]
  return Auto.call("proc.shell", { "line": line, "timeout_ms": timeout_ms }).
end

# Start a program and return its process id without waiting. It is stopped
# when the script ends.
function start(command as Text, args as List[Any]) as Int
  return Conversion.expect_int(Auto.call("proc.spawn", { "cmd": command, "args": args, "detached": false })["pid"]).
end

# Start an application that keeps running after the script ends.
function launch(command as Text, args as List[Any]) as Int
  return Conversion.expect_int(Auto.call("proc.spawn", { "cmd": command, "args": args, "detached": true })["pid"]).
end

# Open a document, folder or web address with its default application.
function open(target as Text) as Void
  Auto.call("proc.open", { "target": target }).
end

# Wait for a process: exited (Bool) and exit_code (-1 while running).
function wait(pid as Int, timeout_ms as Int) as Map[Any, Any]
  return Auto.call("proc.wait", { "pid": pid, "timeout_ms": timeout_ms }).
end

# Stop a process. Anything this script did not start also needs
# process.control and a confirmation.
function stop(pid as Int) as Void
  Auto.call("proc.kill", { "pid": pid, "force": false }).
end

# Stop a process at once, without letting it clean up.
function kill(pid as Int) as Void
  Auto.call("proc.kill", { "pid": pid, "force": true }).
end

# Running processes: pid, parent, name.
function list() as List[Any]
  return Conversion.expect_list(Auto.call("proc.list", {})["processes"]).
end

# Running processes with exactly this name (".exe" is optional).
function find(name as Text) as List[Any]
  return Collections.filter(list(), function(p as Map[Any, Any]) as Bool
    return p["name"] == name or p["name"] == name + ".exe".
    end).
end

# Full path of a program on PATH, or "".
function which(command as Text) as Text
  return Conversion.expect_text(Auto.call("proc.which", { "cmd": command })["path"]).
end
