# Browser: drive Chrome, Edge, Firefox or Safari through the W3C WebDriver
# protocol. Permission: browser=<host> for every site acted on.
#
# The driver program (chromedriver, msedgedriver, geckodriver, safaridriver)
# must be installed; it only ever listens on 127.0.0.1. There is no support
# for hiding automation, solving CAPTCHAs or reading saved passwords.
use Auto.
use Binary.
use Collections.
use Conversion.
use Encoding.
use Folders.
use JSON.
use Strings.
use Time.

native pa_webdriver(method as Text, url as Text, body as Text, timeout_ms as Int) as Map[Any, Any].

# The property name the WebDriver standard uses for element references.
fix element_key be "element-6066-11e4-a52e-4f735466cecf".
let special as Map[Any, Any] be { "enter": 57351, "tab": 57348, "escape": 57356, "backspace": 57347, "delete": 57367, "up": 57363, "down": 57365, "left": 57362, "right": 57364, "home": 57361, "end": 57360, "pageup": 57358, "pagedown": 57359, "space": 32 }.

function send(b as Map[Any, Any], method as Text, path as Text, params as Any) as Any
  if Conversion.expect_bool(b["closed"]) then
    Auto.fail("browser", "this browser session is closed").
  end
  let body be "".
  if method == "POST" then
    set body to JSON.stringify(params).
  end
  let r be pa_webdriver(method, Conversion.expect_text(b["base"]) + path, body, Conversion.expect_int(b["timeout_ms"])).
  let text be Conversion.expect_text(r["body"]).
  if not JSON.valid(text) then
    Auto.fail("browser", "the WebDriver returned an unreadable answer (status " + to_text(r["status"]) + ")").
  end
  let envelope be Conversion.expect_map(JSON.parse(text)).
  let value as Any be nil.
  if Collections.has(envelope, "value") then
    set value to envelope["value"].
  end
  if Conversion.expect_int(r["status"]) >= 400 then
    let info be Conversion.expect_map(value).
    let message be Conversion.expect_text(Strings.split(to_text(info["message"]), "\n")[0]).
    Auto.fail("browser", to_text(info["error"]) + ": " + message).
  end
  return value.
end

function candidates(browser as Text) as List[Any]
  if browser == "chrome" then
    return [["chromedriver", "chrome"]].
  else if browser == "edge" then
    return [["msedgedriver", "edge"]].
  else if browser == "firefox" then
    return [["geckodriver", "firefox"]].
  else if browser == "safari" then
    return [["safaridriver", "safari"]].
  else if browser != "" then
    Auto.fail("browser", "unknown browser '" + browser + "' (use chrome, edge, firefox or safari)").
  end
  if Auto.os() == "windows" then
    return [["msedgedriver", "edge"], ["chromedriver", "chrome"], ["geckodriver", "firefox"]].
  end
  return [["chromedriver", "chrome"], ["geckodriver", "firefox"], ["msedgedriver", "edge"], ["safaridriver", "safari"]].
end

function engine_of(driver as Text) as Text
  for pair in [["edge", "edge"], ["gecko", "firefox"], ["safari", "safari"]] do
    let p be Conversion.expect_list(pair).
    if Strings.contains(Strings.lower(Folders.name(driver)), Conversion.expect_text(p[0])) then
      return Conversion.expect_text(p[1]).
    end
  end
  return "chrome".
end

function capabilities(engine as Text, options as Map[Any, Any]) as Map[Any, Any]
  let args as List[Any] be [].
  for a in Auto.opt_list(options, "args") do
    Collections.push(args, a).
  end
  let headless be Auto.opt_bool(options, "headless", true).
  let binary be Auto.opt_text(options, "binary", Conversion.expect_text(Auto.info()["browser_binary"])).
  let caps as Map[Any, Any] be { "acceptInsecureCerts": false }.
  if engine == "firefox" then
    if headless then
      Collections.push(args, "-headless").
    end
    let o as Map[Any, Any] be { "args": args }.
    if binary != "" then
      set o["binary"] to binary.
    end
    set caps["moz:firefoxOptions"] to o.
  else if engine != "safari" then
    if headless then
      Collections.push(args, "--headless=new").
    end
    let o as Map[Any, Any] be { "args": args }.
    if binary != "" then
      set o["binary"] to binary.
    end
    if engine == "edge" then
      set caps["ms:edgeOptions"] to o.
    else
      set caps["goog:chromeOptions"] to o.
    end
  end
  return caps.
end

# Start a browser with an empty temporary profile. Options: browser
# ("chrome", "edge", "firefox", "safari"; default: the first driver found),
# headless (true), binary, args (List), timeout_ms (60000).
function open(options as Map[Any, Any]) as Map[Any, Any]
  Auto.known(options, ["browser", "headless", "binary", "args", "timeout_ms"], "Browser.open").
  let driver be Conversion.expect_text(Auto.info()["webdriver"]).
  let engine be engine_of(driver).
  let wanted be candidates(Auto.opt_text(options, "browser", "")).
  if driver == "" then
    let first be Conversion.expect_list(wanted[0]).
    set driver to Conversion.expect_text(first[0]).
    set engine to Conversion.expect_text(first[1]).
    for item in wanted do
      let pair be Conversion.expect_list(item).
      if Auto.call("proc.which", { "cmd": pair[0] })["path"] != "" then
        set driver to Conversion.expect_text(pair[0]).
        set engine to Conversion.expect_text(pair[1]).
        break.
      end
    end
  end
  let b as Map[Any, Any] be { "closed": false, "simulated": false, "pid": 0, "base": "", "engine": engine, "url": "about:blank", "timeout_ms": Auto.opt_int(options, "timeout_ms", 60000) }.
  let started be Auto.call("browser.driver", { "name": driver }).
  if Conversion.expect_bool(started["simulate"]) then
    set b["simulated"] to true.
    return b.
  end
  set b["pid"] to started["pid"].
  set b["base"] to "http://127.0.0.1:" + to_text(started["port"]).
  let up be false.
  let deadline be Time.now() + 20000.
  while not up do
    attempt
      let state be Conversion.expect_map(send(b, "GET", "/status", nil)).
      set up to Conversion.expect_bool(state["ready"]).
    rescue e as Error
      if Time.now() > deadline then
        stop_driver(b).
        Auto.fail("browser", "the WebDriver did not start: " + e.message).
      end
    end
    if not up then
      Time.sleep(100).
    end
  end
  attempt
    let s be Conversion.expect_map(send(b, "POST", "/session", { "capabilities": { "alwaysMatch": capabilities(engine, options) } })).
    set b["base"] to Conversion.expect_text(b["base"]) + "/session/" + to_text(s["sessionId"]).
  rescue e as Error
    stop_driver(b).
    raise e.
  end
  return b.
end

function stop_driver(b as Map[Any, Any]) as Void
  set b["closed"] to true.
  if Conversion.expect_int(b["pid"]) > 0 then
    Auto.call("proc.kill", { "pid": b["pid"], "force": false }).
  end
end

# End the session and stop the driver. Safe to call twice.
function close(b as Map[Any, Any]) as Void
  if b["closed"] == true or b["simulated"] == true then
    set b["closed"] to true.
    return.
  end
  attempt
    send(b, "DELETE", "", nil).
  rescue e as Error
    set b["closed"] to true.
  end
  stop_driver(b).
end

# Open a browser, run `work(b)`, and always close it.
function with(options as Map[Any, Any], work as Func) as Any
  let b be open(options).
  attempt
    let result be work(b).
    close(b).
    return result.
  rescue e as Error
    close(b).
    raise e.
  end
  return nil.
end

# Address of the current page.
function url(b as Map[Any, Any]) as Text
  if b["simulated"] == true then
    return Conversion.expect_text(b["url"]).
  end
  return Conversion.expect_text(send(b, "GET", "/url", nil)).
end

# May we act on the page that is open now? False means dry-run: simulate.
function on_page(b as Map[Any, Any], changing as Bool) as Bool
  let r be Auto.call("browser.page", { "url": url(b), "mutating": changing }).
  return b["simulated"] == false and r["simulate"] == false.
end

# Load a page. The host must be granted.
function go(b as Map[Any, Any], address as Text) as Void
  let r be Auto.call("browser.page", { "url": address, "mutating": true }).
  if b["simulated"] == true or r["simulate"] == true then
    set b["url"] to address.
    return.
  end
  send(b, "POST", "/url", { "url": address }).
end

# Go back one page.
function back(b as Map[Any, Any]) as Void
  if on_page(b, true) then
    send(b, "POST", "/back", {}).
  end
end

# Load the page again.
function reload(b as Map[Any, Any]) as Void
  if on_page(b, true) then
    send(b, "POST", "/refresh", {}).
  end
end

# Title of the page.
function title(b as Map[Any, Any]) as Text
  if on_page(b, false) then
    return Conversion.expect_text(send(b, "GET", "/title", nil)).
  end
  return "".
end

# "css" selectors by default; "xpath=//..." and "text=Sign in" also work.
function locator(selector as Text) as Map[Any, Any]
  if Strings.starts_with(selector, "xpath=") then
    return { "using": "xpath", "value": Strings.slice(selector, 6, Strings.length(selector)) }.
  end
  if Strings.starts_with(selector, "text=") then
    let wanted be Strings.slice(selector, 5, Strings.length(selector)).
    let q be "\"".
    if Strings.contains(wanted, q) then
      set q to "'".
      if Strings.contains(wanted, q) then
        Auto.fail("browser", "text= cannot contain both kinds of quotes; use xpath= instead").
      end
    end
    return { "using": "xpath", "value": "//*[normalize-space(.)=" + q + wanted + q + " and not(.//*[normalize-space(.)=" + q + wanted + q + "])]" }.
  end
  return { "using": "css selector", "value": selector }.
end

function reference(v as Any) as Text
  return Conversion.expect_text(Conversion.expect_map(v)[element_key]).
end

# Element ids matching a selector (empty when there are none).
function find_all(b as Map[Any, Any], selector as Text) as List[Any]
  let out as List[Any] be [].
  if on_page(b, false) then
    for e in Conversion.expect_list(send(b, "POST", "/elements", locator(selector))) do
      Collections.push(out, reference(e)).
    end
  end
  return out.
end

# Is there at least one match right now? Does not wait.
function exists(b as Map[Any, Any], selector as Text) as Bool
  return len(find_all(b, selector)) > 0.
end

# Wait up to timeout_ms for an element to be on the page and visible, and
# return its id.
function wait_for(b as Map[Any, Any], selector as Text, timeout_ms as Int) as Text
  let deadline be Time.now() + timeout_ms.
  if b["simulated"] == true then
    return "".
  end
  while true do
    for item in find_all(b, selector) do
      attempt
        if send(b, "GET", "/element/" + to_text(item) + "/displayed", nil) == true then
          return Conversion.expect_text(item).
        end
      # The page replaced the element while we looked; look again.
      rescue e as Error
        if not Strings.contains(e.message, "stale element") then
          raise e.
        end
      end
    end
    if Time.now() >= deadline then
      break.
    end
    Time.sleep(100).
  end
  Auto.fail("browser", "nothing visible matched '" + selector + "' within " + to_text(timeout_ms) + " ms").
  return "".
end

# Run `path` on the first visible match, waiting up to 10 seconds for it.
function act(b as Map[Any, Any], selector as Text, path as Text, params as Map[Any, Any]) as Void
  let id be wait_for(b, selector, 10000).
  if on_page(b, true) then
    send(b, "POST", "/element/" + id + "/" + path, params).
  end
end

# Click the first visible match, waiting up to 10 seconds for it.
function click(b as Map[Any, Any], selector as Text) as Void
  act(b, selector, "click", {}).
end

# Add text to a field. The text is not written to the history.
function type_text(b as Map[Any, Any], selector as Text, text as Text) as Void
  act(b, selector, "value", { "text": text }).
end

# Replace the content of a field.
function set_text(b as Map[Any, Any], selector as Text, text as Text) as Void
  act(b, selector, "clear", {}).
  if text != "" then
    type_text(b, selector, text).
  end
end

# Press a named key such as "enter" or "tab" in a field.
function press(b as Map[Any, Any], selector as Text, key as Text) as Void
  if not Collections.has(special, key) then
    Auto.fail("browser", "unknown key '" + key + "'").
  end
  type_text(b, selector, Strings.chr(Conversion.expect_int(special[key]))).
end

function read_element(b as Map[Any, Any], selector as Text, path as Text) as Any
  let id be wait_for(b, selector, 10000).
  if on_page(b, false) then
    return send(b, "GET", "/element/" + id + "/" + path, nil).
  end
  return "".
end

# Visible text of the first match.
function text(b as Map[Any, Any], selector as Text) as Text
  return Conversion.expect_text(read_element(b, selector, "text")).
end

# Visible text of every match.
function texts(b as Map[Any, Any], selector as Text) as List[Any]
  let out as List[Any] be [].
  for id in find_all(b, selector) do
    Collections.push(out, send(b, "GET", "/element/" + to_text(id) + "/text", nil)).
  end
  return out.
end

# An HTML attribute of the first match, "" when it has none.
function attribute(b as Map[Any, Any], selector as Text, name as Text) as Text
  let v be read_element(b, selector, "attribute/" + name).
  if type_of(v) == "Nil" then
    return "".
  end
  return to_text(v).
end

# Current value of a form field.
function value(b as Map[Any, Any], selector as Text) as Text
  let v be read_element(b, selector, "property/value").
  if type_of(v) == "Nil" then
    return "".
  end
  return to_text(v).
end

# Run JavaScript in the page and return its result. Pass data through `args`
# (arguments[0], ...) instead of pasting it into the code.
function run_script(b as Map[Any, Any], code as Text, args as List[Any]) as Any
  if on_page(b, true) then
    return send(b, "POST", "/execute/sync", { "script": code, "args": args }).
  end
  return nil.
end

# Choose an option of a <select> by its value or visible text.
function choose(b as Map[Any, Any], selector as Text, option as Text) as Void
  let id be wait_for(b, selector, 10000).
  let hit be run_script(b, "const s=arguments[0],v=arguments[1];const o=[...s.options].find(o=>o.value===v||o.text.trim()===v);if(!o||o.disabled||s.disabled)return false;s.value=o.value;s.dispatchEvent(new Event('input',{bubbles:true}));s.dispatchEvent(new Event('change',{bubbles:true}));return true;", [element(id), option]).
  if b["simulated"] == false and hit != true then
    Auto.fail("browser", "'" + selector + "' has no selectable option '" + option + "'").
  end
end

function element(id as Text) as Map[Any, Any]
  let m as Map[Any, Any] be {}.
  set m[element_key] to id.
  return m.
end

# Tick or untick a checkbox (or pick a radio button).
function check(b as Map[Any, Any], selector as Text, on as Bool) as Void
  if read_element(b, selector, "selected") != on then
    click(b, selector).
  end
end

# Fill a form. `fields` maps a selector, or a plain field name, to a value:
# Bool for checkboxes, Text for everything else (an <option> for selects, a
# full path for file inputs).
function fill_form(b as Map[Any, Any], form as Text, fields as Map[Any, Any]) as Void
  for k in Collections.sort(Collections.keys(fields)) do
    let name be Conversion.expect_text(k).
    let selector be name.
    if Folders.matches("*", name) and not Strings.contains(name, "#") and not Strings.contains(name, "[") and not Strings.contains(name, "=") and not Strings.contains(name, " ") then
      set selector to form + " [name=\"" + name + "\"]".
    end
    let v be fields[k].
    if type_of(v) == "Bool" then
      check(b, selector, Conversion.expect_bool(v)).
    else if b["simulated"] == true then
      set_text(b, selector, to_text(v)).
    else
      let kind be to_text(run_script(b, "const e=arguments[0];return e.tagName.toLowerCase()+':'+(e.type||'')", [element(wait_for(b, selector, 10000))])).
      if Strings.starts_with(kind, "select") then
        choose(b, selector, to_text(v)).
      else if kind == "input:file" then
        type_text(b, selector, to_text(v)).
      else if kind == "input:radio" then
        click(b, selector + "[value=\"" + Strings.replace(to_text(v), "\"", "\\\"") + "\"]").
      else
        set_text(b, selector, to_text(v)).
      end
    end
  end
end

# Submit a form the way a user would, so page validation still runs.
function submit(b as Map[Any, Any], form as Text) as Void
  let id be wait_for(b, form, 10000).
  run_script(b, "arguments[0].requestSubmit()", [element(id)]).
end

# Text of an open alert, confirm or prompt box; answers it.
function answer_dialog(b as Map[Any, Any], accept as Bool) as Text
  if not Conversion.expect_bool(not b["simulated"] == true) then
    return "".
  end
  let message be to_text(send(b, "GET", "/alert/text", nil)).
  if accept then
    send(b, "POST", "/alert/accept", {}).
  else
    send(b, "POST", "/alert/dismiss", {}).
  end
  return message.
end

# Save the visible page as a PNG (needs files.write).
function screenshot(b as Map[Any, Any], path as Text) as Void
  if not on_page(b, false) then
    return.
  end
  let bytes be Encoding.base64_decode(Conversion.expect_text(send(b, "GET", "/screenshot", nil))).
  let h be Binary.open(path, "write").
  attempt
    Binary.write(h, bytes).
  rescue e as Error
    Binary.close(h).
    raise e.
  end
  Binary.close(h).
end
