# Total a sales sheet per region and save the result.
#
#   pooria-automation --allow files.write=out run examples/spreadsheet/report.por \
#     examples/spreadsheet/sales.csv out/by-region.csv
use Auto.
use CSV.
use Conversion.
use Folders.

let args be Auto.args().
let sales be CSV.read(Conversion.expect_text(args[0])).
let totals be CSV.summarize(Conversion.expect_list(sales["rows"]), "region", "amount").
for item in totals do
  let row be Conversion.expect_map(item).
  print(to_text(row["region"]) + ": " + to_text(row["count"]) + " sales, " + to_text(row["sum"])).
end
let target be Conversion.expect_text(args[1]).
Folders.ensure(Folders.parent(target)).
CSV.write(target, totals, ["region", "count", "sum"]).
