# Third-party notices

## CrossMux Sudoku and Sokoban

The Sudoku and Sokoban implementations under `src/activities/games/` are adapted from
[CrossMux](https://github.com/0x1abin/crossmux), source revision
`cfdf9825e2efef6489fb81251b7daa02439d13db`.

CrossMux is distributed under the MIT License:

Copyright (c) 2025 Dave Allie
Copyright (c) 2026 FreeInk
Copyright (c) 2026 EEGO A4 Template Firmware contributors
Copyright (c) 2025 CrossPoint Reader organization

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.


## Peg Solitaire, Delve, Lamplighter, Case Files and Kakuro

The Peg Solitaire, Delve, Lamplighter, Case Files and Kakuro adaptations under `src/activities/games/` are based on
[Touch Licorice apps](https://github.com/omer-faruq-xteink/touch-licorice-apps)
by Omer Faruk Inel (2026), MIT licensed. Delve's pixel-art sprites are adapted
from that project's `apps/delve/src/sprites.lua`. The full license and source
attribution are included in each game's directory. Paperio supplies native
C++ game logic, physical-button controls, Russian localization and SD saves.

## Lua runtime for downloadable X4 Classic games

`lib/PaperioLua` vendors Lua 5.4.9, copyright (C) 1994–2026 Lua.org, PUC-Rio,
under the MIT License. The full notice and license are retained in
`lib/PaperioLua/src/lua.h` and `lib/PaperioLua/README-Lua.html`.
Paperio provides the restricted game API, memory/instruction limits and SD package loader.

## Zork map resources

The legacy atlas retains attribution to PaulloDEC's Zork I redraw in
`game-store/apps/zork1-ru/source/Zork1Atlas.h`. The optional five-region
Russian schematic is drawn separately by Paperio; its provenance is recorded in
`game-store/apps/zork1-ru/source/ZorkSchematicAtlas.h`. Map geometry is separate
from the original story data and does not change Zork's routes or rules.
