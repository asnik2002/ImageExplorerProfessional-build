"""Volatile session journal: never serializes, exports or writes to disk."""
from __future__ import annotations
from datetime import datetime
from threading import RLock
from PySide6.QtCore import QObject, Signal, Slot, QEvent, Qt, QAbstractTableModel, QModelIndex, QSortFilterProxyModel
from PySide6.QtGui import QAction, QShortcut
from PySide6.QtWidgets import (QApplication,QWidget,QDialog,QAbstractButton,QComboBox,QAbstractSpinBox,QSlider,QLineEdit,QAbstractItemView,QTableView,QVBoxLayout,QHBoxLayout,QLabel,QPushButton,QHeaderView,QPlainTextEdit,QTextEdit,QToolButton,QMenu,QTabBar,QSplitter,QDockWidget)

class Journal(QObject):
    added=Signal()
    reset=Signal()
    def __init__(self,parent=None):
        super().__init__(parent);self._entries=[];self._lock=RLock()
    def record(self,kind,action,detail=""):
        with self._lock:
            self._entries.append((len(self._entries)+1,datetime.now().astimezone().isoformat(timespec="milliseconds"),str(kind)[:80],str(action)[:300],str(detail)[:500]))
        self.added.emit()
    def entries(self):
        with self._lock:return tuple(self._entries)
    def count(self):
        with self._lock:return len(self._entries)
    def entry(self,index):
        with self._lock:return self._entries[index]
    def clear(self):
        with self._lock:self._entries.clear()
        self.reset.emit()

def _name(w):
    try:
        if isinstance(w,QAction):return w.text().replace("&","") or w.objectName() or "Команда"
        if isinstance(w,QShortcut):return w.key().toString() or "Горячая клавиша"
        if hasattr(w,"text") and isinstance(w,QAbstractButton):return w.text().replace("&","") or w.toolTip() or w.objectName() or type(w).__name__
        return w.accessibleName() or w.toolTip() or w.objectName() or type(w).__name__
    except RuntimeError:return "Элемент"

class SessionFilter(QObject):
    def __init__(self,journal,parent=None):super().__init__(parent);self.journal=journal
    def _record_widget(self,w,kind,detail=""):
        self.journal.record(kind,_name(w),detail)
    def _connect(self,w):
        if w.property("_iep_session_hook"):return
        w.setProperty("_iep_session_hook",True)
        if isinstance(w,QAction):w.triggered.connect(lambda checked=False,w=w:self._record_widget(w,"Команда",("вкл." if checked else "выкл.") if w.isCheckable() else ""))
        elif isinstance(w,QToolButton) and w.defaultAction():self._connect(w.defaultAction())
        elif isinstance(w,QAbstractButton):w.clicked.connect(lambda checked=False,w=w:self._record_widget(w,"Кнопка",("вкл." if checked else "выкл.") if w.isCheckable() else ""))
        elif isinstance(w,QComboBox):w.activated.connect(lambda _=0,w=w:self._record_widget(w,"Выбор",w.currentText()))
        elif isinstance(w,QAbstractSpinBox):w.editingFinished.connect(lambda w=w:self._record_widget(w,"Параметр",w.text()))
        elif isinstance(w,QSlider):w.actionTriggered.connect(lambda _,w=w:self._record_widget(w,"Ползунок",str(w.sliderPosition())))
        elif isinstance(w,QTabBar):w.currentChanged.connect(lambda index,w=w:self._record_widget(w,"Вкладка",w.tabText(index)))
        elif isinstance(w,QSplitter):w.splitterMoved.connect(lambda pos,index,w=w:self._record_widget(w,"Разделитель",f"{index}: {pos}"))
        elif isinstance(w,QDockWidget):w.topLevelChanged.connect(lambda floating,w=w:self._record_widget(w,"Панель","Отделена" if floating else "Закреплена"))
        elif isinstance(w,QLineEdit):w.editingFinished.connect(lambda w=w:self._record_widget(w,"Поле","Ввод завершён (содержимое не записывается)"))
    def eventFilter(self,w,event):
        try:
            typ=event.type()
            if typ==QEvent.Type.ActionAdded:
                self._connect(event.action())
            elif typ==QEvent.Type.Show:
                if isinstance(w,(QAction,QAbstractButton,QComboBox,QAbstractSpinBox,QSlider,QLineEdit,QTabBar,QSplitter,QDockWidget)):self._connect(w)
                if isinstance(w,QDialog):
                    self.journal.record("Диалог","Открыт",w.windowTitle())
                # discover existing widget actions, including menus
                if isinstance(w,QWidget):
                    for a in w.actions():self._connect(a)
            elif typ==QEvent.Type.Hide and isinstance(w,QDialog):self.journal.record("Диалог","Закрытие",w.windowTitle())
            elif typ==QEvent.Type.Shortcut and isinstance(w,QShortcut):self._record_widget(w,"Горячая клавиша")
            elif typ==QEvent.Type.KeyPress:
                view = w if isinstance(w, QAbstractItemView) else (w.parentWidget() if isinstance(w, QWidget) else None)
                if isinstance(view, QAbstractItemView) and event.key() in (Qt.Key.Key_Up, Qt.Key.Key_Down, Qt.Key.Key_Left, Qt.Key.Key_Right, Qt.Key.Key_PageUp, Qt.Key.Key_PageDown, Qt.Key.Key_Home, Qt.Key.Key_End, Qt.Key.Key_Return, Qt.Key.Key_Enter, Qt.Key.Key_Space):
                    index = view.currentIndex()
                    self.journal.record("Выбор", _name(view), f"Клавиатурная навигация · строка {index.row()+1 if index.isValid() else '—'}")
            elif typ==QEvent.Type.MouseButtonRelease:
                if isinstance(w,QWidget) and isinstance(w.parentWidget(),QAbstractItemView):
                    view=w.parentWidget();self.journal.record("Выбор",_name(view),"Строка/миниатюра")
                elif isinstance(w,QMenu):
                    a=w.actionAt(event.position().toPoint())
                    if a:self._record_widget(a,"Выбор команды меню")
                elif isinstance(w,QWidget) and type(w).__name__ in ("PreviewCanvas","RetouchCanvas"):self._record_widget(w,"Рабочая область","Щелчок/перемещение")
            elif typ==QEvent.Type.Wheel and isinstance(w,QWidget) and type(w).__name__ in ("PreviewCanvas","CompareGraphicsView"):self._record_widget(w,"Просмотр","Колесо масштабирования")
            elif typ==QEvent.Type.ContextMenu and isinstance(w,QWidget):self._record_widget(w,"Контекстное меню")
            elif typ==QEvent.Type.Drop and isinstance(w,QWidget):self._record_widget(w,"Перетаскивание","Объект помещён")
            elif typ==QEvent.Type.FocusOut and isinstance(w,(QPlainTextEdit,QTextEdit)) and not w.isReadOnly() and w.document().isModified():
                self._record_widget(w,"Поле","Редактирование текста завершено")
        except (RuntimeError,AttributeError,TypeError):pass
        return False

def install_journal(app=None):
    app=app or QApplication.instance()
    if app is None:raise RuntimeError("Нужно приложение Qt.")
    if not hasattr(app,"_iep_journal"):
        app._iep_journal=Journal(app);app._iep_journal_filter=SessionFilter(app._iep_journal,app)
        app.installEventFilter(app._iep_journal_filter)
        app._iep_journal.record("Сеанс","Программа запущена")
        app.aboutToQuit.connect(app._iep_journal.clear)
    return app._iep_journal

def log(kind,action,detail=""):
    app=QApplication.instance()
    if app and hasattr(app,"_iep_journal"):app._iep_journal.record(kind,action,detail)

class JournalModel(QAbstractTableModel):
    HEADERS=("№","Время (локальное, мс)","Тип","Действие","Подробности")
    def __init__(self,journal,parent=None):
        super().__init__(parent);self.journal=journal;self._count=journal.count();journal.added.connect(self.sync);journal.reset.connect(self.sync_reset)
    def rowCount(self,parent=QModelIndex()):return 0 if parent.isValid() else self._count
    def columnCount(self,parent=QModelIndex()):return 0 if parent.isValid() else 5
    def data(self,index,role=Qt.ItemDataRole.DisplayRole):
        if index.isValid() and role==Qt.ItemDataRole.DisplayRole:
            try:return str(self.journal.entry(index.row())[index.column()])
            except IndexError:return ""
    def headerData(self,section,orientation,role=Qt.ItemDataRole.DisplayRole):
        if role==Qt.ItemDataRole.DisplayRole and orientation==Qt.Orientation.Horizontal:return self.HEADERS[section]
    def sync(self):
        n=self.journal.count()
        if n>self._count:self.beginInsertRows(QModelIndex(),self._count,n-1);self._count=n;self.endInsertRows()
        elif n<self._count:self.sync_reset()
    def sync_reset(self):
        self.beginResetModel();self._count=self.journal.count();self.endResetModel()

class JournalDialog(QDialog):
    def __init__(self,journal,parent=None):
        super().__init__(parent);self.setWindowTitle("Журнал действий текущего сеанса");self.resize(1100,650)
        layout=QVBoxLayout(self);layout.addWidget(QLabel("Только оперативная память. При выходе журнал уничтожается. Текст полей ввода и OCR в журнал не записывается."))
        search=QLineEdit();search.setPlaceholderText("Фильтр по времени, типу, действию или подробностям");layout.addWidget(search)
        self.model=JournalModel(journal,self);self.proxy=QSortFilterProxyModel(self);self.proxy.setSourceModel(self.model);self.proxy.setFilterKeyColumn(-1);self.proxy.setFilterCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive);search.textChanged.connect(self.proxy.setFilterFixedString)
        self.table=QTableView();self.table.setModel(self.proxy);self.table.setAlternatingRowColors(True);self.table.setSelectionBehavior(QTableView.SelectionBehavior.SelectRows)
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Interactive);self.table.setColumnWidth(0,50);self.table.setColumnWidth(1,235);self.table.setColumnWidth(2,135);self.table.setColumnWidth(3,280);self.table.horizontalHeader().setStretchLastSection(True);layout.addWidget(self.table)
        self.journal = journal
        row=QHBoxLayout();self.counter=QLabel();row.addWidget(self.counter);row.addStretch();last=QPushButton("К последней записи");last.clicked.connect(self.table.scrollToBottom);row.addWidget(last);close=QPushButton("Закрыть журнал");close.clicked.connect(self.accept);row.addWidget(close);layout.addLayout(row)
        journal.added.connect(self.update_count)
        journal.reset.connect(self.update_count)
        self.update_count()
        self.table.scrollToBottom()

    @Slot()
    def update_count(self):
        self.counter.setText(f"Записей: {self.journal.count()}")
