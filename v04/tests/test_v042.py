import tempfile, unittest, io, zipfile, sys, json
from pathlib import Path
from PIL import Image
from iep.pro_media import encode_frames, compression_candidate, export_word, Layer, save_ora, load_layers, composite_layers, retouch, run_plugin, register_formats
from iep.ultimate_tools import compose_images
from iep.help_catalog import describe
class ProTests(unittest.TestCase):
 def test_animation_all_frames(self):
    with tempfile.TemporaryDirectory() as tmp:
        src=Path(tmp)/"a.gif";Image.new("RGB",(80,60),"red").save(src,save_all=True,append_images=[Image.new("RGB",(80,60),"blue"),Image.new("RGB",(80,60),"green")],duration=[100,200,300],loop=2)
        data,size,n,fmt=encode_frames(src,"PNG");self.assertEqual(n,3)
        with Image.open(io.BytesIO(data)) as im:
            self.assertEqual(im.n_frames,3);self.assertEqual(im.info["loop"],2);im.seek(1);self.assertEqual(im.info["duration"],200)
        with self.assertRaises(ValueError):encode_frames(src,"JPEG")
 def test_compression_exact_bytes(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.bmp";Image.new("RGB",(512,512),"red").save(p)
        c=compression_candidate(p,"WEBP",92,10,100,False,True);self.assertTrue(c["meets_target"]);self.assertEqual(c["bytes"],len(c["data"]));self.assertEqual(c["size"],(512,512));self.assertLess(c["bytes"],p.stat().st_size)
 def test_ora_layers_and_retouch(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"x.ora";layers=[Layer("red",Image.new("RGBA",(32,32),"red")),Layer("blue",Image.new("RGBA",(10,10),"blue"),5,5,75)]
        save_ora(p,(32,32),layers);size,loaded=load_layers(p);self.assertEqual(size,(32,32));self.assertEqual(len(loaded),2);self.assertEqual(loaded[1].opacity,75);self.assertEqual(composite_layers(size,layers).tobytes(),composite_layers(size,loaded).tobytes())
        register_formats()
        with Image.open(p) as im:self.assertEqual(im.size,(32,32))
        self.assertEqual(retouch(layers[0].image,(10,10),5,"Восстановление").size,(32,32))
 def test_collage_matrix(self):
    with tempfile.TemporaryDirectory() as tmp:
        a,b=[Path(tmp)/x for x in ("a.png","b.png")];Image.new("RGB",(64,64),"red").save(a);Image.new("RGB",(64,64),"blue").save(b)
        im=compose_images([a,b],None,5,0,64,rows=5,vertical=True,preview=True);self.assertEqual(im.size,(320,320));self.assertEqual(im.getpixel((32,96)),(0,0,255))
 def test_export_word(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"r.docx";export_word(p,[{"name":"Фото","text":"Тест & OCR"}])
        with zipfile.ZipFile(p) as z:self.assertIn("Тест &amp; OCR",z.read("word/document.xml").decode())
 def test_plugin_external_command(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"p.json";p.write_text(json.dumps({"api":1,"executable":sys.executable,"args":["-c","import shutil,sys; shutil.copyfile(sys.argv[1],sys.argv[2])","{input}","{output}"]}))
        im=Image.new("RGBA",(10,10),"red");self.assertEqual(run_plugin(p,im).tobytes(),im.tobytes())
 def test_help_right_panel(self):
    self.assertIn("Выбирать файлы не нужно",describe("Справа"));self.assertIn("100%",describe("↺ Сброс"))
class QtProTests(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
    from PySide6.QtWidgets import QApplication
    cls.app=QApplication.instance() or QApplication([])
 def test_zoom_reset_and_settings(self):
    from iep.native_ui_v04 import MainWindow,SettingsDialog
    from PySide6.QtGui import QImage
    w=MainWindow();self.assertEqual(w.zoom_slider.maximum(),1000);w.preview.set_image(QImage(20,20,QImage.Format.Format_RGB32));w.zoom_slider.setValue(1000);self.assertEqual(w.preview.zoom,1000);w._quick_adjust("reset");self.assertEqual(w.zoom_slider.value(),100);d=SettingsDialog(w.settings);self.assertLessEqual(d.controls["language"].maximumWidth(),210);d.close();w.close()
 def test_resize_actual(self):
    from iep.native_ui_v04 import ImageEditDialogV04
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.png";Image.new("RGB",(300,150),"red").save(p);d=ImageEditDialogV04({"path":str(p)})
        d.width_box.setValue(600);self.assertEqual(d.height_box.value(),300);self.assertIn("600 × 300",d.dim_label.text());out=Path(tmp)/"b.png";d.export_image(out)
        with Image.open(out) as im:self.assertEqual(im.size,(600,300))
        d.close()

class FormatTests(unittest.TestCase):
 def test_heif_codec(self):
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"input.png";Image.new("RGB",(32,32),"red").save(p);data,sz,n,fmt=encode_frames(p,"HEIF")
        with Image.open(io.BytesIO(data)) as image:self.assertEqual(image.size,(32,32))
 def test_batch_preserves_animation(self):
    from iep.p1_tools import process_batch
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.gif";Image.new("RGB",(32,32),"red").save(p,save_all=True,append_images=[Image.new("RGB",(32,32),"blue")],duration=[100,200],loop=1)
        result=process_batch([p],Path(tmp)/"dest",{"format":"PNG","keep_frames":True})
        self.assertEqual(result["processed"],1)
        with Image.open(result["results"][0]["output"]) as im:self.assertEqual(im.n_frames,2)
 def test_psd_layer_import(self):
    from psd_tools import PSDImage
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/"a.psd";psd=PSDImage.new("RGB",(32,32));psd.create_pixel_layer(Image.new("RGBA",(16,16),"red"),name="Test");hidden=psd.create_pixel_layer(Image.new("RGBA",(16,16),"blue"),name="Hidden");hidden.visible=False;psd.save(p)
        size,layers=load_layers(p);self.assertEqual(size,(32,32));self.assertEqual(len(layers),2);layer=next(x for x in layers if x.name=="Hidden");self.assertFalse(layer.visible);self.assertEqual(layer.image.getpixel((0,0)),(0,0,255,255))
