---
name: orchestrate
description: How work is delegated in Teleios Engine - research goes to the researcher agent, all code changes go to the implementer agent, and the main session plans and reviews. Use at the start of any task in this repo that needs facts about the code, D3D12 or a library, or that adds, changes, fixes or refactors C++, HLSL or project files.
---

# Orchestrate

**If you are `researcher` or `implementer`, stop here.** Follow your own file in `.ai/agents/` and do not delegate.

The user has asked for this delegation on this project, so using these two agents needs no further approval.

## Who does what

| Work | Goes to |
| --- | --- |
| Finding out how something works, where it is used, what an API requires | `researcher` |
| Any edit to C++, HLSL, `.vcxproj` or `.filters` files, however small | `implementer` |
| Planning, decisions, reviewing, final tests, commits, talking to the user | You |
| Edits to `.ai/`, `CLAUDE.md`, `ARCHITECTURE.md` and other docs | You |

Answer directly, without the researcher, when `ARCHITECTURE.md` or a current report in `.ai/research/` already has the answer.

## Steps

1. Read `.ai/workflow.md`. It has the full process and the templates for both requests.
2. Check `ARCHITECTURE.md` and `.ai/research/INDEX.md` for what is already known.
3. Send the open questions to `researcher` with the Agent tool (`subagent_type: "researcher"`).
4. Confirm the key source lines yourself, then decide on the approach. Ask the user first if important technical decisions are really open, unless they are away or said not to ask.
5. Send a complete brief to `implementer` (`subagent_type: "implementer"`). It cannot see this conversation.
6. Review the real `git diff`. Send corrections back to the same implementer. Update the docs and the research index if needed.
7. Build and test it, then commit the part on `master`, without attribution lines. Research, task notes and other AI files go into that same commit, never into commits of their own. Never push without being asked.
8. Tell the user what changed, what you decided and what was not checked.

If the user only asked a question, stop after step 4 and answer it. Do not change code.

For work of several parts, run independent parts as streams at the same time, see "Stream processing" in `.ai/workflow.md`.

If an agent type is missing, the session was probably not started in the project root. Use `general-purpose` agents with the model of the missing one, which first read their file in `.ai/agents/`.
