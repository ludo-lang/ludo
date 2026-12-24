# Domain Docs

How the engineering skills should consume this repo's domain documentation when exploring the codebase.

## Before exploring, read these

- **`GLOSSARY.md`** at your worktree's root, or
- **`GLOSSARY-MAP.md`** at your worktree's root if it exists — it points at one `GLOSSARY.md` per context. Read each one relevant to the topic.
- **`docs/adr/`** — read ADRs that touch the area you're about to work in. In multi-context repos, also check `src/<context>/docs/adr/` for context-scoped decisions.

If any of these files don't exist, **proceed silently**. Don't flag their absence; don't suggest creating them upfront. The `/domain-modeling` skill (reached via `/grill-with-docs` and `/improve-codebase-architecture`) creates them lazily when terms or decisions actually get resolved.

## File structure

Single-context repo (most repos):

```
/
├── GLOSSARY.md
├── docs/adr/
│   ├── 0001-event-sourced-orders.md
│   └── 0002-postgres-for-write-model.md
└── src/
```

Multi-context repo (presence of `GLOSSARY-MAP.md` at the root):

```
/
├── GLOSSARY-MAP.md
├── docs/adr/                          ← system-wide decisions
└── src/
    ├── ordering/
    │   ├── GLOSSARY.md
    │   └── docs/adr/                  ← context-specific decisions
    └── billing/
        ├── GLOSSARY.md
        └── docs/adr/
```

## Use the glossary's vocabulary

When your output names a domain concept (in an issue title, a refactor proposal, a hypothesis, a test name), use the term as defined in `GLOSSARY.md`. Don't drift to synonyms the glossary explicitly avoids.

If the concept you need isn't in the glossary yet, that's a signal — either you're inventing language the project doesn't use (reconsider) or there's a real gap (note it for `/domain-modeling`).

## When you amend an ADR, stamp the one you amended

An ADR is an immutable record: **never rewrite the prose of an earlier ADR to match a later decision.** The record has to keep saying what was believed and when, because *that this was thought and then corrected* is itself the finding.

But an unstamped ADR is worse than a wrong one — a reader (human or agent) meets the superseded text with no signal that it moved, which is the stale-docs failure mode this project has evidence for. So whenever a new ADR changes, narrows, corrects or overrides any part of an earlier one, **add one line directly under the earlier ADR's front matter and change nothing else**:

```markdown
---
status: accepted
---

> **Amended by [ADR-0007](0007-the-audio-facade-surface.md):** the raw sample push's
> justification is corrected — the caller-authored clip, not the push, is the pixel
> array's analogue.

# The original title stays exactly as it was
```

Rules for the stamp: it is a **forward pointer with a one-clause gist**, never a summary of the new decision; multiple amendments **accumulate as separate lines** in date order rather than being merged; and it goes in the **same commit as the amending ADR**, so the two never disagree in the tree. The amending ADR carries the full argument, including what the earlier one got wrong and why.

### The convention has failed silently, so each spec chapter re-checks its own sources

Two ADRs skipped their stamps without anything noticing ([#72](https://github.com/ludo-lang/ludo/issues/72)), which means the rule depends on the author remembering. Rather than one corpus-wide audit, **a spec chapter checks the stamps on the ADRs it covers before transcribing them**, and records the result in its `coverage/` file. Chapters 2–8 discharge the audit incrementally over the ADRs that matter, which are the ones a chapter is about to turn into normative text.

The check is two-directional, and both directions have produced findings:

- **Missing stamps** — an ADR that changes, narrows or corrects one of your sources without stamping it. Add the stamp retroactively; it is additive metadata, not prose, so the immutability rule is not in tension with it.
- **Stamps not owed** — a later ADR that only *cites* your source as precedent, or that retracts its own misapplication of the source's rule. No stamp. Record the withdrawal so the next author doesn't re-derive it. (ADR-0026 *confirms* ADR-0025 §6; ADR-0043 §4's "that cut was wrong" retracts its own misreading of ADR-0017 §7, whose rule reaches only higher-order functions.)

An amendment whose target is an **issue** cannot be stamped. That is what the next section is for.

Neither can its **source** be one: a stamp names the later ADR (or spec chapter) that moved the
text, never the ticket that did the bookkeeping. When a ticket withdraws a clause because an ADR
made it untenable, the stamp names **that ADR** and the ticket goes in the stamp's prose
([#137](https://github.com/ludo-lang/ludo/issues/137)); a ticket that is genuinely the sole
authority for something belongs in `SOURCES.md` instead.

## An issue citation may not be the whole truth

The corpus cites issues and ADRs interchangeably, and [ADR-0033](../adr/0033-a-stamp-can-go-stale-and-the-companion-count-is-reconciled.md) §1 found this to be the common cause of every Tier-1 finding in the corpus audit: *a claim is checked against the issue that produced it rather than against the ADR that superseded it.* The citations are true but not always complete.

**[`docs/adr/SOURCES.md`](../adr/SOURCES.md) lists the issues that are still the sole authority for something, with no ADR** — the rows an author cannot derive without proving a negative across the whole corpus — and names, for each, what later ADRs moved. Check a source against it before transcribing the source into a spec chapter.

The two failures are siblings: a stamp tells you an ADR moved, and `SOURCES.md` tells you an issue did.

## A marked gap may not outlive its answer

There is a third sibling, and it points at the spec rather than at the corpus. A spec chapter may
write down a **marked gap** rather than block on it (ADR-0044 §8) — but the ticket that gap files
**owns the repair**. Per [ADR-0049](../adr/0049-a-marked-gap-and-its-repair-are-one-obligation.md),
resolving such a ticket is not done when its ADR lands; it is done when **the chapter text, the
chapter's `coverage/` file and the reference program no longer say the gap is open**, all in the
**same commit** as the answer.

This is the stamp rule applied to a second artifact, for the same reason: a stale normative clause
is an unstamped ADR wearing different clothes — true when written, false now, with nothing in the
text warning the reader. Agents read the spec, not the ADR graph.

So a ticket filed by a marked gap says so **in its own body from the day it is filed**: *…and
repair chapter N's clause, coverage rows and gap list.* The one thing that may split into separate
work is a large **reference-program** extension, and only with the split recorded on the map; the
clause repair never splits.

## The spec is where you read the rule, and an absorbed ADR says so

[ADR-0051](../adr/0051-the-spec-is-the-only-normative-surface-and-an-absorbed-adr-is-stamped.md)
makes a landed spec chapter the **only normative surface**. An ADR a chapter has absorbed keeps
the argument and loses the authority, and says so in a stamp of its own — same one-line mechanism
as amendment, in the chapter's commit, owed **whether or not the chapter changed the rule**:

```markdown
> **Absorbed by [spec ch6 §6.2](../spec/06-stdlib.md):** the chapter is normative; this ADR
> keeps the argument.
```

All eight chapters have landed, so **the stamp is the whole answer**: open the ADR you are about to
cite, and if it carries an absorption stamp, read the chapter instead. The `STATUS.md` bridge that
covered the interim is **deleted**
([ADR-0055](../adr/0055-absorption-has-a-complement-and-status-md-is-deleted.md) §3); do not
reinstate an index of ADR status, which is the spec's job by construction.

**Absorption has a complement.** Nine ADRs are absorbed by no chapter and never will be — ADR-0001,
ADR-0002 and ADR-0003 decide an unmandated surface the spec deliberately does not reach, and
ADR-0020, ADR-0033, ADR-0044, ADR-0046, ADR-0049 and ADR-0051 are process rules whose home is this
directory. An unstamped ADR in that list is not a missing stamp. Any *other* unstamped ADR whose
content a chapter transcribes is a defect (ADR-0055 §2).

Issue-keyed lookups are unaffected: check [`SOURCES.md`](../adr/SOURCES.md) before transcribing an
issue, as before.

## Record an induced hole in the chapter that opened it

A [hole](../../GLOSSARY.md) found by transcription is the scanner working and needs no
bookkeeping — it is a finite pass over a fixed corpus. An
**[induced hole](../../GLOSSARY.md)** — one opened by *writing a repair* rather than by
reading — is feedback, and is the only class that can diverge.

So when resolving a ticket opens a new hole, add one line to the `coverage/` file of the chapter it
lands in, naming the ticket whose repair opened it. Nothing else: the ledger answers a **trend**
question, not a per-item one. A short list across chapters means hole arrival is a throughput
problem and the answer is to keep going. A list that grows chapter over chapter means a loop — and
names the repairs driving it, which no amount of auditing would tell you.

The ledger starts with chapter 4. Chapters 1–3 are not backfilled: reconstructing cause for closed
tickets is archaeology, and a trend needs the chapters still to come.

**Chapter 4 was backfilled anyway, and that is not a precedent.** It shipped without the section and
nothing detected it ([#127](https://github.com/ludo-lang/ludo/issues/127)); chapters 5–8 all kept the
rule, so it was skipped once, at the first chapter it bound. The backfill stands on **evidence, not
cost**: ch4's coverage §8 enumerates its own repairs, written by the author in the same commit, so
cause was on record rather than reconstructed. Chapters 1–3 have no such section, so the archaeology
objection holds for them undiminished. Do not read "ch4 was cheap" as licence to backfill anything
cheap.

**The spec is complete, so the ledger now appends to closed chapters.** A repair lands in a chapter
already marked written, and its induced hole goes in that chapter's `coverage/` file all the same —
the hole lands where it lands. What is enforced is that the section **exists**, never that it is
**current**: nothing mechanical can know a repair opened a hole, because that judgement is the whole
content of the convention. A chapter carrying an empty ledger while induced holes accumulate passes
the checker. That blind spot is this rule's ADR-0051 §6 disclosure, and it is stated here rather than
left to be discovered.

## A convention here ships with a checker

The stamp rule failed silently twice ([#72](https://github.com/ludo-lang/ludo/issues/72)) because
it depended on the author remembering. Per ADR-0051 §6: **a convention added to this directory
ships with a mechanical checker, or with an explicit note saying why it cannot have one.** A rule
an agent can forget and nothing can detect is not a rule.

The first one exists: **`python3 tools/check-stamps.py`** (#97). Run it before committing an ADR.
It checks that every amendment an ADR *declares* is stamped on its target, that stamps resolve to
files that exist, that a stamp's label and link agree, and that an amendment always points
backwards. An amendment is declared by a bullet whose bolded lead names the ADR, under any heading
that contains `amend` or `stamp`.

The second one exists too: **`python3 tools/check-absorption.py`** (#126). Run it before
committing a spec chapter or an ADR that repairs one. It reads the `**Absorbed here:**` line in each
`docs/spec/coverage/NN-*.md` and checks both directions — every ADR a chapter claims carries the §4
stamp naming that chapter, and every stamp is claimed by the chapter it names. A chapter that lands
without stamping its sources is the #120 failure, and this is what would have caught it.

The third one exists: **`python3 tools/check-ledger.py`** (#127). Run it before committing a spec
chapter. It checks that every coverage file from chapter 4 on carries an induced-hole section — the
#127 failure, and what would have caught it. It is **structural only**, for the reason given above:
an empty ledger and a correct one are the same to it.

That line is **authored**, not scraped from the coverage prose, and the reason is worth keeping: the
prose source lists name absorbed and merely *reached* ADRs in one breath, and they were written when
the chapter landed, so they miss the repair ADRs a chapter absorbs later. So when a chapter absorbs
an ADR — at landing, or in a later repair like ADR-0054 into chapter 4 — **add it to that line in the
same commit**.

Both checkers are **floors**. An ADR that amends something without declaring it is invisible to the
first, and a chapter that absorbs a source it leaves off its own line is invisible to the second — that
case is the one that actually bit us (#72) and stays human, assigned to the spec chapter covering
the ADR. Its first run over the corpus produced nine findings of which one was real; the eight
false positives came from reading every reference under an amendments heading rather than the
bullet's target, which is now the rule the script applies.

This replaces, rather than adds to, the standing-audit instinct. There are **no recurring corpus
sweeps**: re-reading fifty ADRs on a cadence to usually find nothing is the re-derivation cost paid
on a timer. The corpus got one bootstrap sweep, and no more.

## Flag ADR conflicts

If your output contradicts an existing ADR, surface it explicitly rather than silently overriding:

> _Contradicts ADR-0007 (event-sourced orders) — but worth reopening because…_
