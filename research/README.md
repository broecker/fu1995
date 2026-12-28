# Research scripts

These are Python prototypes used to work out the formats documented in
[`docs/FORMATS.md`](../docs/FORMATS.md). Anything that proves out gets ported into
`fuview_core` (C++); these scripts stay as a scratchpad.

They need Python 3.10+ with `numpy`, and Pillow for the PNG output; the flight-model
tools need `ndisasm` (NASM). Pass paths to your own
copy of the game files; no data is included.

| script | purpose |
|---|---|
| `lgres.py` | LG Res File v2 reader (LZW, compound resources); `lgres.py list FILE.RES` |
| `lg3d.py` | instruction lengths for the 3D interpreter, plus a walker that visits every branch |
| `fu_model.py` | aircraft extractor: `fu_model.py CDROM/GENPILE/MODELRES.RES OUTDIR [ids…]` → PLY files coloured with vcolors and average texture colours (superseded by `fu_res export-models`) |
| `le_load.py` | minimal DOS/4GW LE loader with fixups (used to find tables in `FLIGHT.EXE`) |
| `hoops.py` | hoop courses (`HD/GENPILE/HOOPnnn.DAT`): lists every course with its ghost and how closely the ghost passes the hoops; with a course name, its high scores and hoops in game metres |
| `dosbox_map.py` | finds `FLIGHT.EXE` in a DOSBox debugger memory dump (`MEMDUMPBIN ds:0 2000000`), works out where DOS/4GW loaded the code and data, and prints the aircraft's state (position, velocity and speed, g-load, speed along the nose) and the instrument inputs (airspeed, load, vertical speed, altitude, RPM) and the known globals (controls, control-surface struct, model parameters, world scale); `--find` searches the dump for a value; `--breakpoints` gives runtime addresses for breakpoints; `--lesson` reads the lesson in progress (the instructor's panel, what each step reported, the step the script is on); `--exe` checks the result against the exe |
| `flight_exe.py` | `FLIGHT.EXE` explorer on top of `le_load.py`: strings, cross-references, disassembly (`ndisasm`) and immediates by linear address, with file offsets |
| `fbo.py` | the FBO's rooms: `fbo.py CDROM/GENPILE/FBO00RES.RES…` lists each scene's cubes, walls and objects |
| `terr4.py` | `terr4.py TERR4.RES OUTDIR` → horizon panoramas as PNG |
| `dump_cat_headers.py`, `survey_cat.py`, `tile_order.py` | scenery (`CATS/*.RES`) exploration; `tile_order.py` tests tile arrangements by seam continuity (row by row gives a zero difference) |
| `hx.py` | hex dump: `hx.py FILE [offset] [length] [width]` |
| `fx.py` | helpers over the mapped `FLIGHT.EXE` (`$FLIGHT_EXE`, else `data/flight.exe`): references to address ranges, disassembly, the direct call graph; caches the linear disassembly in `.cache/` |
| `dec.py` | rough decompiler for the Watcom code: `dec.py LO HI [TRACE]` prints C-like pseudo code, `imul`+`shrd 16` as `fx(a * b)`, blocks a trace did not reach marked |
| `raw.py`, `tree.py`, `agg.py` | a function's assembly; the call tree under a function with sizes and x87 counts; executed instructions per function from an oracle trace |
| `flat.py` | `flat.py DUMP OUT BASE`: a DOSBox dump as a flat image of linear memory, for the oracle |
| `oracle/` | the game's own code run natively on a memory dump, to check the flight model's port against; also writes the `fu1995` engine's parameters file (C++, Linux x86-64; see its README) |

Run them with `python3 -I` when pointing them at untrusted files.
