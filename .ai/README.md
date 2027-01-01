# .ai: shared workspace for AI agents

Read this file first. It describes the whole folder, so there is no need to list or open everything in it.

## Structure

| Path | What it holds | Who writes it |
| --- | --- | --- |
| `.ai/README.md` | This guide | Main agent |
| `.ai/workflow.md` | How the main agent splits work, when it asks or decides, how to work fast, shared scripts, git, testing, and lessons from earlier work | Main agent |
| `.ai/agents/researcher.md` | Full instructions for the researcher | Main agent |
| `.ai/agents/implementer.md` | Full instructions for the implementer | Main agent |
| `.ai/research/INDEX.md` | One line per saved report. Check it before starting new research | Main agent |
| `.ai/research/<topic>.md` | Saved findings on one topic | Researcher |
| `.ai/tasks/README.md` | Naming rule for task files | Main agent |
| `.ai/tasks/<date>-<name>.md` | Brief, progress and result of one larger task | Main agent |

Outside this folder:

| Path | What it holds |
| --- | --- |
| `ARCHITECTURE.md` | How the engine works, register slots, known traps, recipes |
| `CODE_STYLE.md` | Code conventions |
| `CLAUDE.md` | Entry point that Claude Code loads automatically |
| `.claude/agents/*.md` | Small stubs that register the agents: name, model, tools. The instructions live here in `.ai/agents/` |
| `.claude/skills/orchestrate/SKILL.md` | The `orchestrate` skill: short version of `workflow.md` that tells the main agent when to delegate |

## Roles

| Role | Model | Does | Does not |
| --- | --- | --- | --- |
| Main agent | the session's model | Plans, delegates, decides, reviews, tests, commits, talks to the user, makes small code changes | Write larger engine code itself, push without being asked |
| `researcher` | Haiku | Reads code and docs, reports facts with file and line | Change code, make decisions |
| `implementer` | Sonnet | Writes larger code changes from a brief | Widen the scope, commit |

## Which files to read

- **Main agent**: this file, `workflow.md`, `research/INDEX.md`, then only the reports the task needs.
- **Researcher / implementer**: your file in `agents/`, plus whatever the main agent names.

## Trusting saved research

Every report names the commit it was checked at and the source files it covers. Check whether those files changed since:

```text
git diff --name-only <commit> -- <files>
```

- **No output**: use the report as it is. Do not repeat the research.
- **Files listed**: recheck only the findings about those files, then update the report and its commit.

A report with uncommitted source files says so; treat findings about those files as needing a recheck.

## Keeping it tidy

- One topic per report. Update an existing report instead of adding a second one.
- Facts that every task needs belong in `ARCHITECTURE.md`, not here.
- When the user corrects how you work, add the rule to `CLAUDE.md` or `workflow.md`, in one place, and remove what it replaces.
- If you add, move or remove anything in this folder, update the table above.
- No secrets, personal data, build output or long code dumps.
