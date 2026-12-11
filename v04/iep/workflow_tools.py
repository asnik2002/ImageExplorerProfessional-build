"""Durable batch work queue (not the volatile action log), image comparison and search helpers."""
from __future__ import annotations
import json, os, re, tempfile, time, uuid, threading
from pathlib import Path
from PIL import Image, ImageOps, ImageChops, ImageStat
from .p1_tools import process_batch
from .advanced_search import fts_match_expression, query_tokens, translate_local_query as _translate_local_query

def atomic_json(path,value):
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w",encoding="utf-8",dir=path.parent,prefix=path.name+".",suffix=".tmp",delete=False) as stream:
        tmp=Path(stream.name)
        json.dump(value,stream,ensure_ascii=False,indent=2);stream.flush();os.fsync(stream.fileno())
    try:os.replace(tmp,path)
    finally:
        if tmp.exists():tmp.unlink()

class BatchQueue:
    """Checkpoint per item. Interrupted items are flagged, never silently duplicated."""
    def __init__(self,path):self.path=Path(path)
    def load(self):
        if not self.path.exists():return None
        data=json.loads(self.path.read_text(encoding="utf-8"))
        if data.get("schema")!=1:raise ValueError("Неизвестная схема очереди")
        return data
    def create(self,paths,output,options):
        old=self.load()
        if old and any(x["state"] in ("pending","running") for x in old["items"]):raise ValueError("Есть незавершённая очередь. Продолжите её или явно сбросьте.")
        data={"schema":1,"id":uuid.uuid4().hex,"output":str(output),"options":dict(options),"items":[{"path":str(p),"state":"pending"} for p in paths]}
        atomic_json(self.path,data);return data
    def reset(self):
        if self.path.exists():self.path.unlink()
    def run(self,cancel_event=None,progress=None):
        data=self.load()
        if not data:raise ValueError("Очередь не найдена")
        total=len(data["items"]);result={"processed":0,"errors":[],"results":[],"output_dir":data["output"],"cancelled":False}
        for i,item in enumerate(data["items"]):
            if cancel_event and cancel_event.is_set():result["cancelled"]=True;break
            if item["state"]=="running":
                item["state"]="interrupted";item["error"]="Прервано во время записи. Проверьте папку результата перед повтором.";atomic_json(self.path,data)
            if item["state"] in ("done","error","interrupted"):
                if item["state"]!="done":result["errors"].append({"source":item["path"],"error":item.get("error","")})
                continue
            item["state"]="running";atomic_json(self.path,data)
            opts=dict(data["options"]);opts["rename_template"]=str(opts.get("rename_template","{name}_{index}")).replace("{index}",str(i+1))
            try:
                r=process_batch([item["path"]],data["output"],opts)
                if not r["processed"]:raise RuntimeError(r["errors"][0]["error"] if r["errors"] else "Не обработано")
                item["output"]=r["results"][0]["output"]
                if opts.get("ocr_after"):
                    from .ocr import recognize_image
                    ocr=recognize_image(item["output"],language=opts.get("ocr_language","rus+eng"),cancel_event=cancel_event)
                    if ocr.get("cancelled"):raise RuntimeError("OCR отменён; изображение уже создано.")
                    side=Path(item["output"]+".ocr.txt")
                    with side.open("x",encoding="utf-8") as f:f.write(ocr["text"])
                    item["ocr_output"]=str(side)
                item["state"]="done";result["processed"]+=1;result["results"].append(dict(item))
            except Exception as exc:item["state"]="error";item["error"]=str(exc);result["errors"].append({"source":item["path"],"error":str(exc)})
            atomic_json(self.path,data)
            if progress:progress(i+1,total,Path(item["path"]).name,item["state"])
        return result

def image_difference(a,b,threshold=12,max_edge=1600):
    """Compare aligned scaled copies. Explicitly reports dimensions mismatch."""
    with Image.open(a) as raw:
        a_size=raw.size;raw.thumbnail((max_edge,max_edge));im1=ImageOps.exif_transpose(raw).convert("RGB")
    with Image.open(b) as raw:
        b_size=raw.size;raw.thumbnail((max_edge,max_edge));im2=ImageOps.exif_transpose(raw).convert("RGB")
    im2=im2.resize(im1.size,Image.Resampling.LANCZOS)
    diff=ImageChops.difference(im1,im2);gray=ImageOps.grayscale(diff);mask=gray.point(lambda p:255 if p>=threshold else 0)
    changed=mask.histogram()[255];count=mask.width*mask.height
    heat=Image.new("RGB",im1.size,"red");overlay=Image.composite(heat,ImageEnhance_brightness(im1),mask)
    return overlay,{"changed_percent":round(changed/max(count,1)*100,2),"mean_difference":round(sum(ImageStat.Stat(diff).mean)/3,2),"size_a":a_size,"size_b":b_size,"comparison_size":im1.size}
def ImageEnhance_brightness(im):
    from PIL import ImageEnhance
    return ImageEnhance.Brightness(im).enhance(.45)

_MONTHS = [
    ("январь", "январе", "января"), ("февраль", "феврале", "февраля"),
    ("март", "марте", "марта"), ("апрель", "апреле", "апреля"),
    ("май", "мае", "мая"), ("июнь", "июне", "июня"),
    ("июль", "июле", "июля"), ("август", "августе", "августа"),
    ("сентябрь", "сентябре", "сентября"), ("октябрь", "октябре", "октября"),
    ("ноябрь", "ноябре", "ноября"), ("декабрь", "декабре", "декабря"),
]
_MONTH_NUMBER = {form: number for number, forms in enumerate(_MONTHS, 1) for form in forms}
_SHOOT_DATE = """replace(substr(coalesce(nullif(json_extract(
 CASE WHEN json_valid(metadata_json) THEN metadata_json ELSE '{}' END,
 '$.EXIF.DateTimeOriginal'), ''), datetime(mtime_ns/1000000000, 'unixepoch')), 1, 10), ':', '-')"""


def translate_local_query(query):
    """Delegate natural-language interpretation to the deterministic offline parser."""
    return _translate_local_query(query)

def format_probe(directory):
    """Test codec round-trip against generated real fixtures, not extension claims."""
    from .pro_media import register_formats
    register_formats();directory=Path(directory);directory.mkdir(parents=True,exist_ok=True)
    formats={"JPEG":"jpg","PNG":"png","WEBP":"webp","AVIF":"avif","HEIF":"heic","TIFF":"tiff","GIF":"gif","BMP":"bmp","JPEG2000":"jp2","TGA":"tga","DDS":"dds","PCX":"pcx","PPM":"ppm"}
    result=[]
    for fmt,suffix in formats.items():
        path=directory/f"probe.{suffix}";record={"format":fmt,"write":False,"read":False,"decoder":"Pillow","fixture":path.name}
        try:
            Image.new("RGB",(32,24),(70,120,180)).save(path,format=fmt);record["write"]=True
            with Image.open(path) as im:im.load();record["read"]=im.size==(32,24)
        except Exception as exc:record["error"]=str(exc)
        result.append(record)
    return result

def build_search(query, *, fts_available=False):
    """Return parameterized WHERE clauses, bound values and fixed SQL ordering."""
    tokens=query_tokens(translate_local_query(query))
    where=[];params=[];sort="name COLLATE NOCASE"
    def like(value):return "%"+value.casefold().replace("\\","\\\\").replace("%","\\%").replace("_","\\_")+"%"
    for raw in tokens:
        token=raw.replace('"','');low=token.casefold()
        if low in ("fav:1","fav:true","favorite:true"):where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.favorite=1)")
        elif low.startswith("rating:") and re.fullmatch(r"\d\+?",low[7:]):
            where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND aa.rating"+(">=" if low.endswith("+") else "=")+"?)");params.append(int(low[7]))
        elif low.startswith(("tag:","album:","color:")):
            key,val=token.split(":",1);col={"tag":"tags_json","album":"albums_json","color":"color_label"}[key.casefold()]
            where.append(f"EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND casefold(aa.{col}) LIKE ? ESCAPE '\\')");params.append(like('"'+val+'"' if key.casefold()!="color" else val))
        elif low.startswith("smartcategory:"):
            slug=low.split(":",1)[1]
            synonyms={
                "documents":("документ","document","договор","contract","invoice"),
                "receipts":("чек","receipt","квитан","invoice"),
                "portraits":("портрет","portrait","лица","face"),
                "people":("человек","people","person"),
                "animals":("животн","animal","dog","cat","собак","кош"),
                "vehicles":("автомоб","машин","транспорт","vehicle","car"),
                "landscapes":("пейзаж","природ","landscape","mountain","море"),
                "interiors":("интерьер","комнат","interior","room"),
                "screenshots":("скриншот","screenshot"),
                "drawings":("чертеж","чертёж","схем","drawing","diagram"),
                "food":("еда","блюд","food"),
                "tables":("таблиц","table"),
                "codes":("qr","штрихкод","barcode"),
            }.get(slug,(slug,))
            clauses=["EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND casefold(aa.tags_json) LIKE ? ESCAPE '\\')"]
            params.append(like('"category:'+slug+'"'))
            for term in synonyms:
                clauses.append("(casefold(name) LIKE ? ESCAPE '\\' OR casefold(path) LIKE ? ESCAPE '\\' OR casefold(format) LIKE ? ESCAPE '\\' OR casefold(metadata_json) LIKE ? ESCAPE '\\' OR EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND casefold(rr.text) LIKE ? ESCAPE '\\') OR EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND casefold(aa.tags_json) LIKE ? ESCAPE '\\'))")
                params.extend([like(term)]*6)
            where.append("("+" OR ".join(clauses)+")")
        elif low.startswith("ext:"):
            where.append("extension=?");params.append("."+low[4:].lstrip("."))
        elif low in ("ocr:1","has_ocr:1"):where.append("EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND length(trim(rr.text))>0)")
        elif low.startswith("ocr:"):
            fts = fts_match_expression(token[4:]) if fts_available else None
            if fts:
                where.append("EXISTS (SELECT 1 FROM recognition_results rr JOIN recognition_fts rf ON rf.rowid=rr.id WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND recognition_fts MATCH ?)")
                params.append(fts)
            else:
                where.append("EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND casefold(rr.text) LIKE ? ESCAPE '\\')")
                params.append(like(token[4:]))
        elif low.startswith("camera:"):
            where.append("EXISTS (SELECT 1 FROM json_tree(CASE WHEN json_valid(metadata_json) THEN metadata_json ELSE '{}' END) mt WHERE lower(CAST(mt.key AS TEXT)) IN ('model','make','cameramodelname','camera') AND casefold(CAST(mt.value AS TEXT)) LIKE ? ESCAPE '\\')")
            params.append(like(token[7:]))
        elif low.startswith("lens:"):
            where.append("EXISTS (SELECT 1 FROM json_tree(CASE WHEN json_valid(metadata_json) THEN metadata_json ELSE '{}' END) mt WHERE lower(CAST(mt.key AS TEXT)) IN ('lensmodel','lens','lensid','lensmake') AND casefold(CAST(mt.value AS TEXT)) LIKE ? ESCAPE '\\')")
            params.append(like(token[5:]))
        elif low.startswith("gps:") and low[4:] in ("1","true","yes","0","false","no"):
            where.append("json_extract(CASE WHEN json_valid(metadata_json) THEN metadata_json ELSE '{}' END,'$.GPS.LatitudeDecimal') " + ("IS NOT NULL" if low[4:] in ("1","true","yes") else "IS NULL"))
        elif (m:=re.fullmatch(r"(iso|aperture|focal)(>=|<=|>|<|=|:)(\d+(?:\.\d+)?)",low)):
            field,op,value=m.groups()
            keys={"iso":("isospeedratings","photographicsensitivity","iso","isospeed"),"aperture":("fnumber","aperturevalue","aperture"),"focal":("focallength","focallengthin35mmformat","focallength35efl")}[field]
            placeholders=",".join("?" for _ in keys)
            where.append("EXISTS (SELECT 1 FROM json_tree(CASE WHEN json_valid(metadata_json) THEN metadata_json ELSE '{}' END) mt WHERE lower(CAST(mt.key AS TEXT)) IN ("+placeholders+") AND CAST(mt.value AS REAL) "+("=" if op==":" else op)+" ?)")
            params.extend([*keys,float(value)])
        elif low.startswith("category:"):
            where.append("EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND casefold(aa.tags_json) LIKE ? ESCAPE '\\')")
            params.append(like('"category:'+token.split(":",1)[1]+'"'))
        elif low.startswith("meta:"):
            where.append("casefold(metadata_json) LIKE ? ESCAPE '\\'");params.append(like(token[5:]))
        elif low.startswith("date:") and re.fullmatch(r"\d{4}(?:-\d{2})?(?:-\d{2})?",low[5:]):
            where.append(_SHOOT_DATE + " LIKE ?");params.append(low[5:]+"%")
        elif re.fullmatch(r"month:(?:0[1-9]|1[0-2])", low):
            where.append("substr(" + _SHOOT_DATE + ",6,2)=?");params.append(low[6:])
        elif low in ("sort:date","sort:date-desc"):
            sort = _SHOOT_DATE + " DESC, mtime_ns DESC, id DESC"
        elif low=="sort:size":sort="size DESC,id DESC"
        elif (m:=re.fullmatch(r"(size|width|height)(>=|<=|>|<|=)(\d+)(kb|mb)?",low)):
            col,op,val,unit=m.groups();where.append(f"{col}{op}?");params.append(int(val)*({"kb":1024,"mb":1048576}.get(unit,1) if col=="size" else 1))
        elif low in ("sort:date-asc",):
            sort = _SHOOT_DATE + " ASC, mtime_ns ASC, id ASC"
        elif low=="sort:size-asc":
            sort="size ASC,id ASC"
        else:
            direct = [f"casefold({column}) LIKE ? ESCAPE '\\'" for column in ("name", "path", "format", "metadata_json")]
            fts = fts_match_expression(token) if fts_available else None
            if fts:
                ocr = "EXISTS (SELECT 1 FROM recognition_results rr JOIN recognition_fts rf ON rf.rowid=rr.id WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND recognition_fts MATCH ?)"
                params.extend([like(token)]*4)
                params.append(fts)
            else:
                ocr = "EXISTS (SELECT 1 FROM recognition_results rr WHERE rr.asset_id=assets.id AND rr.source_mtime_ns=assets.mtime_ns AND casefold(rr.text) LIKE ? ESCAPE '\\')"
                params.extend([like(token)]*5)
            tags = "EXISTS (SELECT 1 FROM asset_annotations aa WHERE aa.asset_id=assets.id AND casefold(aa.tags_json) LIKE ? ESCAPE '\\')"
            where.append("(" + " OR ".join([*direct, ocr, tags]) + ")")
            params.append(like(token))
    return where,params,sort

_PDF_LOCK = threading.RLock()

def preview_document(path,max_edge=1800):
    """Rasterize first page of PDF or SVG; return image and original dimensions/page count."""
    path=Path(path);suffix=path.suffix.lower()
    if suffix==".pdf":
        with _PDF_LOCK:
            import pypdfium2 as pdfium
            doc=pdfium.PdfDocument(str(path))
            try:
                n=len(doc)
                if not n:raise ValueError("PDF без страниц")
                page=doc[0]
                try:
                    w,h=page.get_size();scale=min(2.0,max_edge/max(w,h))
                    bitmap=page.render(scale=scale)
                    try:im=bitmap.to_pil().convert("RGB").copy()
                    finally:bitmap.close()
                    return im,(round(w),round(h)),n,"PDFium"
                finally:page.close()
            finally:doc.close()
    if suffix in (".svg",".svgz"):
        from PySide6.QtSvg import QSvgRenderer
        from PySide6.QtCore import QByteArray,Qt
        from PySide6.QtGui import QImage,QPainter
        import gzip,io
        if path.stat().st_size>16_000_000:raise ValueError("SVG больше 16 МБ")
        if suffix==".svgz":
            with gzip.open(path,"rb") as f:data=f.read(16_000_001)
        else:data=path.read_bytes()
        if len(data)>16_000_000:raise ValueError("SVG больше 16 МБ")
        renderer=QSvgRenderer(QByteArray(data))
        if not renderer.isValid():raise ValueError("Неверный SVG")
        size=renderer.defaultSize();w,h=max(1,size.width()),max(1,size.height());ratio=min(2,max_edge/max(w,h));im=QImage(max(1,round(w*ratio)),max(1,round(h*ratio)),QImage.Format.Format_RGBA8888);im.fill(Qt.GlobalColor.transparent);painter=QPainter(im)
        try:renderer.render(painter)
        finally:painter.end()
        return Image.frombytes("RGBA",(im.width(),im.height()),bytes(im.constBits()),"raw","RGBA",im.bytesPerLine()),(w,h),1,"QtSvg"
    raise ValueError("Неизвестный формат документа")

def render_edit(source,state,preview_limit=None):
    from .p1_tools import apply_color_adjustments
    from .ultimate_tools import apply_filters
    from PIL import ImageFilter,ImageDraw,ImageFont
    im=source.copy()
    crop=[state[k] for k in ("crop_left","crop_top","crop_right","crop_bottom")]
    if crop[2]<=crop[0] or crop[3]<=crop[1]:raise ValueError("Неверная область кадрирования.")
    im=im.crop(tuple(crop));angle=int(state["rotate"].replace("°",""))
    if angle:im=im.rotate(-angle,expand=True)
    if state["flip_h"]:im=ImageOps.mirror(im)
    if state["flip_v"]:im=ImageOps.flip(im)
    # Preserve transparency through RGB-only processing.
    alpha=im.getchannel("A") if "A" in im.getbands() else None
    im=apply_color_adjustments(im,{k:state[k] for k in ("brightness","contrast","saturation","sharpness","gamma","exposure","temperature")}).convert("RGBA")
    if alpha is not None:im.putalpha(alpha)
    if state["auto_contrast"] or state["grayscale"]:
        alpha=im.getchannel("A");rgb=im.convert("RGB")
        if state["auto_contrast"]:rgb=ImageOps.autocontrast(rgb)
        if state["grayscale"]:rgb=ImageOps.grayscale(rgb).convert("RGB")
        im=rgb.convert("RGBA");im.putalpha(alpha)
    if state["blur"]:im=im.filter(ImageFilter.GaussianBlur(state["blur"]))
    width,height=state["width_box"],state["height_box"]
    if width*height>40_000_000:raise ValueError("Максимум 40 Мп.")
    if preview_limit:
        r=min(1,preview_limit/max(width,height));width,height=max(1,round(width*r)),max(1,round(height*r))
    im=im.resize((width,height),Image.Resampling.LANCZOS)
    text=state["watermark"].strip()
    if text:
        draw=ImageDraw.Draw(im);margin=max(5,width//50)
        try:font=ImageFont.truetype("arial.ttf",max(12,width//45))
        except Exception:font=ImageFont.load_default()
        box=draw.textbbox((0,0),text,font=font);x,y=margin,max(0,height-(box[3]-box[1])-margin);draw.rectangle((x-3,y-2,x+box[2]+3,y+box[3]+2),fill=(0,0,0,120));draw.text((x,y),text,font=font,fill=(255,255,255,220))
    return apply_filters(im,state["filters"])
