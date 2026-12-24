# Tools

Scripts that extract the game, translate it and check the result. The names are in Spanish; each is translated below.

| File | What it does |
|---|---|
| `fase1_extraer.py` ("phase 1: extract") | Extracts an Xbox 360 ISO. `--solo-xex` takes out only `default.xex` |
| `iso_a_ftp.py` ("ISO to FTP") | Copies an ISO's files straight to the console's FTP server. Resumable |
| `fetch_thirdparty.py` | Fetches the SDK's third-party sources |
| `codegen.sh` | Runs the code generator on `halo3/`, then `llamadas_directas.py` |
| `llamadas_directas.py` ("direct calls") | Turns calls between recompiled functions without a hook into direct calls |
| `find_gaps.py`, `gap_classify.py`, `pointer_fixpoint.py` | Find functions the code generator missed |
| `lee_antes.py` ("read before") | Lists the non-volatile registers each function reads before writing ([why](../docs/toolchain.md#registers-as-c-locals)) |
| `calientes.py` ("hot ones") | Resolves the samples of `rex_perfil.log` to functions, hottest first |
| `switch/cmake/` | The CMake toolchain for devkitA64 and libnx |
