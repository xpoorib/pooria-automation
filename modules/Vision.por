# Vision: find things on screen with POORIA Vision (optional).
#
# POORIA Vision is a separate program; this module runs it as a child process
# and needs process.launch. Set POORIA_VISION_BIN when `pooria-vision` is not
# on PATH. Everything runs on this machine.
use Auto.
use Collections.
use Conversion.
use Files.
use JSON.
use Proc.
use Screen.
use Strings.

let script as Text be "use Image.\nuse Feature.\nuse Scan.\nuse Files.\nuse JSON.\nuse Conversion.\nlet job be Conversion.expect_map(JSON.parse(Files.read(Files.env(\"PA_VISION_JOB\")))).\nlet img be Image.load(Conversion.expect_text(job[\"image\"])).\nif job[\"task\"] == \"find\" then\n  let tpl be Image.load(Conversion.expect_text(job[\"template\"])).\n  print(JSON.stringify(Feature.template_match(img, tpl, \"ccoeff_normed\"))).\nelse\n  print(JSON.stringify(Scan.ocr_text(img, Conversion.expect_num(job[\"score\"])))).\nend\n".

function program() as Text
  let set_by_operator be Conversion.expect_text(Auto.info()["vision_binary"]).
  if set_by_operator != "" then
    return set_by_operator.
  end
  return "pooria-vision".
end

# Is POORIA Vision installed?
function available() as Bool
  return Proc.which(program()) != "".
end

function ask(job as Map[Any, Any]) as Map[Any, Any]
  let dir be Files.temp_dir().
  let code be Files.join(dir, "vision_task.por").
  let input be Files.join(dir, "job.json").
  Files.write(code, script).
  Files.write(input, JSON.stringify(job)).
  let r be Proc.run(program(), ["run", code], { "env": { "PA_VISION_JOB": input }, "timeout_ms": 120000 }).
  if Collections.has(r, "simulated") then
    return { "simulated": true, "score": 0.0, "text": "", "lines": [] }.
  end
  let lines be Strings.split(Strings.trim(Conversion.expect_text(r["stdout"])), "\n").
  let last be Conversion.expect_text(lines[len(lines) - 1]).
  if r["exit_code"] != 0 or not JSON.valid(last) then
    Auto.fail("vision", "POORIA Vision failed: " + Strings.trim(to_text(r["stderr"]) + " " + to_text(r["stdout"]))).
  end
  return Conversion.expect_map(JSON.parse(last)).
end

# Best match of a template image inside another image. Returns found, x, y
# (center, ready for Input.click), left, top, width, height, score.
function find_in(image as Text, template as Text, min_score as Num) as Map[Any, Any]
  let r be ask({ "task": "find", "image": image, "template": template }).
  if Collections.has(r, "simulated") then
    return { "found": false, "x": 0, "y": 0, "left": 0, "top": 0, "width": 0, "height": 0, "score": 0.0 }.
  end
  let left be Conversion.expect_int(r["x"]).
  let top be Conversion.expect_int(r["y"]).
  let width be Conversion.expect_int(r["width"]).
  let height be Conversion.expect_int(r["height"]).
  let score be to_num(to_text(r["score"])).
  return { "found": score >= min_score, "x": left + width / 2, "y": top + height / 2, "left": left, "top": top, "width": width, "height": height, "score": score }.
end

# Look for a template on the screen (permission: screen). x and y are screen
# coordinates.
function find_on_screen(template as Text, min_score as Num) as Map[Any, Any]
  let shot be Files.join(Files.temp_dir(), "screen.png").
  let area be Screen.size().
  Screen.capture(shot).
  let hit be find_in(shot, template, min_score).
  for pair in [["x", "x"], ["left", "x"], ["y", "y"], ["top", "y"]] do
    let p be Conversion.expect_list(pair).
    set hit[p[0]] to Conversion.expect_int(hit[p[0]]) + Conversion.expect_int(area[p[1]]).
  end
  return hit.
end

# Text in an image: text, lines (text, score, x, y, width, height). Needs
# the optional OCR package of POORIA Vision.
function read_text(image as Text, min_score as Num) as Map[Any, Any]
  return ask({ "task": "read", "image": image, "score": min_score }).
end
