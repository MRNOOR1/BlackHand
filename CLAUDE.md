# Black Hand OS

A small phone: calls, SMS and contacts. Simple, clean code that works. Nothing extra.

## Non-negotiable
1. Simplicity. The smallest code that does the job. No speculative features,
   abstractions, options or config.
2. Clean code. Readable by someone who did not write it. Comments say why, not what.
3. No extra files. No new documents, scripts or tests unless the task cannot be
   done without one.

## How work is done
- One tier at a time, lowest unfinished tier first. A tier depends only on the
  tiers below it.
- The tier's README.md is the spec. If code and README disagree, ask.
- Before changing anything, give a breakdown and wait for a go-ahead.
- Delete before adding. Removal needs evidence that nothing uses it.
- One change per commit, deletions in their own commits, `make test` green after each.
- Phase 1 (tiers 0-4) is clean-up only. Design changes wait for phase 2.

## Proof
- `make test TIER=N`: host tests for tiers 0..N.
- `make image TIER=N`: the image builds in Docker.
- `make device-test TIER=N HOST=<ip>`: run by Mohammad on the board.
- Never claim something works on the device. Only Mohammad verifies that and
  applies `tierN-pass` tags.
- Report with evidence: files changed, line counts, pasted test and build output.

## Never
- Lose user data, weaken security to pass a test, or commit secrets
  (`tier1-boot/wifi.env`).
- Force-push, reset or clean without checking what it removes.
