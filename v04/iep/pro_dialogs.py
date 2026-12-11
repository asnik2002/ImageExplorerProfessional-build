from __future__ import annotations
import io
from pathlib import Path
from PIL import Image
from PySide6.QtCore import Qt,QThread,Signal,QTimer,QSize
from PySide6.QtGui import QPixmap,QImage
from PySide6.QtWidgets import (QDialog,QVBoxLayout,QHBoxLayout,QFormLayout,QLabel,QPushButton,QComboBox,QListWidget,QListWidgetItem,QSpinBox,QCheckBox,QSlider,QFileDialog,QMessageBox,QSplitter,QWidget,QTableWidget,QTableWidgetItem,QHeaderView)
from .pro_media import (compression_candidate, write_new, FORMAT_SUFFIX, load_layers, composite_layers, save_ora, retouch, Layer, run_plugin)

def pixmap(image):
    b=io.BytesIO(); image.save(b,format="PNG"); return QPixmap.fromImage(QImage.fromData(b.getvalue()))

class Task(QThread):
    ready=Signal(object); failed=Signal(str)
    def __init__(self,fn,parent=None):super().__init__(parent);self.fn=fn
    def run(self):
        try:self.ready.emit(self.fn())
        except Exception as exc:self.failed.emit(str(exc))

class CompressionDialog(QDialog):
    def __init__(self,path,parent=None):
        super().__init__(parent);self.path=Path(path);self.worker=None;self.candidates=[];self.serial=0
        self.setWindowTitle("Уменьшение размера файла");self.resize(830,650)
        root=QVBoxLayout(self); form=QFormLayout()
        self.fmt=QComboBox();self.fmt.addItems(["JPEG","WEBP","PNG","AVIF"]);self.fmt.setCurrentText("WEBP")
        self.quality=QSlider(Qt.Orientation.Horizontal);self.quality.setRange(10,100);self.quality.setValue(92)
        self.scale=QSpinBox();self.scale.setRange(10,100);self.scale.setSuffix("%");self.scale.setValue(100)
        self.target=QSpinBox();self.target.setRange(0,1000000);self.target.setSuffix(" КБ");self.target.setSpecialValueText("Без лимита")
        self.resize_allowed=QCheckBox("Разрешить уменьшение разрешения для лимита");self.lossless=QCheckBox("Без потерь (PNG или WebP)")
        self.quality_label=QLabel("92"); self.quality.valueChanged.connect(lambda v:self.quality_label.setText(str(v)))
        row=QHBoxLayout();row.addWidget(self.quality);row.addWidget(self.quality_label)
        form.addRow("Исходный файл",QLabel(f"{self.path.name} · {self.path.stat().st_size/1024:.1f} КБ"));form.addRow("Формат",self.fmt);form.addRow("Качество",row);form.addRow("Размер в пикселях",self.scale);form.addRow("Целевой размер",self.target);form.addRow(self.resize_allowed);form.addRow(self.lossless);root.addLayout(form)
        self.table=QTableWidget(0,5);self.table.setHorizontalHeaderLabels(["Формат","Качество","Разрешение","Размер","Лимит"]);self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.Stretch);self.table.setSelectionBehavior(QTableWidget.SelectionBehavior.SelectRows);root.addWidget(self.table)
        self.status=QLabel("Расчёт выполняется реальным кодированием.");self.status.setWordWrap(True);root.addWidget(self.status)
        self.preview=QLabel();self.preview.setAlignment(Qt.AlignmentFlag.AlignCenter);self.preview.setMinimumHeight(200);root.addWidget(self.preview,1)
        self.save=QPushButton("Сохранить выбранный вариант…");self.save.setEnabled(False);self.save.clicked.connect(self.save_variant);root.addWidget(self.save)
        self.table.itemSelectionChanged.connect(self.show_variant)
        self.timer=QTimer(self);self.timer.setSingleShot(True);self.timer.setInterval(400);self.timer.timeout.connect(self.calculate)
        for control,signal in ((self.fmt,self.fmt.currentTextChanged),(self.quality,self.quality.valueChanged),(self.scale,self.scale.valueChanged),(self.target,self.target.valueChanged),(self.resize_allowed,self.resize_allowed.toggled),(self.lossless,self.lossless.toggled)):
            signal.connect(self.schedule)
        self.schedule()
    def schedule(self,*_):
        self.serial+=1;self.save.setEnabled(False);self.timer.start();self.status.setText("Подготовка расчёта…")
    def calculate(self):
        if self.worker and self.worker.isRunning():self.timer.start();return
        serial=self.serial;fmt=self.fmt.currentText();q=self.quality.value();scale=self.scale.value();target=self.target.value();resize=self.resize_allowed.isChecked();lossless=self.lossless.isChecked();path=self.path
        if lossless and fmt not in ("PNG","WEBP"):self.status.setText("Для режима без потерь выберите PNG или WebP.");return
        def job():
            candidates=[];errors=[]
            for f,quality,loss in [(fmt,q,lossless),("WEBP",95,True),("WEBP",max(q,95),False),("JPEG",max(q,95),False)]:
                if lossless and not loss:continue
                try:
                    c=compression_candidate(path,f,quality,target,scale,resize,loss)
                    if c and not any(x["data"]==c["data"] for x in candidates):candidates.append(c)
                except Exception as exc:errors.append(f"{f}: {exc}")
            return candidates,errors
        self.worker=Task(job,self);self.worker.ready.connect(lambda result:self.received(serial,result));self.worker.failed.connect(self.status.setText);self.worker.start();self.status.setText("Кодирование вариантов…")
    def received(self,serial,result):
        if serial!=self.serial:return
        self.candidates,errors=result;self.table.setRowCount(len(self.candidates))
        for row,c in enumerate(self.candidates):
            reduction=100*(1-c["bytes"]/self.path.stat().st_size)
            values=[c["format"],str(c["quality"]),f'{c["size"][0]} × {c["size"][1]}',f'{c["bytes"]/1024:.1f} КБ ({reduction:+.1f}%)',"Да" if c["meets_target"] else "Нет"]
            for col,v in enumerate(values):self.table.setItem(row,col,QTableWidgetItem(v))
        self.status.setText("Размеры получены кодированием. Сжатие с потерями не гарантирует идентичное качество. "+"; ".join(errors))
        if self.candidates:self.table.selectRow(0);self.show_variant()
    def show_variant(self):
        row=self.table.currentRow()
        if not 0<=row<len(self.candidates):return
        c=self.candidates[row];self.preview.setPixmap(QPixmap.fromImage(QImage.fromData(c["data"])).scaled(650,240,Qt.AspectRatioMode.KeepAspectRatio,Qt.TransformationMode.SmoothTransformation));self.save.setEnabled(c["meets_target"])
    def save_variant(self):
        row=self.table.currentRow()
        if not 0<=row<len(self.candidates):return
        c=self.candidates[row];suffix=FORMAT_SUFFIX.get(c["format"],"."+c["format"].lower())
        path,_=QFileDialog.getSaveFileName(self,"Сохранить копию",str(self.path.with_name(self.path.stem+"_compressed"+suffix)),f"{c['format']} (*{suffix})")
        if path:
            try:write_new(path,c["data"]);self.status.setText("Сохранено: "+path)
            except Exception as exc:QMessageBox.warning(self,"Сжатие",str(exc))
    def reject(self):
        if self.worker and self.worker.isRunning():self.status.setText("Дождитесь окончания текущего расчёта.");return
        super().reject()
    def closeEvent(self,event):
        if self.worker and self.worker.isRunning():event.ignore();return
        super().closeEvent(event)

class RetouchCanvas(QLabel):
    clicked=Signal(int,int,bool)
    def __init__(self):super().__init__();self.setAlignment(Qt.AlignmentFlag.AlignCenter);self.setMinimumSize(400,300);self.image_size=(1,1)
    def mousePressEvent(self,event):
        pm=self.pixmap()
        if pm is None or pm.isNull():return
        x=event.position().x()-(self.width()-pm.width())/2;y=event.position().y()-(self.height()-pm.height())/2
        if 0<=x<pm.width() and 0<=y<pm.height():self.clicked.emit(int(x*self.image_size[0]/pm.width()),int(y*self.image_size[1]/pm.height()),event.button()==Qt.MouseButton.RightButton)

class LayerDialog(QDialog):
    def __init__(self,path,parent=None):
        super().__init__(parent);self.path=Path(path);self.size_px,self.layers=load_layers(path);self.history=[];self.redo_history=[];self.source_point=None;self.worker=None
        self.setWindowTitle("Слои и ретушь");self.resize(1150,720)
        root=QVBoxLayout(self);split=QSplitter();root.addWidget(split,1)
        self.canvas=RetouchCanvas();split.addWidget(self.canvas)
        right=QWidget();layout=QVBoxLayout(right);split.addWidget(right);split.setStretchFactor(0,3)
        self.list=QListWidget();layout.addWidget(self.list,1);self.list.currentRowChanged.connect(self.select)
        buttons=QHBoxLayout()
        for text,fn in [("Добавить слой",self.add_layer),("Удалить слой",self.remove_layer),("Выше",lambda:self.move(1)),("Ниже",lambda:self.move(-1)),("Отменить действие",self.undo),("Повторить действие",self.redo)]:
            b=QPushButton(text);b.clicked.connect(fn);buttons.addWidget(b)
        layout.addLayout(buttons)
        f=QFormLayout();self.opacity=QSpinBox();self.opacity.setRange(0,100);self.opacity.setSuffix("%");self.x=QSpinBox();self.y=QSpinBox()
        for v in (self.x,self.y):v.setRange(-30000,30000)
        self.visible=QCheckBox("Слой видим");self.mode=QComboBox();self.mode.addItems(["Просмотр","Восстановление","Штамп","Размытие","Резкость"]);self.radius=QSpinBox();self.radius.setRange(1,300);self.radius.setValue(20)
        for label,widget in [("Непрозрачность",self.opacity),("X",self.x),("Y",self.y),("",self.visible),("Ретушь",self.mode),("Радиус (пикс.)",self.radius)]:f.addRow(label,widget)
        layout.addLayout(f)
        for widget,signal in [(self.opacity,self.opacity.valueChanged),(self.x,self.x.valueChanged),(self.y,self.y.valueChanged),(self.visible,self.visible.toggled)]:signal.connect(self.update_layer)
        self.canvas.clicked.connect(self.brush);self.status=QLabel("ЛКМ — ретушь; ПКМ — источник штампа. PSD: растровый импорт слоёв, сложные эффекты могут быть сведены.");self.status.setWordWrap(True);root.addWidget(self.status)
        row=QHBoxLayout()
        for text,fn in [("Выполнить внешний плагин…",self.plugin),("Сохранить слои ORA…",lambda:self.save("ORA")),("Сохранить сведение PNG…",lambda:self.save("PNG")),("Закрыть",self.reject)]:
            b=QPushButton(text);b.clicked.connect(fn);row.addWidget(b)
        root.addLayout(row);self.refresh(0)
    def current(self):
        i=self.list.currentRow();return self.layers[i] if 0<=i<len(self.layers) else None
    def snapshot(self):
        self.history.append(self._layer_state());self.redo_history.clear()
        def bytes_used():
            unique={id(l.image):l.image for state in self.history for l in state};return sum(im.width*im.height*4 for im in unique.values())
        while self.history and (len(self.history)>10 or bytes_used()>192*1024**2):self.history.pop(0)
    def _layer_state(self):return [Layer(x.name,x.image,x.x,x.y,x.opacity,x.visible) for x in self.layers]
    def refresh(self,index):
        self.list.blockSignals(True);self.list.clear()
        for layer in self.layers:self.list.addItem(layer.name)
        self.list.setCurrentRow(min(max(0,index),len(self.layers)-1));self.list.blockSignals(False);self.select(self.list.currentRow())
    def select(self,index):
        layer=self.current()
        if layer:
            for w,val in [(self.opacity,layer.opacity),(self.x,layer.x),(self.y,layer.y),(self.visible,layer.visible)]:
                w.blockSignals(True);w.setChecked(val) if isinstance(w,QCheckBox) else w.setValue(val);w.blockSignals(False)
        self.render()
    def render(self):
        im=composite_layers(self.size_px,self.layers);self.canvas.image_size=im.size
        im.thumbnail((700,520));self.canvas.setPixmap(pixmap(im))
    def update_layer(self,*_):
        layer=self.current()
        if layer:
            if (layer.opacity,layer.x,layer.y,layer.visible)==(self.opacity.value(),self.x.value(),self.y.value(),self.visible.isChecked()):return
            self.snapshot();layer.opacity=self.opacity.value();layer.x=self.x.value();layer.y=self.y.value();layer.visible=self.visible.isChecked();self.render()
    def add_layer(self):
        p,_=QFileDialog.getOpenFileName(self,"Добавить изображение")
        if p:
            try:
                _,new=load_layers(p)
                if sum(x.image.width*x.image.height for x in self.layers+new)>80_000_000:raise ValueError("Суммарно максимум 80 Мп слоёв.")
                self.snapshot();self.layers.extend(new);self.refresh(len(self.layers)-1)
            except Exception as exc:self.status.setText(str(exc))
    def remove_layer(self):
        if self.current() and len(self.layers)>1:self.snapshot();i=self.list.currentRow();self.layers.pop(i);self.refresh(i)
    def move(self,delta):
        i=self.list.currentRow();j=i+delta
        if 0<=i<len(self.layers) and 0<=j<len(self.layers):self.snapshot();self.layers[i],self.layers[j]=self.layers[j],self.layers[i];self.refresh(j)
    def undo(self):
        if self.history:self.redo_history.append(self._layer_state());self.layers=self.history.pop();self.refresh(self.list.currentRow())
    def redo(self):
        if self.redo_history:self.history.append(self._layer_state());self.layers=self.redo_history.pop();self.refresh(self.list.currentRow())
    def brush(self,x,y,right):
        layer=self.current()
        if not layer:return
        point=(x-layer.x,y-layer.y)
        if right:self.source_point=point;self.status.setText(f"Источник штампа: {point}");return
        if self.mode.currentText()=="Просмотр":return
        if not 0<=point[0]<layer.image.width or not 0<=point[1]<layer.image.height:return
        try:self.snapshot();layer.image=retouch(layer.image,point,self.radius.value(),self.mode.currentText(),self.source_point);self.render()
        except Exception as exc:self.status.setText(str(exc))
    def plugin(self):
        if self.worker and self.worker.isRunning():return
        layer=self.current()
        if not layer:return
        file,_=QFileDialog.getOpenFileName(self,"Манифест доверенного плагина","","JSON (*.json)")
        if not file:return
        if QMessageBox.question(self,"Внешняя программа","Будет запущена программа из выбранного манифеста с вашими правами. Продолжить?")!=QMessageBox.StandardButton.Yes:return
        self.snapshot();self.worker=Task(lambda:run_plugin(file,layer.image.copy()),self);self.worker.ready.connect(lambda im:self.plugin_done(layer,im));self.worker.failed.connect(self.status.setText);self.worker.start()
    def plugin_done(self,layer,im):
        if layer not in self.layers:self.status.setText("Слой был удалён; результат не применён.");return
        if sum(x.image.width*x.image.height for x in self.layers if x is not layer)+im.width*im.height>80_000_000:self.status.setText("Результат превышает лимит слоёв.");return
        layer.image=im;self.render();self.status.setText("Плагин выполнен.")
    def save(self,fmt):
        path,_=QFileDialog.getSaveFileName(self,"Сохранить копию",str(self.path.with_name(self.path.stem+"_layers."+fmt.lower())),f"{fmt} (*.{fmt.lower()})")
        if not path:return
        try:
            if fmt=="ORA":save_ora(path,self.size_px,self.layers)
            else:
                b=io.BytesIO();composite_layers(self.size_px,self.layers).save(b,format="PNG");write_new(path,b.getvalue())
            self.status.setText("Сохранено: "+path)
        except Exception as exc:self.status.setText(str(exc))
    def reject(self):
        if self.worker and self.worker.isRunning():return
        super().reject()
    def closeEvent(self,event):
        if self.worker and self.worker.isRunning():event.ignore();return
        super().closeEvent(event)
