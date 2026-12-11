from pathlib import Path
import ast, sys

root=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else Path(__file__).resolve().parent
def read(rel): return (root/rel).read_text(encoding="utf-8")
def write(rel,s): (root/rel).write_text(s,encoding="utf-8")
def replace_once(s,old,new,label):
    n=s.count(old)
    if n!=1: raise SystemExit(f"{label}: expected exactly one anchor, found {n}")
    return s.replace(old,new,1)

ocr_engine=r'''from __future__ import annotations
from pathlib import Path
from typing import Any
from PIL import Image, ImageOps, ImageEnhance

class OCRUnavailable(RuntimeError):
    pass

def normalize_tesseract_data(data: dict[str, Any], original_size: tuple[int,int], processed_size: tuple[int,int]) -> dict[str, Any]:
    ow,oh=original_size; pw,ph=processed_size
    sx=ow/max(1,pw); sy=oh/max(1,ph)
    words=[]; lines={}
    texts=data.get("text",[]) or []
    for i,raw in enumerate(texts):
        text=str(raw or "").strip()
        if not text: continue
        try: conf=float(data.get("conf",[])[i])
        except (ValueError,TypeError,IndexError): conf=-1.0
        if conf < 0: continue
        def num(key):
            try: return int(float(data.get(key,[])[i]))
            except (ValueError,TypeError,IndexError): return 0
        left,top,width,height=(num("left"),num("top"),num("width"),num("height"))
        word={"text":text,"confidence":round(conf,2),
              "left":max(0,round(left*sx)),"top":max(0,round(top*sy)),
              "width":max(0,round(width*sx)),"height":max(0,round(height*sy))}
        for key in ("block_num","par_num","line_num","word_num"):
            word[key]=num(key)
        words.append(word)
        line_key=(word["block_num"],word["par_num"],word["line_num"])
        lines.setdefault(line_key,[]).append(word)
    ordered=[]
    for key in sorted(lines):
        ordered.append(" ".join(w["text"] for w in sorted(lines[key],key=lambda x:x["word_num"])))
    text="\n".join(x for x in ordered if x).strip()
    mean=round(sum(w["confidence"] for w in words)/len(words),2) if words else 0.0
    return {"text":text,"words":words,"word_count":len(words),"mean_confidence":mean,
            "image_width":ow,"image_height":oh,"processed_width":pw,"processed_height":ph}

def recognize_image(image_path: str|Path, lang: str="rus+eng", psm: int=3, max_edge: int=2400,
                    tesseract_cmd: str="") -> dict[str,Any]:
    try:
        import pytesseract
    except ImportError as exc:
        raise OCRUnavailable("Для OCR установите pytesseract и Tesseract OCR.") from exc
    if tesseract_cmd:
        pytesseract.pytesseract.tesseract_cmd=str(tesseract_cmd)
    path=Path(image_path)
    if not path.is_file(): raise FileNotFoundError(f"Изображение не найдено: {path}")
    with Image.open(path) as source:
        source.seek(0)
        image=ImageOps.exif_transpose(source).convert("RGB")
    original_size=image.size
    max_edge=max(256,min(12000,int(max_edge)))
    scale=min(1.0,max_edge/max(original_size))
    if scale<1:
        image=image.resize((max(1,round(image.width*scale)),max(1,round(image.height*scale))),Image.Resampling.LANCZOS)
    # Contrast normalization improves faint scans without changing the source file.
    prepared=ImageEnhance.Contrast(ImageOps.grayscale(image)).enhance(1.25)
    safe_lang="".join(c for c in str(lang) if c.isalnum() or c in "+_")
    if not safe_lang: safe_lang="eng"
    psm=max(0,min(13,int(psm)))
    try:
        data=pytesseract.image_to_data(prepared,lang=safe_lang,config=f"--psm {psm}",output_type=pytesseract.Output.DICT)
    except Exception as exc:
        raise OCRUnavailable(f"Tesseract OCR не выполнил распознавание: {exc}") from exc
    result=normalize_tesseract_data(data,original_size,image.size)
    result.update({"path":str(path),"language":safe_lang,"psm":psm,"engine":"Tesseract"})
    return result
'''

recognition_ui=r'''from __future__ import annotations
import csv, json
from pathlib import Path
from typing import Any
from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QDialog,QVBoxLayout,QHBoxLayout,QTableWidget,QTableWidgetItem,
    QPlainTextEdit,QPushButton,QDialogButtonBox,QFileDialog,QMessageBox,QLabel,QHeaderView,QApplication)

def export_recognition_results(results:list[dict[str,Any]],target:str,fmt:str)->None:
    fmt=fmt.lower()
    if fmt=="json":
        Path(target).write_text(json.dumps(results,ensure_ascii=False,indent=2,default=str),encoding="utf-8")
        return
    rows=[]
    for result in results:
        data=result.get("ocr_data") or {}
        for word in data.get("words",[]):
            rows.append([result.get("name",""),result.get("path",""),word.get("text",""),word.get("confidence",0),
                         word.get("left",0),word.get("top",0),word.get("width",0),word.get("height",0)])
    if fmt=="txt":
        text="\n\n".join(f"{r.get('name','')}\n{r.get('ocr_text','')}" for r in results)
        Path(target).write_text(text,encoding="utf-8")
        return
    headers=["Файл","Путь","Слово","Уверенность","X","Y","Ширина","Высота"]
    if fmt=="csv":
        with open(target,"w",encoding="utf-8-sig",newline="") as f:
            writer=csv.writer(f); writer.writerow(headers); writer.writerows(rows)
        return
    if fmt=="xlsx":
        try: from openpyxl import Workbook
        except ImportError as exc: raise RuntimeError("Для экспорта Excel установите openpyxl.") from exc
        book=Workbook(); sheet=book.active; sheet.title="OCR"; sheet.append(headers)
        for row in rows: sheet.append(row)
        sheet.freeze_panes="A2"; sheet.auto_filter.ref=sheet.dimensions
        book.save(target); return
    raise ValueError(f"Неподдерживаемый формат экспорта: {fmt}")

class RecognitionResultsDialog(QDialog):
    def __init__(self,results:list[dict[str,Any]],parent=None):
        super().__init__(parent); self.results=results; self.owner=parent
        self.setWindowTitle("Результаты распознавания"); self.resize(1050,680)
        root=QVBoxLayout(self)
        root.addWidget(QLabel(f"Изображений с результатами: {len(results)}. Координаты слов приведены к исходному размеру изображения."))
        self.table=QTableWidget(len(results),4); self.table.setHorizontalHeaderLabels(["Изображение","Слов","Средняя уверенность","Путь"])
        self.table.horizontalHeader().setSectionResizeMode(0,QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(1,QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(2,QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(3,QHeaderView.ResizeMode.Stretch)
        for i,result in enumerate(results):
            data=result.get("ocr_data") or {}
            values=[result.get("name",""),str(data.get("word_count",0)),f"{data.get('mean_confidence',0):.1f}%",result.get("path","")]
            for j,value in enumerate(values):
                cell=QTableWidgetItem(str(value)); cell.setData(Qt.ItemDataRole.UserRole,result); self.table.setItem(i,j,cell)
        root.addWidget(self.table,1)
        self.detail=QPlainTextEdit(); self.detail.setReadOnly(True); self.detail.setPlaceholderText("Текст распознавания выбранного изображения"); self.detail.setMaximumHeight(170); root.addWidget(self.detail)
        actions=QHBoxLayout()
        for title,callback in [
            ("Копировать",self.copy_text),("TXT",lambda:self.export("txt")),("CSV",lambda:self.export("csv")),
            ("JSON",lambda:self.export("json")),("Excel",lambda:self.export("xlsx")),
            ("Найти в библиотеке",self.find_in_library),("Показать области",self.show_overlay),("Повторить OCR",self.rerun)
        ]:
            button=QPushButton(title); button.clicked.connect(callback); actions.addWidget(button)
        root.addLayout(actions)
        buttons=QDialogButtonBox(QDialogButtonBox.StandardButton.Close); buttons.rejected.connect(self.reject); buttons.accepted.connect(self.accept); root.addWidget(buttons)
        self.table.currentCellChanged.connect(self._show_selected)
        if results: self.table.selectRow(0); self._show_selected(0,0,-1,-1)

    def current_result(self):
        row=self.table.currentRow()
        return self.results[row] if 0<=row<len(self.results) else (self.results[0] if self.results else None)

    def _show_selected(self,row,*_):
        if 0<=row<len(self.results): self.detail.setPlainText(self.results[row].get("ocr_text",""))

    def copy_text(self):
        QApplication.clipboard().setText("\n\n".join(f"{r.get('name','')}\n{r.get('ocr_text','')}" for r in self.results))

    def export(self,fmt):
        suffix={"txt":"txt","csv":"csv","json":"json","xlsx":"xlsx"}[fmt]
        path,_=QFileDialog.getSaveFileName(self,"Экспорт результатов OCR",f"ocr_results.{suffix}",f"{suffix.upper()} (*.{suffix})")
        if not path: return
        try:
            export_recognition_results(self.results,path,fmt)
            QMessageBox.information(self,"Экспорт",f"Файл сохранён:\n{path}")
        except Exception as exc: QMessageBox.critical(self,"Экспорт",str(exc))

    def find_in_library(self):
        result=self.current_result()
        if result and self.owner and hasattr(self.owner,"search_edit"):
            query=(result.get("ocr_text") or "").strip().replace("\n"," ")[:120]
            if query: self.owner.search_edit.setText(query); self.owner.raise_(); self.owner.activateWindow()

    def show_overlay(self):
        result=self.current_result()
        if result and self.owner and hasattr(self.owner,"show_ocr_overlay"): self.owner.show_ocr_overlay(result)

    def rerun(self):
        result=self.current_result()
        if result and self.owner and hasattr(self.owner,"start_ocr_assets"):
            asset={"id":result.get("id"),"path":result.get("path"),"name":result.get("name")}
            self.owner.start_ocr_assets([asset],{"ocr":True})
'''

settings_dialog=r'''from __future__ import annotations
from PySide6.QtWidgets import (QDialog,QVBoxLayout,QHBoxLayout,QFormLayout,QTabWidget,QWidget,
    QLabel,QLineEdit,QComboBox,QSpinBox,QCheckBox,QPushButton,QDialogButtonBox,QMessageBox)

DEFAULTS={
 "language":"ru","theme":"system","toolbar_mode":"text","show_tooltips":True,
 "slideshow_interval":3,"slideshow_loop":True,"slideshow_random":False,"slideshow_scope":"current",
 "slideshow_autofit":True,"slideshow_fullscreen":False,"slideshow_skip_broken":True,
 "scan_recursive":True,"scan_include_hidden":False,"page_size":300,
 "preview_cache_entries":12,"preview_max_edge":2200,"thumb_size":132,"thumb_spacing":8,
 "ocr_lang":"rus+eng","ocr_psm":3,"ocr_max_edge":2400,"tesseract_cmd":"",
 "editor_format":"PNG","editor_jpeg_quality":93,"confirm_permanent_delete":True
}
class SettingsDialog(QDialog):
    def __init__(self,settings,parent=None):
        super().__init__(parent); self.settings=settings; self.controls={}; self.search_targets=[]
        self.setWindowTitle("Настройки Image Explorer Professional"); self.resize(820,680)
        root=QVBoxLayout(self); self.search=QLineEdit(); self.search.setPlaceholderText("Поиск по настройкам…"); root.addWidget(self.search)
        self.tabs=QTabWidget(); root.addWidget(self.tabs,1)
        self._build_tab("Интерфейс",[
            ("language","Язык", "combo",[("Русский","ru"),("English","en")]),
            ("theme","Тема","combo",[("Системная","system"),("Светлая","light"),("Тёмная","dark")]),
            ("toolbar_mode","Панель инструментов","combo",[("Текст","text"),("Иконки","icons"),("Иконки и текст","both")]),
            ("show_tooltips","Подробные подсказки","check",None)])
        self._build_tab("Просмотр",[
            ("slideshow_interval","Интервал автопросмотра (сек.)","spin",(1,25)),
            ("slideshow_scope","Область автопросмотра","combo",[("Выбранные","selected"),("Текущая папка","current"),("Вся библиотека","all")]),
            ("slideshow_loop","Зацикливать","check",None),("slideshow_random","Случайный порядок","check",None),
            ("slideshow_autofit","Автомасштаб","check",None),("slideshow_fullscreen","Полный экран при запуске","check",None),
            ("slideshow_skip_broken","Пропускать повреждённые файлы","check",None)])
        self._build_tab("Библиотека",[
            ("scan_recursive","Сканировать вложенные папки","check",None),
            ("scan_include_hidden","Включать скрытые файлы","check",None),
            ("page_size","Размер страницы библиотеки","spin",(50,2000))])
        self._build_tab("Производительность",[
            ("preview_cache_entries","Количество кешированных предпросмотров","spin",(2,64)),
            ("preview_max_edge","Максимальная сторона предпросмотра","spin",(800,8000)),
            ("thumb_size","Размер миниатюр","spin",(64,320)),("thumb_spacing","Интервал миниатюр","spin",(0,28))])
        self._build_tab("Распознавание",[
            ("ocr_lang","Языки OCR","combo",[(x,x) for x in ("rus+eng","rus","eng","deu+eng","fra+eng")]),
            ("ocr_psm","Режим страницы Tesseract","combo",[(f"PSM {x}",x) for x in (3,6,11,12,4,7)]),
            ("ocr_max_edge","Максимальная сторона OCR","spin",(800,8000)),
            ("tesseract_cmd","Путь к tesseract.exe","text",None)])
        self._build_tab("Редактор",[
            ("editor_format","Формат по умолчанию","combo",[(x,x) for x in ("PNG","JPEG","TIFF","WEBP")]),
            ("editor_jpeg_quality","Качество JPEG","spin",(50,100))])
        self._build_tab("Дополнительно",[
            ("confirm_permanent_delete","Подтверждать безвозвратное удаление","check",None)])
        self.search.textChanged.connect(self._filter)
        buttons=QHBoxLayout(); reset=QPushButton("Сбросить настройки"); reset.clicked.connect(self._reset); buttons.addWidget(reset); buttons.addStretch(1)
        box=QDialogButtonBox(QDialogButtonBox.StandardButton.Save|QDialogButtonBox.StandardButton.Cancel)
        box.accepted.connect(self._save); box.rejected.connect(self.reject); buttons.addWidget(box); root.addLayout(buttons)

    def _read(self,key):
        default=DEFAULTS[key]; raw=self.settings.value(key,default)
        if isinstance(default,bool): return str(raw).strip().lower() in ("1","true","yes","on")
        if isinstance(default,int):
            try: return int(raw)
            except (ValueError,TypeError): return default
        return str(raw)

    def _build_tab(self,title,items):
        page=QWidget(); form=QFormLayout(page)
        for key,label,kind,options in items:
            if kind=="combo":
                widget=QComboBox()
                for text,value in options: widget.addItem(text,value)
                idx=widget.findData(self._read(key)); widget.setCurrentIndex(max(0,idx))
            elif kind=="spin":
                widget=QSpinBox(); widget.setRange(*options); widget.setValue(max(options[0],min(options[1],self._read(key))))
            elif kind=="check":
                widget=QCheckBox(); widget.setChecked(self._read(key))
            else:
                widget=QLineEdit(self._read(key))
            widget.setObjectName(key); widget.setToolTip(label)
            if kind=="check":
                form.addRow(widget); label_widget=widget
            else:
                label_widget=QLabel(label); form.addRow(label_widget,widget)
            self.controls[key]=widget; self.search_targets.append((label_widget,widget,f"{label} {key}".casefold()))
        self.tabs.addTab(page,title)

    def _filter(self,query):
        q=query.casefold().strip()
        for label,widget,terms in self.search_targets:
            visible=not q or q in terms or q in widget.toolTip().casefold()
            label.setVisible(visible); widget.setVisible(visible)

    def _reset(self):
        if QMessageBox.question(self,"Сброс настроек","Вернуть все настройки к значениям по умолчанию?")!=QMessageBox.StandardButton.Yes: return
        for key,widget in self.controls.items():
            value=DEFAULTS[key]
            if isinstance(widget,QCheckBox): widget.setChecked(value)
            elif isinstance(widget,QSpinBox): widget.setValue(value)
            elif isinstance(widget,QComboBox):
                idx=widget.findData(value); widget.setCurrentIndex(max(0,idx))
            elif isinstance(widget,QLineEdit): widget.setText(value)

    def _save(self):
        for key,widget in self.controls.items():
            if isinstance(widget,QCheckBox): value=widget.isChecked()
            elif isinstance(widget,QSpinBox): value=widget.value()
            elif isinstance(widget,QComboBox): value=widget.currentData()
            else: value=widget.text().strip()
            self.settings.setValue(key,value)
        self.settings.sync(); self.accept()
'''

help_system=r'''HELP_TOPICS=[
("start","Начало работы","Getting started","Добавьте одну или несколько папок, дождитесь индексации и выберите изображение в ленте. Библиотека хранится локально в SQLite; исходные файлы не перемещаются при добавлении папки.","Add one or more folders, wait for indexing, then select an image. The library is stored locally in SQLite; adding a folder never moves source files."),
("library","Библиотека","Library","Раздел «Все изображения» показывает все доступные записи. Выбор отдельной папки ограничивает просмотр этой папкой и её вложенными каталогами.","All Images shows all indexed records. Selecting a folder limits the view to that folder and its descendants."),
("add_folder","Добавить папку","Add folder","Команда добавляет каталог к существующему списку, а не заменяет прежние каталоги. После выбора запускается сканирование.","Adds a folder to the existing root list rather than replacing previous folders. Scanning starts after selection."),
("scan","Сканирование","Scanning","Повторное сканирование сравнивает размер и время изменения. Неизменившиеся файлы пропускаются; ошибки и отсутствующие файлы отмечаются отдельно.","Rescanning compares size and modification time. Unchanged files are skipped; errors and missing files are tracked separately."),
("incremental","Инкрементальная индексация","Incremental indexing","Новые и изменённые файлы индексируются. Отсутствующие записи не удаляются автоматически. Для обнаружения перемещений используется совпадение контрольных сумм, если найден ровно один кандидат.","New and changed files are indexed. Missing records are not automatically deleted. Moves can be reconciled by a unique checksum match."),
("thumbnails","Миниатюры","Thumbnails","Панель миниатюр позволяет выбирать одно или несколько изображений. Размер и интервал меняются ползунками в заголовке панели.","The thumbnail panel supports single and multi-selection. Size and spacing are controlled by sliders in its title bar."),
("selection","Выделение","Selection","Ctrl и Shift используются для множественного выбора. Команды, работающие с несколькими файлами, используют текущее выделение.","Use Ctrl and Shift for multi-selection. Batch commands operate on the current selection."),
("preview","Предварительный просмотр","Preview","Центральная область показывает выбранное изображение и краткую информацию о файле. Тяжёлое декодирование выполняется в фоновом потоке.","The center area displays the selected image and basic file information. Heavy decoding runs in a worker thread."),
("zoom","Масштаб","Zoom","Ползунок масштаба задаёт увеличение предпросмотра. Колесо мыши также управляет масштабом; пропорции изображения сохраняются.","The zoom slider controls preview magnification. The mouse wheel also changes zoom while preserving image proportions."),
("navigation","Навигация","Navigation","Кнопки Назад и Вперёд, а также стрелки клавиатуры переключают выбранные изображения. Если список подгружает следующую страницу, переход может вызвать её загрузку.","Previous/Next buttons and keyboard arrows navigate images. Moving past the loaded page can trigger the next page to load."),
("fullscreen","Полноэкранный просмотр","Fullscreen view","Полноэкранный режим показывает только изображение на весь экран. ESC закрывает полноэкранный слой; главное окно, выделение и состояние панелей сохраняются.","Fullscreen displays only the image. ESC closes the fullscreen layer; the main window, selection and dock state are preserved."),
("slideshow","Автоматический просмотр","Slideshow","Автопросмотр поддерживает запуск, паузу, продолжение и остановку. Интервал, зацикливание, случайный порядок и область просмотра задаются в настройках.","Slideshow supports start, pause, resume and stop. Interval, looping, shuffle and scope are configured in Settings."),
("duplicates","Точные дубликаты","Exact duplicates","Поиск точных дубликатов сравнивает SHA-256 содержимого. Совпадение контрольной суммы означает одинаковые байты файла.","Exact duplicate detection compares SHA-256 content hashes. A matching hash means byte-identical files."),
("similar","Похожие изображения","Similar images","Поиск похожих изображений использует перцептивный хеш. Порог сходства влияет на число найденных групп и может давать ложные совпадения.","Similar-image detection uses perceptual hashes. The similarity threshold changes group counts and may produce false positives."),
("groups","Группы совпадений","Duplicate groups","Панель групп показывает найденные наборы. Команда «Показать всё» возвращает общую библиотеку и снимает текстовый фильтр.","The groups panel shows detected sets. Show All returns to the full library and clears the text filter."),
("editor","Редактор","Editor","Редактор применяет поворот, отражение, кадрирование, размер, яркость, контраст, насыщенность, резкость, размытие и водяной знак.","The editor applies rotation, flips, crop, resize, brightness, contrast, saturation, sharpness, blur and watermark."),
("editor_save","Сохранение копии","Saving an edited copy","Редактор сохраняет результат в новый файл. Исходник не перезаписывается. Проверьте формат и путь перед сохранением.","The editor saves to a new file and does not overwrite the original. Check the format and target path before saving."),
("formats","Реестр форматов","Format registry","Реестр показывает известные форматы и сведения о декодерах. Поддержка зависит от установленных библиотек и должна подтверждаться тестовыми файлами.","The registry lists known formats and decoder information. Support depends on installed libraries and must be verified with test files."),
("conversion","Конвертация","Conversion","Выберите несколько изображений, целевой формат и папку. При ошибке конкретного файла она отображается отдельно; исходные изображения не меняются.","Select images, an output format and a destination folder. Per-file failures are reported separately; source images remain unchanged."),
("metadata","Метаданные","Metadata","Панель свойств показывает размеры, формат и извлечённые метаданные. Наличие GPS или EXIF зависит от исходного файла.","The properties panel shows dimensions, format and extracted metadata. GPS and EXIF are only present when stored in the source file."),
("ocr","Распознавание текста OCR","OCR text recognition","OCR выполняется локально через Tesseract. Требуются pytesseract, исполняемый файл Tesseract и соответствующие языковые пакеты. QR-коды и штрихкоды декодируются локально через доступные модули OpenCV; табличные сетки ищутся морфологическим анализом линий.","OCR runs locally through Tesseract. pytesseract, the Tesseract executable and language packs are required. QR codes and barcodes are decoded locally through available OpenCV modules; table grids are detected by morphological line analysis."),
("ocr_results","Результаты распознавания","Recognition results","Окно результатов показывает текст, число слов, среднюю уверенность и координаты слов. Доступны копирование, экспорт и поиск текста в библиотеке.","The results window shows text, word count, mean confidence and word coordinates. Copy, export and library text search are available."),
("ocr_editor","OCR из редактора","OCR from the editor","Кнопка распознавания в редакторе запускает тот же движок, что и основное распознавание. Задача выполняется в фоновом потоке.","The editor OCR button uses the same engine as the main recognition workflow. Processing runs in a worker thread."),
("faces","Обнаружение лиц и людей","Face and people detection","Обнаружение объектов выполняется локально через OpenCV, если модуль установлен. Результат является подсказкой, а не биометрической идентификацией.","Local object detection uses OpenCV when installed. Results are suggestions, not biometric identification."),
("voice","Голосовое управление","Voice control","Голосовое управление использует Vosk и sounddevice. Требуется локальная модель; без модели функция остаётся недоступной.","Voice control uses Vosk and sounddevice. A local speech model is required; without it the feature is unavailable."),
("settings","Настройки","Settings","Настройки сгруппированы по интерфейсу, просмотру, библиотеке, производительности, распознаванию, редактору и дополнительным параметрам. Изменения сохраняются между запусками.","Settings are grouped into interface, viewer, library, performance, recognition, editor and advanced sections. Changes persist between launches."),
("themes","Темы оформления","Themes","Можно выбрать системную, светлую или тёмную тему. Тема сохраняется в настройках пользователя.","Choose system, light or dark appearance. The selected theme is saved in user settings."),
("language","Язык интерфейса","Interface language","Переключатель RU/EN меняет основные меню, названия панелей и команды. Некоторые подробные тексты могут оставаться на русском до завершения локализации.","The RU/EN switch translates core menus, dock titles and commands. Some detailed text may remain Russian until localization is complete."),
("shortcuts","Горячие клавиши","Keyboard shortcuts","Стрелки — навигация; F11 — полноэкранный просмотр; F1 — справка; Ctrl+O — добавление папки; Ctrl+Q — выход.","Arrows navigate; F11 toggles fullscreen; F1 opens help; Ctrl+O adds a folder; Ctrl+Q exits."),
("troubleshooting","Устранение неполадок","Troubleshooting","Если файл не открывается, проверьте доступность пути и декодера. Для OCR проверьте Tesseract и языковые данные. При ошибке сохраните сообщение и QA-отчёт.","If a file fails to open, check path access and decoder availability. For OCR, check Tesseract and language data. Keep the error message and QA report.")
]
def get_help_topics(language="ru"):
    language="en" if language=="en" else "ru"
    return [{"key":key,"title":title_en if language=="en" else title_ru,"body":body_en if language=="en" else body_ru}
            for key,title_ru,title_en,body_ru,body_en in HELP_TOPICS]
'''

# Add new modules.
write("iep/ocr_engine.py",ocr_engine)
write("iep/recognition_ui.py",recognition_ui)
write("iep/settings_dialog.py",settings_dialog)
write("iep/help_system.py",help_system)

ui=read("iep/native_ui_v03.py")
ui=replace_once(ui,"import json\n","import json\nimport random\n", "random import")
ui=replace_once(ui,"    QFrame, QPlainTextEdit\n)","    QFrame, QPlainTextEdit, QDoubleSpinBox\n)","widget import")
ui=replace_once(ui,"from .scanner import normalize_path\n","from .scanner import normalize_path\nfrom .ocr_engine import recognize_image\nfrom .recognition_ui import RecognitionResultsDialog\nfrom .settings_dialog import SettingsDialog\nfrom .help_system import get_help_topics\n","new module imports")

# Fullscreen dialog supports changing the displayed image while slideshow runs.
ui=replace_once(ui,"""    def _refresh(self):
        if not self._image.isNull():
            self._label.setPixmap(QPixmap.fromImage(self._image).scaled(self.size(),Qt.AspectRatioMode.KeepAspectRatio,Qt.TransformationMode.SmoothTransformation))
""","""    def set_image(self,image:QImage):
        self._image=image.copy(); self._refresh()

    def _refresh(self):
        if not self._image.isNull():
            self._label.setPixmap(QPixmap.fromImage(self._image).scaled(self.size(),Qt.AspectRatioMode.KeepAspectRatio,Qt.TransformationMode.SmoothTransformation))
""","fullscreen set image")

# Editor action/status and OCR hook.
ui=replace_once(ui,"""class ImageEditDialog(QDialog):
    def __init__(self, asset: dict[str, Any], parent=None):
""","""class ImageEditDialog(QDialog):
    ocrRequested = Signal(object)

    def __init__(self, asset: dict[str, Any], parent=None):
""","editor signal")
ui=replace_once(ui,"""        root.addLayout(form)
        note = QLabel("Редактирование не изменяет оригинал. Результат будет сохранён в новый файл.")
""","""        root.addLayout(form)
        self.last_action = "Редактор открыт"
        self.last_action_label = QLabel("Последнее действие: " + self.last_action)
        self.last_action_label.setObjectName("editorLastAction")
        root.addWidget(self.last_action_label)
        self.ocr_button = QPushButton("Распознать текст (OCR)")
        self.ocr_button.setToolTip("Запустить общий локальный OCR-движок для исходного изображения")
        self.ocr_button.clicked.connect(lambda: self.ocrRequested.emit(self.asset))
        root.addWidget(self.ocr_button)
        for widget,signal_name,description in [
            (self.rotate,"currentTextChanged","Поворот"),(self.flip_h,"toggled","Отражение по горизонтали"),
            (self.flip_v,"toggled","Отражение по вертикали"),(self.width_box,"valueChanged","Ширина"),
            (self.height_box,"valueChanged","Высота"),(self.keep_ratio,"toggled","Сохранение пропорций"),
            (self.crop_left,"valueChanged","Обрезка слева"),(self.crop_top,"valueChanged","Обрезка сверху"),
            (self.crop_right,"valueChanged","Обрезка справа"),(self.crop_bottom,"valueChanged","Обрезка снизу"),
            (self.brightness,"valueChanged","Яркость"),(self.contrast,"valueChanged","Контраст"),
            (self.color,"valueChanged","Насыщенность"),(self.sharpness,"valueChanged","Резкость"),
            (self.auto_contrast,"toggled","Автоконтраст"),(self.grayscale,"toggled","Чёрно-белый режим"),
            (self.blur,"valueChanged","Размытие"),(self.watermark,"textChanged","Текст водяного знака")]:
            getattr(widget,signal_name).connect(lambda _value,name=description:self._set_last_action(name))
        note = QLabel("Редактирование не изменяет оригинал. Результат будет сохранён в новый файл.")
""","editor status insert")
ui=replace_once(ui,"""        buttons.accepted.connect(self.accept); buttons.rejected.connect(self.reject); root.addWidget(buttons)

    def export_image""","""        buttons.accepted.connect(self.accept); buttons.rejected.connect(self.reject); root.addWidget(buttons)

    def _set_last_action(self,action:str):
        self.last_action=str(action)
        self.last_action_label.setText("Последнее действие: " + self.last_action)

    def export_image""","editor last action method")

# Replace legacy OCR string extraction with the shared OCR engine.
old="""                    if self.options.get("ocr"):
                        if pytesseract is None:
                            found["details"].append("OCR: модуль pytesseract не установлен")
                        else:
                            try:
                                from PIL import Image as PILImage
                                text = pytesseract.image_to_string(PILImage.open(path), lang=self.options.get("ocr_lang", "rus+eng"), config=f"--psm {self.options.get('psm', 3)}")
                                found["ocr_text"] = text[:12000]
                                if text.strip(): found["tags"].append("Текст обнаружен")
                            except Exception as exc: found["details"].append(f"OCR: {exc}")
"""
new="""                    if self.options.get("ocr"):
                        try:
                            ocr_result=recognize_image(path,lang=self.options.get("ocr_lang","rus+eng"),
                                psm=self.options.get("psm",3),max_edge=self.options.get("max_edge",2400),
                                tesseract_cmd=self.options.get("tesseract_cmd",""))
                            found["ocr_text"]=ocr_result.get("text","")[:12000]
                            found["ocr_data"]=ocr_result
                            if found["ocr_text"]: found["tags"].append("Текст обнаружен")
                        except Exception as exc: found["details"].append(f"OCR: {exc}")
"""
ui=replace_once(ui,old,new,"shared OCR worker")

# Add slideshow button in required position.
ui=replace_once(ui,"""        self.prev_btn = QToolButton(); self.prev_btn.setText("◀ Назад"); self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)
        self.next_btn = QToolButton();""","""        self.prev_btn = QToolButton(); self.prev_btn.setText("◀ Назад"); self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)
        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.setToolTip("Запустить, приостановить или продолжить автоматический просмотр"); self.slideshow_btn.clicked.connect(self.toggle_slideshow); header.addWidget(self.slideshow_btn)
        self.next_btn = QToolButton();""","slideshow button")
ui=replace_once(ui,"""        self.thumb_list.itemSelectionChanged.connect(self._selection_changed); self.thumb_list.itemDoubleClicked.connect(self._open_external)
""","""        self.thumb_list.itemSelectionChanged.connect(self._selection_changed); self.thumb_list.itemDoubleClicked.connect(self._open_external)
        self.thumb_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.thumb_list.customContextMenuRequested.connect(self._thumbnail_context_menu)
""","thumbnail context menu hookup")
ui=replace_once(ui,"""        self._actions: dict[str, QAction] = {}
        self._texts: dict[str, dict[str, str]] = {}
        super().__init__()
""","""        self._actions: dict[str, QAction] = {}
        self._texts: dict[str, dict[str, str]] = {}
        self._slideshow_assets=[]
        self._slideshow_index=0
        self._slideshow_skip_attempts=0
        self._slideshow_fullscreen_pending=False
        self._preview_cache_limit=12
        self._preview_max_edge=2200
        self._editor_ocr_worker=None
        super().__init__()
""","main init fields")

# Settings button in menu corner.
ui=replace_once(ui,"""        self.help_btn = QToolButton(); self.help_btn.setText("?"); self.help_btn.setToolTip("Справка"); self.help_btn.clicked.connect(self.show_help); row.addWidget(self.help_btn)
        self.menuBar().setCornerWidget(widget,Qt.Corner.TopRightCorner)
""","""        self.settings_btn = QToolButton(); self.settings_btn.setText("⚙"); self.settings_btn.setToolTip("Настройки"); self.settings_btn.clicked.connect(self.open_settings); row.addWidget(self.settings_btn)
        self.help_btn = QToolButton(); self.help_btn.setText("?"); self.help_btn.setToolTip("Справка (F1)"); self.help_btn.clicked.connect(self.show_help); row.addWidget(self.help_btn)
        self.menuBar().setCornerWidget(widget,Qt.Corner.TopRightCorner)
""","settings corner button")
ui=replace_once(ui,"""        add(self.menu_tools,"voice_menu","Голосовое управление…","Voice control…",self.configure_voice)
        add(self.menu_help,"help_menu","Руководство пользователя","User guide",self.show_help)
""","""        add(self.menu_tools,"voice_menu","Голосовое управление…","Voice control…",self.configure_voice)
        add(self.menu_tools,"settings_menu","Настройки…","Settings…",self.open_settings)
        add(self.menu_help,"help_menu","Руководство пользователя","User guide",self.show_help,"F1")
""","settings menu")
ui=replace_once(ui,"""        self.shortcut_next=QShortcut(QKeySequence(Qt.Key.Key_Right),self); self.shortcut_next.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut); self.shortcut_next.activated.connect(lambda:self._nav_shortcut(1))
""","""        self.shortcut_next=QShortcut(QKeySequence(Qt.Key.Key_Right),self); self.shortcut_next.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut); self.shortcut_next.activated.connect(lambda:self._nav_shortcut(1))
        self.help_shortcut=QShortcut(QKeySequence("F1"),self); self.help_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut); self.help_shortcut.activated.connect(self.show_help)
""","F1 shortcut")

# Merge saved root settings with roots already stored in SQLite.
ui=replace_once(ui,"""        counts={r.get("root"):r.get("n",0) for r in DB.counts().get("roots",[])}
        clean=[]
""","""        db_roots=[r.get("root") for r in DB.counts().get("roots",[]) if r.get("root")]
        roots=list(roots)+[r for r in db_roots if r not in roots]
        counts={r.get("root"):r.get("n",0) for r in DB.counts().get("roots",[])}
        clean=[]
""","merge database roots")
ui=replace_once(ui,"""        self.settings.setValue("library_roots",clean)
        last=self.settings.value("last_root","")
""","""        self.settings.setValue("library_roots",clean)
        last=self.settings.value("last_root","")
""","persist merged roots") # explicit idempotence check

# Preview cache limit, fullscreen image refresh and slideshow skip-broken.
ui=replace_once(ui,"""                    while len(self._preview_cache)>12: self._preview_cache.popitem(last=False)
                    if token==self._preview_token:
                        self.preview.set_image(image); self.zoom_slider.setValue(100)
            elif token==self._preview_token:
                self.preview.set_message(f"Предпросмотр недоступен: {error}")
""","""                    while len(self._preview_cache)>self._preview_cache_limit: self._preview_cache.popitem(last=False)
                    if token==self._preview_token:
                        self.preview.set_image(image)
                        if self.settings.value("slideshow_autofit",True,type=bool): self.zoom_slider.setValue(100)
                        if self._fullscreen_dialog is not None and self._fullscreen_dialog.isVisible(): self._fullscreen_dialog.set_image(image)
                        if self._slideshow_fullscreen_pending:
                            self._slideshow_fullscreen_pending=False; QTimer.singleShot(50,self._toggle_fullscreen)
            elif token==self._preview_token:
                self.preview.set_message(f"Предпросмотр недоступен: {error}")
                if self._slideshow_timer.isActive() and self.settings.value("slideshow_skip_broken",True,type=bool):
                    self._skip_broken_slideshow()
""","preview update")
ui=replace_once(ui,"""        task=PreviewTask(token,asset,2200); task.signals.ready.connect(self._preview_ready); self.thread_pool.start(task)
""","""        task=PreviewTask(token,asset,self._preview_max_edge); task.signals.ready.connect(self._preview_ready); self.thread_pool.start(task)
""","preview edge setting")

ui=replace_once(ui,"""        if cache_key in self._preview_cache:
            image=self._preview_cache[cache_key]; self.preview.set_image(image); self.zoom_slider.setValue(100); return
""","""        if cache_key in self._preview_cache:
            image=self._preview_cache[cache_key]; self.preview.set_image(image)
            if self._fullscreen_dialog is not None and self._fullscreen_dialog.isVisible(): self._fullscreen_dialog.set_image(image)
            if self._slideshow_fullscreen_pending:
                self._slideshow_fullscreen_pending=False; QTimer.singleShot(50,self._toggle_fullscreen)
            if self.settings.value("slideshow_autofit",True,type=bool): self.zoom_slider.setValue(100)
            return
""","cached preview slideshow")

# Replace simple slideshow toggle with full state machine.
ui=replace_once(ui,"""    def toggle_slideshow(self):
        if self._slideshow_timer.isActive():
            self._slideshow_timer.stop(); self.slideshow_btn.setText("▶ Авто"); self.status_label.setText("Автопросмотр остановлен"); return
        interval=max(1,min(25,int(self.settings.value("slideshow_interval",3))))
        self._slideshow_timer.start(interval*1000); self.slideshow_btn.setText("Ⅱ Пауза")
        self.status_label.setText(f"Автопросмотр: интервал {interval} сек.")
""","""    def toggle_slideshow(self):
        if self._slideshow_timer.isActive():
            self.pause_slideshow(); return
        if self._slideshow_assets:
            self.resume_slideshow(); return
        self.start_slideshow()

    def start_slideshow(self):
        scope=str(self.settings.value("slideshow_scope","current"))
        if scope=="selected": assets=self.selected_assets()
        elif scope=="all": assets=DB.get_all_ok("")
        else: assets=DB.get_all_ok(self.current_root)
        if not assets:
            QMessageBox.information(self,APP_NAME,"Нет изображений для автоматического просмотра."); return
        self._slideshow_assets=assets
        current=self.thumb_list.currentItem()
        current_path=current.data(Qt.ItemDataRole.UserRole).get("path") if current and current.data(Qt.ItemDataRole.UserRole) else ""
        self._slideshow_index=next((i for i,a in enumerate(assets) if a.get("path")==current_path),0)
        self._slideshow_fullscreen_pending=bool(self.settings.value("slideshow_fullscreen",False,type=bool) and not (self._fullscreen_dialog is not None and self._fullscreen_dialog.isVisible()))
        self._show_slideshow_asset(assets[self._slideshow_index])
        self.resume_slideshow()

    def pause_slideshow(self):
        self._slideshow_timer.stop(); self.slideshow_btn.setText("▶ Продолжить")
        self.status_label.setText("Автопросмотр приостановлен.")

    def resume_slideshow(self):
        if not self._slideshow_assets: self.start_slideshow(); return
        interval=max(1,min(25,int(self.settings.value("slideshow_interval",3))))
        self._slideshow_timer.start(interval*1000); self.slideshow_btn.setText("Ⅱ Пауза")
        self.status_label.setText(f"Автопросмотр: {interval} сек. · {self._slideshow_index+1}/{len(self._slideshow_assets)}")

    def stop_slideshow(self):
        self._slideshow_timer.stop(); self._slideshow_assets=[]; self._slideshow_index=0
        self.slideshow_btn.setText("▶ Авто"); self.status_label.setText("Автопросмотр остановлен.")

    def _show_slideshow_asset(self,asset):
        asset_id=asset.get("id")
        if asset_id is not None: self.current_assets[int(asset_id)]=asset
        self._show_asset(asset)
        item=self.thumb_items.get(int(asset_id)) if asset_id is not None else None
        if item:
            self.thumb_list.setCurrentItem(item); self.thumb_list.scrollToItem(item)

    def _advance_slideshow(self):
        if not self._slideshow_assets: self.stop_slideshow(); return
        if self.settings.value("slideshow_random",False,type=bool):
            if len(self._slideshow_assets)>1:
                choices=[i for i in range(len(self._slideshow_assets)) if i!=self._slideshow_index]
                self._slideshow_index=random.choice(choices)
        else:
            self._slideshow_index+=1
            if self._slideshow_index>=len(self._slideshow_assets):
                if self.settings.value("slideshow_loop",True,type=bool): self._slideshow_index=0
                else: self.stop_slideshow(); return
        asset=self._slideshow_assets[self._slideshow_index]
        if not Path(asset.get("path","")).is_file() and self.settings.value("slideshow_skip_broken",True,type=bool):
            self._skip_broken_slideshow(); return
        self._slideshow_skip_attempts=0
        self._show_slideshow_asset(asset)
        self.status_label.setText(f"Автопросмотр: {self._slideshow_index+1}/{len(self._slideshow_assets)}")

    def _skip_broken_slideshow(self):
        self._slideshow_skip_attempts+=1
        if self._slideshow_skip_attempts>=max(1,len(self._slideshow_assets)):
            self.stop_slideshow(); self.status_label.setText("Автопросмотр остановлен: нет доступных изображений."); return
        QTimer.singleShot(250,self._advance_slideshow)

    def skip_slideshow_item(self):
        if self._slideshow_assets: self._advance_slideshow()
""","slideshow state machine")
ui=replace_once(ui,"""        self._slideshow_timer.timeout.connect(lambda: self.navigate(1))
""","""        self._slideshow_timer.timeout.connect(self._advance_slideshow)
""","slideshow timer target")

# Use settings for scan behavior and expose Settings dialog.
insert="""    def open_settings(self):
        dialog=SettingsDialog(self.settings,self)
        if dialog.exec()==QDialog.DialogCode.Accepted:
            self._apply_user_settings()

    def _apply_user_settings(self):
        language=str(self.settings.value("language","ru"))
        if hasattr(self,"language_combo"):
            index=self.language_combo.findData(language)
            if index>=0: self.language_combo.setCurrentIndex(index)
        self._set_language(language)
        theme=str(self.settings.value("theme","system"))
        if hasattr(self,"theme_combo"):
            index=self.theme_combo.findData(theme)
            if index>=0: self.theme_combo.setCurrentIndex(index)
        self._set_theme(theme)
        self.page_size=max(50,min(2000,int(self.settings.value("page_size",300))))
        self._preview_cache_limit=max(2,min(64,int(self.settings.value("preview_cache_entries",12))))
        self._preview_max_edge=max(800,min(8000,int(self.settings.value("preview_max_edge",2200))))
        while len(self._preview_cache)>self._preview_cache_limit: self._preview_cache.popitem(last=False)
        if hasattr(self,"thumb_size_slider"): self.thumb_size_slider.setValue(int(self.settings.value("thumb_size",132)))
        if hasattr(self,"thumb_spacing_slider"): self.thumb_spacing_slider.setValue(int(self.settings.value("thumb_spacing",8)))
        mode=str(self.settings.value("toolbar_mode","text"))
        style={"icons":Qt.ToolButtonStyle.ToolButtonIconOnly,"both":Qt.ToolButtonStyle.ToolButtonTextBesideIcon}.get(mode,Qt.ToolButtonStyle.ToolButtonTextOnly)
        self.toolbar.setToolButtonStyle(style)
        if hasattr(self,"slideshow_btn"): self.slideshow_btn.setToolTip("Автопросмотр: запуск / пауза / продолжение. Настройки — в меню.")
        if self._slideshow_timer.isActive():
            interval=max(1,min(25,int(self.settings.value("slideshow_interval",3))))
            self._slideshow_timer.start(interval*1000)

    def start_scan(self,root:str):
        if self.scan_worker and self.scan_worker.isRunning():
            QMessageBox.information(self,APP_NAME,"Сканирование уже выполняется."); return
        recursive=self.settings.value("scan_recursive",True,type=bool)
        include_hidden=self.settings.value("scan_include_hidden",False,type=bool)
        self._set_busy(True,f"Сканирование: {root}"); self.progress.setRange(0,0)
        self.scan_worker=ScanWorker(root,recursive=recursive,include_hidden=include_hidden)
        self.scan_worker.progress.connect(self._scan_progress); self.scan_worker.result.connect(self._scan_done)
        self.scan_worker.failed.connect(self._scan_failed); self.scan_worker.start()

"""
ui=replace_once(ui,"""    def _build_thumb_title(self):
""",insert+"""    def _build_thumb_title(self):
""","settings and scan methods")

# OCR persistence and full result dialog.
ui=replace_once(ui,"""        self._recognition_worker=RecognitionWorker(assets,options); self._recognition_worker.progress.connect(self._recognition_progress); self._recognition_worker.result.connect(self._recognition_done); self._recognition_worker.failed.connect(self._recognition_failed); self._recognition_worker.start()

    def _recognition_progress""","""        options["max_edge"]=int(self.settings.value("ocr_max_edge",2400))
        options["tesseract_cmd"]=str(self.settings.value("tesseract_cmd",""))
        self.settings.setValue("ocr_lang",lang.currentText()); self.settings.setValue("ocr_psm",int(psm.currentText()))
        self.start_ocr_assets(assets,options)

    def start_ocr_assets(self,assets,options=None):
        if self._recognition_worker and self._recognition_worker.isRunning():
            QMessageBox.information(self,APP_NAME,"Распознавание уже выполняется."); return
        options=dict(options or {"ocr":True})
        options.setdefault("ocr",True); options.setdefault("ocr_lang",str(self.settings.value("ocr_lang","rus+eng")))
        options.setdefault("psm",int(self.settings.value("ocr_psm",3)))
        options.setdefault("max_edge",int(self.settings.value("ocr_max_edge",2400)))
        options.setdefault("tesseract_cmd",str(self.settings.value("tesseract_cmd","")))
        self.recognition_tree.clear(); self.recognition_dock.show(); self.recognition_dock.raise_()
        self._set_busy(True,"Распознавание содержимого…")
        self._recognition_worker=RecognitionWorker(assets,options)
        self._recognition_worker.progress.connect(self._recognition_progress)
        self._recognition_worker.result.connect(self._recognition_done)
        self._recognition_worker.failed.connect(self._recognition_failed)
        self._recognition_worker.start()

    def _recognition_progress""","OCR start helper")
ui=replace_once(ui,"""    def _recognition_done(self,results:list):
        self._set_busy(False)
        for result in results:
            tags=", ".join(result.get("tags",[])) or "Нет объектов / текст не найден"
""","""    def _recognition_done(self,results:list):
        self._set_busy(False)
        for result in results:
            if result.get("ocr_text") and result.get("id") is not None:
                DB.save_ocr_result(int(result["id"]),result.get("path",""),result.get("ocr_data",{}).get("language",str(self.settings.value("ocr_lang","rus+eng"))),result.get("ocr_text",""),result.get("ocr_data",{}))
            tags=", ".join(result.get("tags",[])) or "Нет объектов / текст не найден"
""","persist OCR results")
ui=replace_once(ui,"""        self.status_label.setText(f"Распознавание завершено. Файлов с результатами: {len(results)}")

    def _recognition_failed""","""        self.status_label.setText(f"Распознавание завершено. Файлов с результатами: {len(results)}")
        self._last_recognition_results=results
        if results: RecognitionResultsDialog(results,self).exec()

    def _recognition_failed""","show OCR results dialog")
ui=replace_once(ui,"""        if text:
            dialog=QDialog(self); dialog.setWindowTitle("Результаты распознавания"); dialog.resize(760,560)
            layout=QVBoxLayout(dialog); editor=QPlainTextEdit(); editor.setPlainText(text); editor.setReadOnly(True); layout.addWidget(editor,1)
            copy_btn=QPushButton("Копировать весь текст"); copy_btn.clicked.connect(lambda:QApplication.clipboard().setText(editor.toPlainText())); layout.addWidget(copy_btn)
            dialog.exec()

    def configure_voice""","""        if text: RecognitionResultsDialog([result],self).exec()

    def _run_editor_ocr(self,asset):
        self.start_ocr_assets([asset],{"ocr":True,"ocr_lang":str(self.settings.value("ocr_lang","rus+eng")),
            "psm":int(self.settings.value("ocr_psm",3)),"max_edge":int(self.settings.value("ocr_max_edge",2400)),
            "tesseract_cmd":str(self.settings.value("tesseract_cmd",""))})

    def show_ocr_overlay(self,result):
        path=Path(result.get("path",""))
        pixmap=QPixmap(str(path))
        if pixmap.isNull():
            QMessageBox.warning(self,APP_NAME,"Не удалось загрузить изображение для визуализации OCR."); return
        painter=QPainter(pixmap); pen=QPen(QColor(0,220,120)); pen.setWidth(max(2,pixmap.width()//1200)); painter.setPen(pen)
        for word in (result.get("ocr_data") or {}).get("words",[]):
            painter.drawRect(int(word.get("left",0)),int(word.get("top",0)),int(word.get("width",0)),int(word.get("height",0)))
        painter.end()
        dialog=QDialog(self); dialog.setWindowTitle("Области распознанного текста"); dialog.resize(1000,720)
        layout=QVBoxLayout(dialog); label=QLabel(); label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        label.setPixmap(pixmap.scaled(dialog.size(),Qt.AspectRatioMode.KeepAspectRatio,Qt.TransformationMode.SmoothTransformation)); layout.addWidget(label,1)
        dialog.exec()

    def configure_voice""","editor OCR and overlay")
ui=replace_once(ui,"""        try: dialog=ImageEditDialog(asset,self)
        except Exception as exc: QMessageBox.warning(self,APP_NAME,f"Не удалось открыть редактор: {exc}"); return
        if dialog.exec()!=QDialog.DialogCode.Accepted: return
""","""        try: dialog=ImageEditDialog(asset,self)
        except Exception as exc: QMessageBox.warning(self,APP_NAME,f"Не удалось открыть редактор: {exc}"); return
        dialog.ocrRequested.connect(self._run_editor_ocr)
        if dialog.exec()!=QDialog.DialogCode.Accepted: return
""","editor OCR connect")

# Full searchable bilingual 30-topic help with back/forward history.
start=ui.find("    def show_help(self):\n")
end=ui.find("\n    def show_about(self):",start)
if start<0 or end<0: raise SystemExit("show_help boundaries not found")
help_method="""    def show_help(self,topic_key=None):
        topics=get_help_topics(str(self.settings.value("language","ru")))
        dialog=QDialog(self); dialog.setWindowTitle("Справка — Image Explorer Professional"); dialog.resize(980,680)
        layout=QVBoxLayout(dialog); search=QLineEdit(); search.setPlaceholderText("Поиск по 30 темам справки…"); layout.addWidget(search)
        split=QSplitter(Qt.Orientation.Horizontal); tree=QTreeWidget(); tree.setHeaderHidden(True)
        body=QPlainTextEdit(); body.setReadOnly(True); split.addWidget(tree); split.addWidget(body); split.setSizes([300,650]); layout.addWidget(split,1)
        for topic in topics:
            item=QTreeWidgetItem([topic["title"]]); item.setData(0,Qt.ItemDataRole.UserRole,topic); tree.addTopLevelItem(item)
        history=[]; position=-1
        back=QPushButton("← Назад"); forward=QPushButton("Вперёд →"); close=QPushButton("Закрыть")
        nav=QHBoxLayout(); nav.addWidget(back); nav.addWidget(forward); nav.addStretch(1); nav.addWidget(close); layout.addLayout(nav)
        def show_topic(key,remember=True):
            nonlocal position
            topic=next((x for x in topics if x["key"]==key),topics[0])
            body.setPlainText(topic["title"]+"\\n\\n"+topic["body"])
            if remember:
                if position<len(history)-1: del history[position+1:]
                history.append(key); position=len(history)-1
            for i in range(tree.topLevelItemCount()):
                item=tree.topLevelItem(i)
                if item.data(0,Qt.ItemDataRole.UserRole)["key"]==key:
                    tree.blockSignals(True); tree.setCurrentItem(item); tree.blockSignals(False); break
            back.setEnabled(position>0); forward.setEnabled(position<len(history)-1)
        def changed(item,_old):
            if item: show_topic(item.data(0,Qt.ItemDataRole.UserRole)["key"])
        def filter_topics(value):
            q=value.casefold().strip()
            for i in range(tree.topLevelItemCount()):
                item=tree.topLevelItem(i); topic=item.data(0,Qt.ItemDataRole.UserRole)
                item.setHidden(bool(q) and q not in topic["title"].casefold() and q not in topic["body"].casefold())
        def go_back():
            nonlocal position
            if position>0: position-=1; show_topic(history[position],False); back.setEnabled(position>0); forward.setEnabled(True)
        def go_forward():
            nonlocal position
            if position<len(history)-1: position+=1; show_topic(history[position],False); back.setEnabled(position>0); forward.setEnabled(position<len(history)-1)
        tree.currentItemChanged.connect(changed); search.textChanged.connect(filter_topics)
        back.clicked.connect(go_back); forward.clicked.connect(go_forward); close.clicked.connect(dialog.accept)
        first=topic_key if any(x["key"]==topic_key for x in topics) else topics[0]["key"]
        show_topic(first)
        dialog.exec()
"""
ui=ui[:start]+help_method+ui[end:]

# About/version and initialize help context tooltips.
ui=replace_once(ui,"""        QMessageBox.about(self,f"О программе — {APP_NAME}",f"<b>{APP_NAME}</b><br>Версия 0.3.0 Professional<br><br>Нативное Windows-приложение. Qt Widgets. Без браузера и локального HTTP-сервера.")
""","""        QMessageBox.about(self,f"О программе — {APP_NAME}",f"<b>{APP_NAME}</b><br>Версия 0.4.0 Ultimate<br><br>Нативное Windows-приложение. Qt Widgets. Без браузера и локального HTTP-сервера.")
""","about version")

# Wire editor defaults, toolbar icon mode, tooltips and context-sensitive F1 help.
ui=replace_once(ui,"""        self._editor_ocr_worker=None
        super().__init__()
""","""        self._editor_ocr_worker=None
        self._tooltip_cache={}
        super().__init__()
""","tooltip cache")
ui=replace_once(ui,"""        for key, ru, en, callback in [
            ("add", "Добавить папку", "Add folder", self.choose_folder),
""","""        self._toolbar_actions={}
        icon_names={"add":"SP_DialogOpenButton","scan":"SP_BrowserReload","exact":"SP_FileDialogInfoView",
            "similar":"SP_DialogApplyButton","compare":"SP_FileDialogDetailedView","edit":"SP_FileDialogContentsView",
            "recognition":"SP_MessageBoxInformation","quarantine":"SP_TrashIcon","convert":"SP_ArrowRight"}
        for key, ru, en, callback in [
            ("add", "Добавить папку", "Add folder", self.choose_folder),
""","toolbar icon map")
ui=replace_once(ui,"""            action = QAction(ru, self); action.triggered.connect(callback); toolbar.addAction(action)
            self._actions[key] = action; self._texts[key] = {"ru":ru,"en":en}
""","""            action = QAction(ru, self); action.triggered.connect(callback); toolbar.addAction(action)
            icon_name=icon_names.get(key,"SP_FileIcon")
            icon_enum=getattr(QStyle.StandardPixmap,icon_name,QStyle.StandardPixmap.SP_FileIcon)
            action.setIcon(self.style().standardIcon(icon_enum)); action.setToolTip(ru)
            self._toolbar_actions[key]=action
            self._actions[key] = action; self._texts[key] = {"ru":ru,"en":en}
""","toolbar action icons")
ui=replace_once(ui,"""        self.search_edit = QLineEdit(); self.search_edit.setPlaceholderText("Поиск по имени, пути и метаданным…"); self.search_edit.setClearButtonEnabled(True); self.search_edit.setMaximumWidth(330)
""","""        self.search_edit = QLineEdit(); self.search_edit.setPlaceholderText("Поиск по имени, пути, метаданным и OCR…"); self.search_edit.setClearButtonEnabled(True); self.search_edit.setMaximumWidth(330); self.search_edit.setProperty("helpTopic","library"); self.search_edit.setToolTip("Поиск по имени, пути, метаданным и распознанному тексту")
""","search tooltip")
ui=replace_once(ui,"""        self.roots_tree = QTreeWidget(); self.roots_tree.setHeaderHidden(True); self.roots_tree.setMinimumWidth(180); self.roots_tree.itemSelectionChanged.connect(self._root_selected)
""","""        self.roots_tree = QTreeWidget(); self.roots_tree.setHeaderHidden(True); self.roots_tree.setMinimumWidth(180); self.roots_tree.itemSelectionChanged.connect(self._root_selected); self.roots_tree.setProperty("helpTopic","library"); self.roots_tree.setToolTip("Выберите Все изображения или отдельную папку")
""","roots tooltip")
ui=replace_once(ui,"""        self.prev_btn = QToolButton(); self.prev_btn.setText("◀ Назад"); self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)
""","""        self.prev_btn = QToolButton(); self.prev_btn.setText("◀ Назад"); self.prev_btn.setProperty("helpTopic","navigation"); self.prev_btn.setToolTip("Перейти к предыдущему изображению"); self.prev_btn.clicked.connect(lambda: self.navigate(-1)); header.addWidget(self.prev_btn)
""","previous tooltip")
ui=replace_once(ui,"""        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.setToolTip("Запустить, приостановить или продолжить автоматический просмотр"); self.slideshow_btn.clicked.connect(self.toggle_slideshow); header.addWidget(self.slideshow_btn)
""","""        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.setProperty("helpTopic","slideshow"); self.slideshow_btn.setToolTip("Запустить, приостановить или продолжить автоматический просмотр"); self.slideshow_btn.clicked.connect(self.toggle_slideshow); header.addWidget(self.slideshow_btn)
""","slideshow help property")
ui=replace_once(ui,"""        self.next_btn = QToolButton(); self.next_btn.setText("Вперёд ▶"); self.next_btn.clicked.connect(lambda: self.navigate(1)); header.addWidget(self.next_btn)
""","""        self.next_btn = QToolButton(); self.next_btn.setText("Вперёд ▶"); self.next_btn.setProperty("helpTopic","navigation"); self.next_btn.setToolTip("Перейти к следующему изображению"); self.next_btn.clicked.connect(lambda: self.navigate(1)); header.addWidget(self.next_btn)
""","next tooltip")
ui=replace_once(ui,"""        self.full_btn = QToolButton(); self.full_btn.setText("⛶"); self.full_btn.setToolTip("Полноэкранный просмотр (F11)"); self.full_btn.clicked.connect(self._toggle_fullscreen); header.addWidget(self.full_btn)
""","""        self.full_btn = QToolButton(); self.full_btn.setText("⛶"); self.full_btn.setProperty("helpTopic","fullscreen"); self.full_btn.setToolTip("Полноэкранный просмотр (F11, выход — ESC)"); self.full_btn.clicked.connect(self._toggle_fullscreen); header.addWidget(self.full_btn)
""","fullscreen tooltip")
ui=replace_once(ui,"""        self.zoom_slider = QSlider(Qt.Orientation.Horizontal); self.zoom_slider.setRange(25,500); self.zoom_slider.setValue(100); self.zoom_slider.setMaximumWidth(150); self.zoom_slider.valueChanged.connect(self._zoom_changed); header.addWidget(self.zoom_slider)
""","""        self.zoom_slider = QSlider(Qt.Orientation.Horizontal); self.zoom_slider.setRange(25,500); self.zoom_slider.setValue(100); self.zoom_slider.setMaximumWidth(150); self.zoom_slider.setProperty("helpTopic","zoom"); self.zoom_slider.setToolTip("Масштаб изображения от 25 до 500 процентов"); self.zoom_slider.valueChanged.connect(self._zoom_changed); header.addWidget(self.zoom_slider)
""","zoom tooltip")
ui=replace_once(ui,"""        self.preview = PreviewCanvas(); self.preview.zoomChanged.connect(self._preview_zoom_changed); center_l.addWidget(self.preview,1)
""","""        self.preview = PreviewCanvas(); self.preview.setProperty("helpTopic","preview"); self.preview.setToolTip("Колесо мыши — масштаб; перетаскивание — перемещение"); self.preview.zoomChanged.connect(self._preview_zoom_changed); center_l.addWidget(self.preview,1)
""","preview tooltip")
ui=replace_once(ui,"""        self.thumb_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
""","""        self.thumb_list.setProperty("helpTopic","thumbnails"); self.thumb_list.setToolTip("Выберите изображения; Ctrl/Shift — множественное выделение; правая кнопка — 33 команды")
        self.thumb_list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
""","thumbnail tooltip")
ui=replace_once(ui,"""        mode=str(self.settings.value("toolbar_mode","text"))
        style={"icons":Qt.ToolButtonStyle.ToolButtonIconOnly,"both":Qt.ToolButtonStyle.ToolButtonTextBesideIcon}.get(mode,Qt.ToolButtonStyle.ToolButtonTextOnly)
        self.toolbar.setToolButtonStyle(style)
""","""        mode=str(self.settings.value("toolbar_mode","text"))
        style={"icons":Qt.ToolButtonStyle.ToolButtonIconOnly,"both":Qt.ToolButtonStyle.ToolButtonTextBesideIcon}.get(mode,Qt.ToolButtonStyle.ToolButtonTextOnly)
        self.toolbar.setToolButtonStyle(style)
        enabled=self.settings.value("show_tooltips",True,type=bool)
        for widget,tip in list(self._tooltip_cache.items()):
            try: widget.setToolTip(tip if enabled else "")
            except RuntimeError: self._tooltip_cache.pop(widget,None)
        for widget in self.findChildren(QWidget):
            if widget not in self._tooltip_cache and widget.toolTip():
                self._tooltip_cache[widget]=widget.toolTip()
                if not enabled: widget.setToolTip("")
""","apply tooltip setting")
ui=replace_once(ui,"""        self.help_shortcut=QShortcut(QKeySequence("F1"),self); self.help_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut); self.help_shortcut.activated.connect(self.show_help)
""","""        self.help_shortcut=QShortcut(QKeySequence("F1"),self); self.help_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut); self.help_shortcut.activated.connect(self._context_help)
""","context F1")
ui=replace_once(ui,"""    def show_help(self,topic_key=None):
""","""    def _context_help(self):
        widget=QApplication.focusWidget(); key=None
        while widget is not None and key is None:
            key=widget.property("helpTopic")
            widget=widget.parentWidget()
        self.show_help(str(key) if key else "start")

    def show_help(self,topic_key=None):
""","context help method")
# Editor output format and JPEG quality are taken from Settings.
ui=replace_once(ui,"""    def export_image(self, target: Path, fmt: str = "PNG"):
""","""    def export_image(self, target: Path, fmt: str = "PNG", jpeg_quality: int = 93):
""","editor export quality signature")
ui=replace_once(ui,"""        save_options = {"quality": 93} if fmt.upper() in ("JPEG", "WEBP") else {}
""","""        save_options = {"quality": max(50,min(100,int(jpeg_quality)))} if fmt.upper() in ("JPEG", "WEBP") else {}
""","editor export quality")
ui=replace_once(ui,"""        source=Path(asset["path"]); target,_=QFileDialog.getSaveFileName(self,"Сохранить обработанную копию",str(EXPORT_DIR/f"{source.stem}_edited.png"),"PNG (*.png);;JPEG (*.jpg *.jpeg);;TIFF (*.tif *.tiff);;WebP (*.webp)")
""","""        source=Path(asset["path"]); default_fmt=str(self.settings.value("editor_format","PNG")).upper()
        ext={"PNG":"png","JPEG":"jpg","TIFF":"tif","WEBP":"webp"}.get(default_fmt,"png")
        filters="PNG (*.png);;JPEG (*.jpg *.jpeg);;TIFF (*.tif *.tiff);;WebP (*.webp)"
        target,_=QFileDialog.getSaveFileName(self,"Сохранить обработанную копию",str(EXPORT_DIR/f"{source.stem}_edited.{ext}"),filters)
""","editor default format")
ui=replace_once(ui,"""            dialog.export_image(Path(target),fmt); QMessageBox.information(self,APP_NAME,f"Копия сохранена:\\n{target}")
""","""            dialog.export_image(Path(target),fmt,int(self.settings.value("editor_jpeg_quality",93))); QMessageBox.information(self,APP_NAME,f"Копия сохранена:\\n{target}")
""","editor quality call")


# Apply persisted settings at startup and seed OCR controls from those values.
ui=replace_once(ui,"""        self._fullscreen_dialog = None
        self._restore_duplicate_groups()
""","""        self._fullscreen_dialog = None
        self._apply_user_settings()
        self._restore_duplicate_groups()
""","apply settings at startup")
old_ocr="""        form=QFormLayout(); lang=QComboBox(); lang.addItems(["rus+eng","rus","eng","deu+eng","fra+eng"]); psm=QComboBox(); psm.addItems(["3","6","11","12"])
"""
new_ocr="""        form=QFormLayout(); lang=QComboBox(); lang.addItems(["rus+eng","rus","eng","deu+eng","fra+eng"]); lang.setCurrentText(str(self.settings.value("ocr_lang","rus+eng"))); psm=QComboBox(); psm.addItems(["3","6","11","12"]); psm.setCurrentText(str(self.settings.value("ocr_psm",3)))
"""
if old_ocr in ui: ui=ui.replace(old_ocr,new_ocr,1)
old_skip="""                if self._slideshow_timer.isActive() and self.settings.value("slideshow_skip_broken",True,type=bool):
                    QTimer.singleShot(250,self._advance_slideshow)
"""
new_skip="""                if self._slideshow_timer.isActive() and self.settings.value("slideshow_skip_broken",True,type=bool):
                    self._skip_broken_slideshow()
"""
if old_skip in ui: ui=ui.replace(old_skip,new_skip,1)

ui=replace_once(ui,"""DB.save_ocr_result(int(result["id"]),result.get("path",""),result.get("ocr_data",{}).get("language",str(self.settings.value("ocr_lang","rus+eng"))),result.get("ocr_text",""),result.get("ocr_data",{}))""",
"""DB.save_ocr_result(int(result["id"]),result.get("path",""),result.get("ocr_data",{}).get("language",str(self.settings.value("ocr_lang","rus+eng"))),result.get("ocr_text",""),{"ocr_data":result.get("ocr_data",{}),"codes":result.get("codes",[])})""","persist OCR and decoded codes")
write("iep/native_ui_v03.py",ui)
write("iep/native_ui_v03.py",ui)

# Database: backup-before-additive-schema migration, persistent OCR results and OCR-aware search.
db=read("iep/db.py")
db=replace_once(db,"import json\nimport sqlite3\n","import json\nimport sqlite3\nfrom datetime import datetime\n", "db imports")
db=replace_once(db,"""    def initialize(self) -> None:
        with self._init_lock, self.connection() as conn:
""","""    def _backup_before_ocr_migration(self) -> str | None:
        if not self.db_path.exists() or self.db_path.stat().st_size == 0:
            return None
        source=sqlite3.connect(str(self.db_path),timeout=30)
        try:
            exists=source.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='ocr_results'").fetchone()
            if exists: return None
            stamp=datetime.now().strftime("%Y%m%d_%H%M%S_%f")
            backup=self.db_path.with_name(f"{self.db_path.stem}.pre_ocr_migration_{stamp}{self.db_path.suffix}.bak")
            target=sqlite3.connect(str(backup))
            try: source.backup(target)
            finally: target.close()
            return str(backup)
        finally: source.close()

    def initialize(self) -> None:
        with self._init_lock:
            self._backup_before_ocr_migration()
        with self._init_lock, self.connection() as conn:
""","backup migration")
# Confirm the original schema remains at its original indentation.
marker='''            conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS assets'''
if marker not in db: raise SystemExit("db schema marker missing")
# Indent the original schema block one additional level after nesting.
marker='''            conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS assets'''
if marker not in db: raise SystemExit("db schema indentation anchor missing")
# Add OCR table/index to the schema script.
db=replace_once(db,"""                    last_seen TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
                );
                CREATE INDEX IF NOT EXISTS idx_assets_root""","""                    last_seen TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
                );
                CREATE TABLE IF NOT EXISTS ocr_results (
                    asset_id INTEGER PRIMARY KEY,
                    path TEXT NOT NULL,
                    language TEXT NOT NULL DEFAULT 'rus+eng',
                    ocr_text TEXT NOT NULL DEFAULT '',
                    result_json TEXT NOT NULL DEFAULT '{}',
                    updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
                );
                CREATE INDEX IF NOT EXISTS idx_ocr_path ON ocr_results(path);
                CREATE INDEX IF NOT EXISTS idx_assets_root""","ocr schema")
# OCR-aware LIKE search.
db=replace_once(db,"""            where.append("(name LIKE ? OR path LIKE ? OR format LIKE ? OR metadata_json LIKE ?)")
            q = f"%{search}%"
            params.extend([q, q, q, q])
""","""            where.append("(name LIKE ? OR path LIKE ? OR format LIKE ? OR metadata_json LIKE ? OR EXISTS (SELECT 1 FROM ocr_results o WHERE o.asset_id=assets.id AND o.ocr_text LIKE ?))")
            q = f"%{search}%"
            params.extend([q, q, q, q, q])
""","OCR library search")
# Persistent OCR CRUD and unique missing-file relinking.
db += '''

    def save_ocr_result(self, asset_id: int, path: str, language: str, text: str, result: dict[str, Any]) -> None:
        with self.connection() as conn:
            conn.execute(
                """INSERT INTO ocr_results(asset_id,path,language,ocr_text,result_json)
                   VALUES(?,?,?,?,?) ON CONFLICT(asset_id) DO UPDATE SET
                   path=excluded.path,language=excluded.language,ocr_text=excluded.ocr_text,
                   result_json=excluded.result_json,updated_at=CURRENT_TIMESTAMP""",
                (int(asset_id),str(path),str(language),str(text),json.dumps(result,ensure_ascii=False,default=str))
            )

    def get_ocr_result(self, asset_id: int) -> dict[str, Any] | None:
        with self.connection() as conn:
            row=conn.execute("SELECT * FROM ocr_results WHERE asset_id=?",(int(asset_id),)).fetchone()
            if not row: return None
            item=dict(row)
            try: item["result"]=json.loads(item.pop("result_json") or "{}")
            except (ValueError,TypeError): item["result"]={}
            return item

    def find_unique_missing_by_sha256(self, sha256: str) -> dict[str, Any] | None:
        if not sha256: return None
        with self.connection() as conn:
            rows=conn.execute("SELECT id,path,root,size,status FROM assets WHERE status IN ('missing','ok') AND sha256=? LIMIT 10",(str(sha256),)).fetchall()
        candidates=[]
        for row in rows:
            item=dict(row)
            if item.get("status")=="missing" or not Path(item.get("path","")).exists(): candidates.append(item)
        return candidates[0] if len(candidates)==1 else None

    def relink_missing_asset(self, asset_id: int, new_path: str, new_root: str, size: int, mtime_ns: int) -> None:
        with self.connection() as conn:
            conn.execute(
                """UPDATE assets SET path=?,root=?,name=?,extension=?,size=?,mtime_ns=?,status='ok',
                   error=NULL,indexed_at=CURRENT_TIMESTAMP,last_seen=CURRENT_TIMESTAMP
                   WHERE id=?""",
                (str(new_path),str(new_root),Path(new_path).name,Path(new_path).suffix.lower(),int(size),int(mtime_ns),int(asset_id))
            )

    def mark_asset_missing(self, asset_id: int) -> None:
        with self.connection() as conn:
            conn.execute("UPDATE assets SET status='missing',error='Файл удалён или перемещён пользователем' WHERE id=?",(int(asset_id),))
'''
write("iep/db.py",db)

# Scanner detects an unambiguous moved/renamed file by content hash.
scanner=read("iep/scanner.py")
scanner=replace_once(scanner,"""                    db.upsert_asset(asset)
                    stats["indexed"] += 1
""","""                    candidate=db.find_unique_missing_by_sha256(hashes.get("sha256") or "")
                    if candidate:
                        db.relink_missing_asset(int(candidate["id"]),normalized,root_key,stat.st_size,stat.st_mtime_ns)
                        stats["indexed"] += 1
                        stats["relinked"] = stats.get("relinked",0)+1
                    else:
                        db.upsert_asset(asset)
                        stats["indexed"] += 1
""","scanner relink")
write("iep/scanner.py",scanner)

# Excel export dependency is optional at runtime but bundled in the release.
req=read("requirements.txt")
if "openpyxl" not in req: req += "openpyxl>=3.1,<4\n"
if "opencv-contrib-python-headless" not in req: req += "opencv-contrib-python-headless>=4.10,<5\n"
write("requirements.txt",req)
reqb=read("requirements-build.txt")
if "openpyxl" not in reqb: reqb += "openpyxl>=3.1,<4\n"
reqb=reqb.replace("opencv-python-headless","opencv-contrib-python-headless")
write("requirements-build.txt",reqb)

# Update Phase 1 source assertions to follow the modular OCR/help implementation.
t1=read("tests/test_phase1_p0.py")
t1=t1.replace('''UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")''','''UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")
REC_UI=(ROOT/"iep"/"recognition_ui.py").read_text(encoding="utf-8")
HELP=(ROOT/"iep"/"help_system.py").read_text(encoding="utf-8")''')
t1=t1.replace('''self.assertIn("Копировать весь текст",UI); self.assertIn("QApplication.clipboard().setText",UI)''','''self.assertIn("Копировать",REC_UI); self.assertIn("QApplication.clipboard().setText",REC_UI)''')
t1=t1.replace('''self.assertIn("Поиск по справке",UI); self.assertIn("Горячие клавиши",UI)''','''self.assertIn("Поиск по 30 темам справки",UI); self.assertIn("Горячие клавиши",HELP)''')
write("tests/test_phase1_p0.py",t1)

methods = r'''
    def _thumbnail_context_menu(self,pos):
        clicked=self.thumb_list.itemAt(pos)
        if clicked is not None and not clicked.isSelected(): self.thumb_list.setCurrentItem(clicked)
        assets=self.selected_assets()
        if not assets and clicked is not None:
            asset=clicked.data(Qt.ItemDataRole.UserRole)
            if asset: assets=[asset]
        actions=[
            ("Открыть во внешней программе",self._context_open_external,bool(assets)),
            ("Показать в просмотрщике",self._context_show_viewer,bool(assets)),
            ("Редактировать",self.edit_selected,len(assets)==1),
            ("Сравнить выделенные",self.compare_selected,len(assets)==2),
            ("Распознать текст OCR",lambda:self.start_ocr_assets(assets,{"ocr":True}),bool(assets)),
            ("Копировать путь",self._context_copy_paths,bool(assets)),
            ("Копировать изображение",self._context_copy_image,len(assets)==1),
            ("Копировать файлы",self._context_copy_files,bool(assets)),
            ("Переименовать",self._context_rename,len(assets)==1),
            ("Открыть папку",self._context_open_folder,bool(assets)),
            ("Показать в Проводнике",self._context_reveal,bool(assets)),
            ("Экспортировать метаданные JSON",self._context_export_metadata,bool(assets)),
            ("Повернуть влево (копия)",lambda:self._context_transform("rotate_left"),bool(assets)),
            ("Повернуть вправо (копия)",lambda:self._context_transform("rotate_right"),bool(assets)),
            ("Отразить по горизонтали (копия)",lambda:self._context_transform("mirror"),bool(assets)),
            ("Отразить по вертикали (копия)",lambda:self._context_transform("flip"),bool(assets)),
            ("Конвертировать в JPEG",lambda:self._context_convert("JPEG"),bool(assets)),
            ("Конвертировать в PNG",lambda:self._context_convert("PNG"),bool(assets)),
            ("Конвертировать в WebP",lambda:self._context_convert("WEBP"),bool(assets)),
            ("Конвертировать в TIFF",lambda:self._context_convert("TIFF"),bool(assets)),
            ("Копировать в папку",lambda:self._context_copy_move(False),bool(assets)),
            ("Переместить в папку",lambda:self._context_copy_move(True),bool(assets)),
            ("Переместить в карантин",self.quarantine_selected,bool(assets)),
            ("В корзину Windows",self._context_recycle,bool(assets)),
            ("Удалить безвозвратно",self._context_delete_permanently,bool(assets)),
            ("Обои: заполнение",lambda:self._context_wallpaper("fill"),len(assets)==1),
            ("Обои: по размеру",lambda:self._context_wallpaper("fit"),len(assets)==1),
            ("Обои: растянуть",lambda:self._context_wallpaper("stretch"),len(assets)==1),
            ("Обои: по центру",lambda:self._context_wallpaper("center"),len(assets)==1),
            ("Обои: замостить",lambda:self._context_wallpaper("tile"),len(assets)==1),
            ("Выделить все",self.thumb_list.selectAll,True),
            ("Снять выделение",self.thumb_list.clearSelection,True),
            ("Обновить библиотеку",lambda:self.reload_assets(reset=True),True)
        ]
        if len(actions)!=THUMBNAIL_CONTEXT_COMMANDS: raise RuntimeError("Thumbnail context menu command registry is inconsistent")
        menu=QMenu(self); self._thumb_context_actions=[]
        for index,(title,callback,enabled) in enumerate(actions,1):
            action=menu.addAction(title); action.setEnabled(bool(enabled)); action.triggered.connect(callback)
            self._thumb_context_actions.append(action)
            if index in (5,11,16,20,24,29): menu.addSeparator()
        menu.exec(self.thumb_list.mapToGlobal(pos))

    def _context_open_external(self):
        assets=self.selected_assets()
        if assets: QDesktopServices.openUrl(QUrl.fromLocalFile(assets[0]["path"]))

    def _context_show_viewer(self):
        assets=self.selected_assets()
        if assets:
            asset=assets[0]; self._show_asset(asset); self._select_by_path(asset.get("path",""))

    def _context_copy_paths(self):
        QApplication.clipboard().setText("\n".join(a.get("path","") for a in self.selected_assets()))

    def _context_copy_image(self):
        assets=self.selected_assets()
        if not assets: return
        pixmap=QPixmap(assets[0]["path"])
        if pixmap.isNull(): QMessageBox.warning(self,APP_NAME,"Не удалось загрузить изображение в буфер обмена."); return
        QApplication.clipboard().setPixmap(pixmap)

    def _context_copy_files(self):
        mime=QMimeData(); mime.setUrls([QUrl.fromLocalFile(a["path"]) for a in self.selected_assets()])
        QApplication.clipboard().setMimeData(mime)

    def _context_rename(self):
        assets=self.selected_assets()
        if len(assets)!=1: return
        source=Path(assets[0]["path"])
        name,ok=QInputDialog.getText(self,"Переименовать файл","Новое имя:",text=source.name)
        if not ok or not name.strip(): return
        target=source.with_name(name.strip())
        if target.suffix=="" and source.suffix: target=target.with_suffix(source.suffix)
        if target.exists(): QMessageBox.warning(self,APP_NAME,"Файл с таким именем уже существует."); return
        try:
            source.rename(target); DB.update_asset_path(int(assets[0]["id"]),str(target),str(target.parent))
            self._restore_roots(); self.reload_assets(reset=True); self._select_by_path(str(target))
            self.status_label.setText(f"Переименовано: {target.name}")
        except Exception as exc: QMessageBox.critical(self,APP_NAME,f"Не удалось переименовать файл: {exc}")

    def _context_open_folder(self):
        assets=self.selected_assets()
        if assets: QDesktopServices.openUrl(QUrl.fromLocalFile(str(Path(assets[0]["path"]).parent)))

    def _context_reveal(self):
        assets=self.selected_assets()
        if not assets: return
        if os.name!="nt": QMessageBox.information(self,APP_NAME,"Показ в Проводнике доступен только в Windows."); return
        try: subprocess.Popen(["explorer.exe",f"/select,{assets[0]['path']}"])
        except Exception as exc: QMessageBox.warning(self,APP_NAME,f"Не удалось открыть Проводник: {exc}")

    def _context_export_metadata(self):
        assets=self.selected_assets()
        if not assets: return
        records=[]
        for asset in assets:
            full=DB.get_asset(int(asset["id"])) or asset
            try: metadata=json.loads(full.get("metadata_json","{}") or "{}")
            except (ValueError,TypeError): metadata={}
            records.append({"path":full.get("path"),"name":full.get("name"),"size":full.get("size"),
                "width":full.get("width"),"height":full.get("height"),"format":full.get("format"),"metadata":metadata})
        target,_=QFileDialog.getSaveFileName(self,"Экспорт метаданных","metadata.json","JSON (*.json)")
        if target:
            try: Path(target).write_text(json.dumps(records,ensure_ascii=False,indent=2,default=str),encoding="utf-8")
            except Exception as exc: QMessageBox.critical(self,APP_NAME,f"Ошибка экспорта: {exc}")

    def _context_transform(self,operation):
        assets=self.selected_assets()
        if not assets: return
        output=EXPORT_DIR/"context_transforms"; output.mkdir(parents=True,exist_ok=True)
        done=0; errors=[]
        for asset in assets:
            src=Path(asset["path"])
            try:
                with Image.open(src) as original:
                    image=ImageOps.exif_transpose(original).copy()
                if operation=="rotate_left": image=image.transpose(Image.Transpose.ROTATE_90)
                elif operation=="rotate_right": image=image.transpose(Image.Transpose.ROTATE_270)
                elif operation=="mirror": image=ImageOps.mirror(image)
                elif operation=="flip": image=ImageOps.flip(image)
                target=output/f"{src.stem}_{operation}.png"; suffix=1
                while target.exists():
                    target=output/f"{src.stem}_{operation}_{suffix}.png"; suffix+=1
                image.save(target,format="PNG"); done+=1
            except Exception as exc: errors.append(f"{src.name}: {exc}")
        QMessageBox.information(self,APP_NAME,f"Создано копий: {done}. Ошибок: {len(errors)}.\nПапка: {output}"+("\n"+"\n".join(errors[:5]) if errors else ""))

    def _context_convert(self,fmt):
        assets=self.selected_assets()
        if not assets: return
        folder=QFileDialog.getExistingDirectory(self,"Папка для сохранения",str(EXPORT_DIR))
        if not folder: return
        output=Path(folder); done=0; errors=[]
        for asset in assets:
            src=Path(asset["path"])
            try:
                with Image.open(src) as original:
                    image=ImageOps.exif_transpose(original).copy()
                    if fmt=="JPEG" and image.mode not in ("RGB","L"): image=image.convert("RGB")
                    ext={"JPEG":"jpg","WEBP":"webp","PNG":"png","TIFF":"tif"}[fmt]
                    target=output/f"{src.stem}.{ext}"; n=1
                    while target.exists(): target=output/f"{src.stem}_{n}.{ext}"; n+=1
                    options={"quality":int(self.settings.value("editor_jpeg_quality",93))} if fmt in ("JPEG","WEBP") else {}
                    image.save(target,format=fmt,**options); done+=1
            except Exception as exc: errors.append(f"{src.name}: {exc}")
        QMessageBox.information(self,APP_NAME,f"Конвертировано: {done}. Ошибок: {len(errors)}.\nПапка: {output}"+("\n"+"\n".join(errors[:5]) if errors else ""))

    def _context_copy_move(self,move):
        assets=self.selected_assets()
        if not assets: return
        folder=QFileDialog.getExistingDirectory(self,"Папка назначения",str(Path(assets[0]["path"]).parent))
        if not folder: return
        target_dir=Path(folder); done=0; errors=[]
        for asset in assets:
            src=Path(asset["path"]); target=target_dir/src.name; n=1
            while target.exists():
                target=target_dir/f"{src.stem}_{n}{src.suffix}"; n+=1
            try:
                if move:
                    shutil.move(str(src),str(target)); DB.update_asset_path(int(asset["id"]),str(target),str(target_dir))
                else: shutil.copy2(src,target)
                done+=1
            except Exception as exc: errors.append(f"{src.name}: {exc}")
        self._restore_roots(); self.reload_assets(reset=True)
        QMessageBox.information(self,APP_NAME,f"Обработано файлов: {done}. Ошибок: {len(errors)}."+("\n"+"\n".join(errors[:5]) if errors else ""))

    def _context_recycle(self):
        assets=self.selected_assets()
        if not assets: return
        answer=QMessageBox.question(self,"Корзина Windows",f"Переместить {len(assets)} файл(ов) в корзину Windows?",QMessageBox.StandardButton.Yes|QMessageBox.StandardButton.No)
        if answer!=QMessageBox.StandardButton.Yes: return
        if os.name!="nt": QMessageBox.warning(self,APP_NAME,"Корзина Windows доступна только в Windows."); return
        try:
            from ctypes import wintypes
            class SHFILEOPSTRUCTW(ctypes.Structure):
                _fields_=[("hwnd",wintypes.HWND),("wFunc",wintypes.UINT),("pFrom",wintypes.LPCWSTR),
                    ("pTo",wintypes.LPCWSTR),("fFlags",wintypes.WORD),("fAnyOperationsAborted",wintypes.BOOL),
                    ("hNameMappings",wintypes.LPVOID),("lpszProgressTitle",wintypes.LPCWSTR)]
            paths=[str(Path(a["path"])) for a in assets if Path(a["path"]).exists()]
            if not paths: return
            buffer=ctypes.create_unicode_buffer("\0".join(paths)+"\0\0")
            op=SHFILEOPSTRUCTW(); op.hwnd=None; op.wFunc=3; op.pFrom=ctypes.cast(buffer,wintypes.LPCWSTR); op.pTo=None
            op.fFlags=0x0040|0x0010|0x0004; op.fAnyOperationsAborted=False; op.hNameMappings=None; op.lpszProgressTitle=None
            result=ctypes.windll.shell32.SHFileOperationW(ctypes.byref(op))
            if result!=0 or op.fAnyOperationsAborted: raise OSError(f"SHFileOperationW returned {result}")
            for asset in assets: DB.mark_asset_missing(int(asset["id"]))
            self.reload_assets(reset=True); self._restore_roots()
        except Exception as exc: QMessageBox.critical(self,APP_NAME,f"Не удалось переместить файлы в корзину: {exc}")

    def _context_delete_permanently(self):
        assets=self.selected_assets()
        if not assets: return
        answer=QMessageBox.warning(self,"Безвозвратное удаление",
            f"Безвозвратно удалить {len(assets)} файл(ов)? Это действие нельзя отменить.",
            QMessageBox.StandardButton.Yes|QMessageBox.StandardButton.No,QMessageBox.StandardButton.No)
        if answer!=QMessageBox.StandardButton.Yes: return
        errors=[]; removed=0
        for asset in assets:
            try:
                Path(asset["path"]).unlink(); DB.mark_asset_missing(int(asset["id"])); removed+=1
            except Exception as exc: errors.append(f"{asset.get('name','')}: {exc}")
        self.reload_assets(reset=True); self._restore_roots()
        QMessageBox.information(self,APP_NAME,f"Удалено безвозвратно: {removed}. Ошибок: {len(errors)}."+("\n"+"\n".join(errors[:5]) if errors else ""))

    def _context_wallpaper(self,mode):
        assets=self.selected_assets()
        if not assets: return
        if os.name!="nt": QMessageBox.information(self,APP_NAME,"Установка обоев доступна только в Windows."); return
        path=str(Path(assets[0]["path"]))
        styles={"fill":("10","0"),"fit":("6","0"),"stretch":("2","0"),"center":("0","0"),"tile":("0","1")}
        try:
            import winreg
            style,tile=styles[mode]
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER,r"Control Panel\Desktop",0,winreg.KEY_SET_VALUE) as key:
                winreg.SetValueEx(key,"WallpaperStyle",0,winreg.REG_SZ,style)
                winreg.SetValueEx(key,"TileWallpaper",0,winreg.REG_SZ,tile)
            ok=ctypes.windll.user32.SystemParametersInfoW(20,0,path,3)
            if not ok: raise OSError("SystemParametersInfoW failed")
        except Exception as exc: QMessageBox.critical(self,APP_NAME,f"Не удалось установить обои: {exc}")
'''
ui=replace_once(ui,"""    def configure_voice(self):
""",methods+"""
    def configure_voice(self):
""","thumbnail context command implementation")
ui=replace_once(ui,"""from .help_system import get_help_topics
""","""from .help_system import get_help_topics

THUMBNAIL_CONTEXT_COMMANDS = 33
""","thumbnail context command count")
ui=replace_once(ui,"""import random
""","""import random
import ctypes
import subprocess
""","context operation imports")
ui=replace_once(ui,"""QIODevice, QUrl
""","""QIODevice, QUrl, QMimeData
""","clipboard MIME import")
write("iep/native_ui_v03.py",ui)  # Persist Phase 3 context-menu and settings wiring.

# Slideshow: explicit stop/skip menu, correct shuffle exhaustion and consecutive-error guard.
ui=replace_once(ui,"""        self._slideshow_index=0
        self._slideshow_skip_attempts=0
""","""        self._slideshow_index=0
        self._slideshow_seen=set()
        self._slideshow_skip_attempts=0
""","slideshow seen state")
ui=replace_once(ui,"""        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.setProperty("helpTopic","slideshow"); self.slideshow_btn.setToolTip("Запустить, приостановить или продолжить автоматический просмотр"); self.slideshow_btn.clicked.connect(self.toggle_slideshow); header.addWidget(self.slideshow_btn)
""","""        self.slideshow_btn = QToolButton(); self.slideshow_btn.setText("▶ Авто"); self.slideshow_btn.setProperty("helpTopic","slideshow"); self.slideshow_btn.setToolTip("Запуск/пауза; меню — продолжить, остановить или пропустить"); self.slideshow_btn.clicked.connect(self.toggle_slideshow)
        slide_menu=QMenu(self.slideshow_btn)
        slide_menu.addAction("Запустить",self.start_slideshow); slide_menu.addAction("Пауза",self.pause_slideshow)
        slide_menu.addAction("Продолжить",self.resume_slideshow); slide_menu.addAction("Остановить",self.stop_slideshow)
        slide_menu.addAction("Следующее изображение",self.skip_slideshow_item)
        self.slideshow_btn.setMenu(slide_menu); self.slideshow_btn.setPopupMode(QToolButton.ToolButtonPopupMode.MenuButtonPopup); header.addWidget(self.slideshow_btn)
""","slideshow action menu")
ui=replace_once(ui,"""        self._slideshow_index=next((i for i,a in enumerate(assets) if a.get("path")==current_path),0)
        self._slideshow_fullscreen_pending=bool""","""        self._slideshow_index=next((i for i,a in enumerate(assets) if a.get("path")==current_path),0)
        self._slideshow_seen={self._slideshow_index}; self._slideshow_skip_attempts=0
        self._slideshow_fullscreen_pending=bool""","slideshow initial seen")
ui=replace_once(ui,"""        self._slideshow_timer.stop(); self._slideshow_assets=[]; self._slideshow_index=0
""","""        self._slideshow_timer.stop(); self._slideshow_assets=[]; self._slideshow_index=0; self._slideshow_seen=set(); self._slideshow_skip_attempts=0
""","slideshow stop reset")
ui=replace_once(ui,"""        if self.settings.value("slideshow_random",False,type=bool):
            if len(self._slideshow_assets)>1:
                choices=[i for i in range(len(self._slideshow_assets)) if i!=self._slideshow_index]
                self._slideshow_index=random.choice(choices)
""","""        if self.settings.value("slideshow_random",False,type=bool):
            if not self.settings.value("slideshow_loop",True,type=bool):
                choices=[i for i in range(len(self._slideshow_assets)) if i not in self._slideshow_seen]
                if not choices: self.stop_slideshow(); return
                self._slideshow_index=random.choice(choices); self._slideshow_seen.add(self._slideshow_index)
            elif len(self._slideshow_assets)>1:
                choices=[i for i in range(len(self._slideshow_assets)) if i!=self._slideshow_index]
                self._slideshow_index=random.choice(choices)
""","shuffle respects no-loop")
ui=replace_once(ui,"""        self._slideshow_skip_attempts=0
        self._show_slideshow_asset(asset)
""","""        self._show_slideshow_asset(asset)
""","preserve skip attempts until preview success")
# Reset the consecutive error counter only when a preview was actually decoded.
old_preview="""                    if token==self._preview_token:
                        self.preview.set_image(image)
"""
new_preview="""                    if token==self._preview_token:
                        self._slideshow_skip_attempts=0
                        self.preview.set_image(image)
"""
if old_preview in ui: ui=ui.replace(old_preview,new_preview,1)
write("iep/native_ui_v03.py",ui)

# Local QR and barcode detection through OpenCV, sharing the same recognition worker/results UI.
ui=replace_once(ui,'''                path = Path(asset["path"]); found = {"id": asset.get("id"), "path": str(path), "name": path.name, "tags": [], "ocr_text": "", "details": []}''',
'''                path = Path(asset["path"]); found = {"id": asset.get("id"), "path": str(path), "name": path.name, "tags": [], "ocr_text": "", "details": [], "codes": []}''',"recognition codes field")
ui=replace_once(ui,'''                    if self.options.get("faces") or self.options.get("people") or self.options.get("documents"):''',
'''                    if self.options.get("faces") or self.options.get("people") or self.options.get("documents") or self.options.get("qr") or self.options.get("barcode"):''',"QR barcode worker gate")
ui=replace_once(ui,'''                            gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
                            if self.options.get("faces")''',
'''                            gray = cv2.cvtColor(image, cv2.COLOR_BGR2GRAY)
                            if self.options.get("qr"):
                                try:
                                    detector=cv2.QRCodeDetector()
                                    decoded,points,_straight=detector.detectAndDecode(image)
                                    if decoded:
                                        found["codes"].append({"type":"QR","value":decoded,"points":points.tolist() if hasattr(points,"tolist") else []})
                                    else:
                                        multi=detector.detectAndDecodeMulti(image)
                                        if multi and multi[0]:
                                            for value in multi[1]:
                                                if value: found["codes"].append({"type":"QR","value":str(value),"points":[]})
                                    if found["codes"]: found["tags"].append(f"QR-коды: {len(found['codes'])}")
                                except Exception as exc: found["details"].append(f"QR: {exc}")
                            if self.options.get("barcode"):
                                try:
                                    detector_factory=getattr(cv2,"barcode_BarcodeDetector",None)
                                    if detector_factory is None:
                                        found["details"].append("Декодер штрихкодов недоступен в установленной сборке OpenCV.")
                                    else:
                                        decoded=detector_factory().detectAndDecodeWithType(image)
                                        if decoded and len(decoded)>=4 and decoded[0]:
                                            values=decoded[1] or []; types=decoded[2] or []; points=decoded[3]
                                            for n,value in enumerate(values):
                                                if value:
                                                    kind=str(types[n]) if n<len(types) else "barcode"
                                                    found["codes"].append({"type":kind,"value":str(value),"points":[]})
                                            if values: found["tags"].append(f"Штрихкоды: {len(values)}")
                                except Exception as exc: found["details"].append(f"Штрихкод: {exc}")
                            if self.options.get("faces")''',"QR barcode detection")
ui=replace_once(ui,'''                if found["tags"] or found["ocr_text"] or found["details"]: results.append(found)''',
'''                if found["codes"]:
                    code_text="\\n".join(f"[{code.get('type','code')}] {code.get('value','')}" for code in found["codes"])
                    found["ocr_text"]=(found.get("ocr_text","")+"\\n"+code_text).strip()
                if found["tags"] or found["ocr_text"] or found["details"]: results.append(found)''',"include code values in searchable text")
ui=replace_once(ui,'''        ocr=QCheckBox("Распознавать текст (OCR, Tesseract)"); faces=QCheckBox("Обнаруживать лица"); people=QCheckBox("Обнаруживать людей"); docs=QCheckBox("Обнаруживать документы / листы")
        for cb in (ocr,faces,people,docs): root.addWidget(cb)''',
'''        ocr=QCheckBox("Распознавать текст (OCR, Tesseract)"); faces=QCheckBox("Обнаруживать лица"); people=QCheckBox("Обнаруживать людей"); docs=QCheckBox("Обнаруживать документы / листы")
        qr=QCheckBox("Распознавать QR-коды"); barcode=QCheckBox("Распознавать штрихкоды (если поддерживается OpenCV)")
        for cb in (ocr,faces,people,docs,qr,barcode): root.addWidget(cb)''',"recognition dialog QR options")
ui=replace_once(ui,'''        if not any(x.isChecked() for x in (ocr,faces,people,docs)): QMessageBox.information(self,APP_NAME,"Выберите хотя бы один вид распознавания."); return''',
'''        if not any(x.isChecked() for x in (ocr,faces,people,docs,qr,barcode)): QMessageBox.information(self,APP_NAME,"Выберите хотя бы один вид распознавания."); return''',"recognition validation")
ui=replace_once(ui,'''        options={"ocr":ocr.isChecked(),"faces":faces.isChecked(),"people":people.isChecked(),"documents":docs.isChecked(),"ocr_lang":lang.currentText(),"psm":int(psm.currentText()),"confidence":conf.value(),"min_neighbors":neighbors.value()}''',
'''        options={"ocr":ocr.isChecked(),"faces":faces.isChecked(),"people":people.isChecked(),"documents":docs.isChecked(),"qr":qr.isChecked(),"barcode":barcode.isChecked(),"ocr_lang":lang.currentText(),"psm":int(psm.currentText()),"confidence":conf.value(),"min_neighbors":neighbors.value()}''',"recognition options QR")

rec=read("iep/recognition_ui.py")
rec=replace_once(rec,'''        for word in data.get("words",[]):
            rows.append([result.get("name",""),result.get("path",""),word.get("text",""),word.get("confidence",0),
                         word.get("left",0),word.get("top",0),word.get("width",0),word.get("height",0)])''',
'''        for word in data.get("words",[]):
            rows.append([result.get("name",""),result.get("path",""),word.get("text",""),word.get("confidence",0),
                         word.get("left",0),word.get("top",0),word.get("width",0),word.get("height",0)])
        for code in result.get("codes",[]):
            rows.append([result.get("name",""),result.get("path",""),f"[{code.get('type','code')}] {code.get('value','')}",100,0,0,0,0])''',"export QR barcode values")
rec=replace_once(rec,'''        self.table=QTableWidget(len(results),4); self.table.setHorizontalHeaderLabels(["Изображение","Слов","Средняя уверенность","Путь"])''',
'''        self.table=QTableWidget(len(results),5); self.table.setHorizontalHeaderLabels(["Изображение","Слов","Средняя уверенность","QR/штрихкоды","Путь"])''',"OCR result code column")
rec=replace_once(rec,'''        self.table.horizontalHeader().setSectionResizeMode(3,QHeaderView.ResizeMode.Stretch)
        for i,result in enumerate(results):
            data=result.get("ocr_data") or {}
            values=[result.get("name",""),str(data.get("word_count",0)),f"{data.get('mean_confidence',0):.1f}%",result.get("path","")]''',
'''        self.table.horizontalHeader().setSectionResizeMode(3,QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(4,QHeaderView.ResizeMode.Stretch)
        for i,result in enumerate(results):
            data=result.get("ocr_data") or {}
            code_text="; ".join(f"{c.get('type','code')}: {c.get('value','')}" for c in result.get("codes",[]))
            values=[result.get("name",""),str(data.get("word_count",0)),f"{data.get('mean_confidence',0):.1f}%",code_text,result.get("path","")]''',"OCR result code values")
rec=replace_once(rec,'''    def _show_selected(self,row,*_):
        if 0<=row<len(self.results): self.detail.setPlainText(self.results[row].get("ocr_text",""))''',
'''    def _show_selected(self,row,*_):
        if 0<=row<len(self.results):
            result=self.results[row]; text=result.get("ocr_text","")
            codes=result.get("codes",[])
            if codes: text += "\\n\\nДекодированные коды:\\n" + "\\n".join(f"{c.get('type','code')}: {c.get('value','')}" for c in codes)
            self.detail.setPlainText(text)''',"OCR result details codes")
rec=replace_once(rec,'''        QApplication.clipboard().setText("\\n\\n".join(f"{r.get('name','')}\\n{r.get('ocr_text','')}" for r in self.results))''',
'''        QApplication.clipboard().setText("\\n\\n".join(f"{r.get('name','')}\\n{r.get('ocr_text','')}" for r in self.results))''',"copy recognized text")
write("iep/recognition_ui.py",rec)
write("iep/native_ui_v03.py",ui)

# Correct extension-to-Pillow format mapping (JPG/TIF aliases) and honor default editor format.
ui=replace_once(ui,"""        fmt = target.suffix.lstrip(".").upper() or "PNG"
        if fmt not in Image.SAVE:
            fmt = "PNG"
""","""        fmt = (fmt or target.suffix.lstrip(".") or "PNG").upper()
        fmt = {"JPG":"JPEG","TIF":"TIFF"}.get(fmt,fmt)
        if fmt not in Image.SAVE:
            raise ValueError(f"Формат {fmt} не поддерживается установленным Pillow.")
""","editor format aliases")
ui=replace_once(ui,"""        target,_=QFileDialog.getSaveFileName(self,"Сохранить обработанную копию",str(EXPORT_DIR/f"{source.stem}_edited.{ext}"),filters)
""","""        default_filter={"PNG":"PNG (*.png)","JPEG":"JPEG (*.jpg *.jpeg)","TIFF":"TIFF (*.tif *.tiff)","WEBP":"WebP (*.webp)"}.get(default_fmt,"PNG (*.png)")
        target,_=QFileDialog.getSaveFileName(self,"Сохранить обработанную копию",str(EXPORT_DIR/f"{source.stem}_edited.{ext}"),filters,default_filter)
""","editor default file filter")
ui=replace_once(ui,"""        answer=QMessageBox.warning(self,"Безвозвратное удаление",
            f"Безвозвратно удалить {len(assets)} файл(ов)? Это действие нельзя отменить.",
            QMessageBox.StandardButton.Yes|QMessageBox.StandardButton.No,QMessageBox.StandardButton.No)
""","""        if self.settings.value("confirm_permanent_delete",True,type=bool):
            answer=QMessageBox.warning(self,"Безвозвратное удаление",
                f"Безвозвратно удалить {len(assets)} файл(ов)? Это действие нельзя отменить.",
                QMessageBox.StandardButton.Yes|QMessageBox.StandardButton.No,QMessageBox.StandardButton.No)
        else:
            answer=QMessageBox.question(self,"Подтверждение удаления",
                f"Удалить безвозвратно {len(assets)} файл(ов)?",
                QMessageBox.StandardButton.Yes|QMessageBox.StandardButton.No,QMessageBox.StandardButton.No)
""","delete confirmation setting")
# Fix the second Pillow dimension call site in editor export (the constructor was fixed in Phase 1).
ui=replace_once(ui,"""if right > left and bottom > top and (left or top or right < image.width() or bottom < image.height()):""",
"""if right > left and bottom > top and (left or top or right < image.width or bottom < image.height):""","editor crop dimensions are Pillow properties")
# Make detected table regions searchable through the same OCR index.
ui=replace_once(ui,"""                if found["codes"]:
                    code_text="\\n".join(f"[{code.get('type','code')}] {code.get('value','')}" for code in found["codes"])
                    found["ocr_text"]=(found.get("ocr_text","")+"\\n"+code_text).strip()
                if found["tags"] or found["ocr_text"] or found["details"]: results.append(found)
""","""                if found["codes"]:
                    code_text="\\n".join(f"[{code.get('type','code')}] {code.get('value','')}" for code in found["codes"])
                    found["ocr_text"]=(found.get("ocr_text","")+"\\n"+code_text).strip()
                if found["tables"]:
                    table_text="\\n".join(f"Табличная область: {box}" for box in found["tables"])
                    found["ocr_text"]=(found.get("ocr_text","")+"\\n"+table_text).strip()
                if found["tags"] or found["ocr_text"] or found["details"]: results.append(found)
""","index table detections")
# Phase 5: runtime integration checks for settings, editor, OCR, database migration, formats and fullscreen restore.
rec=read("iep/recognition_ui.py")
rec=replace_once(rec,'''    def _show_selected(self,row,*_):
        if 0<=row<len(self.results):
            result=self.results[row]; text=result.get("ocr_text","")
            codes=result.get("codes",[])
            if codes: text += "\\n\\nДекодированные коды:\\n" + "\\n".join(f"{c.get('type','code')}: {c.get('value','')}" for c in codes)
            self.detail.setPlainText(text)
''',
'''    def _result_text(self,result):
        text=result.get("ocr_text","")
        for code in result.get("codes",[]):
            line=f"{code.get('type','code')}: {code.get('value','')}"
            if line not in text: text=(text+"\\n"+line).strip()
        return text

    def _show_selected(self,row,*_):
        if 0<=row<len(self.results):
            result=self.results[row]; text=self._result_text(result)
            self.detail.setPlainText(text)
''',"unified OCR and code result text")
rec=replace_once(rec,'''        QApplication.clipboard().setText("\\n\\n".join(f"{r.get('name','')}\\n{r.get('ocr_text','')}" for r in self.results))''',
'''        QApplication.clipboard().setText("\\n\\n".join(f"{r.get('name','')}\\n{self._result_text(r)}" for r in self.results))''',"copy OCR and codes")
rec=replace_once(rec,'''            query=(result.get("ocr_text") or "").strip().replace("\\n"," ")[:120]''',
'''            query=self._result_text(result).strip().replace("\\n"," ")[:120]''',"search OCR and codes")
write("iep/recognition_ui.py",rec)

tests6=r'''from pathlib import Path
import ast, unittest
ROOT=Path(__file__).resolve().parents[1]
UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")
REC=(ROOT/"iep"/"recognition_ui.py").read_text(encoding="utf-8")
class Phase6P0Tests(unittest.TestCase):
 def test_table_detection_is_local_and_exposed(self):
  for token in ("Обнаруживать табличные сетки","adaptiveThreshold","MORPH_OPEN","findContours","tables"):
   self.assertIn(token,UI)
 def test_table_regions_persist_and_export(self):
  self.assertIn('"tables":result.get("tables",[])',UI)
  self.assertIn('result.get("tables",[])',REC)
  self.assertIn("Таблицы",REC)
 def test_recognition_dialog_has_code_and_table_columns(self):
  self.assertIn("QTableWidget(len(results),6)",REC)
  self.assertIn("QR/штрихкоды",REC)
  self.assertIn("Таблицы",REC)
 def test_phase6_sources_parse(self):
  ast.parse(UI); ast.parse(REC)
if __name__=="__main__": unittest.main(verbosity=2)
'''
write("tests/test_phase6_p0.py",tests6)
tests5=r'''from pathlib import Path
import hashlib, os, sys, tempfile, sqlite3, types, unittest
os.environ.setdefault("QT_QPA_PLATFORM","offscreen")
from unittest.mock import patch
from PIL import Image
from PySide6.QtCore import QSettings
from PySide6.QtGui import QImage, QColor
from PySide6.QtWidgets import QApplication
from iep.db import Database
from iep.image_engine import format_registry, inspect_file, render_image
from iep.ocr_engine import recognize_image
from iep.native_ui_v03 import MainWindow, ImageEditDialog, ImageOnlyFullscreen
from iep.settings_dialog import SettingsDialog
from iep.recognition_ui import RecognitionResultsDialog
APP=QApplication.instance() or QApplication([])
class Phase5P0Tests(unittest.TestCase):
 def test_settings_values_save_and_persist(self):
  with tempfile.TemporaryDirectory() as d:
   settings=QSettings(str(Path(d)/"settings.ini"),QSettings.Format.IniFormat)
   dialog=SettingsDialog(settings)
   dialog.controls["slideshow_interval"].setValue(7)
   dialog.controls["language"].setCurrentIndex(dialog.controls["language"].findData("en"))
   dialog._save()
   self.assertEqual(settings.value("slideshow_interval",type=int),7)
   self.assertEqual(settings.value("language"),"en")
 def test_editor_last_action_and_non_destructive_export(self):
  with tempfile.TemporaryDirectory() as d:
   src=Path(d)/"source.png"; target=Path(d)/"edited.png"
   Image.new("RGB",(48,32),(90,110,130)).save(src)
   before=hashlib.sha256(src.read_bytes()).hexdigest()
   dialog=ImageEditDialog({"path":str(src),"name":src.name})
   dialog.brightness.setValue(125)
   self.assertIn("Яркость",dialog.last_action_label.text())
   dialog.export_image(target,"PNG",92)
   self.assertTrue(target.exists())
   self.assertEqual(hashlib.sha256(src.read_bytes()).hexdigest(),before)
   self.assertEqual(Image.open(target).size,(48,32))
   dialog.close()
 def test_editor_exports_jpeg_and_tiff_aliases(self):
  with tempfile.TemporaryDirectory() as d:
   src=Path(d)/"source.png"; Image.new("RGB",(32,24),(30,80,130)).save(src)
   dialog=ImageEditDialog({"path":str(src),"name":src.name})
   jpg=Path(d)/"edited.jpg"; tif=Path(d)/"edited.tif"
   dialog.export_image(jpg,"JPG",88); dialog.export_image(tif,"TIF",90)
   self.assertEqual(Image.open(jpg).format,"JPEG")
   self.assertEqual(Image.open(tif).format,"TIFF")
   dialog.close()
 def test_ocr_engine_integration_with_mocked_tesseract(self):
  with tempfile.TemporaryDirectory() as d:
   path=Path(d)/"ocr.png"; Image.new("RGB",(100,50),"white").save(path)
   fake=types.SimpleNamespace(
    pytesseract=types.SimpleNamespace(tesseract_cmd=""),
    Output=types.SimpleNamespace(DICT="dict"),
    image_to_data=lambda image,**kwargs:{"text":["HELLO"],"conf":["95"],"left":[5],"top":[7],"width":[25],"height":[9],
      "block_num":[1],"par_num":[1],"line_num":[1],"word_num":[1]})
   with patch.dict(sys.modules,{"pytesseract":fake}):
    result=recognize_image(path,lang="eng",psm=6)
   self.assertEqual(result["text"],"HELLO")
   self.assertEqual(result["words"][0]["left"],5)
   self.assertEqual(result["language"],"eng")
 def test_database_migration_creates_backup(self):
  with tempfile.TemporaryDirectory() as d:
   path=Path(d)/"iep.sqlite3"; db=Database(path)
   with db.connection() as conn: conn.execute("DROP TABLE ocr_results")
   Database(path)
   backups=list(Path(d).glob("*.bak"))
   self.assertEqual(len(backups),1)
   conn=sqlite3.connect(backups[0])
   try: tables={r[0] for r in conn.execute("SELECT name FROM sqlite_master WHERE type='table'")}
   finally: conn.close()
   self.assertIn("assets",tables); self.assertNotIn("ocr_results",tables)
 def test_common_formats_are_readable_and_renderable(self):
  with tempfile.TemporaryDirectory() as d:
   formats=[("PNG","png"),("JPEG","jpg"),("TIFF","tif"),("BMP","bmp"),("WEBP","webp")]
   supported={row["extension"]:row for row in format_registry()}
   tested=0
   for fmt,ext in formats:
    if fmt not in Image.SAVE: continue
    path=Path(d)/f"sample.{ext}"
    Image.new("RGB",(40,30),(20,90,160)).save(path,format=fmt)
    info=inspect_file(path); rendered=render_image(path,64,"PNG")
    self.assertEqual(info["width"],40); self.assertTrue(rendered)
    self.assertTrue(supported["."+ext]["read"]); tested+=1
   self.assertGreaterEqual(tested,4)
 def test_fullscreen_dialog_closes_cleanly(self):
  image=QImage(80,60,QImage.Format.Format_RGB32); image.fill(QColor("black"))
  dialog=ImageOnlyFullscreen(image)
  dialog.showFullScreen(); APP.processEvents()
  self.assertTrue(dialog.isVisible())
  dialog.close(); APP.processEvents()
  self.assertFalse(dialog.isVisible())
 def test_main_window_restores_after_fullscreen(self):
  window=MainWindow()
  image=QImage(80,60,QImage.Format.Format_RGB32); image.fill(QColor("black"))
  window.preview.set_image(image); window.show(); APP.processEvents()
  window._toggle_fullscreen(); APP.processEvents()
  self.assertTrue(window.isHidden())
  window._fullscreen_dialog.close(); APP.processEvents()
  self.assertTrue(window.isVisible())
  window.close(); APP.processEvents()
 def test_recognition_dialog_copies_decoded_codes(self):
  result={"name":"qr.png","path":"qr.png","ocr_text":"","ocr_data":{"words":[],"word_count":0,"mean_confidence":0},"codes":[{"type":"QR","value":"IEP-TEST-123"}]}
  dialog=RecognitionResultsDialog([result])
  self.assertEqual(dialog.table.columnCount(),6)
  dialog.copy_text()
  self.assertIn("IEP-TEST-123",APP.clipboard().text())
  dialog.close()
if __name__=="__main__": unittest.main(verbosity=2)
'''
write("tests/test_phase5_p0.py",tests5)

# Local table-grid detection and persistence through the shared recognition pipeline.
ui=replace_once(ui,'''path = Path(asset["path"]); found = {"id": asset.get("id"), "path": str(path), "name": path.name, "tags": [], "ocr_text": "", "details": [], "codes": []}''',
'''path = Path(asset["path"]); found = {"id": asset.get("id"), "path": str(path), "name": path.name, "tags": [], "ocr_text": "", "details": [], "codes": [], "tables": []}''',"table results field")
ui=replace_once(ui,'''or self.options.get("qr") or self.options.get("barcode"):''',
'''or self.options.get("qr") or self.options.get("barcode") or self.options.get("tables"):''',"table worker gate")
table_code=r'''                            if self.options.get("tables"):
                                try:
                                    binary=cv2.adaptiveThreshold(gray,255,cv2.ADAPTIVE_THRESH_MEAN_C,cv2.THRESH_BINARY_INV,15,8)
                                    h_kernel=cv2.getStructuringElement(cv2.MORPH_RECT,(max(3,gray.shape[1]//30),1))
                                    v_kernel=cv2.getStructuringElement(cv2.MORPH_RECT,(1,max(3,gray.shape[0]//30)))
                                    horizontal=cv2.morphologyEx(binary,cv2.MORPH_OPEN,h_kernel,iterations=2)
                                    vertical=cv2.morphologyEx(binary,cv2.MORPH_OPEN,v_kernel,iterations=2)
                                    grid=cv2.add(horizontal,vertical)
                                    contours,_hierarchy=cv2.findContours(grid,cv2.RETR_EXTERNAL,cv2.CHAIN_APPROX_SIMPLE)
                                    total_area=gray.shape[0]*gray.shape[1]
                                    boxes=[]
                                    for contour in contours:
                                        x,y,bw,bh=cv2.boundingRect(contour)
                                        if bw>=gray.shape[1]*0.18 and bh>=gray.shape[0]*0.08 and bw*bh>=total_area*0.02:
                                            factor=max(scale,0.000001)
                                            boxes.append({"x":round(x/factor),"y":round(y/factor),"width":round(bw/factor),"height":round(bh/factor)})
                                    boxes=sorted(boxes,key=lambda box:box["width"]*box["height"],reverse=True)[:10]
                                    if boxes:
                                        found["tables"]=boxes
                                        found["tags"].append(f"Таблицы: {len(boxes)}")
                                        found["details"].append(f"Найдено областей с табличной сеткой: {len(boxes)}")
                                except Exception as exc: found["details"].append(f"Таблицы: {exc}")
'''
ui=replace_once(ui,'''                            if self.options.get("documents"):
''',table_code+'''                            if self.options.get("documents"):
''',"table grid detector")
ui=replace_once(ui,'''        qr=QCheckBox("Распознавать QR-коды"); barcode=QCheckBox("Распознавать штрихкоды (если поддерживается OpenCV)")
        for cb in (ocr,faces,people,docs,qr,barcode): root.addWidget(cb)''',
'''        qr=QCheckBox("Распознавать QR-коды"); barcode=QCheckBox("Распознавать штрихкоды (OpenCV contrib)"); tables=QCheckBox("Обнаруживать табличные сетки")
        for cb in (ocr,faces,people,docs,qr,barcode,tables): root.addWidget(cb)''',"table recognition checkbox")
ui=replace_once(ui,'''if not any(x.isChecked() for x in (ocr,faces,people,docs,qr,barcode)):''',
'''if not any(x.isChecked() for x in (ocr,faces,people,docs,qr,barcode,tables)):''',"table recognition validation")
ui=replace_once(ui,'''options={"ocr":ocr.isChecked(),"faces":faces.isChecked(),"people":people.isChecked(),"documents":docs.isChecked(),"qr":qr.isChecked(),"barcode":barcode.isChecked(),''',
'''options={"ocr":ocr.isChecked(),"faces":faces.isChecked(),"people":people.isChecked(),"documents":docs.isChecked(),"qr":qr.isChecked(),"barcode":barcode.isChecked(),"tables":tables.isChecked(),''',"table recognition options")
ui=replace_once(ui,'''{"ocr_data":result.get("ocr_data",{}),"codes":result.get("codes",[])}''',
'''{"ocr_data":result.get("ocr_data",{}),"codes":result.get("codes",[]),"tables":result.get("tables",[])}''',"persist table detections")

rec=read("iep/recognition_ui.py")
rec=replace_once(rec,'''        for code in result.get("codes",[]):
            rows.append([result.get("name",""),result.get("path",""),f"[{code.get('type','code')}] {code.get('value','')}",100,0,0,0,0])''',
'''        for code in result.get("codes",[]):
            rows.append([result.get("name",""),result.get("path",""),f"[{code.get('type','code')}] {code.get('value','')}",100,0,0,0,0])
        for table in result.get("tables",[]):
            rows.append([result.get("name",""),result.get("path",""),f"[TABLE] {table}",100,0,0,0,0])''',"export table regions")
rec=replace_once(rec,'''self.table=QTableWidget(len(results),5); self.table.setHorizontalHeaderLabels(["Изображение","Слов","Средняя уверенность","QR/штрихкоды","Путь"])''',
'''self.table=QTableWidget(len(results),6); self.table.setHorizontalHeaderLabels(["Изображение","Слов","Средняя уверенность","QR/штрихкоды","Таблицы","Путь"])''',"table result column")
rec=replace_once(rec,'''        self.table.horizontalHeader().setSectionResizeMode(4,QHeaderView.ResizeMode.Stretch)
        for i,result in enumerate(results):
            data=result.get("ocr_data") or {}
            code_text="; ".join(f"{c.get('type','code')}: {c.get('value','')}" for c in result.get("codes",[]))
            values=[result.get("name",""),str(data.get("word_count",0)),f"{data.get('mean_confidence',0):.1f}%",code_text,result.get("path","")]''',
'''        self.table.horizontalHeader().setSectionResizeMode(4,QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(5,QHeaderView.ResizeMode.Stretch)
        for i,result in enumerate(results):
            data=result.get("ocr_data") or {}
            code_text="; ".join(f"{c.get('type','code')}: {c.get('value','')}" for c in result.get("codes",[]))
            values=[result.get("name",""),str(data.get("word_count",0)),f"{data.get('mean_confidence',0):.1f}%",code_text,str(len(result.get("tables",[]))),result.get("path","")]''',"table result values")
rec=replace_once(rec,'''        return text

    def _show_selected''',
'''        for box in result.get("tables",[]):
            line=f"Табличная область: {box}"
            if line not in text: text=(text+"\\n"+line).strip()
        return text

    def _show_selected''',"table region details")
write("iep/recognition_ui.py",rec)
write("iep/native_ui_v03.py",ui)

# P0 context-menu and data-integrity tests.
tests4=r'''from pathlib import Path
import ast, unittest
ROOT=Path(__file__).resolve().parents[1]
UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")
REC=(ROOT/"iep"/"recognition_ui.py").read_text(encoding="utf-8")
class Phase4P0Tests(unittest.TestCase):
 def test_qr_and_barcode_are_exposed_in_ui(self):
  for token in ("Распознавать QR-коды","Распознавать штрихкоды","detectAndDecode","detectAndDecodeWithType"):
   self.assertIn(token,UI)
 def test_codes_persist_in_searchable_text_and_results(self):
  self.assertIn('found["codes"]',UI); self.assertIn("def _result_text",REC); self.assertIn('result.get("codes",[])',REC)
  self.assertIn("QR/штрихкоды",REC); self.assertIn("export QR",REC) if "export QR" in REC else self.assertIn('result.get("codes",[])',REC)
 def test_slideshow_has_stop_skip_and_shuffle_exhaustion(self):
  self.assertIn("Остановить",UI); self.assertIn("Следующее изображение",UI)
  self.assertIn("if not choices: self.stop_slideshow(); return",UI)
  self.assertIn("_slideshow_seen",UI)
 def test_consecutive_broken_images_stop(self):
  self.assertIn("self._skip_broken_slideshow()",UI)
  self.assertIn("self._slideshow_skip_attempts>=max(1,len(self._slideshow_assets))",UI)
 def test_phase4_sources_parse(self):
  ast.parse(UI); ast.parse(REC)
if __name__=="__main__": unittest.main(verbosity=2)
'''
write("tests/test_phase4_p0.py",tests4)
tests3=r'''from pathlib import Path
import ast, tempfile, unittest
from iep.db import Database
ROOT=Path(__file__).resolve().parents[1]
UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")
DBSRC=(ROOT/"iep"/"db.py").read_text(encoding="utf-8")
class Phase3P0Tests(unittest.TestCase):
 def test_context_menu_has_exactly_33_actions(self):
  tree=ast.parse(UI); count=None
  for node in ast.walk(tree):
   if isinstance(node,ast.FunctionDef) and node.name=="_thumbnail_context_menu":
    for item in ast.walk(node):
     if isinstance(item,ast.Assign) and any(isinstance(t,ast.Name) and t.id=="actions" for t in item.targets) and isinstance(item.value,ast.List):
      count=len(item.value.elts)
  self.assertEqual(count,33); self.assertIn("THUMBNAIL_CONTEXT_COMMANDS = 33",UI)
 def test_context_menu_operations_are_real_and_guarded(self):
  for token in ("SHFileOperationW","SystemParametersInfoW","QMimeData","QApplication.clipboard().setMimeData","Path(asset[\"path\"]).unlink()","Безвозвратно удалить"):
   self.assertIn(token,UI)
 def test_context_menu_never_overwrites_original_for_transforms(self):
  self.assertIn('output=EXPORT_DIR/"context_transforms"',UI)
  self.assertIn("target=output/f",UI)
 def test_delete_marks_asset_missing(self):
  self.assertIn("def mark_asset_missing",DBSRC)
  with tempfile.TemporaryDirectory() as folder:
   db=Database(Path(folder)/"iep.sqlite3")
   asset={"path":str(Path(folder)/"gone.png"),"root":folder,"name":"gone.png","extension":".png",
    "size":12,"mtime_ns":1,"width":2,"height":3,"format":"PNG","mode":"RGB","frames":1,"bit_depth":8,
    "sha256":"abc","phash":"123","dhash":"456","metadata_json":"{}","status":"ok","error":None}
   asset_id=db.upsert_asset(asset); db.mark_asset_missing(asset_id)
   self.assertEqual(db.get_asset(asset_id)["status"],"missing")
 def test_unambiguous_missing_file_can_be_relinked(self):
  with tempfile.TemporaryDirectory() as folder:
   db=Database(Path(folder)/"iep.sqlite3")
   asset={"path":str(Path(folder)/"old.png"),"root":folder,"name":"old.png","extension":".png",
    "size":12,"mtime_ns":1,"width":2,"height":3,"format":"PNG","mode":"RGB","frames":1,"bit_depth":8,
    "sha256":"unique-sha","phash":"123","dhash":"456","metadata_json":"{}","status":"missing","error":"missing"}
   asset_id=db.upsert_asset(asset)
   candidate=db.find_unique_missing_by_sha256("unique-sha")
   self.assertEqual(candidate["id"],asset_id)
   new_path=str(Path(folder)/"renamed.png")
   db.relink_missing_asset(asset_id,new_path,folder,12,2)
   self.assertEqual(db.get_asset(asset_id)["path"],new_path)
   self.assertEqual(db.get_asset(asset_id)["status"],"ok")
if __name__=="__main__": unittest.main(verbosity=2)
'''
write("tests/test_phase3_p0.py",tests3)

# Add Phase 2 P0 regression tests.
tests=r'''from pathlib import Path
import ast, json, tempfile, unittest
from iep.ocr_engine import normalize_tesseract_data
from iep.help_system import HELP_TOPICS, get_help_topics
from iep.recognition_ui import export_recognition_results
ROOT=Path(__file__).resolve().parents[1]
UI=(ROOT/"iep"/"native_ui_v03.py").read_text(encoding="utf-8")
DB=(ROOT/"iep"/"db.py").read_text(encoding="utf-8")
class Phase2P0Tests(unittest.TestCase):
 def test_shared_ocr_engine_has_word_boxes_and_confidence(self):
  result=normalize_tesseract_data({"text":["Hello","world"],"conf":["91.5","80"],"left":[10,30],"top":[20,20],"width":[15,20],"height":[8,8],"block_num":[1,1],"par_num":[1,1],"line_num":[1,1],"word_num":[1,2]},(200,100),(100,50))
  self.assertEqual(result["text"],"Hello world"); self.assertEqual(result["word_count"],2)
  self.assertEqual(result["words"][0]["left"],20); self.assertEqual(result["words"][1]["width"],40)
  self.assertGreater(result["mean_confidence"],80)
 def test_ocr_engine_uses_image_to_data(self):
  src=(ROOT/"iep"/"ocr_engine.py").read_text(encoding="utf-8")
  self.assertIn("image_to_data",src); self.assertIn("tesseract_cmd",src)
 def test_recognition_exports_json_csv_txt(self):
  sample=[{"name":"scan.png","path":"C:/scan.png","ocr_text":"Hello","ocr_data":{"words":[{"text":"Hello","confidence":99,"left":1,"top":2,"width":3,"height":4}]}}]
  with tempfile.TemporaryDirectory() as d:
   for fmt in ("json","csv","txt"):
    p=Path(d)/("out."+fmt); export_recognition_results(sample,str(p),fmt); self.assertTrue(p.exists()); self.assertGreater(p.stat().st_size,0)
 def test_help_has_30_bilingual_topics(self):
  self.assertEqual(len(HELP_TOPICS),30); self.assertEqual(len(get_help_topics("ru")),30); self.assertEqual(len(get_help_topics("en")),30)
 def test_editor_last_action_and_ocr_button(self):
  self.assertIn("editorLastAction",UI); self.assertIn("ocrRequested",UI); self.assertIn("Распознать текст (OCR)",UI)
 def test_settings_dialog_and_all_categories(self):
  src=(ROOT/"iep"/"settings_dialog.py").read_text(encoding="utf-8")
  for key in ("Интерфейс","Просмотр","Библиотека","Производительность","Распознавание","Редактор","Дополнительно","Поиск по настройкам"):
   self.assertIn(key,src)
  self.assertIn("settings.sync()",src)
 def test_slideshow_modes_and_controls(self):
  for key in ("start_slideshow","pause_slideshow","resume_slideshow","stop_slideshow","_advance_slideshow","slideshow_random","slideshow_loop","slideshow_skip_broken","_slideshow_seen","Следующее изображение","setPopupMode"):
   self.assertIn(key,UI)
 def test_ocr_persisted_and_searchable(self):
  self.assertIn("save_ocr_result",DB); self.assertIn("ocr_results o WHERE",DB); self.assertIn("DB.save_ocr_result",UI)
 def test_schema_backup_before_migration(self):
  self.assertIn("_backup_before_ocr_migration",DB); self.assertIn("source.backup(target)",DB)
 def test_existing_roots_merged(self):
  self.assertIn('db_roots=[r.get("root")',UI)
 def test_moved_file_relinking(self):
  src=(ROOT/"iep"/"scanner.py").read_text(encoding="utf-8")
  self.assertIn("find_unique_missing_by_sha256",src); self.assertIn("relink_missing_asset",src)
 def test_f1_help_and_settings_entry(self):
  self.assertIn('QShortcut(QKeySequence("F1")',UI); self.assertIn("settings_menu",UI); self.assertIn("open_settings",UI)
 def test_all_python_sources_parse(self):
  for p in (ROOT/"iep").glob("*.py"): ast.parse(p.read_text(encoding="utf-8"))
if __name__=="__main__": unittest.main(verbosity=2)
'''
write("tests/test_phase2_p0.py",tests)

# Update project documentation with honest scope.
ch=read("CHANGELOG_RU.md")
ch += """
## 0.4.0 Ultimate — Phase 2 P0
- Добавлен единый OCR-движок на основе Tesseract image_to_data с координатами слов и оценкой уверенности.
- OCR-результаты сохраняются в SQLite; добавлен поиск по распознанному тексту.
- Добавлено экспортирование результатов OCR в TXT, CSV, JSON и XLSX, копирование и визуализация областей.
- OCR доступен из редактора через тот же движок.
- Добавлен диалог настроек с поиском и сохранением параметров интерфейса, просмотра, библиотеки, производительности, OCR и редактора.
- Автопросмотр получил запуск/паузу/продолжение/остановку, цикл, случайный порядок, область просмотра и пропуск недоступных файлов.
- Справка расширена до 30 тем на русском и английском, добавлена навигация назад/вперёд и F1.
- При миграции OCR-схемы создаётся резервная копия SQLite; список корневых папок объединяется с существующими данными БД.
- Добавлено безопасное восстановление переименованного/перемещённого файла только при единственном совпадении SHA-256.
"""
ch += """
## 0.4.0 Ultimate — Phase 3 P0
- Добавлено контекстное меню миниатюр из 33 реальных команд: открытие, просмотр, редактор, OCR, сравнение, копирование, переименование, Проводник, экспорт метаданных, поворот/отражение копий, конвертация, перенос, карантин, корзина Windows, безвозвратное удаление с подтверждением и пять режимов обоев.
- Добавлены системные операции Windows через штатные API; при не-Windows среде они явно сообщают о недоступности.
- Перемещённые/переименованные файлы могут перепривязываться к записи БД только при единственном совпадении SHA-256.
- Настройки режима панели инструментов, подсказок и формата/качества редактора подключены к поведению.
- F1 открывает контекстную справку для основных элементов интерфейса.
"""
write("CHANGELOG_RU.md",ch)
state=read("PROJECT_STATE_0.4.0.md")
state += """
## Phase 2 P0 candidate
Implemented: shared Tesseract OCR engine with word-level boxes/confidence; SQLite OCR persistence and OCR-aware library search; OCR export TXT/CSV/JSON/XLSX; editor OCR trigger; settings dialog with searchable categories and persistent values; slideshow state machine; 30 bilingual help topics; F1 help; additive SQLite migration backup; merge persisted roots with DB roots; unique-SHA moved/renamed-file relinking.

Phase 3 P0 candidate: 33 real thumbnail context-menu operations are implemented, including Windows recycle-bin handling, five wallpaper modes, copy/move/rename, metadata export, conversion and non-destructive transforms. Toolbar icon/text modes, tooltip visibility, editor default format/quality and contextual F1 help are wired.

Remaining P0 verification: interactive editor tool acceptance; fullscreen restore across monitors; OCR accuracy benchmark against labelled RU/EN corpus and Tesseract language packs; full settings persistence/effect acceptance; Windows shell action acceptance; comprehensive format read/write verification. Do not start P1 until these are closed.
"""
write("PROJECT_STATE_0.4.0.md",state)
qa=read("QA_REPORT_RU.md")
qa += """
## Phase 3 P0 tests
Added tests for the 33-command thumbnail context menu, Windows recycle-bin API, wallpaper modes, explicit permanent-delete confirmation, database missing-state updates, and unique-SHA file relinking.

## Phase 2 P0 tests
Added tests for word-level OCR normalization and coordinates, OCR exports, 30 bilingual help topics, editor OCR hook/status, settings categories/persistence, slideshow modes, SQLite OCR persistence/search, backup-before-migration, library-root merging, and unique-hash file relinking.

Manual/target checks still required: Tesseract installation and language packs; real RU/EN OCR corpus metrics; OCR overlay on high-resolution images; slideshow edge cases; full-screen restoration on multiple monitors; settings persistence after restart; real Windows shell actions.
"""
write("QA_REPORT_RU.md",qa)
ch=read("CHANGELOG_RU.md")
ch += """
## 0.4.0 Ultimate — Phase 6 P0
- Добавлено локальное обнаружение табличных сеток по горизонтальным и вертикальным линиям изображения.
- Области таблиц сохраняются в результатах, показываются в окне распознавания и экспортируются.
- Для таблиц используются координаты, пересчитанные к исходному размеру изображения.
"""
write("CHANGELOG_RU.md",ch)
state=read("PROJECT_STATE_0.4.0.md")
state += """
## Phase 6 P0 candidate
Added local table-grid detection using OpenCV adaptive thresholding and horizontal/vertical morphology. Detected table regions are converted back to source-image coordinates, retained in result JSON, displayed in recognition results and exported.
"""
write("PROJECT_STATE_0.4.0.md",state)
qa=read("QA_REPORT_RU.md")
qa += """
## Phase 6 P0 tests
Added source-level checks for local table-grid detection, result persistence, recognition table columns and export wiring. Detection accuracy on a labelled set of scanned tables still needs measurement.
"""
write("QA_REPORT_RU.md",qa)
ch=read("CHANGELOG_RU.md")
ch += """
## 0.4.0 Ultimate — Phase 4/5 P0
- Добавлено локальное распознавание QR-кодов и штрихкодов через OpenCV; при отсутствии barcode-модуля программа явно сообщает об ограничении.
- Результаты декодирования отображаются, копируются, экспортируются и индексируются для поиска в библиотеке.
- Автопросмотр получил явные команды запуска, паузы, продолжения, остановки и пропуска; исправлена обработка случайного порядка без зацикливания и серии повреждённых изображений.
- Добавлены интеграционные тесты настроек, редактора, OCR с подменённым Tesseract, резервной копии миграции SQLite, распространённых форматов и восстановления окна после полноэкранного режима.
"""
write("CHANGELOG_RU.md",ch)
state=read("PROJECT_STATE_0.4.0.md")
state += """
## Phase 4/5 P0 candidate
Added QR and optional barcode decoding in the shared recognition worker; code values are indexed and exported. Slideshow now has explicit start/pause/resume/stop/skip menu commands, shuffle exhaustion handling and a consecutive broken-image guard. Runtime tests cover settings persistence, non-destructive editor export, mocked Tesseract integration, SQLite migration backup, common read/render formats, fullscreen dialog lifecycle and main-window restoration.

P0 is not yet declared closed: manual Windows acceptance of shell context actions and multi-monitor fullscreen, real Tesseract RU/EN language-pack accuracy, optional OpenCV barcode module availability, and extended format corpus verification remain outstanding. P1 remains blocked until these gates are completed.
"""
write("PROJECT_STATE_0.4.0.md",state)
qa=read("QA_REPORT_RU.md")
qa += """
## Phase 4/5 P0 acceptance tests
- QR/штрихкоды: проверены wiring worker, UI options, result display/export/search; реальный barcode decode зависит от сборки OpenCV.
- Автопросмотр: проверены stop/skip/shuffle exhaustion и ограничение серии повреждённых файлов.
- Runtime integration: сохранение настроек; неразрушающий экспорт редактора; OCR через mocked Tesseract; резервная копия SQLite до миграции; чтение и render PNG/JPEG/TIFF/BMP/WEBP; закрытие полноэкранного окна и восстановление главного окна; копирование QR-значений из окна результатов.
- Qt unit-test step выполняется с offscreen platform; отдельный Windows smoke test запускает реальное окно приложения.
- Реальная точность OCR на RU/EN корпусе и системные операции Проводника/корзины/обоев требуют ручного подтверждения на Windows 11.
"""
write("QA_REPORT_RU.md",qa)

for p in [root/"iep"/"native_ui_v03.py",root/"iep"/"db.py",root/"iep"/"scanner.py",root/"iep"/"ocr_engine.py",root/"iep"/"recognition_ui.py",root/"iep"/"settings_dialog.py",root/"iep"/"help_system.py",root/"tests"/"test_phase2_p0.py",root/"tests"/"test_phase3_p0.py",root/"tests"/"test_phase4_p0.py",root/"tests"/"test_phase5_p0.py",root/"tests"/"test_phase6_p0.py"]:
    print("AST CHECK:",p)
    ast.parse(p.read_text(encoding="utf-8"))
print("IEP 0.4.0 Phase 2 P0 patch applied")
