import unittest, tempfile, hashlib, os
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from iep.ultimate_tools import reference_matches, compose_images, apply_filters, FILTERS

class HotfixTests(unittest.TestCase):
    def test_direct_match_excludes_transitive(self):
        assets=[dict(id=i,path=str(i),phash=h) for i,h in enumerate(["0","f","ff","ffff"],1)]
        result=reference_matches(assets,assets[0],90)
        self.assertEqual([x["id"] for x in result["groups"][0]["items"]],[1,2])
    def test_collage_and_originals(self):
        with tempfile.TemporaryDirectory() as tmp:
            a,b,out=[Path(tmp)/name for name in ("a.png","b.png","out.png")]
            Image.new("RGB",(20,20),"red").save(a); Image.new("RGB",(20,20),"blue").save(b)
            before=a.read_bytes()
            self.assertEqual(compose_images([a,b],out,2,0,64),(128,64))
            with Image.open(out) as im:
                self.assertEqual(im.getpixel((32,32)),(255,0,0)); self.assertEqual(im.getpixel((96,32)),(0,0,255))
            self.assertEqual(a.read_bytes(),before)
            with self.assertRaises(FileExistsError): compose_images([a,b],out,2)
    def test_effects(self):
        image=Image.new("RGBA",(64,64),(80,90,100,123))
        for name in FILTERS:
            with self.subTest(name=name):
                result=apply_filters(image,[name])
                self.assertEqual(result.size,image.size)
                self.assertEqual(result.getchannel("A").getextrema(),(123,123))
    def test_real_ocr_english(self):
        import pytesseract
        from iep.ultimate_tools import configure_tesseract
        from iep.ocr import recognize_image
        configure_tesseract(pytesseract)
        try: languages=pytesseract.get_languages(config="")
        except Exception:
            if os.environ.get("IEP_REQUIRE_OCR"): raise
            self.skipTest("Tesseract unavailable")
        if os.environ.get("IEP_REQUIRE_OCR"): self.assertTrue({"rus","eng"}<=set(languages))
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"тест.png"; im=Image.new("RGB",(600,180),"white")
            font_path="C:/Windows/Fonts/arial.ttf" if os.name=="nt" else "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
            if not Path(font_path).exists(): self.skipTest("Font unavailable")
            ImageDraw.Draw(im).text((20,50),"TEST 12345",font=ImageFont.truetype(font_path,48),fill="black"); im.save(path)
            result=recognize_image(path,language="eng",psm=6)
            self.assertIn("12345",result["text"])
            if "rus" in languages:
                ImageDraw.Draw(im).rectangle((0,0,600,180),fill="white")
                ImageDraw.Draw(im).text((20,50),"Проверка текста",font=ImageFont.truetype(font_path,48),fill="black"); im.save(path)
                result=recognize_image(path,language="rus",psm=6)
                self.assertIn("Проверка",result["text"])

class HotfixQtTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from PySide6.QtWidgets import QApplication
        cls.app=QApplication.instance() or QApplication([])
    def test_settings_single_form(self):
        from PySide6.QtCore import QSettings
        from PySide6.QtWidgets import QTabWidget,QScrollArea
        from iep.native_ui_v04 import SettingsDialog
        with tempfile.TemporaryDirectory() as tmp:
            dlg=SettingsDialog(QSettings(str(Path(tmp)/"settings.ini"),QSettings.Format.IniFormat))
            self.assertFalse(dlg.findChildren(QTabWidget))
            self.assertEqual(len(dlg.findChildren(QScrollArea)),1)
            self.assertEqual(dlg.values()["toolbar_mode"],"icons_text")
            dlg.close()
    def test_real_gif_animation_quick_rotation_help_and_collage(self):
        from PySide6.QtCore import Qt
        from PySide6.QtTest import QTest
        from iep.native_ui_v04 import MainWindow,HelpDialog,CollageDialog
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"animation.gif"
            Image.new("RGB",(120,80),"red").save(path,save_all=True,append_images=[Image.new("RGB",(120,80),"blue")],duration=100,loop=0)
            w=MainWindow()
            asset=dict(id=99999999,path=str(path),name="animation.gif",format="GIF",width=120,height=80,mtime_ns=0,size=path.stat().st_size)
            w._show_asset(asset)
            QTest.qWait(80)
            self.assertIsNotNone(w._movie)
            self.assertFalse(w.preview.image.isNull())
            w._quick_adjust("angle")
            self.assertEqual((w.preview.image.width(),w.preview.image.height()),(80,120))
            w._quick_adjust("reset")
            self.assertEqual((w.preview.image.width(),w.preview.image.height()),(120,80))
            frames=[]
            w._movie.frameChanged.connect(frames.append)
            QTest.qWait(450)
            self.assertIn(1,frames)
            self.assertIn(0,frames)
            help_dialog=HelpDialog("ru",w)
            self.assertTrue(any("Кнопки главного" in help_dialog.tree.topLevelItem(i).text(0) for i in range(help_dialog.tree.topLevelItemCount())))
            collage=CollageDialog([asset],[asset],w)
            self.assertEqual(collage.queue.count(),1)
            self.assertTrue(collage.source.mimeData([collage.source.item(0)]).hasUrls())
            collage.close(); help_dialog.close(); w.thread_pool.waitForDone(); w.close()
            path.unlink()  # regression: Windows must release the actual GIF handle on close
