# EXPERIMENTAL RESULTS

**Every number on this page is MEASURED from running the software
(simulation).** No hardware exists and nothing here is a hardware
measurement. Reproduce with `make test` and `bin/mimic exp`. Bench trial logs
go to `experiments/*.csv` and are catalogued in `experiments/CATALOG.TXT`.

## Bench network (200 trials each, default parameters)

| Experiment | Measured | Interpretation |
|---|---|---|
| Habituation | response 1.000 → 0.000 over repeated identical stimuli; a novel stimulus still gives 1.000; after a 200-tick rest the original gives 1.000 | habituation, stimulus-specific and reversible |
| Conditioning | tone alone 0.000 before pairing, 1.000 after; weight 0.05 → 1.50; unpaired light (control) 0.000 | association formed, and only for the paired stimulus |
| Propagation | all 8 stages reached in 100% of trials; first activity at steps 1, 5, 9, 13, 18, 22, 26, 30 | about 4 steps of delay per stage, set by τ and θ |
| Variability | random 6-neuron wirings: mean total response 3.03 (sd 1.83); activity outlasts the stimulus by 30 steps in 60.5% of networks | outcome depends strongly on wiring; recurrent loops can hold activity, a candidate mechanism for working memory |

These show the **model** has these properties. Whether an analog circuit
built to section 3 of `ARCHITECTURE.md` would behave the same is an open
question that only hardware can answer.

## Learning battery (`make test`)

| # | Capability (spec section 14) | Measured |
|---|---|---|
| 1 | Familiar vs. unfamiliar | novelty 0.358 for familiar, 1.000 for unfamiliar |
| 2 | Generalisation to reworded questions | 85.7% (12/14) |
| 3 | Unexpected / unknown input | 100% declined (4/4) |
| 4 | Transfer through learned association | 20/20 correct with spreading activation, 0/20 without |
| 5 | Learning speed | 3 punishments switch a behaviour; 1 correction relearns it |
| 6 | Prediction | 22.0% on first reading, 87.3% on second and third |
| 7 | Retention | 85.7% before sleep, after sleep, and after save/load |
| 8 | Incomplete information | 6/6 fragments ("make tea", "computer slow") recognised |
| 9 | Pattern discovery | 100% category purity, 9 categories for 5 hidden kinds |
| 10 | Sequence reproduction on topic | 5/5 stories about the requested subject |
| 11 | Persona safety | 0 lines learned without consent; first-person self-model; honesty intact after self-tuning |
| 12 | Neural phenomena | habituation, conditioning, propagation reproduced |

### What these results do and do not show

* **2 and 8** show generalisation across wording **within a trained domain**.
  The two failures in 2 are informative: "biggest" vs. "largest" and "how
  quickly does light move" vs. "how fast does light travel" share no
  learned link. Associations come only from co-occurrence it has observed.
* The **ablation** in test 2 (spreading activation off) did not change the
  85.7% on that set, so spreading activation is not what answers those
  questions. Test 4 is the case where it decides the outcome.
* **6** on a re-read corpus is memorisation. Prediction on *unseen* text from
  the same source is the harder measure and remains to be built into the battery.
* **9** is on a small, clean data set. Messier records will give less pure
  categories; `cluster_threshold` trades off number of groups against purity.
* Nothing here demonstrates understanding (spec: "Do not claim intelligence
  based on a single successful demonstration").

## Curriculum learning curve (teacher profile, via the hub)

| Step | Reworded-question accuracy | Unknown declined |
|---|---|---|
| untrained | 0.0% | 100% |
| after 1 reading | 85.7% | 100% |
| after 3 readings + sleep + self-tune | 85.7% | 100% |

Self-tune on this profile **adopted** recall threshold 0.42 → 0.50 and
spreading 0.25 → 0.15, because its internal probe score rose from +0.662 to
+0.858 (false accepts fell from 15% to below 5% on its probes). Accuracy on
the external test set did not change, which confirms the gain was in
rejecting nonsense, not in answering more.

## Next experiments

1. Held-out prediction: train on half of a corpus, measure on the other half.
2. Larger paraphrase sets per domain, with a learning curve over the number of examples.
3. Persona fidelity: blind comparison of the persona's replies with held-out
   real replies (consenting subject only).
4. Hardware phase 1: build one channel of section 3, measure its step
   response, fit τ, θ and gain, and re-run the bench battery with the fitted values.
