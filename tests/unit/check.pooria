# Small assertion helpers shared by the unit tests.
use Auto.
use JSON.

function equal(what as Text, actual as Any, wanted as Any) as Void
  if not Auto.same(actual, wanted) then
    raise what + ": expected " + JSON.stringify(wanted) + ", got " + JSON.stringify(actual).
  end
end

# `work` must raise an Error of the given kind whose message has `part`.
function raises(what as Text, kind as Text, part as Text, work as Func) as Void
  let seen be "nothing".
  attempt
    work().
  rescue e as Error
    set seen to e.kind + ": " + e.message.
  end
  if not (len(seen) > 0 and starts(seen, kind + ": ") and has(seen, part)) then
    raise what + ": expected " + kind + " '" + part + "', got " + seen.
  end
end

native str_starts_with(t as Text, prefix as Text) as Bool.

native str_find(haystack as Text, needle as Text) as Int.

function starts(t as Text, p as Text) as Bool
  return str_starts_with(t, p).
end

function has(t as Text, p as Text) as Bool
  return str_find(t, p) >= 0.
end
