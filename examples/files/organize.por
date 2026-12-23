# Sort a folder into subfolders by file type.
#
#   pooria-automation --dry-run run examples/files/organize.por ~/Downloads
#   pooria-automation --allow files.write=$HOME/Downloads \
#     --allow files.delete=$HOME/Downloads run examples/files/organize.por ~/Downloads
#
# Moving a file needs files.delete as well, because it leaves its old place.
use Auto.
use Batch.
use Conversion.
use IO.
use Log.

let args be Auto.args().
if len(args) != 1 then
  print("usage: organize.por <folder>").
  IO.exit(2).
end
let rules as Map[Any, Any] be { "Images": ["*.png", "*.jpg", "*.jpeg", "*.gif", "*.webp"], "Documents": ["*.pdf", "*.docx", "*.txt", "*.md"], "Spreadsheets": ["*.csv", "*.xlsx"], "Archives": ["*.zip", "*.7z", "*.tar.gz"] }.
let plan be Batch.organize(Conversion.expect_text(args[0]), rules).
print(Batch.describe(plan)).
let report be Batch.apply(plan, { "conflict": "number", "stop_on_error": false }).
Log.info("moved " + to_text(len(Conversion.expect_list(report["done"]))) + " file(s), " + to_text(len(Conversion.expect_list(report["failed"]))) + " failed").
