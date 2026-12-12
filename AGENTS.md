# Project workflow

- Development builds only. Leave the current AVB signing configuration unchanged; do not propose alternate bootloader keys for this Xiaomi device.

- Start with the reported failure and relevant tracked files. Batch related reads. Stop exploring when you have enough evidence to act. Skip extracted firmware, artifacts, and archived logs unless the task needs them.
- Search the web instead of guessing when a fact is uncertain, current, or not established by the project. Prefer primary sources and open them directly before relying on search summaries.
- Do small fixes directly. Trace a failure to its cause and make the smallest complete fix. Reproduce a reported failure only if the cause is unclear. Migrate callers before removing an obsolete path. Leave unrelated files alone.
- For changes that span interfaces or partitions, define the data that crosses each boundary, who owns shared state, and how callers see failures. Plan small steps with a check for each one.
- Do not reread unchanged material or restart completed investigation after a handoff. If output was incomplete or a patch anchor is stale, read only the range needed to continue. Check delayed review findings against the current code and discard stale findings.
- Do not repeat a failed command without a changed input, a new hypothesis, or evidence that the failure was temporary. If different fixes fail the same check, identify the assumption they share and test it directly before changing more code. Check required build inputs before starting a build. If an input is unavailable, report it and run the checks that are available.
- Test observable behavior through the interface that callers use. When adding a regression test, show that it fails before the fix if there is a practical local repro. Verify behavior on the affected surface when authorized and available. Do not present a build, host fixture, or synthetic probe as proof of physical device behavior.
- Run the narrowest check that exercises the change. For docs, run `python3 tools/check_sheng_docs.py`. For the GATT actor, run `python3 tools/test_sheng_stylus_actor.py` with a host JDK. Use full ROM builds for image or cross-partition changes. Flash only when asked.
- Do not rerun a passing check unless the checked files, inputs, or environment changed. Stop when the requested result and its required checks are complete.
- Do not add unsolicited provenance notes, evidence inventories, routine check logs, or knowledge-cutoff disclaimers to guides or replies. Keep required citations, license notices, and build and flash verification inputs intact. Report the result, required check outcomes, and material blockers once.
