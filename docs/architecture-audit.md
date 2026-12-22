# FileSolver — Architecture Audit (Phase 0)

Date: 2026-12-15. Baseline commit: `18b117c` (branch `master`).

## 1. Baseline

| Item | Result |
|---|---|
| Toolchain | MinGW-w64 g++ 15.2.0 (UCRT, posix threads, SEH), CMake 4.2.3, Ninja, all under `C:\mingw64\bin` |
| Configure | `cmake -S . -B build -G Ninja` (Release by default) |
| Build | `cmake --build build`: builds cleanly |
| Tests | `.\build\filesolver_tests.exe`: **136 tests, 0 failed checks**; `ctest` in `build`: 1/1 passed (the whole suite is one CTest entry) |
| Warnings | `-Wall -Wextra` on `fsolve_core`: none. Only third-party warning: `miniz.c:3064: 'WIN32_LEAN_AND_MEAN' redefined` (harmless). LTO prints "serial compilation" notes. |
| Installed copy | `install_manifest.txt` points at `%LOCALAPPDATA%\FileSolver\` (`filesolver.exe`, `filesolverw.exe`, `subjects.cfg`). `filesolverw.exe` was **running** during the audit. It reads the *installed* `subjects.cfg`, so repository edits do not reach it until it is reinstalled. |

Known pre-existing issues: none that fail. The gaps listed in §5 are design gaps, not test failures.

## 2. Runtime data flow (one file)

```
main()                               src/main.cpp
 ├─ parse_args / select_mode         src/cli.cpp       (Usage|Install|Uninstall|Explain|Evaluate|Once|Watch)
 ├─ enter_background_mode            (PROCESS_MODE_BACKGROUND_BEGIN + EcoQoS)
 ├─ single-instance mutex (watch only)
 ├─ log_init(%LOCALAPPDATA%\FileSolver\filesolver.log)      src/log.cpp
 ├─ load config (exe_dir()\subjects.cfg or --config)        src/config.cpp
 ├─ downloads = cfg.downloads or FOLDERID_Downloads
 ├─ SeenCache(seen-<fnv(config text) ^ kCacheVersion>.txt)  src/seen_cache.cpp
 ├─ Sorter(cfg, cache, dry_run)                              src/sorter.cpp
 └─ --once: sort_existing(downloads)  |  watch: watch_downloads(downloads)   src/watcher.cpp
        watch: ReadDirectoryChangesW (non-recursive) → 3 s quiet period → Sorter::handle
               busy → exponential backoff (max 5 min, 40 attempts)

Sorter::handle(file)
 1. attributes: skip directory/hidden/system/temporary, "~$*", desktop.ini, partial-download extensions
 2. size 0 → Retry (Firefox placeholder)
 3. key = fnv(name, size, mtime); in SeenCache → Skipped
 4. not quiescent (open for writing) → Retry
 5. pending_moves_ hit → reuse earlier decision (no re-extraction)
 6. extract_text(file, ext)                 src/extract.cpp (+ src/process.cpp for pdftotext)
 7. Classifier::classify(folded stem, ext, folded text)    src/classifier.cpp + src/matcher.cpp
 8. no winner / decoy winner → log "keep", cache key (unless extraction Failed) → Kept
 9. dry run → log "WOULD" → Moved
10. move_into(file, root/dest)              src/mover.cpp  (MoveFileExW, no overwrite, no cross-volume copy)
11. sharing violation → remember decision in pending_moves_ → Retry; else log "moved"/"error"
```

`--explain FILE` runs steps 6–7 and prints every keyword hit. `--evaluate DIR` runs 6–7 over hand-sorted subject folders (`eval_candidates`) and reports correct, wrong and undecided counts, with precision and recall.

## 3. Modules

| Module | Real responsibility | Public API | Side effects | Tests |
|---|---|---|---|---|
| `fold` | UTF-8 → folded ASCII (lowercase, Romanian diacritics, ligatures), path ⇄ UTF-8 | `fold_append`, `fold`, `path_utf8`, `utf8_path` | none | `test_fold` |
| `matcher` | Aho-Corasick DFA, 16-bit states (**max 65 535 trie nodes**), word-edge rules, prefix patterns | `Matcher::add/build/scan` | none | `test_matcher` |
| `config` | Parses `subjects.cfg`: globals + `[CODE]` sections (dest/keep, ext, weighted keywords, `!` anchors, `name` keywords) | `parse_config`, `load_config`, `read_text_file` | reads file | `test_config` |
| `classifier` | Weighted keyword scoring; winner needs `min_score`, `min_margin` × runner-up, and an anchor hit (decoys excepted) | `Classifier::classify` → `Decision` (+ `HitInfo` explain) | none | `test_classifier`, `test_golden` (58 cases against the shipped config) |
| `process` | Runs a child (pdftotext) at idle priority in a Job Object with a memory cap, timeout and capped stdout | `run_capture` | spawns process | `test_process` |
| `extract` | Folded text: PDF (pdftotext, first 3 pages), OOXML/ODF/zip (miniz, content parts only), plain text/code, legacy Office (string scan). ANSI-safe path shim for pdftotext. | `extract_text`, `lower_ext`, helpers | temp hard link/copy for non-ANSI PDF paths | `test_extract` |
| `mover` | Move into a folder, never overwrite (`x (n).ext`), no cross-volume copy | `move_into`, `candidate_name` | creates dirs, renames | `test_mover` |
| `seen_cache` | Persistent set of "kept" verdict keys; config fingerprint invalidates everything | `SeenCache`, `fnv1a` | appends to file | `test_seen_cache` |
| `log` | Global timestamped log, rotates at 1 MB to `.old` | `log_init/log_line/log_close` | file + stdout | `test_seen_cache` |
| `sorter` | **The per-file orchestrator** (filters → cache → extract → classify → move) | `Sorter::handle` → `Outcome` | moves, cache, log | `test_sorter` |
| `watcher` | Startup scan + directory watch loop with debounce and backoff | `sort_existing`, `watch_downloads` | — | `test_watcher` |
| `evaluate` | Accuracy against hand-sorted folders; candidate file selection (skips binaries, build dirs, VCS) | `tally`, `totals`, `eval_candidates` | none | `test_evaluate` |
| `cli` | Strict argument parsing; malformed input never falls through to watch mode | `parse_args`, `select_mode` | none | `test_cli` |
| `main.cpp` | Wiring, registry autostart, stale temp cleanup, explain/evaluate printing | — | registry, files | via `test_cli` only |

`process` is the child-process runner, not the pipeline. The orchestrator is `Sorter::handle`, so new pipeline stages belong there.

## 4. Thread-safety

Everything is single-threaded: `log` uses a global `FILE*`, `SeenCache` and `Sorter::pending_moves_` are unsynchronized, and `fold_cp` uses a `thread_local` buffer. No parallelism should be added without first adding synchronization to `log`, `SeenCache` and `Sorter`. The only concurrency today is the pdftotext child process.

## 5. Observed gaps and risks

| # | Gap | Impact | Plan |
|---|---|---|---|
| G1 | A subject's `dest` is not validated: an absolute path or `..` would move files outside `root` | violates "no moves outside configured dirs" | Phase 1: reject at config load |
| G2 | Reparse points (symlinks) and cloud placeholders in Downloads are not skipped; extraction follows the link | violates the symlink policy | Phase 1: skip `REPARSE_POINT`, `OFFLINE`, `RECALL_ON_*` |
| G3 | No structured move journal (only a free-text log that rotates at 1 MB) | no reliable undo | Phase 8: append-only journal + `--undo` |
| G4 | No post-move verification | low risk (same-volume rename is atomic) | Phase 8: check that the destination exists and the source is gone |
| G5 | `Decision` has scores but no confidence or explanation fields | review queue and confidence policy need them | Phase 4/9 |
| G6 | Destination folders that do not exist are created on the first move (SABD, AN 2 Sem 2 and AN 3 are missing on disk). The config documents this as intended. | conflicts with "the disk is the source of truth" | **user decision**, see §8 |
| G7 | The matcher's 16-bit DFA caps the keyword trie at 65 535 nodes | subject profiles must not be pushed into the matcher | Phase 4: separate profile index |
| G8 | Seen-cache key = name + size + mtime, not content | fine for "already judged"; insufficient for classification caching | Phase 4: content hash + versions |
| G9 | Any edit to `subjects.cfg` resets the seen cache, so the next startup scan re-judges all of Downloads | with Desktop organization enabled, the first run will move **every** non-academic file already in Downloads | documented; run `--dry-run` first |
| G10 | Scanned PDFs produce no text → classified by name only; no OCR | expected | Phase 3 (optional OCR) |

## 6. Reuse map

| Need | Reuse |
|---|---|
| Name normalization and tokenization | `fold` |
| Filename pattern rules | `Matcher` (one small change: an optional *leading* wildcard so `*setup*` matches `ChromeSetup`) |
| Configurable categories | `config` (new `[category NAME]` section type in the same file and grammar) |
| Per-file pipeline | `Sorter::handle` (a Desktop branch after the academic verdict, not a second sorter) |
| Moving | `move_into` (unchanged) |
| Preview | existing `--dry-run` / `--explain` |
| Real-type check | `extract` already reads file prefixes: add a magic-number sniffer there |
| Folder walk for subject profiles | `evaluate::eval_candidates` (already skips binaries, build and VCS folders) |
| Accuracy measurement | `evaluate` + `--evaluate` |

## 7. Target architecture (mapped onto existing modules)

| Logical role | Implementation |
|---|---|
| Discovery | `watcher` + `Sorter::handle` filters + `seen_cache` |
| Academic context | **new `academic` module**: scans `root`, builds the AN/Semestru/subject tree, finds optional and non-standard folders, later builds subject profiles. No existing module owns this. |
| Document analysis | `extract` (+ new format adapters, signature sniffing) |
| Classification | `classifier` (academic, deterministic) → **new `categorize`** (Desktop rules: first match wins, a different algorithm from weighted scoring) → later a semantic ranker behind a provider interface |
| Organization | `mover` + destination validation in `config` |
| Verification | `log` + new journal (Phase 8) |

A single orchestrator stays: `Sorter::handle`. A file reaches the Desktop branch only when the academic classifier saw **no academic evidence**: no winner, best score below `min_score` and no anchor hit for any real subject. Electives (decoy wins) and "almost academic" files (no anchor, ties) therefore stay in Downloads for the user.

## 8. Decisions (taken and open)

1. **Missing destination folders (G6)**: kept as configured. A configured `dest` is valid even before its folder exists (created on the first move). Semantic and AI destinations must be a discovered folder or a configured `dest`. *Open for the user*: require existing folders instead.
2. **Desktop organization**: off by default (`non_academic = keep`). *User action*: run `--dry-run` before turning it on (G9).
3. **Semantic matching**: decided in favour of **local lexical TF-IDF** (no dependency, no cost, no data leaves the machine), because it measured 98.9% precision leave-one-out. Neural embeddings remain possible behind the same `SemanticIndex` interface if lexical matching proves insufficient. *Open*: a local embedding model (it would add an inference runtime).
4. **LLM**: implemented (OpenAI-compatible endpoint, which covers Ollama, LM Studio, llama.cpp and hosted APIs) but `ai_provider = none`. Remote endpoints need `ai_allow_remote = yes`. *Open for the user*: whether to enable it, and with which local model or paid provider.

## 9. Incremental plan

| Phase | Scope | Status |
|---|---|---|
| 0 | Audit, baseline (this document) | done |
| 1 | Desktop categories, dest validation (G1), reparse-point skip (G2) | done (§10) |
| 2 | `academic` scanner: dynamic tree, optional/non-standard folders, `--scan` | done (§11) |
| 3 | Extraction: RTF, Office/ODF/PDF metadata, corrupt/empty tests | done (§11) |
| 4 | Subject profiles + top-K retrieval (local TF-IDF), measured with `--evaluate` | done (§11) |
| 5 | Provider abstraction, mock, OpenAI-compatible HTTP, validated JSON, cache | done (§11), off by default |
| 6 | Semantic/AI stages in `Sorter::handle` behind the confidence policy | done (§11) |
| 7 | Corrections store, used as examples and for identical content | done (§11) |
| 8 | Journal, verification, recovery, undo, review queue, CLI | done (§11) |
| 9 | Final validation and documentation | done (§12) |

## 10. Phase 1 result (Desktop categories)

- **Config** (`config`): new globals `desktop` and `non_academic = keep|desktop` (default `keep`, so there is no behaviour change), plus `[category NAME]` sections with `dest`, `ext` (`*` allowed) and `name` patterns (leading or trailing `*`). New validation: a subject's or category's `dest` must be relative and contain no `.` or `..` component (G1). `check_folders()` refuses at startup a destination that overlaps the watched folder (no self-processing loop).
- **`categorize`** (new module, justified because it is a different algorithm from weighted scoring): first match wins, by folded name and extension.
- **`matcher`**: an optional `suffix` flag (no left word edge). The default argument keeps all existing callers unchanged.
- **`extract`**: `sniff_kind` / `file_kind` / `kind_agrees` read only the first 512 bytes. A file whose extension promises a binary format its bytes contradict is never filed.
- **`sorter`**: the Desktop branch runs only after the academic verdict and only when `no_academic_evidence()` holds: no winner, best < `min_score`, no anchor, no course extension hint. A new `Outcome::Filed`. `pending_moves_` now remembers the destination folder, so busy files retry for both kinds of move. Reparse points and cloud placeholders are skipped (G2).
- **`main`**: resolves `FOLDERID_Desktop`, runs `check_folders`; `--explain` prints the Desktop verdict even while `non_academic = keep`; `--dry-run` previews Desktop moves.
- **Tests**: 136 → 164. New: `test_categorize`, config category/validation tests, a matcher suffix test, 13 sorter tests on a temp `Downloads/Desktop/uni` workspace, golden checks of the shipped categories.
- **Limitations**: path overlap checks are lexical (they do not resolve junctions). The symbolic-link test needs Developer Mode (it is skipped otherwise; the placeholder test covers the same attribute filter). Name rules cannot tell a portable app from an installer when the name gives no hint, so it goes to `Executables`.

## 11. Phases 2–8 result

**New modules** (each justified by having no existing owner):

| Module | Role | Why new |
|---|---|---|
| `academic` | Read-only scan of `root`: years, semesters, subjects, optional groups, non-standard folders, resource types, config linkage, missing folders, fingerprint; `valid_destination`, `resolve_subject` | no module knew the folder tree |
| `semantic` | Term vectors (stemmed, stop words removed), per-file `DocCache`, `SemanticIndex` (profiles = folder documents + config keywords + corrections, subject-level idf, leave-one-out), confidence policy `judge()` | a different algorithm from keyword scoring; must not be pushed into the 16-bit matcher (G7) |
| `ai`, `json` | Provider interface, `MockProvider`, `OpenAiProvider` (WinHTTP, hard deadline via an abortable worker), prompt, strict answer validation (ids only, never paths), `AiCache` | external I/O kept apart from classification |
| `journal` | Write-ahead move journal, post-move verification, recovery, verified undo, `quick_hash` | the free-text log rotates and cannot drive undo (G3, G4) |
| `review` | `ReviewQueue` and `Corrections` (append-only, so the watcher and CLI can share them) | processing state (seen cache) is kept apart from knowledge (corrections) |
| `tsv` | Escaped TSV records, ids, timestamps | shared by the stores |
| `commands` | `--scan/--review/--accept/--reject/--journal/--undo/--correct/--corrections/--forget` | testable, keeps `main.cpp` as wiring |

**Extended**: `extract` (RTF, metadata, `kExtractorVersion`), `evaluate` (`is_skipped_dir` public, `evaluate_semantic`), `mover` (`move_into_named`), `sorter` (`SorterServices`, `Outcome::Queued`), `cli` (new modes, same strictness), `config` (semantic/AI keys; `ai_api_key` rejected).

**Orchestration**: a single orchestrator, `Sorter::handle`: correction → keywords → semantic → AI (ambiguous only) → Desktop → keep. Without services attached it behaves exactly as before (all old tests unchanged).

**Confidence policy** (`judge`):

| Situation | Action |
|---|---|
| keyword winner | move (unchanged) |
| semantic best ≥ `min_similarity`, lead ≥ `min_margin` | review "propose" (or move with `semantic_auto_move`) |
| leads too close | review "ambiguous" (+ AI pick, if enabled) |
| academic hints, no text | review "no-text" |
| nothing close, or an elective (decoy) is closest | unsorted (Desktop/keep path) |
| destination not a real or configured subject | refused |

The policy score combines similarity, lead, agreement with the keyword scores and agreement with the name. It is documented as uncalibrated.

**Cache and refresh**: per-file term vectors keyed by path + size + mtime + extractor/semantic versions; the watcher rebuilds profiles at most every 10 minutes (unchanged files come from the cache); AI answers are cached per content hash + model + profile version + candidates; suggestions record `algorithm_version()`.

## 12. Final validation

- Build: clean with `-Wall -Wextra` (only the pre-existing miniz macro warning).
- Tests: 136 at baseline → 224, all passing. They cover the scanner, extraction (RTF, metadata, corrupt/empty files), semantic ranking and policy, the journal (undo, refusal, recovery), the review queue, corrections, JSON, AI validation (invalid JSON, invented subject, path injection, HTTP 500, timeout, missing key, remote policy) against an in-process HTTP server, end-to-end pipeline runs on a temp `Downloads/Desktop/Facultate` workspace, commands and the CLI.
- End-to-end with the real `filesolver.exe` on a temp workspace (`FILESOLVER_DATA`): scan → dry-run → once → review → accept → journal → undo.
- Real-data evaluation (read-only, 726 files): keyword rules unchanged (0 wrong); semantic 98.9% precision leave-one-out, rescuing 248 of 472 undecided files with 4 wrong suggestions.
- `filesolverw.exe` builds from the same `main.cpp` (WIN32 subsystem unchanged). The installed watcher was not touched.
