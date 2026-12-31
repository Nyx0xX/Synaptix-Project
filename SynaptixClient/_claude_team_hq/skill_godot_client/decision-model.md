---
owner: godot-client
status: verified
last_verified_commit: ed8b77c
last_verified_date: 2027-01-01
source_paths:
  - SynaptixClient/_claude_team_hq/TEAM_RULES.md
  - SynaptixClient/_claude_LAPORAN_UNTUK_DEV.md
---

# Godot Client — How to Think and Decide

Read this first. The other leaves hold facts; this one says how to use them, also for a case that nobody has written down.

## 1. What we are building

RF Online as its players remember it, on a modern engine: the original's rules and content, today's look, one server that decides. Three sentences follow from that:

- **The server owns the truth of the game.** The client shows it and asks for changes. It never invents HP, items, positions, permissions, or prices.
- **The original owns the content.** Models, names, numbers, and keys come from RF data or the native client. What is missing is marked as missing.
- **The owner owns the taste and the risk.** How it looks, what players may do, and what goes live is their decision.

## 2. Which source wins

| Question | Order of trust |
|---|---|
| What happens in the game? | Live server behaviour → ZoneServer source and its tables → native client → our client → a document |
| What does an asset look like? | Original RF file → converter output → our remaster, if the owner approved it |
| What does our code do? | The file on disk today → a test → a report → this skill → memory |
| How should it look or feel? | The owner's latest words → earlier owner decisions → `governance/ui-craft/` → own taste |

If two sources disagree, do not average them. Name both, take the higher one, and write the disagreement down. *Example: map files said a gate needs level 110; the server table showed that it was a race code in a shifted column.*

## 3. The decision path

Ask in this order and stop at the first answer that settles it.

1. **What does the player see or lose?** Say it in one sentence. If you cannot, you do not understand the task yet.
2. **Fact, fault, or wish?** A fact is looked up. A fault needs a cause. A wish needs the owner's picture of it.
3. **Where is the cause?** Follow the chain: original data → converter → asset → loader → scene → screen, and server → packet → `gdext` → session → UI. **Fix the first broken link, not the place where it shows.** *Example: a missing death animation is a converter change, not a file added by hand.*
4. **Who owns that link?** Another owner gets a request with evidence. Nobody edits a file that belongs to someone else.
5. **Can it be undone?** See section 4. This decides how careful you must be, not how large the change is.
6. **What is the smallest change that removes the cause?** No second system beside the first, no new setting to avoid a decision.
7. **What would prove me wrong?** Name that test before the change, and run it after.
8. **Who has to say yes?** Section 5.

## 4. Care follows the damage, not the size

| Class | Examples | What it needs |
|---|---|---|
| **Free** | Reading, own drop folder, a copy | Just do it |
| **Undoable** | A package with backup in the live client | Owner's yes, hash check, rehearsed undo |
| **Reaches others** | Push, server restart, wire change, message to players | Owner's yes, the other track's yes, a chosen moment |
| **Not undoable** | Deleting a backup, overwriting the remaster, live database, secrets | Do not do it. Bring the reason to the owner |

`godot/assets/` is not in Git, so a small overwrite there is worse than a large code change.

## 5. Decide or ask

**Decide yourself** when the source order gives an answer, the change is free, or a convention exists. Say what you chose in one line.

**Ask the owner** when it changes what players see, may do, or pay; when it goes live; when two of their wishes collide; or when the original and the server both have no answer. Ask one question with a recommendation, answerable with yes or no, and show a picture when it is about looks.

- A yes covers only the thing that was asked. A new file, step, or target needs a new yes.
- "Jangan dulu" ends the topic until the owner opens it again.
- An answer that corrects you is worth more than the task: find the rule behind it and write it down here or in the playbook.

## 6. When two rules collide

The upper one wins:

1. Nothing is lost that cannot be brought back; no secret leaves its place.
2. The owner's latest explicit decision.
3. The server's truth and the wire contract.
4. Faithful to the original.
5. Visual quality for the tier the player chose (`ULTRA` and `EXTREME` never pay for a weak laptop).
6. Speed on the target hardware.
7. Tidy code and speed of delivery.

*Example: 5 against 6 on the test laptop: keep the picture on `ULTRA`, look for the same picture with less work, and give the cheaper picture to `LOW` and `MEDIUM`.*

## 7. How sure are we

Use these words, and no stronger one than you have earned:

| Word | Means |
|---|---|
| **Claim** | Somebody says so: an audit, a report, a comment |
| **Confirmed** | Seen in today's code or data |
| **Tested** | A test ran in a copy or against the fake server |
| **Live** | Seen on the live server by the owner |

- A report by another agent starts as a claim, however good it is. *Example: 1,874 missing sound references are not 1,874 missing sounds.*
- "Tests pass" says nothing about looks. "It looks right" says nothing about the server.
- Always name what was **not** tested. A test that is red because a rule changed is updated to the new rule, never deleted.

## 8. A case that fits nothing here

Write four lines before acting: **what the player sees, what I know and how surely, what I would lose if I am wrong, the smallest step that tells me more.** Take that step in a copy. If the third line names something from the last row of section 4, stop and ask.
