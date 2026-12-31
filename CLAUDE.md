# Teleios Engine

DirectX 12 engine in C++23, built as a static library. `Sandbox/` is the application that links it. Windows, Visual Studio 2022, x64 only.

How to build: `BUILDING.md`. Where the project is going: `ROADMAP.md`.

Read section 1 of `ARCHITECTURE.md` to find the right file, section 9 for known traps, and otherwise only the sections your task touches.

@CODE_STYLE.md
@.ai/README.md

## Agents

If you are the main session: you orchestrate. Use the `orchestrate` skill at the start of a task, send larger fact-finding to `researcher` and larger engine code changes to `implementer`. Review their work before reporting it. When the user asks for it, larger work runs as several streams at once, see "Stream processing" in [.ai/workflow.md](.ai/workflow.md).

If you are `researcher` or `implementer`: follow your own file in `.ai/agents/` instead.

## Working with the user

- **Work on `master`.** No feature branches or pull requests. A temporary branch or worktree for parallel work is fine, but bring its commits to `master` and tell the user what you made and removed.
- **Commit each finished part** by itself, in the style of [CODE_STYLE.md](CODE_STYLE.md), section 10. No `Co-Authored-By` or other attribution lines, whatever the tool suggests by default.
- **Every commit must be signed.** GitHub refuses a push to `master` with a single unsigned one. Never turn signing off; how to check is in [.ai/workflow.md](.ai/workflow.md), "Git".
- **No separate commits for AI notes.** Research, task notes and changes in `.ai/` go into the commit of the part they belong to. If there is none, collect them in one commit at the end.
- **Never push** unless the user asks for that push.
- **Ask about technical decisions** which matter when there are several good ways and the request doesn't settle them. Collect the questions, ask them together before the work starts, and recommend one answer each. Don't ask about what the code, the docs or common sense can answer.
- **Don't ask when the user said so**, for example because they are away. Take the option you would recommend, write the decision down and list it in the final report.
- More on this, and what earlier work taught us: [.ai/workflow.md](.ai/workflow.md).

## Working rules

- Use the docs above to find the right file, then read that file before editing. If the code disagrees with the docs, trust the code and update the doc.
- Check "Known limits and traps" in ARCHITECTURE.md before relying on a system. Report those problems; fix them only when asked.
- Keep changes to the requested scope. No drive-by renames, reformatting or spelling fixes.
- C++ and HLSL slots, field order and macro names must be changed together.
- Register new files in both `Teleios Engine.vcxproj` and `Teleios Engine.vcxproj.filters`.
- `Tests.exe` covers everything that needs no GPU: run it after engine changes. Rendering has no automated tests, and shaders compile only at runtime. Say plainly what was built, what was run and what was not checked.
- Ignore `Build/`, `vcpkg_installed/`, `ThirdParty/`, `CppDependOut/` and `Assets/` when searching for code.
- `Sandbox/Src/SandboxApplication.cpp` often has local scene changes. Do not revert them.
- The engine is independent of Unity: no Unity code, tools or formats. Wrap third-party libraries behind engine headers.
