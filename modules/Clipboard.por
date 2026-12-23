# Clipboard: text only. Permissions: clipboard.read, clipboard.write.
use Auto.
use Conversion.

function read() as Text
  return Conversion.expect_text(Auto.call("clipboard.get", {})["text"]).
end

function write(text as Text) as Void
  Auto.call("clipboard.set", { "text": text }).
end
