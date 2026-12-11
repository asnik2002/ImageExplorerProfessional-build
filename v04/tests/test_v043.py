import json, tempfile, unittest, threading, time, sqlite3
from pathlib import Path
from PIL import Image
from iep.workflow_tools import BatchQueue,image_difference,build_search,render_edit,preview_document,format_probe
from iep.db import Database

class WorkflowTests(unittest.TestCase):
 def test_queue_checkpoints_cancel_and_resume(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp);sources=[]
        for i in range(3):
            src=p/f"a{i}.png";Image.new("RGB",(32,32),(i*50,0,0)).save(src);sources.append(src)
        q=BatchQueue(p/"queue.json");q.create(sources,p/"out",{"format":"PNG"})
        ev=threading.Event();r=q.run(ev,lambda *args:ev.set())
        self.assertEqual(r["processed"],1);self.assertEqual([x["state"] for x in q.load()["items"]],["done","pending","pending"])
        ev.clear();r=q.run(ev);self.assertEqual(r["processed"],2);self.assertEqual(len(list((p/"out").glob("*.png"))),3)
        self.assertEqual(q.run()["processed"],0)
 def test_interrupted_is_not_replayed(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp);src=p/"a.png";Image.new("RGB",(10,10)).save(src);q=BatchQueue(p/"queue.json")
        data=q.create([src],p/"out",{"format":"PNG"});data["items"][0]["state"]="running";q.path.write_text(json.dumps(data))
        res=q.run();self.assertEqual(res["processed"],0);self.assertEqual(q.load()["items"][0]["state"],"interrupted")
 def test_hash_matches_legacy_index(self):
    import numpy as np
    from iep.fast_hash import fingerprint
    from iep.image_engine import _phash_single
    rng = np.random.default_rng(123)
    samples = [Image.new("RGB", (23, 41), c) for c in ("black", "white", "gray", "red")]
    samples += [Image.fromarray(rng.integers(0,256,(y,x,3),dtype=np.uint8)) for x,y in ((17,25),(90,80),(153,201),(32,32))]
    for sample in samples:
        for angle in (0,90,180,270):
            rotated = sample.rotate(angle, expand=True)
            self.assertEqual(fingerprint(rotated), _phash_single(rotated))
 def test_difference(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp);a=p/"a.png";b=p/"b.png";im=Image.new("RGB",(100,100),"black");im.save(a);im.paste("white",(0,0,50,100));im.save(b)
        overlay,stats=image_difference(a,b);self.assertEqual(stats["changed_percent"],50)
 def test_db_unicode_filters_and_exact_cache(self):
    with tempfile.TemporaryDirectory() as tmp:
        db=Database(Path(tmp)/"db.sqlite");aid=db.upsert_asset({"path":"/a.png","root":"/","name":"ЧЕК.PNG","size":5000,"mtime_ns":1,"extension":".png","width":400,"height":300,"frames":1,"status":"ok","metadata_json":json.dumps({"EXIF":{"DateTimeOriginal":"2026:03:22 08:23:00"}},ensure_ascii=False)})
        db.save_recognition_result(aid,1,"T","rus",{"psm":6},"Покупка МОЛОКО",{},[])
        self.assertEqual(len(db.list_assets(search='ocr:"молоко" width>=400 date:2026-03 sort:date')),1)
        self.assertEqual(len(db.list_assets(search='найди чеки')),1)
        self.assertEqual(len(db.list_assets(search="size>10kb")),0)
        self.assertIsNotNone(db.get_recognition_result(aid,1,"rus",{"psm":6}));self.assertIsNone(db.get_recognition_result(aid,1,"rus",{"psm":3}))
 def test_natural_months_year_and_local_tags(self):
    with tempfile.TemporaryDirectory() as tmp:
        db = Database(Path(tmp)/"test.sqlite")
        for idx, date in enumerate(("2025:03:01", "2026:03:01", "2026:04:01")):
            asset = dict(path=f"/{idx}.jpg", root="/", name=str(idx), extension=".jpg", size=10,
                         mtime_ns=1, frames=1, status="ok", metadata_json=json.dumps({"EXIF":{"DateTimeOriginal":date}}))
            aid = db.upsert_asset(asset)
            db.set_annotation(aid, tags=["Чек"])
        self.assertEqual(len(db.list_assets(search="найди чеки за март")), 2)
        self.assertEqual(len(db.list_assets(search="покажи чеки в марте 2026 года")), 1)
        self.assertEqual(len(db.list_assets(search="найди чеки за январь")), 0)
 def test_pdf_and_svg(self):
    from PySide6.QtWidgets import QApplication
    app=QApplication.instance() or QApplication([])
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp);pdf=p/"a.pdf";Image.new("RGB",(80,40),"red").save(pdf)
        svg=p/"a.svg";svg.write_text('<svg xmlns="http://www.w3.org/2000/svg" width="40" height="20"><rect width="40" height="20" fill="blue"/></svg>')
        for a in [pdf,svg]:
            im,size,n,decoder=preview_document(a);self.assertEqual(n,1);self.assertGreater(im.width,0)
        from iep.image_engine import inspect_file
        from iep.image_engine import render_image
        import io
        for path in (pdf,svg):
            with Image.open(io.BytesIO(render_image(path,64))) as frame:
                self.assertLessEqual(max(frame.size),64)
                self.assertEqual(frame.format,"JPEG")
        self.assertEqual(inspect_file(pdf)["decoder"],"PDFium");self.assertEqual(inspect_file(svg)["decoder"],"QtSvg")
 def test_low_confidence_noise_score(self):
    from iep.ocr import _normalise_tesseract_data
    def score(words,conf):return _normalise_tesseract_data({"text":words,"conf":conf})[2]["score"]
    self.assertGreater(score(["Молоко","Чек"],[95,90]),score(["x"]*30,[20]*30))
 def test_format_probe(self):
    with tempfile.TemporaryDirectory() as tmp:
        rows=format_probe(tmp);by={r["format"]:r for r in rows}
        for f in ("JPEG","PNG","GIF","TIFF","WEBP","HEIF"):self.assertTrue(by[f]["read"],by[f])
 def test_contact_sheet_does_not_replace_source(self):
    from iep.p1_tools import create_contact_sheet
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.png";Image.new("RGB",(10,10)).save(p);before=p.read_bytes()
        with self.assertRaises(ValueError):create_contact_sheet([p],p)
        self.assertEqual(p.read_bytes(),before)
class QtTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    from PySide6.QtWidgets import QApplication
    cls.app=QApplication.instance() or QApplication([])
 def test_journal_time_memory_and_buttons(self):
    from iep.session_log import install_journal,JournalDialog
    from PySide6.QtWidgets import QPushButton,QDialog,QVBoxLayout
    from PySide6.QtTest import QTest
    from PySide6.QtCore import Qt
    j=install_journal(self.app);j.clear();dlg=QDialog();dlg.setWindowTitle("Тест журнала");lay=QVBoxLayout(dlg);button=QPushButton("Тестовая команда");lay.addWidget(button);dlg.show();self.app.processEvents();QTest.mouseClick(button,Qt.MouseButton.LeftButton)
    rows=j.entries();self.assertTrue(any(r[3]=="Тестовая команда" for r in rows));self.assertTrue(all("T" in r[1] and "." in r[1] for r in rows))
    v=JournalDialog(j);self.assertGreaterEqual(v.model.rowCount(),1);j.record("Тест","Проверка");self.assertEqual(v.model.rowCount(),j.count());v.close();dlg.close();j.clear();self.assertEqual(j.count(),0)
 def test_editor_history_and_alpha(self):
    from iep.native_ui_v04 import ImageEditDialogV04
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.png";Image.new("RGBA",(64,40),(20,30,40,77)).save(p);d=ImageEditDialogV04({"path":str(p)})
        d.brightness.setValue(150);d.undo_edit();self.assertEqual(d.brightness.value(),100);d.redo_edit();self.assertEqual(d.brightness.value(),150)
        im=render_edit(d.source,d.edit_state());self.assertEqual(im.getchannel("A").getextrema(),(77,77));d.reset_edit();self.assertEqual(d.brightness.value(),100);d.close()
 def test_every_setting_has_illustrated_help_and_journal_label(self):
    from iep.native_ui_v04 import MainWindow, SettingsDialog, HelpDialog
    from iep.help_catalog import SETTINGS_HELP
    from PySide6.QtCore import Qt
    w = MainWindow()
    d = SettingsDialog(w.settings)
    help_window = HelpDialog("ru", d)
    group = help_window.tree.findItems("Поля настроек этого окна", Qt.MatchFlag.MatchExactly)[0]
    self.assertEqual(group.childCount(), len(d.controls))
    self.assertEqual(set(SETTINGS_HELP), set(d.controls))
    for i, (key, field) in enumerate(d.controls.items()):
        content = group.child(i).data(0, Qt.ItemDataRole.UserRole)
        self.assertIn("data:image/png;base64,", content)
        self.assertIn(SETTINGS_HELP[key], content)
        self.assertTrue(field.accessibleName())
    help_window.close()
    d.close()
    w.close()
 def test_main_journal_and_settings(self):
    from iep.native_ui_v04 import MainWindow,SettingsDialog
    w=MainWindow();self.assertIsNotNone(w.journal);dlg=SettingsDialog(w.settings);self.assertIn("preview_cache_mb",dlg.values());self.assertIn("slideshow_scope",dlg.values());dlg.close();w.close()

 def test_journal_filter_destroy_reopen_and_quit(self):
    import subprocess, sys, os
    program = """
from pathlib import Path
from PySide6.QtCore import QTimer, QEvent
from PySide6.QtWidgets import QApplication, QLineEdit
from iep.session_log import install_journal, JournalDialog
app = QApplication([])
journal = install_journal(app)
assert not any(row[3] == 'Метка первого запуска' for row in journal.entries())
journal.record('Тест', 'Метка первого запуска')
for _ in range(3):
    dialog = JournalDialog(journal)
    dialog.show()
    dialog.findChild(QLineEdit).setText('Метка первого запуска')
    assert dialog.proxy.rowCount() == 1
    dialog.close()
    dialog.deleteLater()
    app.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    journal.record('Тест', 'После закрытия')
QTimer.singleShot(0, app.quit)
app.exec()
assert journal.count() == 0
"""
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, IEP_DATA_DIR=tmp, QT_QPA_PLATFORM="offscreen")
        for _ in range(2):
            run = subprocess.run([sys.executable, "-c", program], env=env, capture_output=True, timeout=25)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertNotIn(b"Traceback", run.stderr)
        self.assertEqual(list(Path(tmp).iterdir()), [])
