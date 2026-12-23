# Drives tests/desktop_target.py. Usage: desktop.por <state.json> <folder>
use Auto.
use Clipboard.
use Conversion.
use Files.
use Input.
use JSON.
use Screen.
use Time.
use Window.

let args be Auto.args().
let state_file be Conversion.expect_text(args[0]).
let folder be Conversion.expect_text(args[1]).

function reported() as Map[Any, Any]
  for i from 1 to 40 do
    attempt
      return Conversion.expect_map(JSON.parse(Files.read(state_file))).
    rescue e as Error
      Time.sleep(50).
    end
  end
  return {}.
end

let id be Window.wait_for("PA Target*", 20000).
Window.focus(id).
Time.sleep(400).
Input.type_text("Hello, Größe 5 € <tag> done").
Time.sleep(400).
Input.press("mod+a").
Input.press("mod+c").
Time.sleep(400).
print(JSON.stringify({ "copied": Clipboard.read() })).
Clipboard.write("naïve ✓ text").
print(JSON.stringify({ "clipboard": Clipboard.read() })).
let pad be Conversion.expect_list(reported()["pad"]).
let x be Conversion.expect_int(pad[0]).
let y be Conversion.expect_int(pad[1]).
Input.click(x + 50, y + 40).
Time.sleep(700).
Input.right_click(x + 60, y + 45).
Time.sleep(700).
Input.double_click(x + 70, y + 50).
Input.scroll(0, 2).
Input.glide(x + 200, y + 100, 200).
let at be Input.position().
print(JSON.stringify({ "pointer": [Conversion.expect_int(at["x"]) - x, Conversion.expect_int(at["y"]) - y] })).
print(JSON.stringify({ "pixel": Screen.pixel(x + 20, y + 20) })).
Screen.capture(Files.join(folder, "all.png")).
Screen.capture_area(Files.join(folder, "area.png"), x + 5, y + 5, 40, 30).
Screen.capture_window(Files.join(folder, "window.png"), id).
print(JSON.stringify({ "screen": Screen.size() })).
Window.place(id, 200, 150, 500, 340).
Time.sleep(500).
print(JSON.stringify({ "placed": reported()["size"] })).
for w in Window.find("PA Target") do
  print(JSON.stringify({ "window": w })).
end
Window.close(id).
Time.sleep(700).
print(JSON.stringify({ "left": len(Window.find("PA Target")) })).
