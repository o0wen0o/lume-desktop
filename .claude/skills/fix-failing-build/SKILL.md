---
name: fix-failing-build
description: Get a failing build, deploy script, or test suite back to green, and keep the edit-build-test loop fast. Use when a build/deploy/test command fails, when a test run has failures to triage, or when iterating is slow because every change rebuilds or retests everything.
---

# Fix failing builds and tests

Goal: the user's command works, every remaining failure has a known cause,
and the user knows exactly what was proven and what was not.

**Run it before reading it.** Reproduce the failure and read the real error.
The source says what should happen; the output says what did. Find the first
failure: later ones often cascade from it.

**Fix the mechanism, at the narrowest layer.** Be able to say why it fails
("PowerShell 5.1 re-quotes this argument when the path has spaces"), not only
where. If the user rewrites your fix, keep theirs and name any real risk once.

**Classify every test failure before fixing.** Each kind needs different evidence:
- Environment: the test touched something outside itself (foreground window,
  running app, antivirus, tool missing from PATH). The error names a foreign
  process or window, or the test passes in a clean setting.
- Stale test: production changed, the test asserts the old contract. Compare
  the assertion with current production code.
- Flaky: same code both passes and fails. Repeat it through the same harness
  that failed (e.g. `ctest --repeat until-fail:N`), not only by running the exe directly.
- Real bug: reproducible and the test is right. Only this kind changes product code.
"Unknown" is a valid answer. Watch for assertions that pass on garbage, e.g. one
that expects `false` also accepts an unparsable value.

**Instrument freely, then clean up.** Back up before adding debug output,
restore it afterwards, and check `git status` before reporting.

**Verify the way it failed.** Rerun the same command and harness. For a flaky
fix, repeated passes show absence of failure, not proof. Say so.

**Keep the loop fast, keep the full check reachable.** If every change runs
everything, add a fast default (only what the change needs) and an explicit
full mode (all targets and tests, where failures block side effects such as a
deploy). Validate the fast path cheaply, e.g. with a build-system dry run.

**Run long jobs in the background** and write their output to a log. When the
user asks, report partial results from the log.

**Report:** what was wrong, what changed, what ran and its result, what is still
unproven, and whether changes are uncommitted.
