use CSV.
use Conversion.
use Files.
use Strings.
use "check.por".

check.equal("plain", CSV.records("a,b\n1,2\n", ","), [["a", "b"], ["1", "2"]]).
check.equal("quotes", CSV.records("\"x, y\",\"say \"\"hi\"\"\"\n", ","), [["x, y", "say \"hi\""]]).
check.equal("only a quote", CSV.records("\"\"\"\"", ","), [["\""]]).
check.equal("empty quoted", CSV.records("\"\"\n", ","), [[""]]).
check.equal("quoted line break", CSV.records("\"a\r\nb\",c\r\n", ","), [["a\nb", "c"]]).
check.equal("empty cells", CSV.records(",\n", ","), [["", ""]]).
check.equal("blank lines are skipped", CSV.records("a\n\nb\n", ","), [["a"], ["b"]]).
check.equal("no final newline", CSV.records("a;b", ";"), [["a", "b"]]).
check.equal("byte order mark", CSV.records(Strings.chr(65279) + "a", ","), [["a"]]).
check.equal("nothing", CSV.records("", ","), []).
check.raises("unbalanced", "csv", "unbalanced", function() as Any
  return CSV.records("\"a", ",").
  end).
let t be CSV.parse("id,name\n1,Zoë\n2\n", ",").
let rows be Conversion.expect_list(t["rows"]).
check.equal("unicode", Conversion.expect_map(rows[0])["name"], "Zoë").
check.equal("short row", Conversion.expect_map(rows[1])["name"], "").
check.raises("long row", "csv", "record 2", function() as Any
  return CSV.parse("a\n1,2\n", ",").
  end).
let path be Files.temp_file().
let nasty as List[Any] be [{ "k": "a,b\n\"c\"", "v": 1 }, { "k": " pad ", "v": nil }].
CSV.write(path, nasty, ["k", "v"]).
let again be Conversion.expect_list(CSV.read(path)["rows"]).
check.equal("round trip", Conversion.expect_map(again[0])["k"], "a,b\n\"c\"").
check.equal("round trip spaces", Conversion.expect_map(again[1])["k"], " pad ").
check.equal("nil is empty", Conversion.expect_map(again[1])["v"], "").
let sums be CSV.summarize([{ "r": "b", "n": "1.5" }, { "r": "a", "n": "2" }, { "r": "b", "n": "3" }], "r", "n").
check.equal("groups are sorted", Conversion.expect_map(sums[0])["r"], "a").
check.equal("sum", Conversion.expect_map(sums[1])["sum"], 4.5).
check.raises("not a number", "csv", "not a number: 'x'", function() as Any
  return CSV.summarize([{ "r": "b", "n": "x" }], "r", "n").
  end).
let safe be CSV.without_formulas([{ "a": "=1+1", "b": "-5", "c": "@x", "d": "ok" }]).
let s be Conversion.expect_map(safe[0]).
check.equal("formula", s["a"], "'=1+1").
check.equal("negative number", s["b"], "-5").
check.equal("at sign", s["c"], "'@x").
check.equal("text", s["d"], "ok").
