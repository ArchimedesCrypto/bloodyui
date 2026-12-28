<img src="assets/icon.svg" width="64" height="64" alt="">

# bloodyUI

Created in [T3 Code](https://t3.codes).

## Headless reference CLI

Build with Blood 0.0.25 from the repository root.

```powershell
Invoke-Expression (Get-Content -Raw .\tools\blood_env.ps1)
blood build bloody.cli.main -o target\bloody.exe
if ($LASTEXITCODE -ne 0) { throw "Build failed" }
.\target\bloody.exe info
.\target\bloody.exe generate --model tiny-sd15 --prompt "a mountain landscape" --steps 4 --seed 42 --out target\sd15.png
.\target\bloody.exe generate --model tiny-sdxl --sampler dpmpp_2m --scheduler karras --out target\xl.png
.\target\bloody.exe inspect path\to\model.safetensors
```

With no arguments the CLI probes the live device. Both tiny models run on
the CPU with synthetic weights for pipeline verification. Expect abstract
pixels. The default size is 32×32. Use `--width` and `--height` in multiples
of eight, at least 16. The PNG includes the API prompt and editable workflow,
including any text supplied to `--prompt` or `--negative`. The optional
`--checkpoint` argument inspects a file before generation. It does not
replace the tiny weights. Reported VRAM is device capacity.

See [Tier-0 execution](pkg/nodes_core/README.md) for the graph interface.
