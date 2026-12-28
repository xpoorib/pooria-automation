# Clipboard: text only. Permissions: clipboard.read, clipboard.write.
use Auto.
use Conversion.

# Text on the clipboard, "" when it holds something else.
function read() as Text
  return Conversion.expect_text(Auto.call("clipboard.get", {})["text"]).
end

# Replace the clipboard with text.
function write(text as Text) as Void
  Auto.call("clipboard.set", { "text": text }).
end
