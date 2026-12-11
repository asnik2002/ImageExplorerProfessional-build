# Code review before build — Image Explorer Professional 0.4.5

**Parent commit:** 59a6b2503fca016bf4798e28852479451abb7e81  
**Scope:** local natural-language search, EXIF filters, OCR FTS5 index, compact pHash iteration, regression tests.

## Static review

1. **SQLite compatibility.** FTS5 is optional. The database is opened even when the SQLite build lacks FTS5; OCR search falls back to parameterized LIKE. The canonical OCR text remains in the recognition_results table.
2. **Index lifecycle.** FTS5 uses an external-content table with insert/update/delete triggers. On first creation, the index is rebuilt from existing recognition results. A durable app_settings marker is written only after a successful rebuild; if startup is interrupted during the first rebuild, the next launch detects the missing marker and retries. Later application starts do not rebuild it when the table, triggers and marker are valid.
3. **Data preservation.** No existing table or column is dropped or rewritten. The FTS virtual table is additive. The existing SQLite user_version is unchanged.
4. **Query safety.** User values are bound SQL parameters. Numeric operators and metadata field names come from fixed allow-lists/regular expressions; no user-supplied SQL identifiers or operators are interpolated.
5. **Metadata search.** Camera, lens, ISO, aperture, focal length and GPS presence filters inspect JSON metadata with json_tree/json_extract; malformed metadata JSON is guarded with json_valid.
6. **Natural language.** Category and OCR intent translation is deterministic and offline. It does not claim visual AI classification. Unknown words remain ordinary search terms.
7. **Large libraries.** Similarity search now streams only compact rows with pHash using keyset pagination. It no longer loads full metadata_json rows for every indexed image.
8. **Fallback.** If FTS5 is unavailable or a query is too short for prefix matching, OCR search uses the existing LIKE path.

## Tests added

- Russian/English category and OCR-intent translation.
- Combined category + OCR + date search.
- FTS5 insert/update/delete trigger synchronization.
- Recovery after an interrupted first-time index build and LIKE fallback when FTS5 is disabled.
- Camera/lens/ISO/aperture/focal/GPS metadata filters.
- Keyset pHash pagination and root boundary.
- Query parameter binding.

## Release gate

- Python compilation and non-Qt unit tests must pass.
- Full Windows CI must pass all unit/Qt tests, Tesseract smoke test, PyInstaller one-file build and actual Qt EXE startup.
- CI must record the 10,000-row OCR search benchmark.
- Any failed Windows CI step blocks the candidate.

## Known limitations

- FTS5 prefix search is token-based; it is not a Russian morphological stemmer. Natural-language rules cover common category and intent phrases, not arbitrary speech.
- EXIF search depends on metadata actually present in the source image. GPS filters cannot find coordinates that were stripped from the file.
- The pHash search is perceptual similarity, not semantic similarity.
- Automatic animal/vehicle/scene recognition still requires a separately validated local model; these categories remain manually taggable until that stage is complete.
- Windows CI smoke tests do not replace interactive acceptance on a physical Windows 11 workstation.
