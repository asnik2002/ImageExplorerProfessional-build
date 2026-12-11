"""Album destination panel and local category/similarity search for IEP 0.4.4."""
from __future__ import annotations

import json
import shutil
from pathlib import Path

from PySide6.QtCore import QDir, Qt
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGridLayout, QSplitter, QTabWidget,
    QLabel, QPushButton, QFileDialog, QInputDialog, QMessageBox, QTreeView,
    QFileSystemModel, QLineEdit, QComboBox, QSpinBox, QFormLayout, QStyle,
    QListWidgetItem, QAbstractItemView,
)

from .native_app import DB, ThumbnailTask
from .scanner import normalize_path
from .session_log import log
from .album_tools import (
    CATEGORY_CHOICES, category_query, find_similar_to_asset,
    transfer_file, create_album_folder,
)


class AlbumWorkspaceMixin:
    """Adds an album destination tree and parameterized local search to the left pane."""

    def _install_album_workspace(self) -> None:
        left = self.main_splitter.widget(0)
        if left is None:
            return
        left_layout = left.layout()
        if left_layout is None or getattr(self, "album_tabs", None):
            return
        library_widgets = []
        while left_layout.count():
            item = left_layout.takeAt(0)
            widget = item.widget()
            if widget is not None:
                widget.setParent(None)
                library_widgets.append(widget)
        library_panel = QWidget(left)
        library_layout = QVBoxLayout(library_panel)
        library_layout.setContentsMargins(0, 0, 0, 0)
        for widget in library_widgets:
            library_layout.addWidget(widget, 1 if widget is self.roots_tree else 0)

        album_panel = QWidget(left)
        album_layout = QVBoxLayout(album_panel)
        album_layout.setContentsMargins(2, 2, 2, 2)
        self.album_tabs = QTabWidget(album_panel)
        self.album_tabs.setObjectName("IEPAlbumWorkspaceTabs")
        album_layout.addWidget(self.album_tabs)
        self._build_album_destination_tab()
        self._build_album_search_tab()

        self.album_splitter = QSplitter(Qt.Orientation.Vertical, left)
        self.album_splitter.setObjectName("IEPLeftLibraryAlbumSplitter")
        self.album_splitter.setChildrenCollapsible(False)
        self.album_splitter.addWidget(library_panel)
        self.album_splitter.addWidget(album_panel)
        self.album_splitter.setStretchFactor(0, 3)
        self.album_splitter.setStretchFactor(1, 2)
        self.album_splitter.setSizes([560, 360])
        left_layout.addWidget(self.album_splitter)
        left.setMinimumWidth(220)

        self.search_edit.textChanged.connect(self._on_main_search_text_changed)
        self.roots_tree.itemSelectionChanged.connect(self._clear_custom_search_results)
        self.thumb_list.itemSelectionChanged.connect(self._update_album_actions)
        saved_sizes = self.settings.value("left_album_splitter_sizes")
        if isinstance(saved_sizes, (list, tuple)) and len(saved_sizes) == 2:
            try:
                self.album_splitter.setSizes([int(value) for value in saved_sizes])
            except (TypeError, ValueError):
                pass
        self.album_splitter.splitterMoved.connect(lambda *_: self.settings.setValue("left_album_splitter_sizes", self.album_splitter.sizes()))
        self._update_album_actions()
        self._update_album_destination_label()
        self._update_album_language(str(self.settings.value("language", "ru")))
        log("Интерфейс", "Открыта рабочая область альбомов и поиска")

    def _build_album_destination_tab(self) -> None:
        tab = QWidget()
        layout = QVBoxLayout(tab)
        layout.setContentsMargins(4, 4, 4, 4)
        root_row = QHBoxLayout()
        self.album_root_button = QPushButton("Корневая папка…")
        self.album_root_button.setToolTip("Выбрать корень папок, в которых будут собираться фотоальбомы.")
        self.album_root_button.clicked.connect(self._choose_album_root)
        root_row.addWidget(self.album_root_button)
        self.album_new_folder_button = QPushButton("＋ Новая папка")
        self.album_new_folder_button.setToolTip("Создать подпапку внутри выбранной папки назначения.")
        self.album_new_folder_button.clicked.connect(self._create_album_folder)
        root_row.addWidget(self.album_new_folder_button)
        layout.addLayout(root_row)
        self.album_destination_label = QLabel()
        self.album_destination_label.setWordWrap(True)
        self.album_destination_label.setToolTip("Текущая папка назначения для копирования и перемещения.")
        layout.addWidget(self.album_destination_label)

        default_root = Path(str(self.settings.value("album_root", Path.home() / "Pictures"))).expanduser()
        if not default_root.is_dir():
            default_root = Path.home()
        self._album_root = default_root.resolve()
        self.album_fs_model = QFileSystemModel(self)
        self.album_fs_model.setFilter(QDir.Filter.Dirs | QDir.Filter.NoDotAndDotDot)
        self.album_fs_model.setRootPath(str(self._album_root))
        self.album_tree = QTreeView()
        self.album_tree.setObjectName("IEPAlbumFolderTree")
        self.album_tree.setModel(self.album_fs_model)
        root_index = self.album_fs_model.index(str(self._album_root))
        self.album_tree.setRootIndex(root_index)
        self.album_tree.setHeaderHidden(True)
        self.album_tree.setColumnHidden(1, True)
        self.album_tree.setColumnHidden(2, True)
        self.album_tree.setColumnHidden(3, True)
        self.album_tree.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows)
        self.album_tree.setMinimumHeight(110)
        self.album_tree.setAlternatingRowColors(True)
        self.album_tree.selectionModel().currentChanged.connect(self._album_directory_changed)
        self.album_tree.setCurrentIndex(root_index)
        layout.addWidget(self.album_tree, 1)

        actions = QGridLayout()
        self.album_copy_button = QPushButton("Копировать фото сюда")
        self.album_copy_button.setToolTip("Создать копию текущего изображения в выбранной папке альбома. Исходник останется на месте.")
        self.album_copy_button.clicked.connect(self._copy_current_to_album)
        actions.addWidget(self.album_copy_button, 0, 0)
        self.album_move_button = QPushButton("Переместить фото сюда")
        self.album_move_button.setToolTip("Переместить текущее изображение в выбранную папку и обновить путь в библиотеке.")
        self.album_move_button.clicked.connect(self._move_current_to_album)
        actions.addWidget(self.album_move_button, 0, 1)
        layout.addLayout(actions)
        self.album_tabs.addTab(tab, "Альбомы")

    def _build_album_search_tab(self) -> None:
        tab = QWidget()
        layout = QVBoxLayout(tab)
        layout.setContentsMargins(4, 4, 4, 4)
        self.album_search_text = QLineEdit()
        self.album_search_text.setObjectName("IEPAlbumSearchText")
        self.album_search_text.setPlaceholderText("Имя, текст OCR, дата, размер…")
        self.album_search_text.setToolTip("Поддерживаются операторы date:2026-03, month:03, size>1mb, width>=2000, rating:4+, ext:png, ocr:текст, tag:тег.")
        self.album_search_text.returnPressed.connect(self._apply_album_search)
        layout.addWidget(self.album_search_text)
        form = QFormLayout()
        self.album_category_label = QLabel("Категория")
        self.album_category_combo = QComboBox()
        language = str(self.settings.value("language", "ru"))
        for slug, ru, en in CATEGORY_CHOICES:
            self.album_category_combo.addItem(en if language == "en" else ru, slug)
        form.addRow(self.album_category_label, self.album_category_combo)
        self.album_format_label = QLabel("Формат")
        self.album_format_combo = QComboBox()
        self.album_format_combo.addItem("Все форматы", "")
        for extension in ("jpg", "png", "webp", "tif", "tiff", "gif", "heic", "avif", "bmp", "pdf", "svg"):
            self.album_format_combo.addItem(extension.upper(), extension)
        form.addRow(self.album_format_label, self.album_format_combo)
        self.album_rating_label = QLabel("Рейтинг")
        self.album_rating_combo = QComboBox()
        self.album_rating_combo.addItem("Любой рейтинг", "")
        self.album_rating_combo.addItem("От 3 звёзд", "3+")
        self.album_rating_combo.addItem("От 4 звёзд", "4+")
        self.album_rating_combo.addItem("Только 5 звёзд", "5")
        form.addRow(self.album_rating_label, self.album_rating_combo)
        self.album_scope_label = QLabel("Область")
        self.album_scope_combo = QComboBox()
        self.album_scope_combo.addItem("Вся библиотека", "all")
        self.album_scope_combo.addItem("Текущая папка", "current")
        form.addRow(self.album_scope_label, self.album_scope_combo)
        self.album_similarity_label = QLabel("Сходство")
        self.album_similarity_spin = QSpinBox()
        self.album_similarity_spin.setRange(50, 99)
        self.album_similarity_spin.setValue(88)
        self.album_similarity_spin.setSuffix(" %")
        form.addRow(self.album_similarity_label, self.album_similarity_spin)
        layout.addLayout(form)

        actions = QGridLayout()
        self.album_search_button = QPushButton("Найти")
        self.album_search_button.clicked.connect(self._apply_album_search)
        actions.addWidget(self.album_search_button, 0, 0)
        self.album_similar_button = QPushButton("Похожие на текущее фото")
        self.album_similar_button.clicked.connect(self._search_similar_to_current)
        actions.addWidget(self.album_similar_button, 0, 1)
        self.album_assign_category_button = QPushButton("Назначить категорию текущему фото")
        self.album_assign_category_button.clicked.connect(self._assign_current_category)
        actions.addWidget(self.album_assign_category_button, 1, 0, 1, 2)
        self.album_reset_search_button = QPushButton("Сбросить поиск")
        self.album_reset_search_button.clicked.connect(self._reset_album_search)
        actions.addWidget(self.album_reset_search_button, 2, 0, 1, 2)
        layout.addLayout(actions)
        self.album_search_hint = QLabel("Животные, транспорт, пейзажи и другие категории можно искать по назначенным тегам. Документы и портреты дополнительно пополняются локальным OCR/OpenCV-анализом.")
        self.album_search_hint.setWordWrap(True)
        self.album_search_hint.setStyleSheet("font-size: 8pt; color: palette(mid);")
        layout.addWidget(self.album_search_hint)
        self.album_tabs.addTab(tab, "Поиск")

    def _album_directory_changed(self, *_):
        self._update_album_destination_label()

    def _selected_album_directory(self) -> Path:
        index = self.album_tree.currentIndex() if hasattr(self, "album_tree") else None
        candidate = Path(self.album_fs_model.filePath(index)) if index is not None and index.isValid() else self._album_root
        try:
            candidate = candidate.resolve()
            if candidate.is_dir() and candidate.is_relative_to(self._album_root.resolve()):
                return candidate
        except (OSError, RuntimeError):
            pass
        return self._album_root

    def _update_album_destination_label(self) -> None:
        if not hasattr(self, "album_destination_label"):
            return
        english = str(self.settings.value("language", "ru")) == "en"
        self.album_destination_label.setText(("Destination folder: " if english else "Папка назначения: ") + str(self._selected_album_directory()))

    def _choose_album_root(self) -> None:
        folder = QFileDialog.getExistingDirectory(self, "Корневая папка фотоальбомов", str(self._album_root))
        if not folder:
            return
        try:
            self._set_album_root(Path(folder))
            log("Альбомы", "Изменена корневая папка", folder)
        except Exception as exc:
            QMessageBox.warning(self, "Альбомы", str(exc))

    def _set_album_root(self, root: str | Path) -> None:
        path = Path(root).expanduser()
        path.mkdir(parents=True, exist_ok=True)
        if not path.is_dir():
            raise NotADirectoryError(str(path))
        self._album_root = path.resolve()
        self.settings.setValue("album_root", str(self._album_root))
        self.album_fs_model.setRootPath(str(self._album_root))
        index = self.album_fs_model.index(str(self._album_root))
        self.album_tree.setRootIndex(index)
        self.album_tree.setCurrentIndex(index)
        self._update_album_destination_label()

    def _create_album_folder(self) -> None:
        parent = self._selected_album_directory()
        name, ok = QInputDialog.getText(self, "Новая папка альбома", "Название папки:")
        if not ok:
            return
        try:
            created = create_album_folder(parent, name)
            index = self.album_fs_model.index(str(created))
            self.album_tree.setCurrentIndex(index)
            self.album_tree.scrollTo(index)
            self._update_album_destination_label()
            log("Альбомы", "Создана папка", str(created))
            self.status_label.setText("Создана папка альбома: " + str(created))
        except Exception as exc:
            QMessageBox.warning(self, "Не удалось создать папку", str(exc))

    def _library_root_for_destination(self, target: Path) -> str:
        raw = self.settings.value("library_roots", [])
        if isinstance(raw, str):
            try:
                raw = json.loads(raw)
            except Exception:
                raw = []
        roots = [normalize_path(value) for value in raw if value]
        resolved = target.resolve()
        matches = []
        for root in roots:
            try:
                if resolved.is_relative_to(Path(root).resolve()):
                    matches.append(root)
            except OSError:
                continue
        if matches:
            return max(matches, key=len)
        album_root = normalize_path(self._album_root)
        roots.append(album_root)
        self.settings.setValue("library_roots", list(dict.fromkeys(roots)))
        return album_root

    def _transfer_current_asset(self, move: bool) -> None:
        asset = getattr(self, "current_asset", None)
        if not asset:
            QMessageBox.information(self, "Альбомы", "Сначала выберите изображение в библиотеке.")
            return
        full_asset = DB.get_asset(int(asset["id"])) or dict(asset)
        source = Path(full_asset.get("path", ""))
        target_folder = self._selected_album_directory()
        try:
            if move and getattr(self, "_movie", None):
                self._release_movie()
            target = transfer_file(source, target_folder, move=move)
            target_path = normalize_path(target)
            try:
                root = self._library_root_for_destination(target)
                stat = target.stat()
                if move:
                    with DB.connection() as conn:
                        cursor = conn.execute(
                            "UPDATE assets SET path=?,root=?,name=?,extension=?,size=?,mtime_ns=?,status='ok',error=NULL,indexed_at=CURRENT_TIMESTAMP,last_seen=CURRENT_TIMESTAMP WHERE id=?",
                            (target_path, root, target.name, target.suffix.lower(), stat.st_size, stat.st_mtime_ns, int(full_asset["id"])),
                        )
                        if cursor.rowcount != 1:
                            raise LookupError("Запись изображения не найдена в библиотеке; перемещение отменено.")
                    self.current_asset = DB.get_asset(int(full_asset["id"]))
                else:
                    copied = dict(full_asset)
                    copied.update({"path": target_path, "root": root, "name": target.name,
                                   "extension": target.suffix.lower(), "size": stat.st_size,
                                   "mtime_ns": stat.st_mtime_ns, "status": "ok", "error": None})
                    annotation = DB.get_annotation(int(full_asset["id"]))
                    fields = ["path", "root", "name", "extension", "size", "mtime_ns", "width", "height",
                              "format", "mode", "frames", "bit_depth", "sha256", "phash", "dhash",
                              "metadata_json", "status", "error"]
                    values = [copied.get(key) for key in fields]
                    with DB.connection() as conn:
                        conn.execute(
                            f"INSERT INTO assets ({','.join(fields)}) VALUES ({','.join(['?'] * len(fields))}) "
                            f"ON CONFLICT(path) DO UPDATE SET {','.join(f'{key}=excluded.{key}' for key in fields if key != 'path')}, indexed_at=CURRENT_TIMESTAMP,last_seen=CURRENT_TIMESTAMP",
                            values,
                        )
                        new_id = int(conn.execute("SELECT id FROM assets WHERE path=?", (target_path,)).fetchone()[0])
                        conn.execute(
                            "INSERT INTO asset_annotations (asset_id,favorite,rating,color_label,tags_json,albums_json,updated_at) VALUES(?,?,?,?,?,?,CURRENT_TIMESTAMP) "
                            "ON CONFLICT(asset_id) DO UPDATE SET favorite=excluded.favorite,rating=excluded.rating,color_label=excluded.color_label,tags_json=excluded.tags_json,albums_json=excluded.albums_json,updated_at=CURRENT_TIMESTAMP",
                            (new_id, int(bool(annotation.get("favorite", False))), annotation.get("rating"),
                             str(annotation.get("color_label", "")), json.dumps(annotation.get("tags", []), ensure_ascii=False),
                             json.dumps(annotation.get("albums", []), ensure_ascii=False)),
                        )
            except Exception:
                try:
                    if move and target.exists() and not source.exists():
                        source.parent.mkdir(parents=True, exist_ok=True)
                        shutil.move(str(target), str(source))
                    elif not move and target.exists():
                        target.unlink()
                except Exception as rollback_error:
                    log("Ошибка", "Откат операции с альбомом", str(rollback_error))
                raise
            self.current_root = ""
            self.settings.setValue("last_root", "")
            self._custom_search_results = None
            self._preserve_custom_search = True
            self.search_edit.clear()
            self._preserve_custom_search = False
            self._restore_roots()
            self.reload_assets(reset=True)
            if move and self.current_asset:
                self._show_asset(self.current_asset)
            action = "перемещено" if move else "скопировано"
            log("Альбомы", "Изображение " + action, f"{source} -> {target}")
            self.status_label.setText(f"Изображение {action} в альбом: {target}")
            self._update_album_actions()
        except Exception as exc:
            if move and source.exists() and full_asset:
                self._show_asset(full_asset)
            log("Ошибка", "Операция с альбомом", f"{source} -> {target_folder}: {exc}")
            QMessageBox.critical(self, "Ошибка операции с альбомом", str(exc))

    def _copy_current_to_album(self) -> None:
        self._transfer_current_asset(False)

    def _move_current_to_album(self) -> None:
        asset = getattr(self, "current_asset", None)
        if not asset:
            QMessageBox.information(self, "Альбомы", "Сначала выберите изображение в библиотеке.")
            return
        if QMessageBox.question(self, "Переместить изображение", "Переместить текущее изображение? Исходный файл будет перемещён, а путь в библиотеке обновлён.") != QMessageBox.StandardButton.Yes:
            log("Альбомы", "Перемещение отменено", str(asset.get("path", "")))
            return
        self._transfer_current_asset(True)

    def _update_album_actions(self) -> None:
        if not hasattr(self, "album_copy_button"):
            return
        asset = getattr(self, "current_asset", None)
        enabled = bool(asset and Path(asset.get("path", "")).is_file())
        self.album_copy_button.setEnabled(enabled)
        self.album_move_button.setEnabled(enabled)
        self.album_similar_button.setEnabled(bool(asset and asset.get("phash")))
        self.album_assign_category_button.setEnabled(bool(asset))

    def _on_main_search_text_changed(self, _text: str) -> None:
        if not getattr(self, "_preserve_custom_search", False):
            self._custom_search_results = None

    def _clear_custom_search_results(self, *_args) -> None:
        self._custom_search_results = None

    def reload_assets(self, reset: bool = False):
        custom = getattr(self, "_custom_search_results", None)
        if custom is None:
            return super().reload_assets(reset)
        if reset:
            self.current_offset = 0
            self.thumb_list.clear()
            self.current_assets.clear()
            self.thumb_items.clear()
        assets = custom[self.current_offset:self.current_offset + self.page_size]
        for asset in assets:
            asset_id = int(asset["id"])
            self.current_assets[asset_id] = asset
            similarity = asset.get("similarity")
            suffix = f"\nСходство: {similarity}%" if similarity is not None else ""
            label = f"{asset.get('name', '')}\n{asset.get('width') or '—'} × {asset.get('height') or '—'}{suffix}"
            item = QListWidgetItem(self.style().standardIcon(QStyle.StandardPixmap.SP_FileIcon), label)
            item.setData(Qt.ItemDataRole.UserRole, asset)
            item.setToolTip(asset.get("path", ""))
            self.thumb_list.addItem(item)
            self.thumb_items[asset_id] = item
            task = ThumbnailTask(asset)
            task.signals.ready.connect(self._thumbnail_ready)
            self.thread_pool.start(task)
        self.current_offset += len(assets)
        self.load_more_btn.setVisible(len(assets) == self.page_size)
        self.stats_label.setText(f"Результаты поиска: {len(custom):,}".replace(",", " "))
        if reset and assets:
            self.thumb_list.setCurrentRow(0)
        elif reset:
            self.preview.set_message("По заданным параметрам изображения не найдены.")
            self.preview_info.setText("")
            self._clear_metadata()

    def _apply_album_search(self) -> None:
        scope = self.album_scope_combo.currentData()
        if scope == "all":
            self.current_root = ""
            self.settings.setValue("last_root", "")
        elif not self.current_root and getattr(self, "current_asset", None):
            self.current_root = str(self.current_asset.get("root", ""))
            self.settings.setValue("last_root", self.current_root)
        query = category_query(
            self.album_category_combo.currentData() or "",
            self.album_search_text.text(),
            self.album_format_combo.currentData() or "",
            self.album_rating_combo.currentData() or "",
        )
        self._custom_search_results = None
        self._preserve_custom_search = True
        self.search_edit.setText(query)
        self._preserve_custom_search = False
        self._restore_roots()
        self.reload_assets(reset=True)
        scope_label = "вся библиотека" if scope == "all" else "текущая папка"
        details = f"категория={self.album_category_combo.currentData() or 'все'}; формат={self.album_format_combo.currentData() or 'все'}; рейтинг={self.album_rating_combo.currentData() or 'любой'}; область={scope_label}; текстовый запрос={'есть' if self.album_search_text.text().strip() else 'нет'}"
        log("Поиск", "Поиск по параметрам альбомов", details)
        self.status_label.setText("Поиск выполнен: " + (query or "вся библиотека"))

    def _search_similar_to_current(self) -> None:
        asset = getattr(self, "current_asset", None)
        if not asset:
            QMessageBox.information(self, "Похожие изображения", "Сначала выберите текущее изображение.")
            return
        reference = DB.get_asset(int(asset["id"])) or dict(asset)
        scope = self.album_scope_combo.currentData()
        root = self.current_root if scope == "current" else ""
        if scope == "current" and not root:
            root = str(reference.get("root", ""))
        try:
            matches = find_similar_to_asset(reference, DB.get_all_ok(root), self.album_similarity_spin.value())
        except Exception as exc:
            QMessageBox.warning(self, "Похожие изображения", str(exc))
            return
        self._custom_search_results = matches
        self._preserve_custom_search = True
        self.search_edit.setText("similar:" + Path(reference.get("path", "")).name)
        self._preserve_custom_search = False
        self.reload_assets(reset=True)
        log("Поиск", "Похожие на текущее изображение", f"найдено {len(matches)} · порог {self.album_similarity_spin.value()}%")
        self.status_label.setText(f"Похожие на «{reference.get('name','')}»: найдено {len(matches)}, порог {self.album_similarity_spin.value()}%.")

    def _assign_current_category(self) -> None:
        asset = getattr(self, "current_asset", None)
        category = self.album_category_combo.currentData()
        if not asset:
            QMessageBox.information(self, "Категории", "Сначала выберите изображение.")
            return
        if not category:
            QMessageBox.information(self, "Категории", "Выберите конкретную категорию, а не «Все категории».")
            return
        annotation = DB.get_annotation(int(asset["id"]))
        tags = list(annotation.get("tags", []))
        tag = "category:" + str(category)
        if tag not in tags:
            tags.append(tag)
            DB.set_annotation(int(asset["id"]), tags=tags)
        log("Категории", "Назначена категория", f"{asset.get('name','')} → {category}")
        self.status_label.setText(f"Категория назначена: {self.album_category_combo.currentText()}.")

    def _reset_album_search(self) -> None:
        self.album_search_text.clear()
        self.album_category_combo.setCurrentIndex(0)
        self.album_format_combo.setCurrentIndex(0)
        self.album_rating_combo.setCurrentIndex(0)
        self.album_scope_combo.setCurrentIndex(0)
        self._custom_search_results = None
        self.current_root = ""
        self.settings.setValue("last_root", "")
        self._preserve_custom_search = True
        self.search_edit.clear()
        self._preserve_custom_search = False
        self._restore_roots()
        self.reload_assets(reset=True)
        log("Поиск", "Сброшены параметры поиска альбомов")

    def _update_album_language(self, language: str) -> None:
        if not hasattr(self, "album_category_combo"):
            return
        english = language == "en"
        current = self.album_category_combo.currentData()
        self.album_category_combo.blockSignals(True)
        self.album_category_combo.clear()
        for slug, ru, en in CATEGORY_CHOICES:
            self.album_category_combo.addItem(en if english else ru, slug)
        index = self.album_category_combo.findData(current)
        self.album_category_combo.setCurrentIndex(max(0, index))
        self.album_category_combo.blockSignals(False)
        self.album_tabs.setTabText(0, "Albums" if english else "Альбомы")
        self.album_tabs.setTabText(1, "Search" if english else "Поиск")
        self.album_root_button.setText("Root folder…" if english else "Корневая папка…")
        self.album_new_folder_button.setText("＋ New folder" if english else "＋ Новая папка")
        self.album_copy_button.setText("Copy photo here" if english else "Копировать фото сюда")
        self.album_move_button.setText("Move photo here" if english else "Переместить фото сюда")
        self.album_search_button.setText("Find" if english else "Найти")
        self.album_similar_button.setText("Similar to current photo" if english else "Похожие на текущее фото")
        self.album_assign_category_button.setText("Assign category to current photo" if english else "Назначить категорию текущему фото")
        self.album_reset_search_button.setText("Reset search" if english else "Сбросить поиск")
        self.album_search_text.setPlaceholderText("Name, OCR text, date, size…" if english else "Имя, текст OCR, дата, размер…")
        self.album_category_label.setText("Category" if english else "Категория")
        self.album_format_label.setText("Format" if english else "Формат")
        self.album_rating_label.setText("Rating" if english else "Рейтинг")
        self.album_scope_label.setText("Scope" if english else "Область")
        self.album_similarity_label.setText("Similarity" if english else "Сходство")
        self.album_format_combo.setItemText(0, "All formats" if english else "Все форматы")
        for index, (ru, en) in enumerate((("Любой рейтинг", "Any rating"), ("От 3 звёзд", "3 stars or more"), ("От 4 звёзд", "4 stars or more"), ("Только 5 звёзд", "5 stars only"))):
            self.album_rating_combo.setItemText(index, en if english else ru)
        self.album_scope_combo.setItemText(0, "Entire library" if english else "Вся библиотека")
        self.album_scope_combo.setItemText(1, "Current folder" if english else "Текущая папка")
        self.album_search_hint.setText(
            "Animals, vehicles, landscapes and other categories can be searched by assigned tags. Documents and portraits are also populated by local OCR/OpenCV analysis."
            if english else
            "Животные, транспорт, пейзажи и другие категории можно искать по назначенным тегам. Документы и портреты дополнительно пополняются локальным OCR/OpenCV-анализом."
        )
        self._update_album_destination_label()
