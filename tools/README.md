# Tools

Scripts that extract the game, translate it and check the result. The names are in Spanish; each is translated below.

| File | What it does |
|---|---|
| `fase1_extraer.py` ("phase 1: extract") | Extracts an Xbox 360 ISO. `--solo-xex` takes out only `default.xex` |
| `iso_a_ftp.py` ("ISO to FTP") | Copies an ISO's files straight to the console's FTP server. Resumable |
| `fetch_thirdparty.py` | Fetches the SDK's third-party sources |
| `release.sh` | Checks and publishes a release of one game, in the form the updater reads |
| `particles.sh` | Compiles the disc's particle programs to C++ (`halo3/generated/particles.inc`) |
| `hot_functions.py` | From recordings of slow frames, the order the linker puts the most used functions in (`halo3/hot_functions.ld`) |
| `tests/halo3_config_test.cpp` | Tests of adding new settings to a player's `halo3.toml` |
| `tests/halo3_update_test.cpp` | Tests of the updater's parts that need no console |
| `tests/particles_test.sh` | The compiled particle programs against the interpreter, bit for bit |
| `tests/equalizer_test.cpp` | The rewritten equalizer against the plain one: the same bits |
| `tests/extract_dlc_test.py` | The map copying tool, on a made-up disc |
| `tests/online_test.sh <server folder>` | Online play between two programs, through a local copy of Halo 3 Reloaded's server |
| `tests/ring_copies_test.cpp` | The command ring's runs of registers against plain loops |
| `tests/hard_drive_test.cpp` | The folder that stands for the console's hard drive, used as the game uses it |
| `tests/unpack_test.cpp` | The rewritten map unpacking against a plain one, on data packed by zlib |
| `codegen.sh` | Runs the code generator on `halo3/`, then `llamadas_directas.py` and `optimize_generated.py` on the game and on its audio DLLs (`OPTIMIZE=0`: the first, and `guest_memory.py`) |
| `optimize_generated.py` | Optimizes the generated code with an analysis of the whole program: guest registers as locals, arguments and results in ARM registers, single-precision operations in 32 bits, displaced addresses. Same results |
| `llamadas_directas.py` ("direct calls") | Turns calls between recompiled functions without a hook into direct calls |
| `find_gaps.py`, `gap_classify.py`, `pointer_fixpoint.py` | Find functions the code generator missed |
| `map_addresses.py` | Finds one game's functions in another built from the same code, and carries a codegen file's addresses over: how ODST got Halo 3's |
| `jump_tables.py` | Lists the jump tables of a game's code, for `switch_tables.toml` |
| `lee_antes.py` ("read before") | Lists the non-volatile registers each function reads before writing ([why](../docs/toolchain.md#registers-as-c-locals)) |
| `extract_dlc.py` | Copies the 13 downloadable maps from ODST's second disc ([dlc.md](../docs/dlc.md)) |
| `calientes.py` ("hot ones") | Resolves the samples of `rex_perfil.log` to functions, hottest first |
| `switch/cmake/` | The CMake toolchain for devkitA64 and libnx |
