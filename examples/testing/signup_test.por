# Automated test of a web page: fills in the form like a visitor would and
# checks what the page shows.
#
#   pooria-automation --allow browser=file run examples/testing/signup_test.por
use Auto.
use Browser.
use Conversion.
use Files.
use Strings.

function expect(what as Text, actual as Text, wanted as Text) as Void
  if actual != wanted then
    Auto.fail("assert", what + ": expected '" + wanted + "', got '" + actual + "'").
  end
  print("ok - " + what).
end

function page_address(path as Text) as Text
  let full be Strings.replace(Files.join(Files.cwd(), path), "\\", "/").
  if not Strings.starts_with(full, "/") then
    set full to "/" + full.
  end
  return "file://" + Strings.replace(full, " ", "%20").
end

let options as Map[Any, Any] be {}.
if Files.env("CI") != "" and Auto.os() == "linux" then
  # Containers have no user namespaces for the browser's own sandbox.
  set options["args"] to ["--no-sandbox", "--disable-dev-shm-usage"].
end
# An empty form must not be accepted.
Browser.with(options, function(page as Map[Any, Any]) as Any
  Browser.go(page, page_address("examples/testing/signup.html")).
    expect("title", Browser.title(page), "Workshop sign-up").
      Browser.submit(page, "#signup").
        expect("empty form is refused", to_text(Browser.exists(page, "#list li")), "false").
          Browser.fill_form(page, "#signup", { "name": "Ada", "email": "ada@example.com", "session": "Afternoon", "lunch": true, "pace": "fast", "notes": "Window seat, please" }).
            Browser.click(page, "text=Sign up").
              Browser.wait_for(page, "#result", 5000).
                expect("thanks the visitor", Browser.text(page, "#result"), "Thank you, Ada!").
                  expect("records every field", Browser.text(page, "#list li"), "Ada, pm, lunch, fast, Window seat, please").
                    return nil.
                    end).
