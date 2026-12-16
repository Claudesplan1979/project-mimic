# PROJECT MIMIC

An experimental mind that is not programmed to do a job but **trained** to do
it, by observing examples, being corrected, and being rewarded. The same core
can become a storyteller, a teacher, a helper, a data organizer, a persona
that speaks as a specific person, or anything else you can show it examples of.

It is built the way an ambitious laboratory might have built it in 1979: a C
core (virtual analog neurons, memory, signal handling) under a Pascal
supervisor (the control hub, curricula, catalogs, backups), joined by one
small documented interface (`core/mimic.h`).

```
 YOU ──► hub (Pascal) ──► mimic.h ──► C core
                                       ├─ virtual analog brain   (mm_brain.c)
                                       ├─ memory systems          (mm_memory.c)
                                       ├─ decision engine         (mm_mind.c)
                                       └─ storage / training / tests (mm_store.c)
```

## Windows: run it in 4 steps (no installing)

1. On the GitHub page, click the green **Code** button, then **Download ZIP**.
2. Open your Downloads folder, right-click the ZIP and choose **Extract All...**, then **Extract**.
   (Don't run it from inside the ZIP. It needs to be extracted first.)
3. Open the extracted folder, then the **`windows`** folder.
4. Double-click **`mimichub.exe`**.

If Windows shows "Windows protected your PC", click **More info**, then
**Run anyway**. Windows says this for any program that isn't from a big publisher.

In the hub, press **P** then Enter, then **N** then Enter, to make your
first mind. Type a key and press **Enter** for every menu choice.

## Linux / macOS: build from source

```sh
make            # C core, console 'mimic', Pascal hub (needs fpc), test battery
make test       # 18 measured tests
./bin/mimichub  # the control hub
```

Without Free Pascal you still get `bin/mimic`, the plain console:

```sh
./bin/mimic new  profiles/tom.mim "Old Tom" storyteller
./bin/mimic train profiles/tom.mim training/storyteller.txt
./bin/mimic ask  profiles/tom.mim tell me a story about a dragon
./bin/mimic chat profiles/tom.mim
```

## The control hub

```
+==============================================================================+
| PROJECT MIMIC  --  CONTROL HUB 2.0                  MIMIC-79 core r2.0       |
+==============================================================================+
| PROFILE captain    IDENTITY Captain Reyes    ROLE PERSONA                    |
| ** SIMULATED PERSONA: imitation learned from recorded examples **            |
| WORDS 155  SYNAPSES 589  BEHAVIOURS 10  FACTS 9  EPISODES 16  CATEGORIES 14  |
| PREDICTION 7.5%  NOVELTY 0.37  AGE 20  OBSERVED 16  EXPERIMENTS 4  [UNSAVED] |
+------------------------------------------------------------------------------+
|  1 Converse            6 Neural diagnostics     P Profiles (open / new)      |
|  2 Train from file     7 Experiments lab        B Backups / rollback         |
|  3 Teach directly      8 Sleep (consolidate)    S Save                       |
|  4 Role, identity,     9 Self-tune (guarded)    C Curriculum (train+test)    |
|    consent, safety     E Evaluate on a test     J Journal                    |
|  5 Memory inspector    G Generate (story/text)  Q Quit                       |
+------------------------------------------------------------------------------+
```

| Key | What it does |
|---|---|
| **P** | Profiles. Each profile is one separately trained mind (`profiles/<name>.mim`). New profiles pick a role and can start from a starter pack. |
| **1** | Talk to it. `/good` `/bad` reinforce, `/fix <answer>` corrects, `/why` shows how it chose the last answer. When it doesn't know, it asks you to teach it. |
| **2** | Train from a file: stories, Q/A lessons, transcripts, data records (format in `docs/TRAINING.md`). |
| **3** | Teach one behaviour, passage or record by hand. |
| **4** | Change role or identity, record consent, curiosity on/off, safety report. |
| **5** | Memory inspector: behaviours, facts, categories, episodes, search, forget. |
| **6** | Neural diagnostics: active neurons (short-term memory), synapses, a concept's associations, an ASCII oscilloscope trace, parameters. |
| **7** | Experiments lab: habituation, conditioning, propagation, variability on an isolated bench network; CSV trial logs and `experiments/CATALOG.TXT`. |
| **8** | Sleep: consolidation (decay and prune synapses, merge duplicates, forget punished behaviour, rebuild categories). |
| **9** | Self-tune: proposes parameter changes, tests them, adopts only measured improvements. |
| **E / C** | Evaluate on a test file; run a curriculum (train, test, sleep, tune) and log the learning curve. |
| **B / J** | Versioned backups with rollback; the session journal. |

## Training it to be something

| Program | How to train it | Try |
|---|---|---|
| Storyteller | plain stories, one per paragraph | `tell me a story about a fox`, `continue` |
| Teacher | facts as sentences plus `Q:`/`A:` lessons | `what is gravity`, `explain photosynthesis`, `quiz me` |
| Helper | two-speaker transcripts (`User:` / `Helper:`) | `how do I cook rice`, `remember that ...`, `what is my name` |
| Data organizer | `@records` ... `@end`, one item per line | `categories`, `find unpaid invoices` |
| Persona | `@consent`, `@persona Name`, transcripts of that person | `who are you`, `where do you live`, anything they've talked about |
| Anything else | combine the above and use role `custom` | |

Starter packs for each are in `training/`. Learning never stops at the file:
every correction, reward and "teach me" exchange in conversation changes it too.

### Personas and real people

A persona profile takes on the person's identity: its self-model *is* that
name, and it answers in the first person from what it learned ("I live in
Valparaiso"). Two rules are part of the protected safety layer, and no
amount of training can change them:

1. Persona transcripts are **refused without a recorded consent statement**.
   For a real person, record who gave permission, when, and for what.
2. Asked sincerely whether it is real, human, or an AI, it **always tells
   the truth**: it is MIMIC imitating that person.

Note on "thinks it is them": MIMIC's identity slot holds the person's name,
and it answers about itself from their recorded facts. It has no inner
experience of being anyone; "thinks" here means "its self-model says".

## What it can and cannot do (measured, `make test`)

| Test | Result |
|---|---|
| Reworded questions it was never shown verbatim | 85.7% (12/14) |
| Unfamiliar questions correctly declined | 100% (4/4) |
| Behaviour transfer through a learned association (laptop ≈ computer) | 20/20 with spreading activation, 0/20 without |
| Next-word prediction, first to third reading of a corpus | 22.0% → 87.3% |
| Corrections needed to relearn an answer | 1 |
| Self-organised categories vs. hidden true labels | 100% purity (9 groups, 5 true kinds) |
| Retention through consolidation and save/load | no loss |

Limits, plainly: it works by statistics over what it has observed. It
recombines rather than reasons, and it generalises only through shared words,
stems and learned associations ("biggest" does not match "largest" until it has
seen them used together). Its stories are recombinations of the stories it was
fed. The 87% prediction figure on a re-read corpus is memorisation, not
understanding. More examples always help more than more cleverness.

## Project layout

```
core/       C core: mimic.h (the interface), brain, memory, mind, store, console
hub/        Pascal control hub and its binding unit
training/   starter packs, an evaluation set, curricula
tests/      the experimental test battery
docs/       ARCHITECTURE.md  TRAINING.md  EXPERIMENTS.md
windows/    ready-to-run Windows programs: mimichub.exe, mimic.dll, mimic.exe
tools/      build-windows.sh (rebuilds windows/ from Linux)
profiles/   your trained minds, journals, versioned backups (not in git)
experiments/ bench trial logs and CATALOG.TXT (not in git)
```

## Honesty labels used throughout

* **SIMULATED**: produced by software. Every neural value and every bench
  experiment in this project is simulated. No hardware is attached.
* **THEORETICAL**: a design that has not been built (the analog circuit
  boards in `docs/ARCHITECTURE.md`).
* **MEASURED**: a number produced by running this code (`make test`,
  `docs/EXPERIMENTS.md`). Never hardware measurements.
