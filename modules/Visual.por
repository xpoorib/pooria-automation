# Visual: draw a workflow as a Mermaid diagram or an editable web page.
use Collections.
use Conversion.
use Folders.
use JSON.
use Strings.
use VisualPage.

function label_of(s as Map[Any, Any]) as Text
  let t be "".
  if Collections.has(s, "action") then
    set t to to_text(s["action"]).
  else if Collections.has(s, "if") then
    set t to "if " + JSON.stringify(s["if"]).
  else if Collections.has(s, "for_each") then
    set t to "for each " + to_text(s["for_each"]).
  else
    set t to "try".
  end
  if Collections.has(s, "id") then
    set t to to_text(s["id"]) + ": " + t.
  end
  for pair in [["&", "&amp;"], ["\"", "&quot;"], ["<", "&lt;"], [">", "&gt;"], ["\n", " "], ["`", "'"]] do
    let p be Conversion.expect_list(pair).
    set t to Strings.replace(t, Conversion.expect_text(p[0]), Conversion.expect_text(p[1])).
  end
  return t.
end

function next_id(g as Map[Any, Any]) as Text
  set g["n"] to Conversion.expect_int(g["n"]) + 1.
  return "n" + to_text(g["n"]).
end

function emit(g as Map[Any, Any], line as Text) as Void
  Collections.push(Conversion.expect_list(g["out"]), "  " + line).
end

# Draw steps after the open ends in `ends` ([node, edge label] pairs) and
# return the new open ends.
function draw(g as Map[Any, Any], steps as List[Any], ends as List[Any]) as List[Any]
  let open_ends be ends.
  for item in steps do
    let s be Conversion.expect_map(item).
    let id be next_id(g).
    let t be label_of(s).
    if Collections.has(s, "if") then
      emit(g, id + "{\"" + t + "\"}").
    else if Collections.has(s, "for_each") then
      emit(g, id + "[[\"" + t + "\"]]").
    else
      emit(g, id + "[\"" + t + "\"]").
    end
    for e in open_ends do
      let end_pair be Conversion.expect_list(e).
      if end_pair[1] == "" then
        emit(g, to_text(end_pair[0]) + " --> " + id).
      else
        emit(g, to_text(end_pair[0]) + " -->|" + to_text(end_pair[1]) + "| " + id).
      end
    end
    set open_ends to [[id, ""]].
    if Collections.has(s, "if") then
      let yes be draw(g, Conversion.expect_list(s["then"]), [[id, "yes"]]).
      let no as List[Any] be [[id, "no"]].
      if Collections.has(s, "else") then
        set no to draw(g, Conversion.expect_list(s["else"]), no).
      end
      set open_ends to Collections.concat(yes, no).
    else if Collections.has(s, "for_each") then
      for e in draw(g, Conversion.expect_list(s["do"]), [[id, "each"]]) do
        emit(g, to_text(Conversion.expect_list(e)[0]) + " -.-> " + id).
      end
      set open_ends to [[id, "done"]].
    else if Collections.has(s, "try") then
      set open_ends to draw(g, Conversion.expect_list(s["try"]), [[id, ""]]).
      if Collections.has(s, "rescue") then
        set open_ends to Collections.concat(open_ends, draw(g, Conversion.expect_list(s["rescue"]), [[id, "on error"]])).
      end
      if Collections.has(s, "finally") then
        set open_ends to draw(g, Conversion.expect_list(s["finally"]), open_ends).
      end
    end
  end
  return open_ends.
end

# A Mermaid flowchart of a workflow.
function mermaid(definition as Map[Any, Any]) as Text
  let g as Map[Any, Any] be { "n": 0, "out": [] }.
  draw(g, Conversion.expect_list(definition["steps"]), []).
  return "flowchart TD\n" + Strings.join(Conversion.expect_list(g["out"]), "\n") + "\n".
end

# A single offline web page that shows the workflow and can edit it.
function page(definition as Map[Any, Any], action_names as List[Any]) as Text
  let data be JSON.stringify({ "workflow": definition, "actions": action_names }).
  # Keep the data from ending the script element it is placed in.
  return Strings.replace(VisualPage.html(), "/*DATA*/null", Strings.replace(data, "<", "\\u003c")).
end
