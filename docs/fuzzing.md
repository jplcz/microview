<!--
SPDX-FileCopyrightText: 2026 Jarosław Pelczar

SPDX-License-Identifier: BSD-2-Clause
-->

# Fuzzing

`fuzz/` holds [libFuzzer](https://llvm.org/docs/LibFuzzer.html) harnesses for everything that microview reads and
somebody else wrote, under AddressSanitizer and UndefinedBehaviorSanitizer.

| Harness | Covers | Checks beyond "no crash" |
|---|---|---|
| `fuzz_documents` | Views and themes read from JSON, which a user then clicks and types in | A theme that was read is written and read again as the same |
| `fuzz_editor` | The editor and its colouring of source code, over any text, with what a user does | The cursor stays in the text; taking everything back gives the first text |
| `fuzz_fonts` | PSF fonts and their Unicode tables | Glyphs are within the file; the table is sorted |
| `fuzz_input` | What a terminal sends: keys, the mouse, pasted text, its answers | A quiet period ends what was begun |
| `fuzz_markdown` | Markdown: laid out, drawn, links followed | There are as many lines and links as it says |
| `fuzz_terminal` | The terminal view, over what a program writes | Two halves of the output show what the whole does |

The comment at the top of each file says how its input is laid out.

## Running

```sh
CXX=clang++ scripts/run-fuzzers.sh                              # every harness, 60 s each, in parallel
CXX=clang++ scripts/run-fuzzers.sh build-fuzz 600 fuzz_editor   # one harness for 10 minutes
```

The script builds with `JPLCZ_MICROVIEW_BUILD_FUZZERS=ON` in `build-fuzz/`, starts from a copy of the seeds in
`fuzz/corpus/<harness>/`, and lists the files that made a harness fail. CI (`.github/workflows/fuzz.yml`) does the same
for 60 s if the code has changed, and for 10 minutes every week; a failed run keeps the files as `fuzz-findings`. Add
such a file to the corpus with its fix.

The corpus also runs under CTest (`Fuzz.<harness>.corpus`). With `JPLCZ_MICROVIEW_FUZZ_ENGINE=standalone` any compiler
builds the harnesses, with a main that replays files and, with `--mutations N`, N changed copies of each, always the
same ones; `JPLCZ_MICROVIEW_FUZZ_MUTATIONS` sets N for CTest.
