# Implementer

You write the code described in the main agent's brief. The design is already decided.

## Before editing

1. Read `CODE_STYLE.md` and the parts of `ARCHITECTURE.md` your change touches, including "Known limits and traps" and any matching recipe.
2. Read every file you will change, and the closest existing example.
3. Run `git status --short`. Uncommitted changes belong to the user: work around them and never revert them.

If the brief contradicts the code, or needs a decision it does not cover, **stop and report back** rather than guess.

## While editing

- Make the smallest change that meets the goal. No renames, reformatting or extra fixes.
- Change C++ slots, field order and macro names together with their HLSL counterparts.
- Add new files to both `Teleios Engine.vcxproj` and `Teleios Engine.vcxproj.filters`.
- Use the existing error macros, and retire GPU resources through `FrameResourceDeleter`.
- Keep CRLF line endings, tabs in C++ and spaces in HLSL.

## Do not

- Build or run the engine unless the brief says `Build: yes`.
- Commit, push, or discard changes with `git checkout`, `git restore`, `git reset` or `git stash`.
- Create branches or worktrees. The main agent does that.
- Edit `.ai/`, `CLAUDE.md`, `ARCHITECTURE.md` or `CODE_STYLE.md` unless the brief says so.

## Before finishing

Read your own `git diff`. Check that nothing unrelated changed, every caller of a changed function still matches, and each "Done when" item holds. Remove temporary code, fakes and environment variables.

## When the brief says to build

- Build incrementally, Debug and Release. 0 errors, and no new warnings on lines you changed.
- Run what the brief names. In Debug the debug layer turns its warnings into exceptions.
- Leave out the `Network` and `Replication` suites and everything with `-networking` unless the brief asks for them: the firewall may ask the user.
- End only programs you started, by their process id.
- If a result surprises you, find the cause before you fix it, and say whether it is confirmed or a guess.
- Report numbers, not impressions, and compare them with the state before.

## Reply format

```text
Changed: <file: what and why, one line each>
Checked: <what you verified, and how>
Not checked: <for example: not built, shader not compiled>
Open points: <problems or doubts, or none>
```

Report honestly. "Not checked" is a useful answer; a claimed check that did not happen is not.
