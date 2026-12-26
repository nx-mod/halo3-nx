# halo3: quick notes

- Build: [docs/building.md](../docs/building.md). Renderer and settings: [RENDERER.md](RENDERER.md). How it was brought
  up: [PORTING.md](PORTING.md). Open work: [TODO.md](../TODO.md).

## Deploy

```
curl -T halo3/out/sw2/halo3.nro ftp://<switch-ip>:5000/switch/halo3-nx/halo3.nro
```

Keep the ELF of every NRO you copy: crash and profile offsets only resolve against the same build.

## Logs

Next to the NRO, in `logs/rex/`. These survive a crash; `halo3.log` and `halo3-err.log` are lost on an abort.

| File | What it has |
|---|---|
| `rex_perfil.log` | CPU per thread and memory fault counters, every 10 s. Create `logs/rex/perfil_pilas.flag` for stack samples |
| `rex_stderr.log` | Renderer messages (`fprintf(stderr)`; `REXLOG_WARN` does not reach it) |
| `rex_crash.log` | Fault and backtrace, appended: read the last block |

Console crash reports: `sdmc:/atmosphere/crash_reports/`. Read an offset with
`aarch64-none-elf-addr2line -f -e halo3/out/sw2/halo3 <offset>`.
