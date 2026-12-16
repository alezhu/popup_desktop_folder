# Agent Rules

These rules apply to any AI agent working in this repository.

Technical knowledge about the project (overview, architecture, verified
status, known limitations) lives in `PROJECT_CONTEXT.md` — read it at the
beginning of each task, as described below.

## Project Knowledge and Agent Handoff

The project uses two mechanisms for sharing knowledge between agents:

- `PROJECT_CONTEXT.md` — persistent, shared technical knowledge about the project.
- `.agent/handoffs/` — temporary task-specific context intended to be passed between agents or sessions.

### 1. PROJECT_CONTEXT.md — Shared Technical Knowledge

`PROJECT_CONTEXT.md` is the project's collective technical memory. It must preserve important discoveries so that other agents do not have to repeat research or rediscover non-obvious implementation details.

**At the beginning of each task:**
- Read `PROJECT_CONTEXT.md` before starting work.
- Check for existing information relevant to the task.
- Verify important context against the current source code and configuration when necessary.

**During and after the task:**
- Record newly discovered technical information that may be useful to future agents.
- Update existing entries when implementation details change.
- Remove or correct outdated and invalid information.
- Keep the document concise, structured and easy to scan.

**What to record:**
- Architectural decisions and non-obvious design constraints.
- Module dependencies and interactions.
- Important implementation details not obvious from the source code.
- Technology and library limitations, quirks and workarounds.
- Build, configuration and environment-specific requirements.
- Known technical issues and their causes.
- Other discoveries that can save future agents time.

**What NOT to record:**
- Information that can be easily inferred from the source code.
- Routine task progress or implementation logs.
- Temporary debugging observations that have no lasting value.
- Duplicate information already documented elsewhere.

For extensive topics, create dedicated documentation under `docs/` and add a short summary and reference to it in `PROJECT_CONTEXT.md`.

### 2. .agent/handoffs/ — Temporary Agent Handoffs

Handoff files preserve task-specific context when work needs to be continued by another agent or in another session.

Create a handoff file when:
- A task is too large to complete in one session.
- Work is being deliberately transferred to another agent.
- An investigation or implementation has produced important intermediate results that would be expensive to reproduce.
- The task is blocked and requires further investigation.

Use descriptive filenames, for example:
- `.agent/handoffs/auth-refactoring.md`
- `.agent/handoffs/database-migration.md`

Each handoff should contain, as applicable:

1. **Task** — the original objective and expected result.
2. **Current state** — what has already been done and what remains.
3. **Technical findings** — relevant discoveries, constraints and conclusions.
4. **Decisions** — choices already made and their rationale.
5. **Files and components** — relevant source paths and their purpose.
6. **Problems and blockers** — known issues, failed approaches and unresolved questions.
7. **Next steps** — concrete actions for the next agent.

**Handoff maintenance:**
- Create or update the handoff throughout the task when important intermediate results are obtained.
- Before transferring work, ensure the handoff accurately reflects the current state.
- Clearly distinguish completed work, verified findings, assumptions and unresolved questions.
- Include enough context for another agent to continue without repeating completed investigation.
- When continuing a task, read its existing handoff before proceeding and update it as work progresses.
- Remove the handoff once the task is completed and no further continuation is expected.

### 3. General Rules

- Both mechanisms are shared across agents. Never assume that information discovered in the current session will be available to another agent unless it has been written to a shared file.
- Prefer updating existing documents rather than creating duplicate or competing sources of truth.
- Do not blindly trust old context: verify information against the current project state when relevant.
- Never store credentials, access tokens, passwords or other secrets.
- Keep persistent project knowledge separate from temporary task state.
- When a task reveals reusable technical knowledge, transfer the relevant findings from its handoff into `PROJECT_CONTEXT.md` before removing the handoff.
- Documentation must describe the actual state of the project, not an intended or assumed state.

## Commits

- One logical change per commit. Do not mix unrelated fixes, refactorings,
  formatting and documentation in a single commit.
- Split a task that contains several independent changes into separate commits.
- Commit messages are written in English, in the imperative mood, and use the
  conventional prefix used by this repository: `feat:`, `fix:`, `docs:`,
  `build:`, `chore:`, `refactor:`, `test:`.
- Keep the tree buildable at every commit.
- Never commit generated artifacts (`Debug/`, `Release/`, `x64/`, `publish/`,
  `packages/`, `*.exe`, `*.dll`, `*.aps`); they are already ignored.

## Changelog

- `CHANGELOG.md` is maintained in the Keep a Changelog format.
- Per-commit update: CHANGELOG.md is updated as needed with each change and committed together with it in the same commit (do not defer changelog maintenance until release)
- Write entries from the end user's perspective rather than the developer's:
  describe user-visible behavior, stability, or packaging changes; avoid
  internal technical details, function/variable names, compiler warning codes,
  or implementation mechanics.
- Every commit that changes behaviour, build output or the public interface
  must update `CHANGELOG.md` in the same commit.
- Unreleased work goes under `## [Unreleased]` in the matching subsection:
  `Added`, `Changed`, `Deprecated`, `Removed`, `Fixed`, `Security`.
- When a release is made, move the entries from `[Unreleased]` into a new
  `## [<version>] - <YYYY-MM-DD>` section.
- Actualization and removal of outdated entries: Outdated entries in CHANGELOG.md are removed or updated. If functionality was changed, cancelled, or reworked by subsequent changes, changelog entries are brought in line with the current system state, and outdated or meaningless items are removed
- No fixes or new logic changes in Fixed and Changed: Do not write in Fixed and Changed sections fixes for errors, improvements, or behavior changes if the functionality itself was added in this same revision (version). New functionality behavior is immediately described in Added in its final correct form. Fixed and Changed sections are intended exclusively for behavior changes or defect fixes of functionality already present in previous releases


## Releases

- A release is a separate commit that contains only release metadata: version
  bumps, the moved changelog section and release notes.
- The release commit is tagged `v<version>` (for example `v1.0.2`).
- Do not create a release commit or a tag together with regular changes (only version and changelog).

### Version

- The version has three components, `MAJOR.MINOR.PATCH` (for example `1.0.1`).
  Do not add a fourth component.
- Bump `PATCH` when the release contains only fixes.
- Bump `MINOR` when functionality is added or changed.
- Bump `MAJOR` only on an explicit instruction from the user.
- `VERSION` is the single source of truth for the project version (e.g. `1.1.0`).
  All build systems (MSBuild, CMake, NSIS installer, resource scripts) derive their
  version definitions automatically from this file.
- The About dialog dynamically pulls the application version directly from the executable's
  version resource (properties) at runtime, with fallback to `VERSION_STRING`. When releasing
  a new version, verify that the About window reflects the new release version.
- Update every place below in the same release commit:
  - `VERSION`: the single-line version string (`MAJOR.MINOR.PATCH`).
  - `CHANGELOG.md`: the new `## [<version>] - <YYYY-MM-DD>` section.
  - The `v<version>` tag on the release commit.

## Git operations

- Do not commit, amend, tag or push unless the user explicitly asks for it in
  the current request.
- Never force-push, rewrite published history or change remotes without an
  explicit request.
- When asked to commit, stage only the files that belong to the logical change.

## Build

- Build with CMake using presets:
  `cmake --preset x64-release`
  `cmake --build --preset x64-release`
  `ctest --preset x64-release`
  Available presets: `x64-release`, `x64-debug`, `x86-release`, `x86-debug`.
- Alternatively, run `build.cmd` (defaults to Debug) or `build.cmd release` to build all architectures via CMake.
- The compiler is the Microsoft Visual C++ compiler (MSVC) from Visual Studio.
- If the build fails because a running instance of the app's own executable
  holds the output file (e.g. `LNK1104` / `LNK1168`), that process may be
  terminated without asking the user, and the build retried. This does not
  count as a live GUI run and needs no confirmation.
- After a successful build, relaunch every instance that was stopped for
  the build (same executable path and arguments). Leave processes that
  were already stopped by the user untouched.

## Live GUI verification

A "live run" means exercising the built app on the user's real
desktop: launching it and sending synthetic mouse/keyboard input,
showing or minimizing the user's windows, or taking screenshots.

- **Before starting**, warn the user in the chat that a live run is
  about to begin and ask them not to touch the mouse or keyboard
  (and not to use the machine) until told it is finished. Wait for
  their confirmation — never assume the desktop is idle. If the
  user is actively working, postpone the live run or fall back to
  non-GUI verification (builds, unit tests, standalone probes).
- **After finishing** — including cleanup: stopping the test
  instance, restoring any settings or windows changed for the test,
  and removing test artifacts — explicitly tell the user the live
  run is over and they can continue working.
- If a live run is aborted or fails midway, still complete the
  cleanup and tell the user they can continue working.
