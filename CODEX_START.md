# Agent entry point

1. Read AGENTS.md before editing, then docs/PROJECT_SPEC.md and docs/DECISIONS.md.
2. Check git status, repository-local identity, current branch and remote. Preserve unrelated work.
3. Read docs/PROVENANCE.md and docs/REFERENCE_ANALYSIS.md before consulting or reusing references. Source snapshots belong outside this repository.
4. Read docs/SECURITY.md and docs/OPEN_QUESTIONS.md before changing security, protocol, storage, GPIO or administration behavior.
5. Select only the authorized milestone from docs/ROADMAP.md. The maintainer subsequently authorized autonomous incremental implementation through completion; keep unresolved evidence and final-review items in docs/OPEN_QUESTIONS.md. Review contracts and validation before implementation.
6. State objective, evidence, acceptance criteria and limitations; make small commits, validate and update documents together.

The first foundation PR has been implemented and integrated; consult docs/IMPLEMENTATION_STATUS.md and current PR state before choosing the next increment. Reference branch names are mutable; use the full SHA inventory, never silently follow a branch tip. No reference is a substitute for authorized hardware evidence.

Status vocabulary: **Accepted** = maintainer requirement; **Proposed** = design awaiting validation; **Verified** = evidence inspected at a pinned source; **Assumption** = explicit unverified premise; **Open** = unresolved question; **Blocker** = condition preventing a specified gate. Code inspection findings are not hardware results.
