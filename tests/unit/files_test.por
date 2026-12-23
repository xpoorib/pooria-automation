use Batch.
use Collections.
use Conversion.
use Files.
use Folders.
use "check.por".

check.equal("name", Folders.name("a/b/c.txt"), "c.txt").
check.equal("name of a folder path", Folders.name("a/b/"), "b").
check.equal("parent", Folders.parent("a/b/c.txt"), "a/b").
check.equal("parent of bare name", Folders.parent("c.txt"), ".").
check.equal("parent at root", Folders.parent("/c.txt"), "/").
check.equal("extension", Folders.extension("x/Photo.JPG"), ".jpg").
check.equal("dotfile", Folders.extension(".bashrc"), "").
check.equal("stem", Folders.stem("a/b.tar.gz"), "b.tar").
check.equal("star", Folders.matches("*.txt", "a.TXT"), true).
check.equal("star stays in folder", Folders.matches("*.txt", "d/a.txt"), false).
check.equal("double star", Folders.matches("**/*.txt", "d/e/a.txt"), true).
check.equal("double star matches zero folders", Folders.matches("**/*.txt", "a.txt"), true).
check.equal("question mark", Folders.matches("a?c", "abc"), true).
check.equal("question mark needs one", Folders.matches("a?c", "ac"), false).
check.equal("backtracking", Folders.matches("*ab*ab", "abxabyab"), true).
check.equal("windows separators", Folders.matches("in/*.csv", "in\\a.csv"), true).
let dir be Files.temp_dir().
for name in ["one.png", "two.txt", "three.TXT", "four.bin"] do
  Files.write(Files.join(dir, Conversion.expect_text(name)), to_text(name)).
end
Folders.ensure(Files.join(dir, "sub/deep")).
Files.write(Files.join(dir, "sub/deep/five.txt"), "5").
check.equal("find top level", len(Folders.find(dir, "*.txt")), 2).
check.equal("find everywhere", len(Folders.find(dir, "**/*.txt")), 3).
check.equal("subfolders", len(Folders.subfolders(dir)), 2).
# plan, apply, undo
let rules as Map[Any, Any] be { "Pictures": ["*.png"], "Text": ["*.txt"] }.
let plan be Batch.organize(dir, rules).
check.equal("plan size", len(plan), 3).
check.equal("planning changes nothing", Files.exists(Files.join(dir, "one.png")), true).
let report be Batch.apply(plan, {}).
check.equal("moved", Files.read(Files.join(dir, "Pictures/one.png")), "one.png").
check.equal("source is gone", Files.exists(Files.join(dir, "one.png")), false).
check.equal("unmatched stays", Files.exists(Files.join(dir, "four.bin")), true).
Batch.undo(report).
check.equal("undo", Files.read(Files.join(dir, "two.txt")), "two.txt").
# conflicts
Files.write(Files.join(dir, "Text/two.txt"), "old").
let one be Batch.move_all([Files.join(dir, "two.txt")], Files.join(dir, "Text")).
check.raises("conflict", "conflict", "already exists", function() as Any
  return Batch.apply(one, {}).
  end).
check.equal("conflict changed nothing", Files.exists(Files.join(dir, "two.txt")), true).
let skipped be Batch.apply(one, { "conflict": "skip" }).
check.equal("skipped", len(Conversion.expect_list(skipped["skipped"])), 1).
Batch.apply(one, { "conflict": "number" }).
check.equal("numbered", Files.read(Files.join(dir, "Text/two (2).txt")), "two.txt").
check.equal("original kept", Files.read(Files.join(dir, "Text/two.txt")), "old").
# two sources with the same name
Files.write(Files.join(dir, "Text/one.png"), "b").
let twins be Batch.copy_all([Files.join(dir, "one.png"), Files.join(dir, "Text/one.png")], Files.join(dir, "all")).
check.raises("collision inside a plan", "conflict", "used twice", function() as Any
  return Batch.apply(twins, { "conflict": "overwrite" }).
  end).
Batch.apply(twins, { "conflict": "number" }).
check.equal("both copied", len(Files.list(Files.join(dir, "all"))), 2).
# rename and delete
let renamed be Batch.rename_all(Folders.find(Files.join(dir, "all"), "*.png"), "{n}-{name}{ext}").
check.equal("rename template", Folders.name(to_text(Conversion.expect_map(renamed[0])["to"])), "001-one (2).png").
check.raises("rename cannot leave the folder", "fault", "invalid name", function() as Any
  return Batch.rename_all(["a/b.txt"], "../{name}").
  end).
Batch.apply(Batch.delete_all([Files.join(dir, "all")]), {}).
check.equal("deleted", Files.exists(Files.join(dir, "all")), false).
let seen be Batch.each([Files.join(dir, "four.bin"), Files.join(dir, "missing")], function(p as Any) as Any
  return Files.read(Conversion.expect_text(p)).
  end).
check.equal("each: results", len(Conversion.expect_list(seen["done"])), 1).
check.equal("each: failures", len(Conversion.expect_list(seen["failed"])), 1).
check.raises("unknown option", "fault", "unknown option 'conflicts'", function() as Any
  return Batch.apply([], { "conflicts": "skip" }).
  end).
