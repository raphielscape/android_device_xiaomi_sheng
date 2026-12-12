# Project workflow

- Development builds only. Leave the current AVB signing configuration unchanged; do not propose alternate bootloader keys for this Xiaomi device.

- Start with the reported failure and relevant tracked files. Batch related reads. Stop exploring when you have enough evidence to act. Skip extracted firmware, artifacts, and archived logs unless the task needs them.
- Search the web instead of guessing when a fact is uncertain, current, or not established by the project. Prefer primary sources and open them directly before relying on search summaries.
- Do small fixes directly. Plan changes that span interfaces or partitions in verifiable steps. Reproduce a reported failure only if the cause is unclear. Fix the root cause and leave unrelated files alone.
- Do not reread unchanged material or restart completed investigation after a handoff. If output was incomplete or a patch anchor is stale, read only the range needed to continue. Check delayed review findings against the current code and discard stale findings.
- Do not repeat a failed command without a changed input, a new hypothesis, or evidence that the failure was temporary. Check required build inputs before starting a build. If an input is unavailable, report it and run the checks that are available.
- Run the narrowest check that exercises the change. For docs, run `python3 tools/check_sheng_docs.py`. For the GATT actor, run `python3 tools/test_sheng_stylus_actor.py` with a host JDK. Use full ROM builds for image or cross-partition changes. Flash only when asked.
- Do not rerun a passing check unless the checked files, inputs, or environment changed. Stop when the requested result and its required checks are complete.
- Do not add unsolicited provenance notes, evidence inventories, routine check logs, or knowledge-cutoff disclaimers to guides or replies. Keep required citations, license notices, and build and flash verification inputs intact. Report the result, required check outcomes, and material blockers once.
