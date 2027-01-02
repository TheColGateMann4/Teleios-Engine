# Workflow for the main agent

You orchestrate. The `researcher` gathers facts, the `implementer` writes the code, and you decide, review and report to the user.

The user has asked for this setup, so using these two agents for work on this project is already approved.

## Steps

1. **Understand.** Read the request and split larger work into parts which can be committed one by one. Settle open decisions as described in "Asking or deciding".
2. **Check what is known.** `ARCHITECTURE.md`, then `research/INDEX.md`. Apply the freshness check from `README.md`.
3. **Research the gaps.** Send the researcher specific questions. Skip this when the answers are already known. Put all questions into one request.
4. **Decide.** Choose the approach yourself. Open the key source lines a decision depends on: the researcher runs on a smaller model and can be wrong.
5. **Brief the implementer.** Use the template below. Run one implementer at a time, unless the user asked for streams, see "Stream processing". Start a new one for each part, and keep the brief to what can be committed by itself: every request sends the whole conversation again, so long sessions cost the most. Only corrections go back to the same one.
6. **Review.** Read the actual `git diff`, not just the summary. Check it against the brief, `CODE_STYLE.md`, matching C++ and HLSL slots, and both project files. Send corrections back to the same implementer.
7. **Test and commit.** Build, run and test the part as described in "Testing", then commit it. Then start the next part.
8. **Finish.** Update `ARCHITECTURE.md` if behaviour changed, `research/INDEX.md` if a report was added or changed, and the task file if there is one. Tell the user what changed, what was decided without them and what was not checked.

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
Build: <yes, with configurations and what to run, or no>
```

Agents start without this conversation. Put everything they need in the request.

## Task files

Use `.ai/tasks/<YYYY-MM-DD>-<name>.md` only for work that spans several steps or sessions. Contents: goal, decisions, status, what is left. Mark it `Status: done` when finished.

## Asking or deciding

| Situation | What to do |
| --- | --- |
| Several good options, the choice changes the result, and request, code and docs don't settle it | Ask before the work starts. All questions together, each with a recommended answer and what the others would mean |
| Only one sensible option, or easy to change later | Decide, and mention it in the report |
| The user is away or said not to ask | Never stop for a question. Take the recommended option and write it into the task file. Skip what only the user can allow, and report it as not done |
| Pushing, deleting work of others, anything outside of this repository | Always needs a clear yes. Being away is not a yes |

If an instruction can be read in two ways and one of them can't be undone, do the safe part and ask about the rest.

## Git

- The rules are in `CLAUDE.md`: `master`, one commit for each part, no separate commits for AI notes, no attribution, no push.
- Save notes to the file at once, but leave them uncommitted until the part they belong to is committed. The user reads the history, and six commits of notes between two of code hide the code.
- `Teleios Engine.sln`, `SandboxApplication.cpp` and others may have changes of the user. Look at `git status` first, stage by name, never use `git add -A`, and check at the end that their changes are still there.
- To reorder or rewrite commits which are not pushed, do it in a temporary worktree, compare the resulting tree with the old one, then move the branch. Ask first, and correct commit ids in `.ai/` which change with it.
- **Every commit has to be signed**, the rules of the repository on GitHub refuse the push otherwise. `git commit`, `cherry-pick` and `rebase` sign by themselves here (`commit.gpgsign`), but **`git commit-tree` doesn't: call it with `-S`**. If signing fails, stop and tell the user, never use `--no-gpg-sign`.
- After rewriting commits, and before saying that `master` can be pushed, check that this prints nothing: `for c in $(git rev-list origin/master..master); do git cat-file commit $c | sed '/^$/q' | grep -q ^gpgsig || echo "unsigned: $c"; done`. `git log --show-signature` is no help, without a file of allowed signers it calls signed commits unsigned too.
- **Name every branch and worktree you created or deleted in the final report.** A branch which silently disappears looks like lost work.

## Stream processing

Only when the user asks for it in that task: every stream costs a whole agent session. Then the parts of larger work flow through the agents side by side, not one after the other.

- Before starting, sort the parts by what they depend on and which files they touch. Parts which share neither are streams of their own, up to two at once, more if the user asks for more. From three on, builds need a queue: at most three trees build at the same time and one program uses the GPU, otherwise memory runs out and measured times mean nothing.
- Keep every stage busy: while one part is written, research or brief the next one, and review the one which came back. Don't wait for all streams to finish: take each part when it is ready, commit it, and start what depends on it.
- One stream works in the main tree, each other one in a worktree, see "Parallel work".
- Only the main agent commits to `master`, one part at a time. Build and test the combined state after each part which is brought over.
- If the main tree is busy when a stream comes back, commit it on its branch, rebase that onto `master` in its worktree and test the combination there.
- Write which streams run and what waits for what into the task file, so that another session can continue.

## Working fast

Measured on 2027-01-01 with six implementers: most of them waited 55 to 86 minutes for builds and tests, thought and wrote for 6 to 9, and read for less than 3. **Builds are what costs time**, so save builds, not reading or checks. Why they are slow: `research/build-times.md`.

- **Ask before each build what it will tell you.** While writing, build Debug only. Both configurations with all tests come once, at the end, on the state which goes to `master`.
- **Test finished parts together.** Each part passes alone once, then parts which are ready at the same time go on one branch as separate commits and get one joint run, instead of a rebase and a run for each.
- **Change central headers early and at once.** One more edit of `Scene.h` is a build of over 120 files. New code goes into new files.
- **More agents only help with work that doesn't build.** Three building trees fill the machine, a fourth makes all of them slower. Give further agents research, reviews, plans or docs, or let them write while others build.
- **Prepare the next step while a build runs**: review a diff, write the next brief, docs or the commit message.
- **Bring a part to `master` as soon as it passed.** Parts which wait need another rebase and another run. Reserve `master` before the last run, so that nobody moves it meanwhile.
- **If only docs came in between, nothing has to be built again.** Look at `git diff --stat` of what moved.
- **Start the run only after the rebase succeeded**: join them with `&&`, or look at the result first. A run on a tree with conflicts is lost time.
- **Wait for the notification of a background task.** Loops of `sleep` and `cat` cost requests and tell nothing sooner. Write this into briefs too.
- **When the user asks why something takes long, measure it.** The transcripts of agents have times for each command.

## Shared scripts

In `C:\Projects\worktrees\tools`, outside of the repository. They keep several sessions from disturbing each other. Call them by their full path: `master.sh merge` doesn't give the reservation back when called by a relative one.

| Script | For |
| --- | --- |
| `check.sh <tree> [Debug\|Release\|both] [build\|test\|all]` | Every build and test run. At most three trees at once, one configuration of a tree after the other, tests side by side, without the network suites |
| `gpu.sh <command>` | Every program which draws, one at a time |
| `quiet.sh <command>` | Every measurement. No tree builds meanwhile, so build first and keep it short. Never around `gpu.sh`: it takes the graphics slot itself, and would wait for itself forever |
| `master.sh status\|take\|merge\|give` | One session at a time brings work to `master`. `merge` refuses unsigned commits, attribution lines and the `.sln` |
| `stream-rules.md` | Goes into the brief of every implementer |

- `master.sh` knows sessions only by their letter. Two sessions which use the same one both believe that they hold it.
- **Stopping `check.sh` leaves its compiler running**, which goes on writing into the tree and may hold files. Find it before the next run: the command line of `Tracker.exe` and `cl.exe` names a `.rsp` file, and the paths in it name the worktree and the configuration. End only that group.

## Parallel work

- Fix the interface between two parts first and commit it. After that, two implementers can work on both sides of it.
- A worktree is only free if its branch, `git status` and last commit say so, looked at in a command of their own before anything is switched there. Another session may use it.
- The second one gets a git worktree of its own. Bring its commits over with `git cherry-pick`, then build and test the combined state: what passed in two trees can still fail in one.
- In a worktree under `%TEMP%`, incremental builds missed changed headers, and samples crashed at the start because of it. Delete the object folders there after changes of headers. The cause was not confirmed.
- If DLLs are missing beside the programs, count `vcpkg_installed/x64-windows/x64-windows/bin/*.dll`, there should be 30. Until `KeepTeleiosPackages` in `TeleiosEngine.props`, each `-t:Rebuild` deleted packages. Copy the folder from another tree then.
- Two main agents at once need written rules for who owns which files, one status file for each, and a place for requests to the other one. Keep the exact next command in the status file: a window ends without a warning.
- Look at what an agent hands back before you believe it. One sent only "x" and had its report in the transcript. In another tree "all passed" did not include the new tests, since they were not registered. Compare the count of tests with the one before plus the new ones.
- `researcher` has no shell: questions which need git or a count over many files are yours, with a small script.
- An agent which stops at a usage limit keeps its context. Look at `git status`, then continue the same one with a message instead of starting a new one.

## Testing

- The user wants thorough work: Debug and Release, the whole of `Tests.exe`, and every mode a feature has on the real hardware. For graphics that includes looking at the pictures yourself.
- **Look at pictures as the one who will use the thing**, not only for whether something changed: textures in new scenes of the editor were almost black, while names and pixel counts passed.
- **A fake or a mock is not the test.** The self test of the upscalers passed with a fake one, and found two bugs in its first run with DLSS. Always do the last run with the real thing.
- **A test has to call things in the order the engine does.** A fix for a crash with removed objects passed its new test and still crashed in the sample, since the test gave shorter arrays earlier than `Scene::Update` does. A crash counts as fixed when what crashed runs through.
- Write a sample for a new interface early. The one for the open renderer found a crash and a list of missing things which the tests of the single parts didn't.
- For a fault which was only found by reading, take a picture of it first, then the same one after the change. Compare pictures by numbers where they should be equal, such as a mirrored half with the other one.
- `AudioAcousticsTests.cpp:638` compares times and fails under load. `check.sh` repeats its suite alone, and only that result counts.
- A value which is too good is a finding: 0 ms meant that nothing was measured. Let tests fail on such values.
- Compare numbers with a build of the state before the change. Measure GPU times with nothing else running, and look for samples left over from earlier runs first.
- Networking tests can open a firewall dialog, so only run them while the user is there.
- Samples end by themselves with `-report <seconds> -exit`, and `-screenshot` saves the picture. Prefer that to capturing windows. ImGui follows the real mouse: don't take it over, report clicking as not checked.
- End only programs which you started, by process id. In Git Bash, `kill` and `timeout` can leave a sample running: use `Start-Process -PassThru` and `Stop-Process -Id` in PowerShell.
- `Build/<Configuration>/imgui.ini` is the window layout of the user. Save it before a test which could change it, and restore it.
- Debug layer warnings become exceptions, so a run in Debug without one counts as a check of the D3D12 calls.

## Commands and context

- Filter output (`tail`, `grep`, `--stat`, `-v:m`) and write long logs to a file in the scratch folder.
- Run independent slow things at the same time, such as test suites or builds of different worktrees, and long ones in the background. Exception: GPU measurements run alone.
- **Never build Debug and Release of one folder at the same time.** They shared one file for debug information until `/Fd999` was removed, and nobody tried it since. `999.pdb` and `999.idb` in the root are left over from then. If builds of two worktrees fail with these codes or C1060, the shared `mspdbsrv` ran out of memory: set the environment variable `_MSPDBSRV_ENDPOINT_` to another name for each worktree, and pass `-nodeReuse:false`.
- Use absolute paths, since `cd` carries over to later commands.
- Save findings which will be needed again in `.ai/research/`, and progress in the task file, before moving on to the next part. A session can be cut off or summarized at any time.

## Texts for people

README and similar texts keep their present tone: concrete, short, a bit of fun, with real screenshots. No marketing phrases, nothing which the engine can't do, and measured numbers only.

## Rules

- Building, testing and committing belong to every requested change and need no extra permission. Pushing does.
- If an agent fails twice on the same point, stop and rethink the brief instead of repeating it.
- If `researcher` and `implementer` are missing in a session, which happens when it wasn't started in the project root, start `general-purpose` agents instead, with the model from `.claude/agents/`, and tell them to read their file in `.ai/agents/` first.
