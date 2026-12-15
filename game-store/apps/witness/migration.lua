-- The original puzzles and the investigations have different solutions.
-- Keep the last original session before the runtime replaces session.bin.
local startInvestigation = init
function init(saved,resume)
  if saved:sub(1,3)=="W1:" then
    if paper.load("legacy-w1")~=saved then
      assert(paper.save("legacy-w1",saved) and paper.load("legacy-w1")==saved,
             "Не удалось сохранить старое дело. Проверьте SD-карту.")
    end
    saved,resume="",false
  end
  return startInvestigation(saved,resume)
end
