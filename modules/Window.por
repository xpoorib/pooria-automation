# Window: find and arrange top-level windows. Permission: window.
use Auto.
use Collections.
use Conversion.
use Folders.
use Strings.
use Time.

# Windows: id, title, app, pid, x, y, width, height, active, minimized.
function list() as List[Any]
  return Conversion.expect_list(Auto.call("window.list", {})["windows"]).
end

# Windows whose title matches a wildcard ("*Notepad*") or contains the text.
function find(title as Text) as List[Any]
  let wild be Strings.contains(title, "*") or Strings.contains(title, "?").
  return Collections.filter(list(), function(w as Map[Any, Any]) as Bool
    let t be Conversion.expect_text(w["title"]).
      if wild then
        return Folders.match_segment(Strings.lower(title), Strings.lower(t)).
      end
          return Strings.contains(Strings.lower(t), Strings.lower(title)).
          end).
end

# Wait until a matching window exists and return its id. Raises after
# timeout_ms. In dry-run it returns 0 at once.
function wait_for(title as Text, timeout_ms as Int) as Int
  let deadline be Time.now() + timeout_ms.
  while true do
    let hits be find(title).
    if len(hits) > 0 then
      return Conversion.expect_int(Conversion.expect_map(hits[0])["id"]).
    end
    if Auto.dry_run() then
      return 0.
    end
    if Time.now() >= deadline then
      break.
    end
    Time.sleep(150).
  end
  Auto.fail("desktop", "no window matching '" + title + "' appeared within " + to_text(timeout_ms) + " ms").
  return 0.
end

function act(id as Int, op as Text) as Void
  Auto.call("window.do", { "id": id, "op": op }).
end

# Bring a window to the front and give it the keyboard.
function focus(id as Int) as Void
  act(id, "focus").
end

# Minimize a window.
function minimize(id as Int) as Void
  act(id, "minimize").
end

# Maximize a window.
function maximize(id as Int) as Void
  act(id, "maximize").
end

# Undo minimize or maximize.
function restore(id as Int) as Void
  act(id, "restore").
end

# Ask a window to close. Needs a confirmation (window.close).
function close(id as Int) as Void
  act(id, "close").
end

# Move and resize a window.
function place(id as Int, x as Int, y as Int, width as Int, height as Int) as Void
  Auto.call("window.do", { "id": id, "op": "move", "x": x, "y": y }).
  Auto.call("window.do", { "id": id, "op": "resize", "width": width, "height": height }).
end
