# Teleios Engine

DirectX 12 engine in C++23, built as a static library. `Sandbox/` is the application that links it. Windows, Visual Studio 2022, x64 only.

How to build: `BUILDING.md`. Where the project is going: `ROADMAP.md`.

@ARCHITECTURE.md
@CODE_STYLE.md
@.ai/README.md

## Agents

If you are the main session: you orchestrate. Use the `orchestrate` skill at the start of a task, send fact-finding to `researcher`, and send all engine code changes to `implementer`. Review their work before reporting it.

If you are `researcher` or `implementer`: follow your own file in `.ai/agents/` instead.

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
