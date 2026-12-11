"""Professional media utilities: explicit animation, layered documents, compression and plugins."""
from __future__ import annotations
import io, json, os, subprocess, tempfile, zipfile
from pathlib import Path
from dataclasses import dataclass
from xml.etree import ElementTree as ET
from PIL import Image, ImageOps, ImageChops, ImageFilter, ImageDraw

MAX_PIXELS=40_000_000
MAX_FRAMES=1000
MULTI={"GIF","PNG","WEBP","TIFF","AVIF","PDF"}
FORMAT_SUFFIX={"JPEG":".jpg","JPEG2000":".jp2","TIFF":".tif","HEIF":".heic","PNG":".png","WEBP":".webp","GIF":".gif"}

def register_formats():
    """Enable actual decoders, not just extensions."""
    try:
        import pillow_heif
        pillow_heif.register_heif_opener()
    except ImportError: pass
    Image.init()
    def ora_factory(fp,filename=""):
        try:
            with zipfile.ZipFile(fp) as z:
                if z.read("mimetype")!=b"image/openraster":raise SyntaxError("Not OpenRaster")
                if z.getinfo("mergedimage.png").file_size>100_000_000:raise SyntaxError("Large OpenRaster")
                with Image.open(io.BytesIO(z.read("mergedimage.png"))) as im:
                    image=im.copy();image.format="ORA"
                if filename:fp.close()
                return image
        except (zipfile.BadZipFile,KeyError):raise SyntaxError("Not OpenRaster")
    Image.register_open("ORA",ora_factory,lambda prefix:prefix.startswith(b"PK"))
    Image.register_extension("ORA",".ora")

def _guard(size):
    if size[0]*size[1]>MAX_PIXELS: raise ValueError("Изображение превышает лимит 40 Мп для этой операции.")

def _jpeg_rgb(im):
    if "A" in im.getbands():
        background=Image.new("RGB",im.size,"white"); background.paste(im,mask=im.getchannel("A")); return background
    return im.convert("RGB")

def encode_frames(source, fmt, transform=lambda x:x, quality=92, preserve=True, keep_frames=True, lossless=False):
    register_formats(); fmt=fmt.upper()
    with Image.open(source) as im:
        fmt=im.format if fmt=="ORIGINAL" else fmt
        n=int(getattr(im,"n_frames",1)); loop=im.info.get("loop",0)
        if n>1 and keep_frames and fmt not in MULTI:
            raise ValueError(f"{fmt} не поддерживает все кадры. Выберите GIF/APNG/WebP/TIFF или отключите сохранение кадров.")
        count=n if keep_frames else 1
        if count>MAX_FRAMES: raise ValueError("Лимит 1000 кадров; исходник сохранён.")
        frames=[]; durations=[]; pixels=0
        exif=im.getexif()
        if 274 in exif: del exif[274]
        icc=im.info.get("icc_profile")
        for i in range(count):
            im.seek(i); frame=ImageOps.exif_transpose(im).convert("RGBA"); _guard(frame.size)
            durations.append(max(0,int(im.info.get("duration",100))))
            frame=transform(frame); _guard(frame.size)
            pixels+=frame.width*frame.height
            if pixels>80_000_000: raise ValueError("Общий объём кадров больше 80 Мп; уменьшите размеры или обработайте отдельно.")
            if fmt in ("JPEG","PDF","PCX","PPM"): frame=_jpeg_rgb(frame)
            if fmt=="HEIF": frame=frame.convert("RGB")
            if fmt=="GIF": frame=frame.convert("RGBA")
            frames.append(frame)
        opts={}
        if fmt in ("JPEG","WEBP","AVIF","HEIF"): opts["quality"]=int(quality)
        if fmt=="JPEG": opts.update(optimize=True,progressive=True)
        if fmt=="PNG": opts["optimize"]=True
        if fmt=="WEBP": opts["lossless"]=lossless
        if fmt=="TIFF": opts["compression"]="tiff_deflate"
        if preserve and fmt in ("JPEG","WEBP","TIFF","PNG","AVIF","HEIF"):
            if exif: opts["exif"]=exif.tobytes()
            if icc: opts["icc_profile"]=icc
        if count>1:
            opts.update(save_all=True,append_images=frames[1:])
            if fmt in ("GIF","PNG","WEBP","AVIF"): opts.update(duration=durations,loop=loop)
            if fmt=="GIF": opts.update(disposal=2,optimize=False)
            if fmt=="PNG": opts.update(disposal=0,blend=0)
        buf=io.BytesIO(); frames[0].save(buf,format=fmt,**opts)
        data=buf.getvalue()
        if count>1 and fmt!="PDF":
            with Image.open(io.BytesIO(data)) as check:
                if getattr(check,"n_frames",1)!=count: raise ValueError("Кодировщик объединил/потерял кадры; результат не сохранён.")
        return data,frames[0].size,count,fmt

def compression_candidate(source,fmt,quality=92,max_kb=0,scale=100,allow_resize=False,lossless=False,preserve=True,keep_frames=True):
    fmt=fmt.upper(); cap=int(max_kb)*1024
    if lossless and fmt not in ("PNG","WEBP"):raise ValueError("Без потерь доступно для PNG или WebP.")
    def generate(q,s):
        def transform(im):
            if s==100:return im
            return im.resize((max(1,round(im.width*s/100)),max(1,round(im.height*s/100))),Image.Resampling.LANCZOS)
        return encode_frames(source,fmt,transform,q,preserve,keep_frames,lossless)
    scales=[scale]
    if allow_resize and cap: scales.extend(x for x in (90,80,70,60,50,40,30,20,10) if x<scale)
    best=None
    for s in scales:
        choices=[quality] if not cap or lossless or fmt not in ("JPEG","WEBP","AVIF","HEIF") else list(range(quality,9,-5))+[10]
        for q in choices:
            data,size,n,actual=generate(q,s)
            candidate=dict(data=data,bytes=len(data),size=size,frames=n,format=actual,quality=q,scale=s,meets_target=not cap or len(data)<=cap)
            if best is None or len(data)<best["bytes"]:best=candidate
            if candidate["meets_target"]:
                if cap and not lossless and q<quality and fmt in ("JPEG","WEBP","AVIF","HEIF"):
                    for fine in range(min(quality,q+4),q,-1):
                        raw,dims,frames,form=generate(fine,s)
                        if len(raw)<=cap:return dict(data=raw,bytes=len(raw),size=dims,frames=frames,format=form,quality=fine,scale=s,meets_target=True)
                return candidate
    return best

def write_new(path,data):
    path=Path(path)
    with path.open("xb") as f: f.write(data)
    return path

def export_word(path,results):
    """Create standards-compliant minimal DOCX without external office software."""
    ns="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
    ET.register_namespace("w",ns)
    doc=ET.Element(f"{{{ns}}}document"); body=ET.SubElement(doc,f"{{{ns}}}body")
    def para(text):
        p=ET.SubElement(body,f"{{{ns}}}p"); r=ET.SubElement(p,f"{{{ns}}}r"); t=ET.SubElement(r,f"{{{ns}}}t")
        t.set("{http://www.w3.org/XML/1998/namespace}space","preserve"); t.text="".join(c for c in str(text) if ord(c)>=32 or c in "\t\n\r")
    para("Результаты распознавания")
    for result in results:
        para(result.get("name",result.get("path","")))
        for line in (result.get("text") or result.get("error") or "Текст не обнаружен").splitlines():para(line)
    with zipfile.ZipFile(path,"w",zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>')
        z.writestr("_rels/.rels",'<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>')
        z.writestr("word/document.xml",ET.tostring(doc,encoding="utf-8",xml_declaration=True))

@dataclass
class Layer:
    name:str
    image:Image.Image
    x:int=0
    y:int=0
    opacity:int=100
    visible:bool=True

def load_layers(path):
    path=Path(path); register_formats()
    if path.suffix.lower()==".ora":
        with zipfile.ZipFile(path) as z:
            info=z.getinfo("stack.xml")
            if info.file_size>2_000_000:raise ValueError("Слишком большой stack.xml")
            root=ET.fromstring(z.read(info)); size=(int(root.attrib["w"]),int(root.attrib["h"])); _guard(size)
            layers=[]; total=0
            for node in reversed(list(root.iter("layer"))):
                info=z.getinfo(node.attrib["src"])
                if info.file_size>100_000_000:raise ValueError("Слишком большой слой")
                with Image.open(io.BytesIO(z.read(info))) as im: _guard(im.size); img=im.convert("RGBA")
                total+=img.width*img.height
                if total>80_000_000:raise ValueError("Слишком много пикселей слоёв")
                layers.append(Layer(node.attrib.get("name","Слой"),img,int(node.attrib.get("x",0)),int(node.attrib.get("y",0)),round(float(node.attrib.get("opacity",1))*100),node.attrib.get("visibility","visible")=="visible"))
            return size,layers
    if path.suffix.lower() in (".psd",".psb"):
        from psd_tools import PSDImage
        psd=PSDImage.open(path); size=psd.size; _guard(size); layers=[]; total=0
        for item in reversed(list(psd)):
            im=item.topil() if getattr(item,"kind","")=="pixel" else item.composite(layer_filter=lambda child:True)
            if im is None: continue
            _guard(im.size); total+=im.width*im.height
            if total>80_000_000:raise ValueError("Слишком много пикселей слоёв")
            layers.append(Layer(item.name,im.convert("RGBA"),item.left,item.top,round(item.opacity*100/255),item.is_visible()))
        if not layers:layers=[Layer("Сведённое изображение",psd.composite().convert("RGBA"))]
        return size,layers
    with Image.open(path) as im:
        _guard(im.size);img=ImageOps.exif_transpose(im).convert("RGBA");return img.size,[Layer(path.stem,img)]

def composite_layers(size,layers):
    _guard(size); canvas=Image.new("RGBA",size)
    for layer in layers:
        if not layer.visible:continue
        im=layer.image.copy()
        if layer.opacity<100:im.putalpha(im.getchannel("A").point(lambda x:x*layer.opacity//100))
        l=max(0,layer.x);t=max(0,layer.y);r=min(size[0],layer.x+im.width);b=min(size[1],layer.y+im.height)
        if r>l and b>t:canvas.alpha_composite(im.crop((l-layer.x,t-layer.y,r-layer.x,b-layer.y)),(l,t))
    return canvas

def save_ora(path,size,layers):
    root=ET.Element("image",w=str(size[0]),h=str(size[1]),name=Path(path).stem); stack=ET.SubElement(root,"stack")
    with zipfile.ZipFile(path,"x",zipfile.ZIP_DEFLATED) as z:
        z.writestr("mimetype","image/openraster",compress_type=zipfile.ZIP_STORED)
        for index,layer in enumerate(reversed(layers)):
            src=f"data/layer{index}.png"; b=io.BytesIO();layer.image.save(b,format="PNG");z.writestr(src,b.getvalue())
            ET.SubElement(stack,"layer",name=layer.name,src=src,x=str(layer.x),y=str(layer.y),opacity=str(layer.opacity/100),visibility="visible" if layer.visible else "hidden",**{"composite-op":"svg:src-over"})
        z.writestr("stack.xml",ET.tostring(root,encoding="utf-8"))
        b=io.BytesIO();composite_layers(size,layers).save(b,format="PNG");z.writestr("mergedimage.png",b.getvalue())

def retouch(image,point,radius,mode,source=None):
    import numpy as np
    import cv2
    out=image.convert("RGBA"); mask=Image.new("L",out.size); x,y=point; r=max(1,int(radius))
    ImageDraw.Draw(mask).ellipse((x-r,y-r,x+r,y+r),fill=255)
    if mode=="Восстановление":
        rgb=np.array(out.convert("RGB")); result=cv2.inpaint(rgb,np.array(mask),3,cv2.INPAINT_TELEA)
        cleaned=Image.fromarray(result);cleaned.putalpha(out.getchannel("A")); return cleaned
    if mode=="Штамп":
        if source is None:raise ValueError("Укажите источник штампа.")
        dx,dy=source[0]-x,source[1]-y
        copied=out.transform(out.size,Image.Transform.AFFINE,(1,0,dx,0,1,dy));return Image.composite(copied,out,mask)
    changed=out.filter(ImageFilter.GaussianBlur(max(1,r//4))) if mode=="Размытие" else out.filter(ImageFilter.UnsharpMask(2,170,2))
    return Image.composite(changed,out,mask)

def hidden_process(args,timeout=60,**kwargs):
    if os.name=="nt":kwargs["creationflags"]=subprocess.CREATE_NO_WINDOW
    return subprocess.run(args,timeout=timeout,check=True,capture_output=True,**kwargs)

def run_plugin(manifest,image):
    """Explicitly chosen local command-line plugin. No shell or auto-discovery execution."""
    manifest=Path(manifest); data=json.loads(manifest.read_text(encoding="utf-8"))
    if data.get("api")!=1 or not isinstance(data.get("args"),list):raise ValueError("Неверный манифест IEP API 1.")
    exe=Path(data["executable"])
    if not exe.is_absolute() or not exe.is_file():raise ValueError("Укажите абсолютный путь к установленной программе.")
    with tempfile.TemporaryDirectory() as tmp:
        src=Path(tmp)/"input.png";dst=Path(tmp)/"output.png";image.save(src)
        args=[str(exe)]+[str(x).replace("{input}",str(src)).replace("{output}",str(dst)) for x in data["args"]]
        hidden_process(args,timeout=120)
        if not dst.is_file():raise ValueError("Плагин не создал output.png.")
        with Image.open(dst) as im: _guard(im.size);return im.convert("RGBA")
