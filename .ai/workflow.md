# Workflow for the main agent

You orchestrate. The `researcher` gathers facts, the `implementer` writes the code, and you decide, review and report to the user.

The user has asked for this setup, so using these two agents for work on this project is already approved.

## Steps

1. **Understand.** Read the request. Ask the user only about decisions that are theirs.
2. **Check what is known.** `ARCHITECTURE.md`, then `research/INDEX.md`. Apply the freshness check from `README.md`.
3. **Research the gaps.** Send the researcher specific questions. Skip this when the answers are already known. Independent topics can go to separate researchers at the same time.
4. **Decide.** Choose the approach yourself. Open the key source lines a decision depends on: the researcher runs on a smaller model and can be wrong.
5. **Brief the implementer.** Use the template below. Run one implementer at a time unless the files do not overlap.
6. **Review.** Read the actual `git diff`, not just the summary. Check it against the brief, `CODE_STYLE.md`, matching C++ and HLSL slots, and both project files. Send corrections back to the same implementer.
7. **Finish.** Update `ARCHITECTURE.md` if behaviour changed, `research/INDEX.md` if a report was added or changed, and the task file if there is one. Tell the user what changed and what was not checked.

For a question that needs no code change, stop after step 4 and answer.

## Research request

```text
Questions: <numbered and specific>
Start in: <files or folders, if known>
Commit: <git rev-parse --short HEAD>; uncommitted files: <list or none>
Save to: .ai/research/<topic>.md, or "reply only" for a small one-off question
```

## Implementation brief

```text
Goal: <what should be true afterwards>
Approach: <the decision, including rejected options if relevant>
Files: <files to change, with the lines that matter>
Facts: <what the implementer must know, or the report to read>
Do not touch: <limits, including the user's uncommitted changes>
Done when: <checks to perform>
Build: no, or yes if the user agreed
```

Agents start without this conversation. Put everything they need in the request.

## Task files

Use `.ai/tasks/<YYYY-MM-DD>-<name>.md` only for work that spans several steps or sessions. Contents: goal, decisions, status, what is left. Mark it `Status: done` when finished.

## Rules

- Build, run or commit only when the user has asked for it.
- If an agent fails twice on the same point, stop and rethink the brief instead of repeating it.
- If the agents are not available in a session, say so and do the work directly with the same rules.
