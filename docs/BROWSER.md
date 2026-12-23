# Browser automation

`Browser` speaks the [W3C WebDriver](https://www.w3.org/TR/webdriver2/) protocol, the
same standard Selenium uses. You need a browser and its driver program:

| Browser | Driver on `PATH` |
| --- | --- |
| Chrome, Chromium | `chromedriver` |
| Edge | `msedgedriver` |
| Firefox | `geckodriver` |
| Safari | `safaridriver` (included; run `safaridriver --enable` once) |

The driver version has to match the browser. `pooria-automation doctor` shows what is
found. Without a `browser` option, the first driver found is used, Edge first on
Windows. Two environment variables help with unusual setups: `POORIA_WEBDRIVER` (path of
the driver) and `POORIA_BROWSER_BINARY` (path of the browser). They are read when the
program starts; scripts cannot change them.

The test suite drives Chrome. The other three use the same protocol but are not
covered by it.

```pooria
use Browser.
Browser.with({ "headless": false }, function(page as Map[Any, Any]) as Any
  Browser.go(page, "https://example.com/contact").
  Browser.fill_form(page, "form", { "name": "Ada", "topic": "Support", "copy": true }).
  Browser.click(page, "text=Send").
  Browser.wait_for(page, ".thanks", 10000).
  return nil.
end).
```

- **Selectors** are CSS; `text=Send` finds an element by its visible text and
  `xpath=//...` takes XPath.
- **Waiting:** actions wait up to 10 seconds for a visible match, so pauses are rarely
  needed. Use `wait_for` when a page takes longer.
- **Forms:** `fill_form` accepts field names or selectors. Text goes to inputs, `true` and
  `false` to checkboxes, an option's value or label to selects, a full path to file
  inputs. `submit` lets the page validate first.
- **Profile:** every session starts empty and is discarded. Your own cookies, history
  and saved passwords are not used.
- **Permission** is per site: `--allow browser=example.com`. Pages opened from disk need
  `browser=file`.
- **In containers** Chrome may need `"args": ["--no-sandbox"]`. This switches off a
  security layer of the browser, so use it only there.

Automate only sites and accounts you are allowed to. When a site asks for a CAPTCHA
or a second factor, a person has to answer it: run with `"headless": false` and wait
for the page that follows.
