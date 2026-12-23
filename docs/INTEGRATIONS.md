# POORIA AI and POORIA Vision

Both are optional. Nothing else in the framework depends on them.

## POORIA AI

[POORIA AI](https://github.com/xpoorib/pooria-ai) is built in: `use AI.` gives the
library itself, and `Assistant` is a small layer for automations.

```pooria
use Assistant.
let label be Assistant.classify({ "model": "llama3.2" }, mail, ["invoice", "question", "other"]).
```

- The default provider is `ollama`, which runs on your computer and is free
  (`--allow network=127.0.0.1:11434`). `openai`, `groq`, `openrouter` and any compatible
  server through `base_url` work too; their keys come from `OPENAI_API_KEY`,
  `GROQ_API_KEY` and `OPENROUTER_API_KEY`. No key is sent to a custom `base_url`.
- A model never starts an action. It returns text, or one of the labels you gave, and
  your script decides. A made-up label is an error.
- With a hosted provider, the text you pass leaves your computer.

## POORIA Vision

[POORIA Vision](https://github.com/xpoorib/pooria-vision) is a separate program that
`Vision` starts when needed. Build it, then put it on `PATH` or set
`POORIA_VISION_BIN`.

```pooria
use Input.
use Vision.
let hit be Vision.find_on_screen("ok-button.png", 0.92).
```

- `find_in` and `find_on_screen` match a picture at its original size, so take the
  template on the same display scale.
- `read_text` (OCR) also needs the optional OCR package of POORIA Vision. The
  test suite covers picture matching but not OCR.
- Permissions: `process.launch=pooria-vision`, and `screen` to look at the screen.
