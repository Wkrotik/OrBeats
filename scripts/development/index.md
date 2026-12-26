# Development Scripts Index

> **Purpose:** Utility and experimental scripts for Beat Saber PS4 custom song development.
> Each script is documented with its purpose, usage, and relevant experiments.

## Scripts

| Script | Purpose | Created In | Requires | Last Used |
|--------|---------|-----------|----------|-----------|
| `regen_il2cpp_dump.sh` | Re-run Il2CppDumper on `Il2CppUserAssemblies.prx` + `global-metadata.dat` to regenerate `dump.cs`, `il2cpp.h`, `script.json` | Exp 117 | .NET SDK, Il2CppDumper | Exp 117 |

## Notes
- Scripts in this directory are utility/experimental tools, not part of the main pipeline
- They may be superseded by IL2CPP hook approaches in future versions
- All scripts should be run from the workspace root (`/workspace`) unless otherwise noted
