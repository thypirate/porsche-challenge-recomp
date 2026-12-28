# AGENTS.md

Guidance for coding agents (Codex, GitHub Copilot, OpenCode and others) working in this repository. `CLAUDE.md` has the
full detail: build commands, runtime facts, layout and rules. Where the two differ, `CLAUDE.md` wins. The owner's
instructions and the current task come before both.

Roles: Claude, Codex, GitHub Copilot and OpenCode can all implement. Only Claude and Codex plan and review. Only Codex
does refinement.

## What this repo is

A static-recompilation port of **Porsche Challenge (USA)** (one disc: SCUS-94187) on
[PSXRecomp](https://github.com/mstan/psxrecomp) (PolyForm Noncommercial 1.0.0). The framework is the `psxrecomp/`
submodule on the owner's fork `thypirate/psxrecomp`, branch `main`. The Syphon Filter ports
(`thypirate/syphon-filter-1-recomp`, `-2-recomp`, `-3-recomp`) are the reference for framework, feature and
packaging work, but they use another engine: none of their addresses or byte patterns apply here.

The boot EXE is a loader; the game's code (`\SRC\CAR.EXE`, `MENU.BIN`, `GAME.BIN`) is compressed on the disc and
unpacked into RAM at run time. `generate` recompiles it ahead of time. See "Packed game code" and "Feature code and
hooks" in `CLAUDE.md`.

`psxrecomp/AGENTS.md` belongs to the upstream framework author; its Beads database, `F:/` paths and build rules do
not apply here. The engineering rules in `psxrecomp/CLAUDE.md` do apply.

## Hard rules

- Never commit disc-derived or proprietary data: disc images, the BIOS, extracted or unpacked files, runtime
  dumps, `generated/`, `evidence/`, `analysis/`, build trees, zips. Never commit `scratchpad.md`, `plan.md`,
  `why.md` or `SKILL-FEEDBACK.md`. All are gitignored; keep it that way.
- Never hand-edit `generated/`. Fix the recompiler or the config instead.
- Framework fixes go only to the fork `thypirate/psxrecomp` (`main`), never upstream.
- One new branch per task, from `main`. Commit only after the owner has tested and OK'd the change. Push only when
  the owner asks. Subjects `feat: …`, `fix: …`, `chore: …`.
- Don't post issues or PRs anywhere without explicit approval.
- Evidence over inference: a finding cites an address plus a debug-server observation or disassembly reference.
  Static analysis never counts as observed execution.
- Same feel: no new effects, no AI art or upscales, no change to the handling, no official art.

## Privacy

These rules apply to every agent. Where they differ from `CLAUDE.md` or a brief, the stricter rule wins.

- **Secrets.** Do not read, print, copy or send `.env` files, key files, tokens, credentials or an agent's own login
  file. If you find a secret in the project, stop and report the file and line, never the value. If one leaks, the owner
  rotates it first: removing a commit does not unsend it.
- **Personal data.** No personal email, home folder path or absolute local path in commits, issues, PRs, kits or web
  requests. Commits use the GitHub noreply address.
- **Owner's files.** Recordings, screenshots, saves and local notes are private. Do not publish one, or quote it in a
  public place, unless the owner names it.
- **Outside services.** Do not upload project files, disc data, BIOS files, savestates or decompiled code to a website,
  converter, paste site or AI tool. The agent the owner started is the only one that reads the project.
- **Scope.** Stay in your worktree and the paths your brief names. Do not change global settings or install packages
  without asking.
- **Before a push or a release**, check the diff and the kit for the points above, and report what you checked.

## Working alongside Claude

Claude Code also works in this repo, often at the same time. To avoid stepping on each other:

- Work in your own git worktree and branch (`git worktree add ../porsche-<task>-tree -b <type>/<task> main`), with
  your own build folder inside it.
- Use your own debug port. Codex: **4750-4769**. Copilot: **4770-4779**. OpenCode: **4780-4789**. Claude uses the
  rest of 4700-4799. SF1 sessions use 4600-4699, SF2 4500-4599, SF3 43xx/44xx.
- Load the `ps1-recomp` skill from `.agents/skills/` before you start. It is a gitignored copy, so a new worktree
  needs it copied in (the brief says when it is there). Note in your report every place the skill was wrong or
  missing for this game.
- Each task comes with a brief from Claude, Codex or the owner: goal, files you own, savestates, done criteria. Don't edit
  files outside your brief; if you must, say so in your report.
- Deliverable: the diff, a short report (findings with evidence, before/after numbers, open questions) and, for
  runtime changes, a zip build for the owner to playtest. Claude or Codex reviews the diff; the owner OKs it.
- Write findings into a report file in your worktree's `analysis/<task>/`, not into the shared `scratchpad.md`.
- Only kill processes you started. Run the game muted and with the controller blocked (see `CLAUDE.md`).
