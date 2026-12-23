# Folders: paths, wildcards and folder walking. Reads need no permission.
use Auto.
use Collections.
use Conversion.
use Files.
use Strings.

# File name without its folder.
function name(path as Text) as Text
  let parts be Strings.split(Strings.replace(path, "\\", "/"), "/").
  while len(parts) > 1 and Conversion.expect_text(parts[len(parts) - 1]) == "" do
    Collections.pop(parts).
  end
  return Conversion.expect_text(parts[len(parts) - 1]).
end

# Folder part of a path ("." when there is none).
function parent(path as Text) as Text
  let p be Strings.replace(path, "\\", "/").
  while Strings.length(p) > 1 and Strings.ends_with(p, "/") do
    set p to Strings.slice(p, 0, Strings.length(p) - 1).
  end
  let cut be Strings.length(p) - Strings.length(name(p)).
  if cut <= 0 then
    return ".".
  end
  if cut == 1 then
    return "/".
  end
  return Strings.slice(p, 0, cut - 1).
end

# Lowercase extension with its dot, or "". Dotfiles have none.
function extension(path as Text) as Text
  let n be name(path).
  let parts be Strings.split(n, ".").
  if len(parts) < 2 or len(parts) == 2 and Conversion.expect_text(parts[0]) == "" then
    return "".
  end
  return "." + Strings.lower(Conversion.expect_text(parts[len(parts) - 1])).
end

# File name without its last extension.
function stem(path as Text) as Text
  let n be name(path).
  return Strings.slice(n, 0, Strings.length(n) - Strings.length(extension(path))).
end

function match_segment(pattern as Text, text as Text) as Bool
  let pl be Strings.length(pattern).
  let tl be Strings.length(text).
  let p be 0.
  let t be 0.
  let star be -1.
  let mark be 0.
  while t < tl do
    let c be "".
    if p < pl then
      set c to Strings.slice(pattern, p, p + 1).
    end
    if c == "*" then
      set star to p.
      set mark to t.
      set p to p + 1.
    else if c != "" and (c == "?" or c == Strings.slice(text, t, t + 1)) then
      set p to p + 1.
      set t to t + 1.
    else if star >= 0 then
      set mark to mark + 1.
      set t to mark.
      set p to star + 1.
    else
      return false.
    end
  end
  while p < pl and Strings.slice(pattern, p, p + 1) == "*" do
    set p to p + 1.
  end
  return p == pl.
end

function match_parts(ps as List[Any], i as Int, ts as List[Any], j as Int) as Bool
  if i == len(ps) then
    return j == len(ts).
  end
  let p be Conversion.expect_text(ps[i]).
  if p == "**" then
    for k from j to len(ts) do
      if match_parts(ps, i + 1, ts, k) then
        return true.
      end
    end
    return false.
  end
  return j < len(ts) and match_segment(p, Conversion.expect_text(ts[j])) and match_parts(ps, i + 1, ts, j + 1).
end

# Wildcard match: * and ? stay inside one path segment, ** spans folders.
# Letter case is ignored, so rules behave the same on every platform.
function matches(pattern as Text, path as Text) as Bool
  let p be Strings.split(Strings.lower(Strings.replace(pattern, "\\", "/")), "/").
  let t be Strings.split(Strings.lower(Strings.replace(path, "\\", "/")), "/").
  return match_parts(p, 0, t, 0).
end

function walk_into(root as Text, rel as Text, out as List[Any], folders as Bool, depth as Int) as Void
  if depth > 64 then
    Auto.fail("fs", "folders are nested too deeply under " + root).
  end
  for item in Files.list(Files.join(root, rel)) do
    let entry be Conversion.expect_text(item).
    let r be entry.
    if rel != "" then
      set r to rel + "/" + entry.
    end
    let full be Files.join(root, r).
    if Files.is_dir(full) and not Files.is_symlink(full) then
      if folders then
        Collections.push(out, r).
      end
      walk_into(root, r, out, folders, depth + 1).
    else if not folders and Files.is_file(full) then
      Collections.push(out, r).
    end
  end
end

# All files under a folder, as paths relative to it. Links to folders are
# not followed.
function walk(root as Text) as List[Any]
  let out as List[Any] be [].
  walk_into(root, "", out, false, 0).
  return out.
end

# All folders under a folder, as relative paths.
function subfolders(root as Text) as List[Any]
  let out as List[Any] be [].
  walk_into(root, "", out, true, 0).
  return out.
end

# Files under root matching a wildcard: find("inbox", "*.csv") looks at the
# top level only, find("inbox", "**/*.csv") at every level.
function find(root as Text, pattern as Text) as List[Any]
  let out as List[Any] be [].
  let deep be Strings.contains(pattern, "/") or Strings.contains(pattern, "**").
  let candidates as List[Any] be [].
  if deep then
    set candidates to walk(root).
  else
    set candidates to Files.list(root).
  end
  for item in candidates do
    let r be Conversion.expect_text(item).
    if matches(pattern, r) and Files.is_file(Files.join(root, r)) then
      Collections.push(out, Files.join(root, r)).
    end
  end
  return out.
end

# Create a folder and any missing parents.
function ensure(path as Text) as Void
  if path != "" and not Files.is_dir(path) then
    let above be parent(path).
    if above != path and above != "." then
      ensure(above).
    end
    Files.mkdir(path).
  end
end

# A name that is not taken: "a.txt", "a (2).txt", "a (3).txt", ...
function unused(path as Text, taken as Map[Any, Any]) as Text
  let candidate be path.
  let n be 2.
  while Files.exists(candidate) or Collections.has(taken, candidate) do
    set candidate to Files.join(parent(path), stem(path) + " (" + to_text(n) + ")" + Strings.slice(name(path), Strings.length(stem(path)), Strings.length(name(path)))).
    set n to n + 1.
  end
  return candidate.
end
