# Input: keyboard and mouse. Permission: input.
#
# Fail-safe: push the pointer into the top-left corner of the screen and the
# next input call raises an Error of kind "failsafe".
use Auto.
use Collections.
use Conversion.
use Strings.

# Pointer position: x, y.
function position() as Map[Any, Any]
  return Auto.call("mouse.position", {}).
end

# Move the pointer.
function move(x as Int, y as Int) as Void
  Auto.call("mouse.move", { "x": x, "y": y, "ms": 0 }).
end

# Move smoothly over a number of milliseconds.
function glide(x as Int, y as Int, ms as Int) as Void
  Auto.call("mouse.move", { "x": x, "y": y, "ms": ms }).
end

# Click "left", "middle" or "right" where the pointer is.
function press_button(button as Text, count as Int) as Void
  Auto.call("mouse.button", { "button": button, "action": "click", "count": count }).
end

# Move to a point and click.
function click(x as Int, y as Int) as Void
  move(x, y).
  press_button("left", 1).
end

# Move to a point and double-click.
function double_click(x as Int, y as Int) as Void
  move(x, y).
  press_button("left", 2).
end

# Move to a point and right-click.
function right_click(x as Int, y as Int) as Void
  move(x, y).
  press_button("right", 1).
end

# Drag with the left button; `ms` is how long it takes.
function drag(x1 as Int, y1 as Int, x2 as Int, y2 as Int, ms as Int) as Void
  move(x1, y1).
  Auto.call("mouse.button", { "button": "left", "action": "down" }).
  attempt
    glide(x2, y2, ms).
  rescue e as Error
    release_left().
    raise e.
  end
  release_left().
end

function release_left() as Void
  Auto.call("mouse.button", { "button": "left", "action": "up" }).
end

# Positive dy scrolls down, positive dx scrolls right.
function scroll(dx as Int, dy as Int) as Void
  Auto.call("mouse.scroll", { "dx": dx, "dy": dy }).
end

# Type text into the focused window. The history records only its length.
function type_text(text as Text) as Void
  Auto.call("keyboard.text", { "text": text }).
end

# Press one key, or several together: press("enter"), press("ctrl+shift+s").
# "mod" means ctrl, or cmd on macOS. Use "plus" for the + key.
function press(keys as Text) as Void
  let parts as List[Any] be [].
  for k in Strings.split(Strings.lower(keys), "+") do
    let key be Strings.trim(Conversion.expect_text(k)).
    if key == "mod" then
      if Auto.os() == "macos" then
        set key to "cmd".
      else
        set key to "ctrl".
      end
    end
    if key == "plus" then
      set key to "+".
    end
    Collections.push(parts, key).
  end
  Auto.call("keyboard.keys", { "keys": parts }).
end
