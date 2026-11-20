# Submodule patches

Part of the splitscreen engine work lives inside two git submodules that point at
upstream repositories. Those edits are kept here as patch files rather than as
submodule commits.

| Patch | Applies to | Base commit |
|---|---|---|
| `RecompFrontend.patch` | `lib/RecompFrontend` | `6d187f7964a44801a4095287acc23a043033aff3` |
| `rt64.patch` | `lib/rt64` | `e437f2a5010b813cf5827b84fa249997ea910903` |

After `git submodule update --init --recursive`:

```bash
git -C lib/RecompFrontend apply ../../engine-patches/RecompFrontend.patch
git -C lib/rt64 apply ../../engine-patches/rt64.patch
```
