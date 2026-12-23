# File text notes by topic with a local model, after showing the plan.
#
#   ollama serve & ollama pull llama3.2
#   pooria-automation --allow network=127.0.0.1:11434 --allow files.write=notes \
#     --allow files.delete=notes run examples/ai/triage.por notes llama3.2
#
# The model only names a topic from the list. The moves are planned here,
# shown, and carried out under the usual permissions.
use Assistant.
use Auto.
use Batch.
use Collections.
use Conversion.
use Files.
use Folders.

let args be Auto.args().
let folder be Conversion.expect_text(args[0]).
let model as Map[Any, Any] be { "model": args[1] }.
let topics as List[Any] be ["invoices", "travel", "other"].
let plan as List[Any] be [].
for item in Folders.find(folder, "*.txt") do
  let path be Conversion.expect_text(item).
  let topic be Assistant.classify(model, Files.read(path), topics).
  Collections.push(plan, Batch.step("move", path, Files.join(Files.join(folder, topic), Folders.name(path)))).
end
print(Batch.describe(plan)).
Batch.apply(plan, { "conflict": "number" }).
