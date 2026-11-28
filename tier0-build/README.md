# Tier 0 — Build

**Purpose:** turn the tier folders into a flashable image, the same way every time.

**Builds on:** nothing.
**Needed by:** every tier. If Tier 0 is broken, nothing can be built or tested.

## What's here
| File | Role |
|---|---|
| `Dockerfile` | Ubuntu 24.04 build environment, run as an unprivileged user |
| `build.sh` | runs in the container: clones Buildroot **2024.02.13**, stacks tiers 0..N, builds |
| `buildroot.fragment` | target CPU, toolchain, root filesystem |
| `tests/check.sh` | structure and script-syntax checks across all tiers |

## How tiers stack
`make image TIER=N` runs `build.sh N`. For each tier 0..N in order it collects:

- `buildroot.fragment`: appended to the defconfig
- `linux.fragment`: kernel config fragment
- `overlay/`: files copied into the root filesystem
- `post-build.sh`: rootfs fix-ups
- `services.conf`: appended to `/etc/blackhand/services.conf`
- `config.txt`: appended to `/boot/config.txt`

`build.sh` also writes `/etc/blackhand/build-id` (tier, git commit, build time).
After `defconfig` it **fails if Kconfig dropped any option a fragment asked for**.
In the old tree, `BR2_GCC_VERSION_14_X` and `BR2_BINUTILS_VERSION_2_45_X` don't
exist in 2024.02.13 and were silently ignored.

The `blackhand-cache` Docker volume holds Buildroot, downloads, ccache and one
output directory per tier, so a rebuild is incremental. To force a clean build of
one tier, run `make shell` and then `rm -rf /work/cache/output-tierN`.

## Tests
### Host: `make test TIER=0` (`tests/check.sh`)
- Every tier folder has a `README.md` and a `tests/`.
- No two tier folders share a number.
- No Buildroot or kernel option is set by two tiers.
- No two start-up scripts share a number.
- Every shell and bash script parses.

### Gate (approved 2026-11-15)
| # | Check | How | Pass |
|---|---|---|---|
| 1 | Repo structure | `make test TIER=0` | `PASS: tier0 structure and script syntax` |
| 2 | Every tier's host tests run | `make test TIER=5` | no tier fails |
| 3 | Builds from an empty cache | `make shell`, `rm -rf /work/cache/output-tier1`, then `make image TIER=1` | `output/tier1-sdcard.img` written |
| 4 | Kconfig drops nothing | part of every `make image` | no `dropped by Kconfig` line |
| 5 | Build stamp | `cat /etc/blackhand/build-id` in the image | `tier=`, `commit=`, `built=` |
| 6 | Builds repeat | build the same commit twice, compare the package lists | identical |
| 7 | The guards fail when they should | add an unknown option and a duplicate option on purpose, then revert | `make image` and `make test` both stop |

## Known issues
- The Buildroot pin is a tag, not a hash. That's good enough unless upstream re-tags.
- Builds happen only in Docker. On macOS a case-insensitive bind mount breaks
  Buildroot output, which is why the output lives on the volume.
