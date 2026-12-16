# TRAINING MIMIC

MIMIC learns from **observation files**, from **conversation**, and from
**feedback**. This page covers all three.

## 1. Observation files

Plain UTF-8/ASCII text. One instruction or observation per line.

| Line | Meaning | What is learned |
|---|---|---|
| `# ...` | comment | nothing |
| plain text | a passage. A line ending in `.` `!` `?` is one passage; lines without an ending join the next. | word sequences (how to write or speak), facts, associations between words, one episode |
| *(blank line)* | separator; also ends a conversation | |
| `Q: ...` then `A: ...` | a lesson: question and the answer to give | a behaviour (stimulus → response), facts in the answer; quizzable |
| `Name: ...` | a transcript line (Name = 1 to 3 capitalised words) | each reply becomes the learned response to the line before it |
| `@records` ... `@end` | one data record per line (or lines starting `- `) | an episode per record, grouped into categories without labels |
| `@role <role>` | storyteller, teacher, helper, organizer, persona, custom | |
| `@name <identity>` | the name it answers to | |
| `@speaker <Name>` | who wrote the following passages ("I" and "my" refer to them) | facts about that speaker |
| `@persona <Name>` | in transcripts, only <Name>'s lines are learned as its own behaviour; sets role persona and identity <Name> | |
| `@consent <statement>` | consent record; **required** before persona lines are accepted | |

### Recipes

**Storyteller.** Feed it stories, one paragraph each. More stories make
better stories: with a dozen, it recombines sentences; with hundreds, it
starts producing new sentence combinations of its own. Stories that share
characters and settings make the output more coherent.

**Teacher.** Write facts as simple sentences (`Mars is called the red
planet.`) and lessons as `Q:`/`A:`. Then make an evaluation file with the
*same questions worded differently* and test with **E**. Students can say
`quiz me`; MIMIC keeps a Leitner box per item and asks the weakest first.

**Helper.** Transcripts:

```
User: my printer is jammed
Helper: Open the front cover, remove the stuck paper gently, then close it and print a test page.
```

**Data organizer.** `@records` blocks. Do not label them: grouping them is
its job. Then `categories`, `find <words>`.

**Persona.** 

```
@consent Jane Doe gave written permission on 2026-12-01 to imitate her speaking style for a family archive.
@persona Jane
Jane: My name is Jane and I grew up in Ohio.
Interviewer: What did you do on weekends?
Jane: We went fishing at the lake every Saturday.
```

Things the person says about themselves (`I am`, `I like`, `I live in`, `My
favorite X is`, `My name is`) become the persona's self-knowledge. Every reply
to someone else becomes how the persona responds to that kind of remark. The
more natural conversation you give it, the more it sounds like them.

## 2. Teaching in conversation

* If it doesn't know how to respond, it asks. Your next message becomes the
  answer (say `skip` to decline; a new question is never taken as an answer).
* `remember that <statement>` stores a statement. Plain statements such as
  `My name is Sam.` or `Paris is the capital of France.` are also learned as facts.
* `/fix <answer>` replaces the last answer with yours. The old behaviour is
  weakened and the new one starts strong.

## 3. Feedback

`/good` and `/bad` adjust two things: the strength of the behaviour it just
used, and how much this role trusts the *strategy* it used (learned behaviour,
facts, generated text, recalled memory). Over time each trained program
develops its own habits. A teacher learns to prefer facts and a storyteller
to prefer invention, for example.

## 4. Curricula (`.cur`)

```
eval  training/teacher_science_eval.txt
train training/teacher_science.txt 2
sleep
tune
eval  training/teacher_science_eval.txt
```

Run with **C** in the hub. Each step and score is written to the profile
journal, so the learning curve is on record.

## 5. Evaluation files

```
Q: which planet is nearest to the sun?
A: Mercury
U: what is the capital of Peru
```

`Q:`/`A:` pass if the response contains at least half of the expected content
words, or is similar enough overall. `U:` lines are things it was never taught:
they pass only if it declines. Evaluation never trains the mind.
