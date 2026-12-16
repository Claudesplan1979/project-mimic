# MIMIC ARCHITECTURE

Status labels: **[BUILT]** working code in this repository, **[SIMULATED]**
behaviour of software standing in for hardware, **[THEORETICAL]** designed
but not built.

## 1. Four things not to confuse

| | What it is | In MIMIC |
|---|---|---|
| Biological neural network | living neurons: spikes, neurotransmitters, growth, chemistry | only an inspiration; nothing here is biological |
| Analog neural circuit | op-amps, capacitors and resistors whose voltages behave like neurons | the THEORETICAL board in section 3 |
| Artificial neural network | equations describing neuron-like units, run on a computer | the virtual brain, `mm_brain.c` [BUILT, SIMULATED] |
| Modern machine learning | large models trained by gradient descent on huge datasets | not used. MIMIC learns online, by Hebbian change, counting, similarity and reinforcement |

Matching electrical behaviour would not mean a mind exists. Producing
fluent text does not either.

## 2. The 1979 design and the software split

A 1979 laboratory would have a minicomputer (PDP-11 class, 64-256 KB), a
Pascal compiler for supervision and a C compiler for speed and hardware
access, with a teletype or a glass terminal. MIMIC keeps that shape:

| Layer | Language | Responsibilities | File |
|---|---|---|---|
| Neural simulation, memory management, signal processing, sensory encoding, persistence | C | everything that touches neurons and memories | `core/*.c` |
| Interface | C header + Pascal unit | ~25 routines, plain types only, caller-owned buffers | `core/mimic.h`, `hub/mimicapi.pas` |
| Supervision, experiments, curricula, cataloging, diagnostics, backups | Pascal | everything a researcher operates | `hub/mimichub.pas` |

The hub never touches a neuron, and the core never prints a menu. All data
crosses `mimic.h`, which makes the boundary testable and keeps both sides
replaceable.

Modern tools are kept outside the core: the test battery and the build
system. Brain files are plain text so 1979 tools (an editor, `diff`) can
inspect them.

## 3. The physical brain board [THEORETICAL]

One neuron = one channel:

```
 inputs ─┬─[R_w1]─┐                         ┌──────────┐
         ├─[R_w2]─┼──►(−) OP-AMP INTEGRATOR ├─► V ──►(+) COMPARATOR ─► out (0..1)
         └─[R_wn]─┘   (feedback: C ‖ R_leak) │        (−) THRESHOLD θ
                       τ = R_leak · C        └──────────┘
 synaptic weights: digitally switched resistor ladders (memristors where available)
 habituation: a second slow RC stage that subtracts from the input gain
 noise: reverse-biased zener → amplifier, summed at the integrator input
```

Per board: 16 channels, a 16×16 crosspoint of weight ladders, and a
multiplexed 12-bit ADC sampling every channel's V and out at 1 kHz into the
minicomputer, which also sets weights through DACs. That gives the
recording architecture of spec section 4: every sample is timestamped and
tagged with the stimulus that caused it.

None of this has been built or measured. The constants in `mm_brain.c`
(τ step 0.25, θ = 0.35, gain 2.5, rails −1.0 to +1.5) are **design
targets**. When a board is characterised (phases 1-4), these constants are
what gets fitted to the measurements (phase 5, stage C), and the
bench-network experiments are what gets repeated on hardware for validation
(stage E).

## 4. The virtual brain [BUILT, SIMULATED] (`mm_brain.c`)

* **Concept neurons:** one per word or concept observed. They are created
  on first exposure, so the network grows with experience.
* **Dynamics:** `dV/dt = (−V + I_ext·hab + Σ w·out + noise)/τ`,
  `out = clamp((V−θ)·gain, 0, 1)`.
* **Plasticity:** Hebbian. Concepts co-active in one observation strengthen
  their synapse, `Δw = η(1−w)`. Sleep decays every synapse and prunes the weak.
* **Habituation:** repeated stimulation lowers a neuron's input gain, which
  recovers with time. Novelty is computed from this and from familiarity.
* **Short-term memory:** residual charge on the integrators, halved each
  turn, so recent topics stay primed.
* **Spreading activation:** active neurons recruit their neighbours. This is
  what lets "laptop" retrieve a behaviour learned about "computer" (test 4).
* **Bench network:** an isolated 16-neuron network using the same equations,
  for experiments that must not disturb learned memory (section 9).

## 5. Memory systems (`mm_memory.c`)

| Memory | Implementation | Compression / maintenance |
|---|---|---|
| Sensory | ring of the last 8 raw inputs | overwritten |
| Short-term | integrator charge in the virtual brain | decays each turn |
| Long-term episodic | episodes with text, feature vector, time, source | duplicates removed in sleep |
| Associative | stimulus → response behaviours with strength, uses, Leitner box; plus Hebbian synapses | near-duplicates merged, punished ones forgotten |
| Procedural | n-gram sequence statistics, orders 1-3, separate passage-opening context | counts, never raw text |
| Contextual | tick and source stored with every episode, behaviour and fact | |
| Semantic | subject / relation / object facts extracted from observed sentences | weak unconfirmed facts fade |
| Experimental | summaries of every bench experiment | |

Features are content-word stems (IDF-weighted) plus word bigrams. Similarity is
cosine. Categories are formed online (leader clustering), then refined with
k-means passes during sleep, and named from their heaviest words.

## 6. Learning mechanisms (spec section 6)

| Mechanism | Where |
|---|---|
| A. Observational | `mind_observe`, `mind_pair`: passages, pairs and transcripts become sequences, behaviours, facts and episodes |
| B. Associative | Hebbian synapses; spreading activation in recall |
| C. Reinforcement | `mimic_feedback` changes behaviour strength and per-role strategy values; `mimic_correct` |
| D. Unsupervised | categories found without labels; fact extraction |
| E. Temporal | sequence statistics; passage-opening vs. mid-passage structure |
| F. Predictive | next-word predicted before each word is seen; accuracy tracked |
| G. Adaptive memory | duplicates strengthen instead of piling up; sleep consolidates; corrections overwrite |

They share data: a behaviour learned from a transcript also creates synapses
(B), sequence statistics (E, F) and facts (D), and is then subject to
reinforcement (C).

## 7. The decision engine (`mm_mind.c`)

Each turn: perceive (stimulate the brain), check the safety layer, finish any
pending exchange, then let four strategies compete:

* **assoc:** reuse a learned behaviour (similarity ≥ threshold)
* **fact:** answer from semantic memory
* **generate:** produce new text from sequence memory (generate-and-test:
  several drafts, scored for topic and continuity)
* **recall:** quote the closest episode

Score = confidence × the learned value of that strategy for the current
role. Below 0.2 it asks to be taught.

**Innate reflexes.** Some fixed phrase patterns exist so a person can drive
the learner. They are wiring, not learning: `quiz me`, `tell me a story
[about X]`, `continue`, `categories`, `find X`, `remember that X`,
`tell me about X`, `tell me more`, `who are you`, and question frames such as
`what is X`, `where does X live`, `what does X like`.

## 8. Self-modification, kept separate from safety (spec section 11)

* Learned content is **data**. A brain file is never executed, and nothing
  learned can change the program.
* `mimic_self_tune` follows the loop hypothesis → controlled test → adopt
  only if better. It builds probes from its own memories (each learned
  stimulus with a word removed), plus nonsense probes it should reject,
  scores neighbouring settings of recall threshold and spreading gain, and
  adopts a change only if it scores more than 0.01 better. Only parameters in
  the bounded table in `mm_store.c` are reachable.
* The **safety record** (honest identity, consent) is not in that table, has
  no command to change it, and is checked before any learned behaviour.
* Every save first copies the previous version to `profiles/backups/`
  (10 kept). Rollback is in the hub (**B**).

## 9. Development phases (spec section 13), as they stand

| Phase | Status |
|---|---|
| 1 Artificial neuron | THEORETICAL circuit (section 3); neuron equations BUILT in software |
| 2 Connected network | SIMULATED: propagation experiment |
| 3 Adaptive connections | SIMULATED: conditioning experiment, Hebbian synapses |
| 4 Experimental recording | BUILT for simulation: CSV trial logs, catalog, experimental memory. No hardware recordings exist. |
| 5 Virtual brain | BUILT with design-target constants. **Not** fitted to hardware, because no hardware exists yet. |
| 6 Basic sensory learning | BUILT for text (the only sensor attached). Repeated patterns detected (test 1). |
| 7 Associative learning | BUILT (tests 4, 12b) |
| 8 Behavioural learning | BUILT for verbal behaviour: reusable behaviours, sequence reproduction, correction |
| 9 Adaptive intelligence | BUILT: memory + prediction + observation + reproduction in one loop |
| 10 Integrated MIMIC | BUILT as software: persistent profiles, expanding repertoire, the hub |

Robotics, cameras and audio were taken out of scope at the project
owner's request. The only sensory channel is text, but the observation
format (stimulus, response, speaker, time) is the same one a camera or
microphone front end would have to produce.
