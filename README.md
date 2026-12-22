# FileSolver

A small native Windows background tool. It watches **Downloads**, moves university material into the matching subject folder of your faculty tree (`AN x\Semestrul y\CODE`), and files clearly non-university files into category folders on the **Desktop** (optional). When it is unsure, it **asks** through a review queue instead of moving.

Design rule: *deterministic first, semantic when needed, AI only when it adds measurable value.*

| Stage | What decides | Moves on its own? |
|---|---|---|
| 1. Your corrections | identical content you already placed | yes (your decision) |
| 2. Keyword rules (`subjects.cfg`) | weighted keywords + course anchors | yes |
| 3. Semantic (local TF-IDF vs the documents already in each subject folder) | similarity + margin + agreement | **no**: review queue (unless `semantic_auto_move = on`) |
| 4. AI (optional, off) | an LLM picks among the semantic stage's real candidates | **never**: review queue |
| 5. Desktop categories | extension, name, real file type | yes, only with `non_academic = desktop` |
| otherwise | — | stays in Downloads |

Every move is journaled and can be undone.

## Build

Requirements: MinGW-w64 g++ ≥ 13 (tested with 15.2 UCRT), CMake ≥ 3.20 and Ninja on `PATH` (e.g. `C:\mingw64\bin`). For PDFs you also need `pdftotext` (and optionally `pdfinfo`, for titles) from Poppler or MiKTeX.

```powershell
cmake -S . -B build -G Ninja
cmake --build build
.\build\filesolver_tests.exe            # all tests (or: ctest --test-dir build)
.\build\filesolver_tests.exe pipeline   # only tests whose name contains "pipeline"
```

Outputs: `filesolver.exe` (console), `filesolverw.exe` (windowless watcher), `filesolver_tests.exe`. Builds are static (no DLLs), use `-march=native`, and link only Windows system libraries plus the vendored miniz. The tests need no network and no API key.

Install: `cmake --install build --prefix "$env:LOCALAPPDATA\FileSolver"`, then `filesolver --install` to start the watcher at login. The watcher reads the `subjects.cfg` next to its exe, so reinstall (or edit that copy) after changing the config.

## Web console

```powershell
python web\server.py        # http://127.0.0.1:8765, opens the browser (--port N, --no-browser)
```

Every command below runs from the browser, with its output streamed live and colored by verdict, plus a live view of the watcher's log. Review, journal and corrections lines get Accept / Undo / Forget buttons. Commands that move files ask for confirmation first. Uses only the Python standard library, listens on 127.0.0.1 only, and runs `build\filesolver.exe` (or `FILESOLVER_EXE`) from a fixed whitelist of commands, never through a shell.

## Commands

| Command | What it does |
|---|---|
| `filesolver` / `filesolverw` | Watch Downloads and sort new files |
| `filesolver --dry-run` | **Preview**: print every move and suggestion; changes nothing |
| `filesolver --once` | Sort what is in Downloads now, then exit |
| `--rescan` | With `--once`/`--dry-run`: forget earlier "keep" verdicts |
| `filesolver --explain FILE` | Keyword hits, verdict, Desktop category and semantic candidates for one file (no move) |
| `filesolver --evaluate DIR` | Accuracy on already-sorted subject folders, plus the semantic stage measured leave-one-out (no move) |
| `filesolver --scan` | The faculty tree as discovered (years, semesters, subjects, optionals, missing folders) and the subject profiles |
| `filesolver --review` | Suggestions waiting for you |
| `filesolver --accept ID [--to SUBJECT] [--reason TEXT]` | Move a suggested file. With `--to` another subject; that choice is remembered as a correction |
| `filesolver --reject ID [--reason TEXT]` | Close a suggestion; the file stays |
| `filesolver --journal` | Recent moves with ids |
| `filesolver --undo ID` / `--undo last` | Put a move back (only if the file is unchanged; never overwrites) |
| `filesolver --correct FILE --to SUBJECT [--reason TEXT]` | Tell FileSolver where a file really belongs: remembered, and the file is moved there if it is in Downloads or the faculty folder |
| `filesolver --corrections` / `--forget ID` | List / delete remembered corrections |
| `filesolver --install` / `--uninstall` | Login entry for `filesolverw.exe` |
| `--config FILE` | Another config (default: `subjects.cfg` next to the exe) |

`SUBJECT` is a configured code (`AF`), a discovered folder name (`Robotica`) or a relative subject path.

Data folder: `%LOCALAPPDATA%\FileSolver` (override with the `FILESOLVER_DATA` environment variable):

| File | Content |
|---|---|
| `filesolver.log` | Human-readable log (rotates at 1 MB) |
| `moves.tsv` | Write-ahead move journal (undo, recovery) |
| `review.tsv` | Review queue |
| `corrections.tsv` | Your corrections: file name, content hash, chosen subject, reason, top terms (no document text) |
| `seen-*.txt` | Files already judged (reset when the config changes) |
| `docs.tsv` | Term-vector cache of the faculty documents (so profile rebuilds only read new files) |
| `ai-cache.tsv` | AI answers already obtained (never asks twice about the same content) |

## How a file is handled

1. **Skipped**: folders, hidden/system/temporary files, symbolic links and reparse points, cloud placeholders, Office lock files, partial downloads (`.crdownload`, `.part`, …), files already judged.
2. **Waits** while the file is still being written or is locked (retried with backoff; the decision is remembered).
3. **Correction**: if you corrected identical content before, it goes where you said, provided that folder still exists.
4. **Keyword rules**: best score ≥ `min_score`, ≥ `min_margin` × runner-up, **and** a course anchor (`!`) hit. Decoys (`dest = keep`) keep electives in Downloads.
5. **Semantic stage** (`semantic = on`): only for files the keyword rules did not move (electives that a decoy caught are excluded). The document's terms (title metadata + name + text) are compared with each subject's profile. A profile is built from the documents already in the subject's folder plus its config keywords and your corrections.
   - **propose**: one subject clearly ahead → review suggestion
   - **ambiguous**: several close → review, with the candidates (and the AI's pick, if enabled)
   - **no-text**: academic hints but nothing readable (a scan) → review
   - **none** → continues to step 6
6. **Desktop** (`non_academic = desktop`): only with **no academic evidence at all**. The first matching `[category]` wins. A file whose first bytes contradict its extension stays put.
7. Everything else **stays in Downloads**.

Safety: moves never overwrite (`name (1).ext`) and never copy across drives. A non-keyword destination must be a real subject folder (or a configured `dest`). Config destinations must be relative, without `.`/`..`. FileSolver refuses to start if a destination overlaps Downloads. Each move is recorded before it happens and verified after (the destination has the same size, the source is gone). An interrupted run is settled at the next start by looking at the disk. Undo checks the recorded size and content hash first.

## The faculty folder

The tree on disk is the source of truth for semantic and AI destinations. Folder names are compared case- and diacritics-insensitively:

```
<root>\AN 1 | Anul 2 | Year 3 | An III            year
       \Semestrul 1 | Sem 2 | Semester 1          semester
          \<Subject>                              subject
       \<Subject>                                 subject with a year only
<root>\<Subject>                                  non-standard subject (no year)
any level\Optionale | Optional* | Facultativ* | Electiv*   its subfolders are optional subjects
```

To add a subject, create its folder. The semantic stage picks it up at the next profile refresh (within 10 minutes, or run `--scan`). Configured subjects whose folder does not exist yet are still valid; the folder is created on the first move.

## Configuration (`config/subjects.cfg`)

Globals (before the first section):

| Key | Default | Meaning |
|---|---|---|
| `root` | required | Faculty folder |
| `downloads` | your Downloads | Watched folder (top level only) |
| `desktop` | your Desktop | Base of the `[category]` destinations |
| `non_academic` | `keep` | `desktop`: file non-uni material into categories |
| `pdftotext`, `pdfinfo` | on PATH / next to pdftotext | PDF text and title tools |
| `min_score`, `min_margin`, `ext_weight` | 8, 1.5, 10 | Keyword decision thresholds |
| `semantic` | `off` (shipped: `on`) | Semantic stage |
| `semantic_min_similarity` | 0.20 | Best similarity needed for a suggestion |
| `semantic_min_margin` | 0.05 | Lead over the runner-up, else "ambiguous" |
| `semantic_auto_move` | `off` | Move confident semantic proposals without review |
| `semantic_docs_per_subject` | 40 | Documents read per subject folder for its profile |
| `ai_provider` | `none` | `openai`: any OpenAI-compatible `/chat/completions` server |
| `ai_endpoint`, `ai_model` | — | e.g. `http://localhost:11434/v1/chat/completions`, `llama3.1:8b` |
| `ai_api_key_env` | — | **Name** of the environment variable holding the key (`ai_api_key` is rejected) |
| `ai_allow_remote` | `no` | A non-localhost endpoint is refused unless `yes` (documents leave the machine and calls may cost money) |
| `ai_timeout_ms`, `ai_max_input_chars` | 20000, 6000 | Hard deadline and excerpt size |

Subject sections: `[CODE]` with `dest`, `ext`, `<weight> <pattern>`, `!<weight> <pattern>` (anchor), `name <weight> <pattern>`.

Category sections (tried in file order, first match wins):

```ini
[category Installers]
dest = Installers          # relative to `desktop`
ext = .exe .msi            # `ext = *` = any extension
name *setup*               # trailing * = longer words, leading * = inside a word
```

> Before turning on `non_academic = desktop`: a config edit resets the "already judged" cache, so the next start also files what is **already** in Downloads. Run `filesolver --dry-run` first.

## Extraction

| Format | How | Limits | Corrupt / scanned |
|---|---|---|---|
| PDF | `pdftotext` (first 3 pages, idle priority, job object, 20 s timeout); title, subject and keywords via `pdfinfo` | 64 KB of text | unreadable → judged by name; scanned → no text → "no-text" review if there are academic hints (no OCR) |
| DOCX/PPTX/XLSX, ODT/ODP/ODS | miniz, content parts only (+ `docProps/core.xml` / `meta.xml` metadata) | entries > 1 MB streamed; containers > 512 MB name only | invalid zip → name only |
| ZIP | entry names + text entries | as above | — |
| RTF | built-in parser (control words, `\'xx` cp1250, `\uN`) | first 4 MB | garbage → whatever text survives |
| DOC/XLS/PPT | text runs (UTF-16 and 8-bit) | first 4 MB | — |
| Text and source code (`.txt .md .c .cpp .py .java .hs .sql .html …`) | read directly | first 128 KB | — |
| Images, video, audio, binaries | not read (Desktop categories use the extension, the name and the first 512 bytes only) | — | — |

Metadata feeds only the semantic stage; the keyword scores use the same text as before.

## Measured (on the author's faculty folder, 726 files)

- **Keyword rules:** 254 correct, **0 wrong**; 472 left in Downloads (recall 35%).
- **Semantic stage, leave-one-out:** 435 proposals, 430 correct (**98.9% precision**); 35 ambiguous; 256 abstained. It rescues **248** of the 472 keyword-undecided files, with 4 wrong suggestions (generic `main.cpp` files and one slide deck). All of these are suggestions that you review.

Re-run with `filesolver --evaluate <root>` after editing keywords or thresholds.

## Limitations

- Semantic matching is lexical (stemmed TF-IDF), not neural embeddings. It needs a few documents per subject. Its score is a heuristic, not a calibrated probability.
- `--evaluate` measures only files that do belong to a subject. False suggestions on non-university documents are not measured, which is why suggestions are reviewed by default.
- No OCR. Path overlap checks are lexical (junctions are not resolved).
- The AI provider is implemented and tested against a local fake server only; no real model was called during development.

See `docs/architecture-audit.md` for the module map, decisions and risks.
