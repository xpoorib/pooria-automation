# CSV: read and write spreadsheet data (RFC 4180 quoting).
#
# A table is a Map: columns (List of Text, in file order) and rows (List of
# Maps from column name to Text). JSON-like Maps have no order of their own,
# which is why the column list travels along.
use Auto.
use Collections.
use Conversion.
use Files.
use Strings.

# Parse into a list of records, each a list of Text. Handles quoted
# separators, quoted line breaks, doubled quotes, CRLF and a leading BOM.
function records(source as Text, separator as Text) as List[Any]
  let text be source.
  if Strings.starts_with(text, Strings.chr(65279)) then
    set text to Strings.slice(text, 1, Strings.length(text)).
  end
  set text to Strings.replace(text, "\r\n", "\n").
  let out as List[Any] be [].
  let row as List[Any] be [].
  let field be "".
  let quoted be false.
  # Between quotes the pieces alternate: outside, inside, outside, ...
  let pieces be Strings.split(text, "\"").
  let last be len(pieces) - 1.
  if last % 2 != 0 then
    Auto.fail("csv", "CSV: unbalanced quotes").
  end
  for i from 0 to last do
    let piece be Conversion.expect_text(pieces[i]).
    if i % 2 == 1 then
      set field to field + piece.
      set quoted to true.
    else if piece == "" and i > 0 and i < last then
      set field to field + "\"".
    else
      let lines be Strings.split(piece, "\n").
      for l from 0 to len(lines) - 1 do
        if l > 0 then
          Collections.push(row, field).
          if len(row) > 1 or field != "" or quoted then
            Collections.push(out, row).
          end
          set row to [].
          set field to "".
          set quoted to false.
        end
        let cells be Strings.split(Conversion.expect_text(lines[l]), separator).
        for c from 0 to len(cells) - 1 do
          if c > 0 then
            Collections.push(row, field).
            set field to "".
          end
          set field to field + Conversion.expect_text(cells[c]).
        end
      end
    end
  end
  Collections.push(row, field).
  if len(row) > 1 or field != "" or quoted then
    Collections.push(out, row).
  end
  return out.
end

# Parse with a header line. Short rows are filled with "", rows with more
# cells than the header raise.
function parse(text as Text, separator as Text) as Map[Any, Any]
  let all be records(text, separator).
  if len(all) == 0 then
    return { "columns": [], "rows": [] }.
  end
  let columns be Conversion.expect_list(all[0]).
  let rows as List[Any] be [].
  for i from 1 to len(all) - 1 do
    let cells be Conversion.expect_list(all[i]).
    if len(cells) > len(columns) then
      Auto.fail("csv", "CSV: record " + to_text(i + 1) + " has " + to_text(len(cells)) + " cells but the header has " + to_text(len(columns))).
    end
    let r as Map[Any, Any] be {}.
    for c from 0 to len(columns) - 1 do
      if c < len(cells) then
        set r[columns[c]] to cells[c].
      else
        set r[columns[c]] to "".
      end
    end
    Collections.push(rows, r).
  end
  return { "columns": columns, "rows": rows }.
end

function quote(value as Any, separator as Text) as Text
  let t be "".
  if type_of(value) != "Nil" then
    set t to to_text(value).
  end
  if Strings.contains(t, separator) or Strings.contains(t, "\"") or Strings.contains(t, "\n") or Strings.contains(t, "\r") or Strings.trim(t) != t then
    return "\"" + Strings.replace(t, "\"", "\"\"") + "\"".
  end
  return t.
end

# Rows as CSV text with a header line.
function stringify(rows as List[Any], columns as List[Any], separator as Text) as Text
  let lines as List[Any] be [].
  let head as List[Any] be [].
  for c in columns do
    Collections.push(head, quote(c, separator)).
  end
  Collections.push(lines, Strings.join(head, separator)).
  for item in rows do
    let r be Conversion.expect_map(item).
    let cells as List[Any] be [].
    for c in columns do
      if Collections.has(r, c) then
        Collections.push(cells, quote(r[c], separator)).
      else
        Collections.push(cells, "").
      end
    end
    Collections.push(lines, Strings.join(cells, separator)).
  end
  return Strings.join(lines, "\n") + "\n".
end

# Read a comma-separated file: columns and rows.
function read(path as Text) as Map[Any, Any]
  return parse(Files.read(path), ",").
end

# Write rows as a comma-separated file.
function write(path as Text, rows as List[Any], columns as List[Any]) as Void
  Files.write(path, stringify(rows, columns, ",")).
end

# Make text cells safe to open in a spreadsheet: a leading = + - @ would be
# run as a formula, so it gets an apostrophe. Numbers are left alone. Use it
# for data that comes from outside.
function without_formulas(rows as List[Any]) as List[Any]
  let out as List[Any] be [].
  for item in rows do
    let r be Conversion.expect_map(item).
    let copy as Map[Any, Any] be {}.
    for k in r do
      set copy[k] to r[k].
      if type_of(r[k]) == "Text" then
        let t be Conversion.expect_text(r[k]).
        let first be Strings.slice(Strings.trim(t) + " ", 0, 1).
        if Collections.contains(["=", "+", "-", "@"], first) and not is_number(t) then
          set copy[k] to "'" + t.
        end
      end
    end
    Collections.push(out, copy).
  end
  return out.
end

# Can this text be read as a number?
function is_number(t as Text) as Bool
  attempt
    let n be to_num(Strings.trim(t)).
    return n == n.
  rescue e as Error
    return false.
  end
  return false.
end

# Cell as a number; `where` names the cell in the error.
function number(row as Map[Any, Any], column as Text) as Num
  let t be Strings.trim(to_text(row[column])).
  if not is_number(t) then
    Auto.fail("csv", "column '" + column + "' is not a number: '" + t + "'").
  end
  return to_num(t).
end

# Group rows by a column. Returns rows of: <key_column>, count, sum, sorted by <key_column>.
function summarize(rows as List[Any], key_column as Text, value as Text) as List[Any]
  let counts as Map[Any, Any] be {}.
  let sums as Map[Any, Any] be {}.
  for item in rows do
    let r be Conversion.expect_map(item).
    let key be to_text(r[key_column]).
    if not Collections.has(counts, key) then
      set counts[key] to 0.
      set sums[key] to 0.0.
    end
    set counts[key] to Conversion.expect_int(counts[key]) + 1.
    set sums[key] to Conversion.expect_num(sums[key]) + number(r, value).
  end
  let out as List[Any] be [].
  for key in Collections.sort(Collections.keys(counts)) do
    let r as Map[Any, Any] be {}.
    set r[key_column] to key.
    set r["count"] to counts[key].
    set r["sum"] to sums[key].
    Collections.push(out, r).
  end
  return out.
end
