from pathlib import Path
import ast, sys

root=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else Path(__file__).resolve().parent
ui=root/"iep"/"native_ui_v03.py"
s=ui.read_text(encoding="utf-8")

# Confirmed Pillow Image.width/height are properties.
s=s.replace("self.source.width()","self.source.width").replace("self.source.height()","self.source.height")

# Image-only fullscreen dialog.
anchor="\n\nclass ImageEditDialog(QDialog):"
if "class ImageOnlyFullscreen" not in s:
    block="""

class ImageOnlyFullscreen(QDialog):
    def __init__(self, image: QImage, parent=None):
        super().__init__(parent, Qt.WindowType.FramelessWindowHint | Qt.WindowType.WindowStaysOnTopHint)
        self._image=image.copy()
        self._label=QLabel(self)
        self._label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.setStyleSheet("background:#000;border:0;margin:0;padding:0;")
        self._label.setStyleSheet("background:#000;border:0;margin:0;padding:0;")
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setCursor(Qt.CursorShape.BlankCursor)
        self._refresh()
    def _refresh(self):
        if not self._image.isNull():
            self._label.setPixmap(QPixmap.fromImage(self._image).scaled(self.size(),Qt.AspectRatioMode.KeepAspectRatio,Qt.TransformationMode.SmoothTransformation))
    def resizeEvent(self,event):
        self._label.setGeometry(self.rect()); self._refresh(); super().resizeEvent(event)
    def keyPressEvent(self,event):
        if event.key()==Qt.Key.Key_Escape: self.close()
        event.accept()
"""
    if anchor not in s: raise SystemExit("fullscreen class insertion anchor missing")
    s=s.replace(anchor,block+anchor)

# Do not create a QObject child before QMainWindow.__init__.
s=s.replace("""        self._slideshow_timer = QTimer(self)
        self._slideshow_timer.timeout.connect(lambda: self.navigate(1))
        self._fullscreen_dialog = None
        self._actions: dict[str, QAction] = {}
        self._texts: dict[str, dict[str, str]] = {}
        super().__init__()
        self._restore_duplicate_groups()
""","""        self._slideshow_timer = None
        self._fullscreen_dialog = None
        self._actions: dict[str, QAction] = {}
        self._texts: dict[str, dict[str, str]] = {}
        super().__init__()
        self._slideshow_timer = QTimer(self)
        self._slideshow_timer.timeout.connect(lambda: self.navigate(1))
        self._restore_duplicate_groups()
""")

s=s.replace("""        super().__init__()
        self._restore_duplicate_groups()
""","""        super().__init__()
        self._slideshow_timer = QTimer(self)
        self._slideshow_timer.timeout.connect(lambda: self.navigate(1))
        self._fullscreen_dialog = None
        self._restore_duplicate_groups()
""")

s=s.replace('self.setWindowTitle(f"{APP_NAME} — 0.3.0 Professional")','self.setWindowTitle(f"{APP_NAME} — 0.4.0 Ultimate")')
s=s.replace('        self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)\n        self.next_btn = QToolButton();',
'''        self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)
        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.clicked.connect(self.toggle_slideshow); header.addWidget(self.slideshow_btn)
        self.next_btn = QToolButton();''')

s=s.replace('''        self.thumb_position_btn = QToolButton(); self.thumb_position_btn.setText("Справа ▸"); self.thumb_position_btn.clicked.connect(self.move_thumbnails_right); row.addWidget(self.thumb_position_btn)''',
'''        self.thumb_position_btn = QToolButton(); self.thumb_position_btn.clicked.connect(self.toggle_thumbnail_position); row.addWidget(self.thumb_position_btn); self._update_thumbnail_position_button()''')

s=s.replace('''    def move_thumbnails_right(self):
        self.addDockWidget(Qt.DockWidgetArea.RightDockWidgetArea,self.thumb_dock); self.tabifyDockWidget(self.info_dock,self.thumb_dock); self.thumb_dock.raise_()

    def move_thumbnails_bottom(self):
        self.addDockWidget(Qt.DockWidgetArea.BottomDockWidgetArea,self.thumb_dock); self.thumb_dock.show()
''','''    def _update_thumbnail_position_button(self):
        if hasattr(self,"thumb_position_btn"):
            right=self.dockWidgetArea(self.thumb_dock)==Qt.DockWidgetArea.RightDockWidgetArea
            self.thumb_position_btn.setText("Снизу ▾" if right else "Справа ▸")

    def toggle_thumbnail_position(self):
        if self.dockWidgetArea(self.thumb_dock)==Qt.DockWidgetArea.RightDockWidgetArea: self.move_thumbnails_bottom()
        else: self.move_thumbnails_right()

    def move_thumbnails_right(self):
        self.addDockWidget(Qt.DockWidgetArea.RightDockWidgetArea,self.thumb_dock); self.tabifyDockWidget(self.info_dock,self.thumb_dock); self.thumb_dock.raise_(); self.thumb_dock.show()
        self.settings.setValue("thumbnail_dock_area","right"); self._update_thumbnail_position_button()

    def move_thumbnails_bottom(self):
        self.addDockWidget(Qt.DockWidgetArea.BottomDockWidgetArea,self.thumb_dock); self.thumb_dock.show()
        self.settings.setValue("thumbnail_dock_area","bottom"); self._update_thumbnail_position_button()

    def toggle_slideshow(self):
        if self._slideshow_timer.isActive():
            self._slideshow_timer.stop(); self.slideshow_btn.setText("▶ Авто"); self.status_label.setText("Автопросмотр остановлен"); return
        interval=max(1,min(25,int(self.settings.value("slideshow_interval",3))))
        self._slideshow_timer.start(interval*1000); self.slideshow_btn.setText("Ⅱ Пауза")
        self.status_label.setText(f"Автопросмотр: интервал {interval} сек.")

    def _show_all_library(self):
        self.current_root=""; self.settings.setValue("last_root",""); self.search_edit.clear()
        self._restore_roots(); self.roots_tree.setCurrentItem(self.roots_tree.topLevelItem(0))
        self.reload_assets(reset=True); self.status_label.setText("Показана вся библиотека")
''')

s=s.replace('''    def _toggle_fullscreen(self):
        self.showNormal() if self.isFullScreen() else self.showFullScreen()
''','''    def _toggle_fullscreen(self):
        if self._fullscreen_dialog is not None and self._fullscreen_dialog.isVisible():
            self._fullscreen_dialog.close(); return
        if self.preview.image.isNull():
            QMessageBox.information(self,APP_NAME,"Сначала выберите изображение."); return
        dialog=ImageOnlyFullscreen(self.preview.image,self); self._fullscreen_dialog=dialog
        dialog.finished.connect(lambda _result:self.show())
        self.hide(); dialog.showFullScreen(); dialog.setFocus(Qt.FocusReason.ActiveWindowFocusReason)
''')
s=s.replace('        if event.key()==Qt.Key.Key_Escape and self.isFullScreen(): self.showNormal(); event.accept(); return\n','')
s=s.replace('''        if saved_state: self.restoreState(saved_state)
        self._set_language''','''        if saved_state: self.restoreState(saved_state)
        self._update_thumbnail_position_button()
        self._set_language''')

s=s.replace('''        self.groups_tree.itemDoubleClicked.connect(self._group_item_open); self.groups_tree.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu); self.groups_tree.customContextMenuRequested.connect(self._groups_context_menu)
        self.groups_dock.setWidget(self.groups_tree); self.addDockWidget(Qt.DockWidgetArea.RightDockWidgetArea,self.groups_dock); self.groups_dock.hide()
''','''        self.groups_tree.itemDoubleClicked.connect(self._group_item_open); self.groups_tree.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu); self.groups_tree.customContextMenuRequested.connect(self._groups_context_menu)
        panel=QWidget(); panel_layout=QVBoxLayout(panel); panel_layout.setContentsMargins(3,3,3,3)
        buttons=QHBoxLayout()
        show_all=QPushButton("Показать всё"); show_all.clicked.connect(self._show_all_library); buttons.addWidget(show_all)
        clear_filter=QPushButton("Очистить фильтр"); clear_filter.clicked.connect(self._show_all_library); buttons.addWidget(clear_filter)
        panel_layout.addLayout(buttons); panel_layout.addWidget(self.groups_tree,1)
        self.groups_dock.setWidget(panel); self.addDockWidget(Qt.DockWidgetArea.RightDockWidgetArea,self.groups_dock); self.groups_dock.hide()
''')

s=s.replace('''    def _recognition_item_open(self,item:QTreeWidgetItem,_column:int):
        result=item.data(0,Qt.ItemDataRole.UserRole)
        if result: self._select_by_path(result.get("path",""))
''','''    def _recognition_item_open(self,item:QTreeWidgetItem,_column:int):
        result=item.data(0,Qt.ItemDataRole.UserRole)
        if not result: return
        self._select_by_path(result.get("path",""))
        text=result.get("ocr_text","")
        if text:
            dialog=QDialog(self); dialog.setWindowTitle("Результаты распознавания"); dialog.resize(760,560)
            layout=QVBoxLayout(dialog); editor=QPlainTextEdit(); editor.setPlainText(text); editor.setReadOnly(True); layout.addWidget(editor,1)
            copy_btn=QPushButton("Копировать весь текст"); copy_btn.clicked.connect(lambda:QApplication.clipboard().setText(editor.toPlainText())); layout.addWidget(copy_btn)
            dialog.exec()
''')

# Replace terse help with a searchable guide. Topics describe the implemented 0.4 candidate, not planned functions.
a=s.find('    def show_help(self):\n'); b=s.find('\n    def show_about(self):',a)
if a<0 or b<0: raise SystemExit("help method not found")
s=s[:a]+'''    def show_help(self):
        topics={
          "Начало работы":"Добавьте папки кнопкой «Добавить папку». Выберите каталог слева или «Все изображения». Сканирование строит индекс изображений.",
          "Библиотека":"Левая панель содержит зарегистрированные каталоги. Поиск вверху фильтрует библиотеку по имени, пути и индексированным метаданным.",
          "Миниатюры":"Настройте размер и расстояние в заголовке панели. Кнопка положения переключает панель между правой и нижней областями.",
          "Просмотр":"Колесо мыши меняет масштаб, перетаскивание перемещает изображение. Стрелки и кнопки Назад/Вперёд переключают фотографии.",
          "Полноэкранный режим":"Отображается только изображение без интерфейса. Выход выполняется клавишей ESC.",
          "Автопросмотр":"Кнопка «Авто» запускает смену изображений с интервалом slideshow_interval от 1 до 25 секунд. Значение хранится в настройках Qt.",
          "Группы совпадений":"Двойной щелчок открывает изображение. «Показать всё» возвращает полную библиотеку и очищает текстовый фильтр.",
          "Редактор":"Редактор сохраняет результат в новый файл. Оригинал не изменяется. Доступны поворот, отражение, обрезка, размер, яркость, контраст, насыщенность, резкость и водяной знак.",
          "OCR":"OCR требует Tesseract и языковые данные. Двойной щелчок по результату открывает текст, который можно скопировать в буфер обмена.",
          "Форматы":"Чтение и запись зависят от реально установленных декодеров и кодировщиков. Наличие расширения в списке само по себе не гарантирует поддержку.",
          "Голос":"Голосовое управление требует Vosk и локальную модель речи, которую нужно отдельно скачать и указать в настройках.",
          "Горячие клавиши":"Стрелки переключают изображения. F11 запускает полноэкранный просмотр. ESC закрывает полноэкранное изображение."
        }
        dialog=QDialog(self); dialog.setWindowTitle("Справка — Image Explorer Professional"); dialog.resize(900,620)
        layout=QVBoxLayout(dialog); search=QLineEdit(); search.setPlaceholderText("Поиск по справке…"); layout.addWidget(search)
        split=QSplitter(Qt.Orientation.Horizontal); tree=QTreeWidget(); tree.setHeaderHidden(True); text=QPlainTextEdit(); text.setReadOnly(True)
        split.addWidget(tree); split.addWidget(text); split.setSizes([260,620]); layout.addWidget(split,1)
        for title,body in topics.items():
            item=QTreeWidgetItem([title]); item.setData(0,Qt.ItemDataRole.UserRole,body); tree.addTopLevelItem(item)
        tree.currentItemChanged.connect(lambda item,_old:text.setPlainText(item.data(0,Qt.ItemDataRole.UserRole) if item else ""))
        def filter_help(value):
            q=value.casefold().strip()
            for i in range(tree.topLevelItemCount()):
                item=tree.topLevelItem(i); item.setHidden(bool(q) and q not in item.text(0).casefold() and q not in str(item.data(0,Qt.ItemDataRole.UserRole)).casefold())
        search.textChanged.connect(filter_help)
        if tree.topLevelItemCount(): tree.setCurrentItem(tree.topLevelItem(0))
        close=QPushButton("Закрыть"); close.clicked.connect(dialog.accept); layout.addWidget(close); dialog.exec()
''' + s[b:]

ui.write_text(s,encoding="utf-8")
(root/"iep"/"__init__.py").write_text('"""Image Explorer Professional native desktop application."""\n__version__ = "0.4.0"\n',encoding="utf-8")
(root/"VERSION.txt").write_text("Image Explorer Professional\nVersion: 0.4.0 Ultimate\nPlatform: Windows 11 x64\nUI: PySide6 / Qt Widgets\n",encoding="utf-8")

legacy=root/"tests"/"test_native_entry.py"
if legacy.exists(): legacy.write_text(legacy.read_text(encoding="utf-8").replace('"0.3.0"','"0.4.0"'),encoding="utf-8")
test=root/"tests"/"test_phase1_p0.py"
test.write_text('''from pathlib import Path\nimport ast, unittest\nROOT=Path(__file__).resolve().parents[1]\nUI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")\nclass Phase1P0Tests(unittest.TestCase):\n def test_pillow_dimensions_are_properties(self):\n  self.assertNotIn("self.source.width()",UI); self.assertNotIn("self.source.height()",UI)\n  self.assertIn("self.source.width)",UI); self.assertIn("self.source.height)",UI)\n def test_image_only_fullscreen_and_escape(self):\n  self.assertIn("class ImageOnlyFullscreen(QDialog)",UI); self.assertIn("Qt.Key.Key_Escape",UI); self.assertIn("self.hide(); dialog.showFullScreen()",UI)\n def test_slideshow(self):\n  self.assertIn("self._slideshow_timer.timeout.connect",UI); self.assertIn("min(25",UI)\n def test_show_all_groups(self):\n  self.assertIn("def _show_all_library(self):",UI); self.assertIn("Показать всё",UI)\n def test_dock_toggle_label(self):\n  self.assertIn("def toggle_thumbnail_position(self):",UI); self.assertIn("Снизу ▾",UI)\n def test_ocr_copy(self):\n  self.assertIn("Копировать весь текст",UI); self.assertIn("QApplication.clipboard().setText",UI)\n def test_searchable_help(self):\n  self.assertIn("Поиск по справке",UI); self.assertIn("Горячие клавиши",UI)\n def test_source_parses(self): ast.parse(UI)\nif __name__=="__main__": unittest.main(verbosity=2)\n''',encoding="utf-8")
for p in [ui,root/"run.py",test]: ast.parse(p.read_text(encoding="utf-8"))
print("IEP 0.4.0 Phase 1 patch applied")


(root/"CHANGELOG_RU.md").write_text("""# История изменений

## 0.4.0 Ultimate — Phase 1 candidate
- Исправлено обращение к Pillow Image.width/height как к методам.
- Добавлен отдельный полноэкранный режим только с изображением, выход по ESC.
- Добавлен автопросмотр с интервалом 1–25 секунд.
- Добавлены «Показать всё» и «Очистить фильтр» для групп совпадений.
- Исправлено динамическое название кнопки расположения миниатюр.
- Добавлено окно текста OCR с копированием в буфер обмена.
- Добавлена справка с темами и поиском.
""",encoding="utf-8")
(root/"PROJECT_STATE_0.4.0.md").write_text("""# Project State — Image Explorer Professional 0.4.0 Ultimate

Base branch: professional-0.3.0
Base commit: c33a66051ebc6e9266904574bbced43a21833434
Phase 0 inventory completed. Phase 1 P0 candidate patch applied.

Implemented in this candidate: editor Pillow dimension fix; image-only fullscreen dialog; slideshow timer; show-all group action; dynamic thumbnail dock action label; OCR result text dialog with clipboard copy; searchable topic-based help.

Not yet implemented/verified: unified OCR and auto-tuning; complete thumbnail context menu; full settings UI and icon-only mode; complete RU/EN localization; editor history/advanced tools; P1/P2 scope.

GUI runtime and Windows 11 manual acceptance remain required.
""",encoding="utf-8")
(root/"QA_REPORT_RU.md").write_text("""# QA Report — Image Explorer Professional 0.4.0 Ultimate

## Implemented in Phase 1 candidate
- Fixed confirmed Pillow width/height callable error in ImageEditDialog.
- Added image-only fullscreen dialog with ESC exit.
- Added slideshow timer with 1–25 second interval setting.
- Added show-all/clear-filter actions for duplicate groups.
- Added dynamic thumbnail docking action label.
- Added OCR text detail dialog with clipboard copy.
- Added searchable topic-based help.

## Automated tests
- Original core suite: 6 tests.
- Original native source suite: 4 tests.
- New Phase 1 P0 regression suite: 8 tests.
- Python syntax compilation: required in CI.
- GUI runtime: must be verified by Windows CI smoke test.
- Manual acceptance on user's Windows 11: NOT YET VERIFIED.

## Remaining P0
Unified OCR pipeline and OCR auto-tuning; full context menu; complete settings dialog; icon-only mode; editor last-action status and undo/redo; complete bilingual help; validation of library persistence against user's real data.
""",encoding="utf-8")
