from __future__ import annotations
import argparse, json, shutil, subprocess
from pathlib import Path
from PIL import Image, ImageDraw

def main() -> int:
    ap=argparse.ArgumentParser(); ap.add_argument('--out',required=True); ap.add_argument('--magick',default='magick')
    args=ap.parse_args(); root=Path(args.out); root.mkdir(parents=True,exist_ok=True)
    # WebP: generated from a deterministic synthetic image.
    im=Image.new('RGB',(640,480),(28,74,126)); d=ImageDraw.Draw(im)
    for i in range(24):
        x=(i*37)%640; y=(i*61)%480; d.ellipse((x,y,x+90,y+90),fill=((i*29)%256,(i*71)%256,(i*113)%256))
    im.save(root/'sample.webp',format='WEBP',quality=88,method=4)
    # HEIF/HEIC: use the same Pillow plugin that IEP 0.4.4 optionally registers.
    try:
        import pillow_heif
        pillow_heif.register_heif_opener()
        im.save(root/'sample.heic',format='HEIF',quality=88)
    except Exception as exc:
        (root/'HEIF_FIXTURE_ERROR.txt').write_text(str(exc),encoding='utf-8')
    # PSD and PSB: two input images make a layered Photoshop document in ImageMagick.
    magick=shutil.which(args.magick) or args.magick
    for ext in ('psd','psb'):
        target=root/f'sample.{ext}'
        cmd=[magick,'-size','640x480','xc:#1c4a7e','-size','640x480','xc:#d07030',str(target)]
        proc=subprocess.run(cmd,capture_output=True,text=True,timeout=90)
        if proc.returncode!=0:
            (root/f'{ext.upper()}_FIXTURE_ERROR.txt').write_text(proc.stderr[-3000:],encoding='utf-8')
    expected=['sample.webp','sample.heic','sample.psd','sample.psb']
    report={name:{'exists':(root/name).is_file(),'bytes':(root/name).stat().st_size if (root/name).is_file() else 0} for name in expected}
    (root/'fixture_manifest.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))
    return 0
if __name__=='__main__': raise SystemExit(main())
