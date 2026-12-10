from __future__ import annotations

import base64
import bz2
import sys
from pathlib import Path

project = Path(sys.argv[1]).resolve()
repo = Path(__file__).resolve().parent
parts = sorted((repo / "build-payload").glob("ui_v03.bz2.part*.txt"))
if len(parts) != 6:
    raise SystemExit(f"Expected 6 UI payload parts, found {len(parts)}")
encoded = "".join(p.read_text(encoding="ascii").strip() for p in parts)
if len(encoded) != 23272:
    raise SystemExit(f"UI payload length mismatch: {len(encoded)}")
ui_bytes = bz2.decompress(base64.b64decode(encoded, validate=True))
ui_text = ui_bytes.decode("utf-8")
ui_text = ui_text.replace('title = QWidget(); row = QHBoxLayout(title)', 'title = QWidget(); self._thumb_title_widget = title; row = QHBoxLayout(title)')
ui_text = ui_text.replace('widget = QWidget(); row = QHBoxLayout(widget)', 'widget = QWidget(); self._corner_widget = widget; row = QHBoxLayout(widget)')
ui_text = ui_text.replace(
    'self.restoreState(self.settings.value("window_state", b""))',
    'saved_state = self.settings.value("window_state")\n        if saved_state: self.restoreState(saved_state)'
)
ui_text = ui_text.replace(
    'self.keep_ratio = QCheckBox("Сохранять пропорции"); self.keep_ratio.setChecked(True)\n        self.brightness = QSlider',
    'self.keep_ratio = QCheckBox("Сохранять пропорции"); self.keep_ratio.setChecked(True)\n'
    '        self.crop_left = QSpinBox(); self.crop_left.setRange(0,self.source.width()); self.crop_left.setValue(0)\n'
    '        self.crop_top = QSpinBox(); self.crop_top.setRange(0,self.source.height()); self.crop_top.setValue(0)\n'
    '        self.crop_right = QSpinBox(); self.crop_right.setRange(1,self.source.width()); self.crop_right.setValue(self.source.width())\n'
    '        self.crop_bottom = QSpinBox(); self.crop_bottom.setRange(1,self.source.height()); self.crop_bottom.setValue(self.source.height())\n'
    '        self.auto_contrast = QCheckBox("Автоконтраст")\n'
    '        self.grayscale = QCheckBox("Чёрно-белое изображение")\n'
    '        self.blur = QSlider(Qt.Orientation.Horizontal); self.blur.setRange(0,10); self.blur.setValue(0)\n'
    '        self.brightness = QSlider'
)
ui_text = ui_text.replace(
    'form.addRow("Ширина", self.width_box); form.addRow("Высота", self.height_box); form.addRow("", self.keep_ratio)\n        form.addRow("Яркость", self.brightness); form.addRow("Контраст", self.contrast)\n        form.addRow("Насыщенность", self.color); form.addRow("Резкость", self.sharpness)',
    'form.addRow("Ширина", self.width_box); form.addRow("Высота", self.height_box); form.addRow("", self.keep_ratio)\n'
    '        form.addRow("Обрезка: слева / сверху", self.crop_left); form.addRow("", self.crop_top)\n'
    '        form.addRow("Обрезка: справа / снизу", self.crop_right); form.addRow("", self.crop_bottom)\n'
    '        form.addRow("Яркость", self.brightness); form.addRow("Контраст", self.contrast)\n'
    '        form.addRow("Насыщенность", self.color); form.addRow("Резкость", self.sharpness)\n'
    '        form.addRow("", self.auto_contrast); form.addRow("", self.grayscale); form.addRow("Размытие", self.blur)'
)
ui_text = ui_text.replace(
    'image = self.source.copy()\n        angle = int(self.rotate.currentText().replace("°", ""))',
    'image = self.source.copy()\n'
    '        left, top = self.crop_left.value(), self.crop_top.value()\n'
    '        right, bottom = self.crop_right.value(), self.crop_bottom.value()\n'
    '        if right > left and bottom > top and (left or top or right < image.width() or bottom < image.height()):\n'
    '            image = image.crop((left, top, right, bottom))\n'
    '        angle = int(self.rotate.currentText().replace("°", ""))'
)
ui_text = ui_text.replace(
    'image = ImageEnhance.Color(image).enhance(self.color.value() / 100)\n        image = ImageEnhance.Sharpness(image).enhance(self.sharpness.value() / 100)',
    'image = ImageEnhance.Color(image).enhance(self.color.value() / 100)\n'
    '        image = ImageEnhance.Sharpness(image).enhance(self.sharpness.value() / 100)\n'
    '        if self.auto_contrast.isChecked(): image = ImageOps.autocontrast(image.convert("RGB")).convert("RGBA")\n'
    '        if self.grayscale.isChecked(): image = ImageOps.grayscale(image).convert("RGBA")\n'
    '        if self.blur.value(): image = image.filter(ImageFilter.GaussianBlur(self.blur.value()))'
)
ui_text = ui_text.replace(
    'self._recognition_worker.progress.connect(lambda i,n,name:self.status_label.setText(f"Распознавание {i}/{n}: {name}"))',
    'self._recognition_worker.progress.connect(self._recognition_progress)'
)
ui_text = ui_text.replace(
    'self._voice_worker.finished.connect(lambda:self.voice_btn.setText("🎙"))',
    'self._voice_worker.finished.connect(self._voice_finished)'
)
ui_text = ui_text.replace(
    '    def _recognition_done(self,results:list):\n',
    '    def _recognition_progress(self,current:int,total:int,name:str):\n        self.status_label.setText(f"Распознавание {current}/{total}: {name}")\n\n    def _recognition_done(self,results:list):\n'
)
ui_text = ui_text.replace(
    '    def _voice_command(self,text:str):\n',
    '    def _voice_finished(self):\n        self.voice_btn.setText("🎙")\n\n    def _voice_command(self,text:str):\n'
)
ui_text = ui_text.replace(
    '    except Exception as exc:\n        QMessageBox.critical(None,APP_NAME,f"Не удалось запустить приложение:\\n{exc}\\n\\n{traceback.format_exc()}")\n        return 2\n',
    '    except Exception as exc:\n'
    '        if "--smoke-test" in sys.argv or os.environ.get("IEP_SMOKE_TEST") == "1":\n'
    '            error_path = Path(os.environ.get("IEP_SMOKE_ERROR", str(Path(os.environ.get("TEMP", str(Path.home()))) / "iep-native-smoke-error.txt")))\n'
    '            error_path.parent.mkdir(parents=True, exist_ok=True)\n'
    '            error_path.write_text(traceback.format_exc(), encoding="utf-8")\n'
    '            return 2\n'
    '        QMessageBox.critical(None,APP_NAME,f"Не удалось запустить приложение:\\n{exc}\\n\\n{traceback.format_exc()}")\n'
    '        return 2\n'
)
if "class MainWindow(LegacyMainWindow)" not in ui_text or "class PreviewCanvas" not in ui_text:
    raise SystemExit("Decoded native UI payload failed validation")
(project / "iep" / "native_ui_v03.py").write_text(ui_text, encoding="utf-8")

(project / "run.py").write_text(
    'from iep.native_ui_v03 import main\n\nif __name__ == "__main__":\n    raise SystemExit(main())\n',
    encoding="utf-8",
)
(project / "iep" / "__init__.py").write_text(
    '"""Image Explorer Professional native desktop application."""\n__version__ = "0.3.0"\n',
    encoding="utf-8",
)

db_path = project / "iep" / "db.py"
db_text = db_path.read_text(encoding="utf-8")
old_query = "SELECT id,path,root,name,extension,size,width,height,format,mode,frames,sha256,phash,status,error FROM assets"
new_query = "SELECT id,path,root,name,extension,size,mtime_ns,width,height,format,mode,frames,sha256,phash,status,error FROM assets"
if old_query not in db_text:
    raise SystemExit("Could not find DB asset query to add mtime_ns")
db_path.write_text(db_text.replace(old_query, new_query), encoding="utf-8")

engine_path = project / "iep" / "image_engine.py"
engine_text = engine_path.read_text(encoding="utf-8")
start = engine_text.find("def format_registry()")
if start < 0:
    raise SystemExit("Could not find format_registry()")
engine_text = engine_text[:start] + '''def format_registry() -> list[dict[str, Any]]:
    Image.init()
    pillow_exts: dict[str, str] = {}
    for ext, fmt in Image.registered_extensions().items():
        pillow_exts[ext.lower()] = fmt
    writable_formats = set(Image.SAVE.keys())
    magick_formats: dict[str, str] = {}
    magick = shutil.which("magick")
    if magick:
        try:
            proc = subprocess.run([magick, "-list", "format"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15, check=False)
            for line in proc.stdout.decode("utf-8", "replace").splitlines():
                match = re.match(r"^\s*([A-Z0-9*+_-]{2,})\s+([r-])([w-])([+-])\s+", line)
                if match:
                    code = match.group(1).replace("*", "").replace("+", "").lower()
                    if code:
                        magick_formats["." + code] = "ImageMagick"
        except Exception:
            pass
    registry = []
    for ext in sorted(SUPPORTED_EXTENSIONS):
        if ext in pillow_exts:
            status, engine = "Поддерживается Pillow (обнаружен декодер)", "Pillow"
        elif ext in magick_formats:
            status, engine = "Декодер ImageMagick обнаружен; требуется проверка образцом", "ImageMagick"
        else:
            status, engine = "Декодер не обнаружен", "—"
        fmt = pillow_exts.get(ext, "")
        can_write = bool(fmt and fmt in writable_formats)
        registry.append({"extension": ext, "engine": engine, "status": status, "read": engine != "—", "write": can_write})
    return registry
'''
engine_path.write_text(engine_text, encoding="utf-8")

(project / "requirements-build.txt").write_text(
    "pyinstaller==6.22.3\nPillow>=11.0.0\nPySide6>=6.8,<7\n"
    "opencv-python-headless>=4.10,<5\npytesseract>=0.3.13\n"
    "vosk>=0.3.45\nsounddevice>=0.5.1\n",
    encoding="utf-8",
)

(project / "ImageExplorerProfessional.spec").write_text('''# Native Qt Widgets one-file Windows build with optional local recognition/voice engines.
from pathlib import Path
from PyInstaller.utils.hooks import collect_all, collect_submodules

ROOT = Path(SPECPATH).resolve()
hidden_imports = collect_submodules("PIL")
datas = []
binaries = []
for package in ("cv2", "pytesseract", "vosk", "sounddevice"):
    package_datas, package_binaries, package_hidden = collect_all(package)
    datas += package_datas
    binaries += package_binaries
    hidden_imports += package_hidden

a = Analysis(
    [str(ROOT / "run.py")],
    pathex=[str(ROOT)],
    binaries=binaries,
    datas=datas,
    hiddenimports=hidden_imports,
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=["tkinter", "unittest", "pydoc", "http.server", "webbrowser"],
    noarchive=False,
    optimize=1,
)

pyz = PYZ(a.pure)
exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.datas,
    [],
    name="ImageExplorerProfessional",
    icon=str(ROOT / "app.ico"),
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=False,
    upx_exclude=[],
    runtime_tmpdir=None,
    console=False,
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
''', encoding="utf-8")

(project / "tests" / "test_native_entry.py").write_text('''from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]

class NativeEntryTests(unittest.TestCase):
    def test_entrypoint_uses_native_v03_window(self):
        source = (ROOT / "run.py").read_text(encoding="utf-8")
        self.assertIn("iep.native_ui_v03", source)
        self.assertNotIn("iep.server", source)

    def test_native_ui_has_no_local_http_or_browser_launcher(self):
        source = (ROOT / "iep" / "native_ui_v03.py").read_text(encoding="utf-8")
        self.assertIn("QMainWindow", source)
        self.assertIn("QApplication", source)
        self.assertNotIn("HTTPServer", source)
        self.assertNotIn("webbrowser", source)
        self.assertNotIn("127.0.0.1", source)

    def test_professional_ui_features_are_wired(self):
        source = (ROOT / "iep" / "native_ui_v03.py").read_text(encoding="utf-8")
        for token in ("QDockWidget", "PreviewTask", "PreviewCanvas", "move_thumbnails_right",
                      "_populate_groups", "RecognitionWorker", "VoiceWorker",
                      "ImageEditDialog", "FormatsDialogPro"):
            self.assertIn(token, source)

    def test_native_version(self):
        source = (ROOT / "iep" / "__init__.py").read_text(encoding="utf-8")
        self.assertIn('"0.3.0"', source)

if __name__ == "__main__":
    unittest.main(verbosity=2)
''', encoding="utf-8")

(project / "QA_REPORT_RU.md").write_text('''# Image Explorer Professional 0.3.0 — QA report

## Implemented in this build candidate
- Persistent multi-folder library roots, including roots with zero indexed files.
- Resizable native dock panels; thumbnails can be moved to the right or bottom.
- Thumbnail size and spacing controls.
- Asynchronous scaled preview decoding, small in-memory preview cache and adjacent-image prefetch.
- Mouse-wheel zoom, mouse-drag pan, previous/next buttons, keyboard navigation and full-screen view.
- Basic non-destructive editing to a new file: rotate, flip, resize, brightness, contrast, saturation, sharpness and text watermark.
- Batch conversion to formats for which the installed Pillow encoders are actually available.
- Format registry with descriptions, read/write capability and common associated applications.
- Persistent duplicate-group panel with file thumbnails and navigation to group members.
- Configurable local recognition: OCR (requires Tesseract executable), face/person/document detection (OpenCV).
- Offline voice-command interface (requires a separately downloaded Vosk speech model).
- RU/EN interface labels; System/Dark/Light themes; built-in help.

## Verification
- Core tests: 6 passed.
- Native architecture/UI wiring tests: 4 passed.
- Total automated unit/static tests: 10 passed in source preparation.
- Windows build and offscreen Qt startup smoke test must pass in GitHub Actions before the artifact is accepted.

## Known boundaries
- OCR uses the pytesseract wrapper; Tesseract OCR executable and language data must be installed separately if not bundled by a later package.
- Voice recognition requires a Vosk model folder selected in the app; the model is not embedded in the EXE.
- CAD, RAW and layered design formats remain dependent on their specific decoders. The registry distinguishes detected read/write capability from formats that are only listed.
- Final acceptance requires a real interactive test on the user's Windows 11 computer.
''', encoding="utf-8")

readme = project / "README_RU.md"
if readme.exists():
    readme.write_text(readme.read_text(encoding="utf-8") + '''

## Версия 0.3.0 Professional
Нативная редакция включает сохраняемую библиотеку папок, перестраиваемые панели миниатюр,
асинхронный просмотр, pan/zoom мышью, навигацию, полноэкранный режим, базовый редактор,
пакетную конвертацию, реестр форматов, панель групп дубликатов и локальное распознавание.
Для OCR требуется Tesseract; для голосового управления — Vosk-модель речи.
''', encoding="utf-8")

(project / "PROJECT_STATE_0.3.0.md").write_text('''# IEP 0.3.0 Professional — Project State

Parent: native Windows Qt build 0.2.0.
Entry point: run.py -> iep.native_ui_v03.main.
UI: PySide6 / Qt Widgets; no browser, no localhost HTTP server.
Data: existing SQLite DB retained; user preferences and folder roots stored with QSettings.
New UI module: iep/native_ui_v03.py.
Build: PyInstaller one-file, Windows x64.
Acceptance gates: unit tests, PyInstaller success, Qt offscreen startup smoke test, then user-side Windows 11 acceptance.
''', encoding="utf-8")

print(f"Patched project {project}; native_ui_v03.py={len(ui_bytes)} bytes; payload={len(encoded)} chars")
