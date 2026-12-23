# Retry: run work again when it fails for a reason that may pass.
use Auto.
use Collections.
use Conversion.
use Time.

# Errors that trying again cannot fix.
function permanent(kind as Text) as Bool
  return Collections.contains(["permission", "declined", "failsafe", "dry-run"], kind).
end

# Call `work()` until it succeeds. Options:
#   attempts  total tries (3)          delay_ms   first pause (500)
#   backoff   pause multiplier (2)     max_delay_ms  longest pause (30000)
#   on        error kinds to retry; empty means every kind that may pass
# The last error is raised unchanged.
function run(work as Func, options as Map[Any, Any]) as Any
  Auto.known(options, ["attempts", "delay_ms", "backoff", "max_delay_ms", "on"], "Retry.run").
  let attempts be Auto.opt_int(options, "attempts", 3).
  let pause be Auto.opt_int(options, "delay_ms", 500).
  let backoff be Auto.opt_int(options, "backoff", 2).
  let longest be Auto.opt_int(options, "max_delay_ms", 30000).
  let kinds be Auto.opt_list(options, "on").
  let tries be 0.
  while true do
    set tries to tries + 1.
    attempt
      return work().
    rescue e as Error
      let worth_it be not permanent(e.kind) and (len(kinds) == 0 or Collections.contains(kinds, e.kind)).
      if tries >= attempts or not worth_it then
        raise e.
      end
      Auto.call("history", { "event": "retry", "fields": { "attempt": tries, "kind": e.kind, "message": e.message } }).
    end
    if not Auto.dry_run() then
      if pause > longest then
        set pause to longest.
      end
      Time.sleep(pause).
    end
    set pause to pause * backoff.
  end
  return nil.
end

# Poll `check()` until it returns true. Returns false when time runs out.
function until(check as Func, timeout_ms as Int, every_ms as Int) as Bool
  let deadline be Time.now() + timeout_ms.
  while true do
    if Conversion.expect_bool(check()) then
      return true.
    end
    if Time.now() >= deadline or Auto.dry_run() then
      return false.
    end
    Time.sleep(every_ms).
  end
  return false.
end
