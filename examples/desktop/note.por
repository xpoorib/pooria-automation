# Open a text editor, type a note, copy it back and take a screenshot.
# Written for Windows Notepad; pass another program and window title to use
# something else.
#
#   pooria-automation --allow process.launch,window,input,clipboard.read,screen \
#     --allow files.write=out run examples/desktop/note.por
use Auto.
use Clipboard.
use Conversion.
use Folders.
use Input.
use Proc.
use Screen.
use Time.
use Window.

let args be Auto.args().
let program be "notepad.exe".
let title be "Notepad".
if len(args) == 2 then
  set program to Conversion.expect_text(args[0]).
  set title to Conversion.expect_text(args[1]).
end
Proc.start(program, []).
let id be Window.wait_for(title, 15000).
Window.focus(id).
Time.sleep(500).
Input.type_text("Meeting moved to 14:30. Größe: 5 €").
Input.press("mod+a").
Input.press("mod+c").
Time.sleep(300).
print("the editor holds: " + Clipboard.read()).
Folders.ensure("out").
Screen.capture_window("out/note.png", id).
