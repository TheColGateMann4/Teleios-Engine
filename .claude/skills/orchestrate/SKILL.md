---
name: orchestrate
description: How work is delegated in Teleios Engine - larger research goes to the researcher agent, larger code changes go to the implementer agent, and the main session does the rest, plans and reviews. Use at the start of a task in this repo which needs research in many files, or changes over about 30 lines or several files of C++, HLSL or project files.
---

# Orchestrate

**If you are `researcher` or `implementer`, stop here.** Follow your own file in `.ai/agents/` and do not delegate.

The user has asked for this delegation on this project, so using these two agents needs no further approval.

## Who does what

| Work | Goes to |
| --- | --- |
| Questions which need more than about 5 files or a web search | one `researcher` |
| Code changes over about 30 lines, or in several files | one `implementer` |
| Smaller questions and code changes, planning, review, commits, docs | You |

## Steps

1. Look in `ARCHITECTURE.md` and `.ai/research/INDEX.md`. Research only what is missing, all questions in one request.
2. Decide. Ask the user first only if an important decision is really open.
3. Brief the implementer with the template in `.ai/workflow.md`. Read only the sections of that file which you need.
4. Review `git diff` and update the docs. Then test and commit on `master`, without attribution lines. Research, task notes and other AI files go into that same commit, never into commits of their own. Don't repeat checks the implementer has shown to pass. Never push without being asked.
5. Report what changed, what you decided and what was not checked.

Builds cost the most time, not reading or writing: see "Working fast" in `.ai/workflow.md` before starting them.

One implementer at a time. Run streams only when the user asks for them in that task.

If an agent type is missing, use `general-purpose` with the same model, and effort medium for the implementer. It first reads its file in `.ai/agents/`.
