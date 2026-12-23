# Click a button that can only be recognized by how it looks.
#
#   pooria-automation --allow process.launch=pooria-vision,screen,input \
#     run examples/vision/click_image.por ok-button.png
use Auto.
use Conversion.
use Input.
use Retry.
use Vision.

let template be Conversion.expect_text(Auto.args()[0]).
let seen as Map[Any, Any] be {}.
let found be Retry.until(function() as Bool
  set seen["hit"] to Vision.find_on_screen(template, 0.92).
    return Conversion.expect_bool(Conversion.expect_map(seen["hit"])["found"]).
    end, 15000, 500).
if found then
  let hit be Conversion.expect_map(seen["hit"]).
  Input.click(Conversion.expect_int(hit["x"]), Conversion.expect_int(hit["y"])).
  print("clicked").
else
  Auto.fail("vision", "the button is not on screen").
end
