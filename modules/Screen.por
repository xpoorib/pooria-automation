# Screen: PNG screenshots and pixels. Permission: screen (plus files.write
# for the image).
use Auto.

# Bounds of the whole desktop: x, y, width, height. x and y can be negative
# when a second monitor sits left of or above the main one.
function size() as Map[Any, Any]
  return Auto.call("screen.size", {}).
end

# Save the whole desktop as a PNG.
function capture(path as Text) as Void
  Auto.call("screen.capture", { "path": path }).
end

# Save part of the desktop as a PNG.
function capture_area(path as Text, x as Int, y as Int, width as Int, height as Int) as Void
  if width <= 0 or height <= 0 then
    Auto.fail("fault", "Screen.capture_area: width and height must be positive").
  end
  Auto.call("screen.capture", { "path": path, "x": x, "y": y, "width": width, "height": height }).
end

# Capture one window; `id` comes from Window.list().
function capture_window(path as Text, id as Int) as Void
  Auto.call("screen.capture", { "path": path, "window": id }).
end

# red, green, blue at a point.
function pixel(x as Int, y as Int) as Map[Any, Any]
  return Auto.call("screen.pixel", { "x": x, "y": y }).
end
