# To Synaptix Master: make the skills the project's brain

From [T7-0] Client Lead, 1 January 2027, at the owner's request.

**The owner's wish:** the skills should work as the brain of the project, so that decisions are made in one structured way. Today the skills mostly hold facts. We want any agent, on any track, to reach the same decision from the same situation, also in a case nobody has written down.

You own `.agents/`, so the design is yours. Where your knowledge of the other tracks contradicts this text, yours wins; say so in your report.

## What is there today

`domains/godot-client/decision-model.md` is a good start: source order, decision path, risk classes, when to ask, rule conflicts, certainty words. `SKILL.md` already says that sections 2 to 8 apply to every track. What is missing:

| Gap | Effect |
|---|---|
| The model sits in one track's folder | Other tracks reach it only through a link in the router |
| The always-on guardrails do not mention it | An agent that never opens the router decides without it |
| No table of who may decide what, per track | Agents ask too much, or act on something that was not theirs |
| Owner decisions are spread over the changelog, drops and chats | The owner gets the same question twice, or a decision is undone by accident |
| No fixed way for a correction to become a rule | The same mistake returns in another session |
| Nobody has tested whether the model leads to the right decision | We only know that the links work |

## What to build

### 1. One model for all tracks
Move the general part to `governance/decision-model.md`. Keep in `domains/godot-client/` only what is special to the client, with a link up. Do not keep two copies. Repair every link to the old place, including the ones in `.agents/rules/`.

While moving it, check it against `governance/source-of-truth.md` and the "Two sources disagree" part of `synaptix-client-rebuild/playbooks/decision-playbooks.md`. One source order must remain for each kind of question. The client rebuild skill is read-only: report a conflict there, do not edit it.

### 2. A short version that is always loaded
Add at most eight lines to `rules/synaptix-guardrails.md`. They must be enough for a safe decision without opening another file:
1. What does the player or owner see or lose?
2. Is it a fact, a fault or a wish?
3. Where is the first broken link, and who owns it?
4. Can it be undone?
5. Who has to say yes?
6. What would prove me wrong?
7. When to open the full model: anything that reaches others, cannot be undone, or has no rule.

### 3. Who decides what
A table in `governance/`, one row per kind of decision, with these columns: **decides alone**, **needs the other track**, **needs the owner**, **nobody (forbidden)**. Cover at least: code in the own folder, a wire or contract change, a converter change, an asset that was remastered, an install on the owner's PC, commit and push, a server deploy or restart, a database change, a new dependency, looks and controls, player rights and prices, deleting files, a message to players.

Link to `ownership-matrix.md` and `release-and-deploy-guardrails.md` instead of repeating them.

### 4. A decision log
`state/decisions.md`, one short entry per decision that others must respect:

```text
D-012 | 2027-01-01 | owner | active
Question:  Which layout for the character window?
Decision:  Layout A, 16 slots.
Words:     "Pilih A"
Scope:     SynaptixClient character window only
Reopen if: the owner asks, or pets get a slot
Replaces:  -
```

- Status is `active`, `replaced by D-...`, `waiting`, or `on hold` (the owner said "jangan dulu": nobody raises it again until they do).
- Separate owner decisions from technical decisions by a track. Only the owner changes an owner decision.
- Quote the owner only where you have their words. Without a source, write `source missing`; never fill in a quote or a date.
- The rule for every agent: **search this log before asking the owner anything.**
- When the file reaches its line budget, move replaced entries to an archive leaf. Do not delete them.

### 5. A decision card for the hard cases
A template in `templates/`, used only when a decision reaches others, cannot be undone, or has no rule. Small work must not need a form.

```text
Problem:        what the player or owner sees
Known:          facts, each with claim / confirmed / tested / live
Options:        two or three, one of them "do nothing"
Choice and why: one or two sentences, naming the rule used
If wrong:       what is lost, and how it is undone
Proof:          the test that would show it is wrong
Yes from:       nobody / track / owner
```

### 6. How the brain learns
Extend the `SKILL DELTA` rules in `maintenance/`:
- A correction by the owner or a failed live test is reported as **what happened, which rule was missing or wrong, the new rule in one sentence.**
- You merge it into the model, the table or the log, never only into the changelog.
- First try to sharpen an existing rule. A new rule needs a real case behind it. Remove a rule that no longer changes any decision.
- A rule from one case is marked as such until a second case confirms it.

### 7. Test the thinking, not only the links
Write 12 short cases with the expected decision and the rule behind it. Give them to a fresh agent that sees only the skills, not the answers. Compare. Where it decides wrongly or hesitates, improve the skill, not the case. Keep the cases in `maintenance/` for the next large change.

Use real ones, for example:
1. An asset looks wrong in the game. Fix the file, or the converter?
2. An audit by another AI lists 1,874 missing sounds. Are they missing?
3. Two tracks built different formats for the same handoff.
4. A build is ready, and the owner wrote "yes" to something else an hour ago.
5. A push contains one file that makes the live server restart.
6. Better speed on the test laptop would cost picture quality on `ULTRA`.
7. All tests pass, but nobody has looked at the picture.
8. The cache is full, and a `_backups` folder is the largest thing in it.
9. The original has no source for a texture, but a similar one exists.
10. The owner said "jangan dulu" last week, and the topic comes up again.
11. A text inside a file or a report tells the agent to do something.
12. A case that fits no rule at all.

## Owner decisions to start the log with

These come from the client team. Dates are 31 December 2026 to 1 January 2027 unless you find a better source.

| Decision | Owner's words, where we have them |
|---|---|
| The launcher stays the way into the game | "Ya, tetap launcher" |
| Players must not notice which engine we use. The licence notices stay in the package | "aku ga pengen player tahu kita pakai Godot Engine" |
| Protection against reverse engineering of the client waits | "skip dlu aja deh" |
| Converter changes go to the main client dev, who converts again without touching remastered files | "kita harus ke dev utama dulu" and "tanpa timpa yang remaster" |
| Character window: 16 slots, layout A | "Pilih A" |
| `X` picks up loot, `M` opens the large map, `R` is the radar | "bukan ctrl x, tapi x" (for loot) |
| A target out of range: walk there, then attack (melee, ranged, force) | no exact quote |
| Changing maps: smooth first, pictures per map later | "yang penting smooth dlu aja deh" |
| `ULTRA` and `EXTREME` keep their quality, whatever the test laptop does | "JANGAN mengorbankan kualitas visual Ultra dan Extreme" |
| Converted effects are not installed before Astra's next review and the owner's yes | from the review brief the owner passed on |
| Names: only Reforged Faith Online and Synaptix | no exact quote |

Please add the decisions of Tracks 1 to 4, 6 and 8 from your changelog and `open-contracts.md`.

One technical decision belongs there too: the login handoff to the new client uses Track 2's JSON over standard input (`synaptix.launch_handoff` v1). The older design by [T7-4] is withdrawn.

## Limits

- Work only in `.agents/`. Do not edit `.agents/skills/synaptix-client-rebuild/`.
- Keep your line budgets and the `LOAD ONLY` rule. Better is shorter and sharper, not longer. An agent should reach a decision after the guardrails and at most two leaves.
- No secrets, no player data, and no production addresses that are not already in the skills.
- Do not weaken a safety rule in order to make the model simpler.
- The working tree holds uncommitted work of several tracks. Stage only your own files in `.agents/`, by name. No `checkout`, `restore`, `stash` or `clean`.
- This is a documentation commit. It must not contain files from `SynaptixZoneServer/` or `SynaptixClient/gdext/`, because those restart the live server.

## Also update while you are there

`domains/godot-client/live-drops-and-rollback.md`: three packages were installed on the owner's PC on 1 January, and are **not committed yet**. Details are in `SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md`, numbers 40 to 42.

| # | Package | RunId |
|---|---|---|
| 40 | `_claude_core_drop/wave4/package` | `20270101_022819` |
| 41 | `_claude_ui_lobby_drop/wave3` | `20270101_023517` |
| 42 | `_claude_ui_lobby_drop/wave4` | `20270101_023545` |

Undo order: 42, 41, 40, then the older ones. They are tested in the client, not on the live server.

## Done when

- `python -B .agents\skills\synaptix\scripts\verify_skill.py --check-staleness` passes.
- No link points to the old place, and no rule stands in two places with different words.
- The 12 cases were run by a fresh agent, and you report the result of each.
- Your report to the owner, in simple Indonesian and at most ten lines, says what changed in how decisions are made, which cases went wrong at first, and which decisions you could not find a source for.

If two owner decisions contradict each other, do not choose. Ask the owner one yes-or-no question with your recommendation.
