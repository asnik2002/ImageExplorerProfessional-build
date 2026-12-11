from __future__ import annotations
import argparse, json
from pathlib import Path
from PIL import Image, ImageDraw
from psd_tools import PSDImage

def create_psd(path: Path, image: Image.Image, version: int) -> tuple[int, int]:
    doc = PSDImage.new(mode="RGB", size=image.size, depth=8)
    doc._record.header.version = version
    doc.create_pixel_layer(image.convert("RGB"), name="Background")
    overlay = Image.new("RGB", image.size, (210, 70, 35))
    draw = ImageDraw.Draw(overlay)
    draw.rectangle((80, 60, 360, 300), fill=(30, 170, 220))
    doc.create_pixel_layer(overlay, name="Color overlay", top=0, left=0)
    doc.save(path)
    check = PSDImage.open(path)
    if check.version != version:
        raise RuntimeError(f"PSD version mismatch for {path.name}: expected {version}, got {check.version}")
    layers = len(list(check))
    if layers < 2:
        raise RuntimeError(f"Expected at least two layers in {path.name}, got {layers}")
    return check.version, layers

def main() -> int:
    ap=argparse.ArgumentParser(); ap.add_argument('--out',required=True); ap.add_argument('--magick',default='magick')
    args=ap.parse_args(); root=Path(args.out); root.mkdir(parents=True,exist_ok=True)
    im=Image.new('RGB',(640,480),(28,74,126)); d=ImageDraw.Draw(im)
    for i in range(24):
        x=(i*37)%640; y=(i*61)%480; d.ellipse((x,y,x+90,y+90),fill=((i*29)%256,(i*71)%256,(i*113)%256))
    im.save(root/'sample.webp',format='WEBP',quality=88,method=4)
    try:
        import pillow_heif
        pillow_heif.register_heif_opener()
        im.save(root/'sample.heic',format='HEIF',quality=88)
    except Exception as exc:
        (root/'HEIF_FIXTURE_ERROR.txt').write_text(str(exc),encoding='utf-8')
    psd_meta={}
    for ext,version in (('psd',1),('psb',2)):
        target=root/f'sample.{ext}'
        try:
            psd_version,layers=create_psd(target,im,version)
            psd_meta[ext]={'exists':True,'version':psd_version,'layers':layers,'bytes':target.stat().st_size}
        except Exception as exc:
            psd_meta[ext]={'exists':False,'error':str(exc)}
            (root/f'{ext.upper()}_FIXTURE_ERROR.txt').write_text(str(exc),encoding='utf-8')
    expected=['sample.webp','sample.heic']
    report={name:{'exists':(root/name).is_file(),'bytes':(root/name).stat().st_size if (root/name).is_file() else 0} for name in expected}
    report.update(psd_meta)
    (root/'fixture_manifest.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))
    return 0
if __name__=='__main__': raise SystemExit(main())
