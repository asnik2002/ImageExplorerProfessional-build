from __future__ import annotations

from pathlib import Path


def replace_once(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise SystemExit(f"{label}: expected one patch anchor, found {count}")
    return text.replace(old, new, 1)


def apply(project: Path) -> None:
    db_path = project / "iep" / "db.py"
    text = db_path.read_text(encoding="utf-8")
    text = replace_once(
        text,
        "import json\nimport sqlite3\nimport threading\n",
        "import json\nimport sqlite3\nimport threading\nfrom datetime import datetime\n",
        "DB imports",
    )
    text = replace_once(
        text,
        "    def initialize(self) -> None:\n        with self._init_lock, self.connection() as conn:\n",
        """    def _backup_before_migration(self) -> None:
        if not self.db_path.exists() or self.db_path.stat().st_size == 0:
            return
        source = sqlite3.connect(str(self.db_path), timeout=30)
        try:
            version = int(source.execute("PRAGMA user_version").fetchone()[0])
            if version >= 1:
                return
            has_assets = source.execute(
                "SELECT 1 FROM sqlite_master WHERE type='table' AND name='assets'"
            ).fetchone()
            if not has_assets:
                return
            stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
            backup_path = self.db_path.with_name(f"{self.db_path.name}.pre_0_4_0_{stamp}.bak")
            destination = sqlite3.connect(str(backup_path))
            try:
                source.backup(destination)
            finally:
                destination.close()
        finally:
            source.close()

    def initialize(self) -> None:
        self._backup_before_migration()
        with self._init_lock, self.connection() as conn:
""",
        "DB migration backup hook",
    )

    schema_old = """                CREATE TABLE IF NOT EXISTS app_settings (
                    key TEXT PRIMARY KEY,
                    value TEXT NOT NULL
                );
                """
    schema_new = """                CREATE TABLE IF NOT EXISTS app_settings (
                    key TEXT PRIMARY KEY,
                    value TEXT NOT NULL
                );
                CREATE TABLE IF NOT EXISTS recognition_results (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    asset_id INTEGER NOT NULL,
                    source_mtime_ns INTEGER NOT NULL DEFAULT 0,
                    engine TEXT NOT NULL DEFAULT 'Tesseract',
                    language TEXT NOT NULL DEFAULT '',
                    options_json TEXT NOT NULL DEFAULT '{}',
                    text TEXT NOT NULL DEFAULT '',
                    metrics_json TEXT NOT NULL DEFAULT '{}',
                    created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
                    FOREIGN KEY(asset_id) REFERENCES assets(id) ON DELETE CASCADE
                );
                CREATE INDEX IF NOT EXISTS idx_recognition_asset_mtime
                    ON recognition_results(asset_id, source_mtime_ns, language);
                CREATE INDEX IF NOT EXISTS idx_recognition_text
                    ON recognition_results(text);
                CREATE TABLE IF NOT EXISTS recognition_regions (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    result_id INTEGER NOT NULL,
                    ordinal INTEGER NOT NULL DEFAULT 0,
                    text TEXT NOT NULL DEFAULT '',
                    confidence REAL NOT NULL DEFAULT 0,
                    left_px INTEGER NOT NULL DEFAULT 0,
                    top_px INTEGER NOT NULL DEFAULT 0,
                    width_px INTEGER NOT NULL DEFAULT 0,
                    height_px INTEGER NOT NULL DEFAULT 0,
                    block_num INTEGER NOT NULL DEFAULT 0,
                    par_num INTEGER NOT NULL DEFAULT 0,
                    line_num INTEGER NOT NULL DEFAULT 0,
                    word_num INTEGER NOT NULL DEFAULT 0,
                    FOREIGN KEY(result_id) REFERENCES recognition_results(id) ON DELETE CASCADE
                );
                CREATE INDEX IF NOT EXISTS idx_recognition_regions_result
                    ON recognition_regions(result_id, ordinal);
                CREATE TABLE IF NOT EXISTS asset_annotations (
                    asset_id INTEGER PRIMARY KEY,
                    favorite INTEGER NOT NULL DEFAULT 0,
                    rating INTEGER,
                    color_label TEXT NOT NULL DEFAULT '',
                    tags_json TEXT NOT NULL DEFAULT '[]',
                    albums_json TEXT NOT NULL DEFAULT '[]',
                    updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
                    FOREIGN KEY(asset_id) REFERENCES assets(id) ON DELETE CASCADE
                );
                PRAGMA user_version=1;
                """
    text = replace_once(text, schema_old, schema_new, "DB schema migration v1")

    methods_new = r'''    def find_missing_by_sha256(self, sha256: str, size: int) -> dict[str, Any] | None:
        if not sha256:
            return None
        with self.connection() as conn:
            row = conn.execute(
                "SELECT * FROM assets WHERE status IN ('missing','ok') AND sha256=? AND size=? ORDER BY id LIMIT 1",
                (sha256, int(size)),
            ).fetchone()
            return dict(row) if row else None

    def save_recognition_result(self, asset_id: int, source_mtime_ns: int, engine: str,
                                language: str, options: dict[str, Any], text_value: str,
                                metrics: dict[str, Any], regions: list[dict[str, Any]]) -> int:
        options_json = json.dumps(options, ensure_ascii=False, sort_keys=True, default=str)
        with self.connection() as conn:
            conn.execute(
                "DELETE FROM recognition_results WHERE asset_id=? AND source_mtime_ns=? AND language=? AND options_json=?",
                (int(asset_id), int(source_mtime_ns), str(language), options_json),
            )
            cur = conn.execute(
                "INSERT INTO recognition_results (asset_id,source_mtime_ns,engine,language,options_json,text,metrics_json) VALUES(?,?,?,?,?,?,?)",
                (int(asset_id), int(source_mtime_ns), str(engine), str(language), options_json,
                 str(text_value), json.dumps(metrics, ensure_ascii=False, default=str)),
            )
            result_id = int(cur.lastrowid)
            conn.executemany(
                "INSERT INTO recognition_regions (result_id,ordinal,text,confidence,left_px,top_px,width_px,height_px,block_num,par_num,line_num,word_num) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
                [
                    (result_id, index, str(region.get("text", "")), float(region.get("confidence", 0)),
                     int(region.get("left", 0)), int(region.get("top", 0)),
                     int(region.get("width", 0)), int(region.get("height", 0)),
                     int(region.get("block_num", 0)), int(region.get("par_num", 0)),
                     int(region.get("line_num", 0)), int(region.get("word_num", 0)))
                    for index, region in enumerate(regions)
                ],
            )
            return result_id

    def get_recognition_result(self, asset_id: int, source_mtime_ns: int, language: str = "", options: dict | None = None) -> dict[str, Any] | None:
        with self.connection() as conn:
            row = conn.execute(
                "SELECT * FROM recognition_results WHERE asset_id=? AND source_mtime_ns=? AND (?='' OR language=?) AND (? IS NULL OR options_json=?) ORDER BY created_at DESC,id DESC LIMIT 1",
                (int(asset_id), int(source_mtime_ns), str(language), str(language), None if options is None else json.dumps(options, ensure_ascii=False, sort_keys=True, default=str), None if options is None else json.dumps(options, ensure_ascii=False, sort_keys=True, default=str)),
            ).fetchone()
            if not row:
                return None
            result = dict(row)
            result["options"] = json.loads(result.pop("options_json") or "{}")
            result["metrics"] = json.loads(result.pop("metrics_json") or "{}")
            result["regions"] = [
                {**dict(region), "left": region["left_px"], "top": region["top_px"],
                 "width": region["width_px"], "height": region["height_px"]}
                for region in conn.execute(
                    "SELECT * FROM recognition_regions WHERE result_id=? ORDER BY ordinal",
                    (result["id"],),
                ).fetchall()
            ]
            return result

    def search_ocr(self, text: str, limit: int = 500) -> list[dict[str, Any]]:
        needle = f"%{text}%"
        with self.connection() as conn:
            rows = conn.execute(
                "SELECT DISTINCT a.* FROM assets a JOIN recognition_results r ON r.asset_id=a.id WHERE a.status='ok' AND r.source_mtime_ns=a.mtime_ns AND r.text LIKE ? ORDER BY a.name COLLATE NOCASE LIMIT ?",
                (needle, max(1, min(int(limit), 5000))),
            ).fetchall()
            return [dict(row) for row in rows]

    def get_annotation(self, asset_id: int) -> dict[str, Any]:
        with self.connection() as conn:
            row = conn.execute("SELECT * FROM asset_annotations WHERE asset_id=?", (int(asset_id),)).fetchone()
            if not row:
                return {"asset_id": int(asset_id), "favorite": False, "rating": None,
                        "color_label": "", "tags": [], "albums": []}
            result = dict(row)
            result["favorite"] = bool(result.get("favorite"))
            result["tags"] = json.loads(result.pop("tags_json") or "[]")
            result["albums"] = json.loads(result.pop("albums_json") or "[]")
            return result

    def set_annotation(self, asset_id: int, **changes) -> None:
        current = self.get_annotation(asset_id)
        allowed = {"favorite", "rating", "color_label", "tags", "albums"}
        for key, value in changes.items():
            if key in allowed:
                current[key] = value
        with self.connection() as conn:
            conn.execute(
                "INSERT INTO asset_annotations (asset_id,favorite,rating,color_label,tags_json,albums_json,updated_at) VALUES(?,?,?,?,?,?,CURRENT_TIMESTAMP) ON CONFLICT(asset_id) DO UPDATE SET favorite=excluded.favorite,rating=excluded.rating,color_label=excluded.color_label,tags_json=excluded.tags_json,albums_json=excluded.albums_json,updated_at=CURRENT_TIMESTAMP",
                (int(asset_id), int(bool(current.get("favorite"))), current.get("rating"),
                 str(current.get("color_label", "")),
                 json.dumps(current.get("tags", []), ensure_ascii=False),
                 json.dumps(current.get("albums", []), ensure_ascii=False)),
            )

    def set_setting(self, key: str, value: str) -> None:
'''
    text = replace_once(
        text,
        "    def set_setting(self, key: str, value: str) -> None:\n",
        methods_new,
        "DB persistence methods",
    )

    list_old = """        if search:
            where.append("(name LIKE ? OR path LIKE ? OR format LIKE ? OR metadata_json LIKE ?)")
            q = f"%{search}%"
            params.extend([q, q, q, q])
        if root:
            where.append("(root=? OR path LIKE ?)")
            params.extend([root, root.rstrip("/\\\\") + "%"])
"""
    list_new = """        if search:
            regular_terms = []
            for token in str(search).split():
                lower = token.casefold()
                if lower in ("fav:1", "fav:true", "favorite:true"):
                    where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.favorite=1)")
                elif lower.startswith("rating:"):
                    value = token.split(":", 1)[1]
                    if value.endswith("+") and value[:-1].isdigit():
                        where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.rating>=?)")
                        params.append(int(value[:-1]))
                    elif value.isdigit():
                        where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.rating=?)")
                        params.append(int(value))
                elif lower.startswith("tag:") and len(token) > 4:
                    where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.tags_json LIKE ?)")
                    params.append(f'%"{token[4:]}"%')
                elif lower.startswith("album:") and len(token) > 6:
                    where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.albums_json LIKE ?)")
                    params.append(f'%"{token[6:]}"%')
                elif lower.startswith("ext:") and len(token) > 4:
                    extension = token[4:].lower()
                    where.append("extension=?")
                    params.append(extension if extension.startswith(".") else "." + extension)
                elif lower in ("ocr:1", "has_ocr:1"):
                    where.append("EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND length(trim(rr.text))>0)")
                else:
                    regular_terms.append(token)
            if regular_terms:
                q = f"%{' '.join(regular_terms)}%"
                where.append("(name LIKE ? OR path LIKE ? OR format LIKE ? OR metadata_json LIKE ? OR EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND rr.text LIKE ?))")
                params.extend([q, q, q, q, q])
        if root:
            prefix = root.rstrip("/\\\\") + str(Path(root).anchor[-1:] or "/")
            where.append("(root=? OR substr(path,1,?)=?)")
            params.extend([root, len(prefix), prefix])
"""
    text = replace_once(text, list_old, list_new, "DB search/root boundary")

    all_old = """            if root:
                rows = conn.execute("SELECT * FROM assets WHERE status='ok' AND (root=? OR path LIKE ?) ORDER BY id", (root, root.rstrip("/\\\\") + "%")).fetchall()
"""
    all_new = """            if root:
                prefix = root.rstrip("/\\\\") + str(Path(root).anchor[-1:] or "/")
                rows = conn.execute(
                    "SELECT * FROM assets WHERE status='ok' AND (root=? OR substr(path,1,?)=?) ORDER BY id",
                    (root, len(prefix), prefix),
                ).fetchall()
"""
    text = replace_once(text, all_old, all_new, "DB all-assets root boundary")

    path_old = """            conn.execute("UPDATE assets SET path=?,root=?,name=?,extension=?,indexed_at=CURRENT_TIMESTAMP WHERE id=?", (new_path, new_root, Path(new_path).name, Path(new_path).suffix.lower(), asset_id))
"""
    path_new = """            conn.execute("UPDATE assets SET path=?,root=?,name=?,extension=?,status='ok',error=NULL,indexed_at=CURRENT_TIMESTAMP,last_seen=CURRENT_TIMESTAMP WHERE id=?", (new_path, new_root, Path(new_path).name, Path(new_path).suffix.lower(), asset_id))
"""
    text = replace_once(text, path_old, path_new, "DB path update")
    # Centralized parameterized search grammar; SQLite LIKE otherwise cannot casefold Cyrillic.
    text=text.replace('conn.row_factory = sqlite3.Row','conn.row_factory = sqlite3.Row\n        conn.create_function("casefold",1,lambda value:str(value or "").casefold(),deterministic=True)',1)
    a=text.index('        if search:',text.index('    def list_assets('))
    b=text.index('        if root:',a)
    text=text[:a]+"""        from .workflow_tools import build_search
        filters,values,sort=build_search(search or "")
        where.extend(filters);params.extend(values)
"""+text[b:]
    text=text.replace("ORDER BY name COLLATE NOCASE LIMIT ? OFFSET ?", "ORDER BY {sort} LIMIT ? OFFSET ?",1)
    db_path.write_text(text, encoding="utf-8")

    scanner_path = project / "iep" / "scanner.py"
    scanner = scanner_path.read_text(encoding="utf-8")
    scanner = replace_once(
        scanner,
        """                    hashes = calculate_hashes(path)
                    asset = {
""",
        """                    hashes = calculate_hashes(path)
                    if not existing and hashes.get("sha256"):
                        moved = db.find_missing_by_sha256(hashes["sha256"], stat.st_size)
                        if moved and not Path(moved["path"]).exists():
                            db.update_asset_path(int(moved["id"]), normalized, root_key)
                    asset = {
""",
        "Scanner moved/renamed detection",
    )
    scanner_path.write_text(scanner, encoding="utf-8")

    config_path = project / "iep" / "config.py"
    config = config_path.read_text(encoding="utf-8")
    config = replace_once(config, 'APP_VERSION = "0.2.0"', 'APP_VERSION = "0.4.0"', "config version")
    config_path.write_text(config, encoding="utf-8")
    (project / "iep" / "__init__.py").write_text(
        '"""Image Explorer Professional native desktop application."""\n__version__ = "0.4.0"\n',
        encoding="utf-8",
    )
    (project / "VERSION.txt").write_text(
        "Image Explorer Professional\nVersion: 0.4.0\nEdition: Ultimate Native Windows Desktop\nTarget: Windows 11 x64\nUI: PySide6 / Qt Widgets\nPackaging: PyInstaller One-File\n",
        encoding="utf-8",
    )
    (project / "run.py").write_text(
        "from iep.native_ui_v04 import main\n\nif __name__ == '__main__':\n    raise SystemExit(main())\n",
        encoding="utf-8",
    )


    # 0.4.5: optional FTS5 OCR index, bounded-memory pHash iteration.
    db_text = db_path.read_text(encoding="utf-8")
    db_text = replace_once(
        db_text,
        "        self._init_lock = threading.Lock()\n        self.initialize()\n",
        "        self._init_lock = threading.Lock()\n        self._fts_available = False\n        self.initialize()\n",
        "OCR FTS availability flag",
    )
    fts_method = r'''            )
            self._initialize_ocr_fts(conn)

    def _initialize_ocr_fts(self, conn: sqlite3.Connection) -> None:
        """Create an optional FTS5 index; keep canonical OCR text in SQLite."""
        try:
            existing = conn.execute(
                "SELECT 1 FROM sqlite_master WHERE type='table' AND name='recognition_fts'"
            ).fetchone() is not None
            trigger_names = {
                row[0] for row in conn.execute(
                    "SELECT name FROM sqlite_master WHERE type='trigger' AND name LIKE 'recognition_results_fts_%'"
                ).fetchall()
            }
            conn.execute(
                "CREATE VIRTUAL TABLE IF NOT EXISTS recognition_fts "
                "USING fts5(text, content='recognition_results', content_rowid='id', "
                "tokenize='unicode61 remove_diacritics 2')"
            )
            conn.executescript(
                """
                CREATE TRIGGER IF NOT EXISTS recognition_results_fts_ai
                AFTER INSERT ON recognition_results BEGIN
                    INSERT INTO recognition_fts(rowid, text) VALUES(new.id, new.text);
                END;
                CREATE TRIGGER IF NOT EXISTS recognition_results_fts_ad
                AFTER DELETE ON recognition_results BEGIN
                    INSERT INTO recognition_fts(recognition_fts, rowid, text)
                    VALUES('delete', old.id, old.text);
                END;
                CREATE TRIGGER IF NOT EXISTS recognition_results_fts_au
                AFTER UPDATE ON recognition_results BEGIN
                    INSERT INTO recognition_fts(recognition_fts, rowid, text)
                    VALUES('delete', old.id, old.text);
                    INSERT INTO recognition_fts(rowid, text) VALUES(new.id, new.text);
                END;
                """
            )
            expected = {
                "recognition_results_fts_ai", "recognition_results_fts_ad", "recognition_results_fts_au"
            }
            built = conn.execute(
                "SELECT value FROM app_settings WHERE key='ocr_fts_built'"
            ).fetchone()
            if not existing or not expected.issubset(trigger_names) or not built or built[0] != "1":
                conn.execute("INSERT INTO recognition_fts(recognition_fts) VALUES('rebuild')")
                conn.execute(
                    "INSERT INTO app_settings(key,value) VALUES('ocr_fts_built','1') "
                    "ON CONFLICT(key) DO UPDATE SET value=excluded.value"
                )
            self._fts_available = True
        except sqlite3.OperationalError:
            # Older SQLite builds may lack FTS5; keep LIKE search available.
            self._fts_available = False

    def get_asset_by_path'''
    db_text = replace_once(
        db_text,
        "            )\n\n    def get_asset_by_path",
        fts_method,
        "OCR FTS schema hooks",
    )
    db_text = replace_once(
        db_text,
        "filters,values,sort=build_search(search or \"\")",
        "filters,values,sort=build_search(search or \"\", fts_available=self._fts_available)",
        "FTS-aware library search",
    )
    iter_method = r'''    def iter_assets_with_phash(self, root: str = "", batch_size: int = 2000):
        """Yield compact pHash rows in keyset-paginated batches."""
        batch_size = max(100, min(int(batch_size), 10000))
        prefix = root.rstrip("/\\\\") + str(Path(root).anchor[-1:] or "/") if root else ""
        last_id = 0
        while True:
            where = ["status='ok'", "phash IS NOT NULL", "phash<>''", "id>?"]
            params: list[Any] = [last_id]
            if root:
                where.append("(root=? OR substr(path,1,?)=?)")
                params.extend([root, len(prefix), prefix])
            params.append(batch_size)
            sql = (
                "SELECT id,path,root,name,extension,size,width,height,format,sha256,phash "
                f"FROM assets WHERE {' AND '.join(where)} ORDER BY id LIMIT ?"
            )
            with self.connection() as conn:
                rows = conn.execute(sql, params).fetchall()
            if not rows:
                break
            for row in rows:
                yield dict(row)
            last_id = int(rows[-1]["id"])

    def counts(self) -> dict[str, Any]:
'''
    db_text = replace_once(
        db_text,
        "    def counts(self) -> dict[str, Any]:\n",
        iter_method,
        "compact pHash iterator",
    )
    old_ocr = '''    def search_ocr(self, text: str, limit: int = 500) -> list[dict[str, Any]]:
        needle = f"%{text}%"
        with self.connection() as conn:
            rows = conn.execute(
                "SELECT DISTINCT a.* FROM assets a JOIN recognition_results r ON r.asset_id=a.id WHERE a.status='ok' AND r.source_mtime_ns=a.mtime_ns AND r.text LIKE ? ORDER BY a.name COLLATE NOCASE LIMIT ?",
                (needle, max(1, min(int(limit), 5000))),
            ).fetchall()
            return [dict(row) for row in rows]
'''
    new_ocr = '''    def search_ocr(self, text: str, limit: int = 500) -> list[dict[str, Any]]:
        from .advanced_search import fts_match_expression
        match = fts_match_expression(text) if self._fts_available else None
        with self.connection() as conn:
            if match:
                rows = conn.execute(
                    "SELECT DISTINCT a.* FROM assets a "
                    "JOIN recognition_results r ON r.asset_id=a.id "
                    "JOIN recognition_fts rf ON rf.rowid=r.id "
                    "WHERE a.status='ok' AND r.source_mtime_ns=a.mtime_ns "
                    "AND recognition_fts MATCH ? ORDER BY a.name COLLATE NOCASE LIMIT ?",
                    (match, max(1, min(int(limit), 5000))),
                ).fetchall()
            else:
                needle = f"%{str(text).casefold()}%"
                rows = conn.execute(
                    "SELECT DISTINCT a.* FROM assets a JOIN recognition_results r ON r.asset_id=a.id "
                    "WHERE a.status='ok' AND r.source_mtime_ns=a.mtime_ns AND casefold(r.text) LIKE ? "
                    "ORDER BY a.name COLLATE NOCASE LIMIT ?",
                    (needle, max(1, min(int(limit), 5000))),
                ).fetchall()
            return [dict(row) for row in rows]
'''
    db_text = replace_once(db_text, old_ocr, new_ocr, "FTS-backed OCR search")
    db_path.write_text(db_text, encoding="utf-8")
