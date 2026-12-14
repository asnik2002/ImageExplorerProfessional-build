# Follow-up candidate (parent 4d97165b3fffe52384222ef4a9c5eb3ac79a4f2d)
- Windows preview workers self-assign to a job before decode, fail closed on assignment failure, 512 MiB process/job memory, one process, parent 15 s timeout. Explicit WIC and Qt preview menu only; not a security sandbox, normal preview/OCR/metadata still in-process. No parent-death guarantee with self-owned job.
- Batch OCR: all pages of TIFF up to 200 per file, first page of other formats, up to 500 selected files, partial pages retained; progress per file and saved page count.
- EXIF literal key + value in same JSON entry; no claim of normalized numeric ISO/GPS support.
- Fresh catalogue SHA-256 run (up to 1M entries), separate report excludes prior cached-only matches, bounded displayed groups 500; point-in-time evidence only. Existing cache API retains compatibility.
- Size change invalidates OCR via trigger, hash updates optionally guard size/path.
- Backup-only quarantine intent, atomic manifest, explicit recovery using user-selected original and verified copies; no deletion of original, no destructive quarantine, no auto-purge. Recovery may retain extra copies. No claim of full power-loss durability.
- CI and manual release gates remain mandatory.