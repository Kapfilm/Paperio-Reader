# Text adventures engine

Native C++ adaptation of Omer Faruk Inel's MIT-licensed `apps/textadv/src/zmachine.lua`:
https://github.com/omer-faruq-xteink/touch-licorice-apps
Upstream blob: `f7692e8a06418eedfbf3861822fd6957e06da58c`.
The original MIT notice is in `LICENSE.txt`.

The engine has no display, network or filesystem dependency. Its implementation is
compiled only for `FREEINK_DEVICE_X4CLASSIC` or `PAPERIO_TEXTADV_HOST`. Large story
and working-memory buffers explicitly use Classic PSRAM. A UI must own the instance
only while playing; normal reader operation does not retain game memory.

`run(budget)` executes a bounded number of instructions and yields for line/character
input. The frontend drains UTF-8 `takeOutput()`, supplies story-language commands,
and saves `snapshot()` when waiting. Snapshots bind to the complete story hash and
carry dynamic memory, call/evaluation stacks, input state, RNG and upper window;
corrupt or wrong-story snapshots are rejected before mutating the running VM.

Supported bytecode versions: 3, 4, 5, 7 and 8; no version 6 graphics or Glulx.
The primary tested package is Zork I. Initial commands and save/restore are also
verified against upstream Zork II and III. These checks are not exhaustive full
walkthroughs of every story or a claim of complete Z-machine conformance.

For a translated package, `setTranslationLookup()` accepts a callback keyed by the
original encoded string byte address. The callback can read a PSRAM-backed locale
JSON without copying its entire content into a second map. The original string is
still decoded to find the correct next instruction address. Translation does not
change dictionary tokens: the UI maps Russian action labels to the game's original
English commands. Exact full-command aliases are also available for tests/frontends.

Host checks:

```
c++ -DPAPERIO_TEXTADV_HOST=1 -std=c++17 -Wall -Wextra -Werror -UNDEBUG -Isrc \
  test/textadv_engine/TextAdventureEngineTest.cpp \
  src/activities/games/textadv/engine/ZMachine.cpp -o /tmp/zmachine-test
/tmp/zmachine-test
/tmp/zmachine-test '/path/to/Zork I.z3'
```

Root CMake integration: `add_subdirectory(textadv_engine)`. Synthetic bytecode tests
always run; set `TEXTADV_STORY_PATH` when configuring CMake to add the real-story test.
Story files belong on SD/download packages and are not compiled into the firmware.
