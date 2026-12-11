from __future__ import annotations
import argparse, hashlib, io, json, shutil, subprocess, time
from pathlib import Path
from PIL import Image, ImageOps, UnidentifiedImageError

MAX_PIXELS=200_000_000

def register_formats():
    try:
        import pillow_heif
        pillow_heif.register_heif_opener()
    except Exception:
        pass
    Image.init()

def identify_with_magick(path: Path, magick: str):
    proc=subprocess.run([magick,'identify','-ping','-format','%w|%h|%m',str(path)],
        stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=45,check=False)
    if proc.returncode!=0:
        raise RuntimeError(proc.stderr.decode('utf-8','replace')[-800:] or 'ImageMagick identify failed')
    parts=proc.stdout.decode('utf-8','replace').split('|')
    if len(parts)<3:
        raise RuntimeError('ImageMagick returned incomplete identify metadata')
    return int(parts[0]),int(parts[1]),parts[2]

def magick_preview(path: Path, magick: str, max_size: int=512):
    command=[magick,'-limit','memory','256MiB','-limit','map','512MiB','-limit','area',str(MAX_PIXELS),
        '-limit','time','60',str(path),'-auto-orient','-thumbnail',f'{max_size}x{max_size}','png:-']
    proc=subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=90,check=False)
    if proc.returncode!=0 or not proc.stdout:
        raise RuntimeError(proc.stderr.decode('utf-8','replace')[-800:] or 'ImageMagick returned no preview pixels')
    with Image.open(io.BytesIO(proc.stdout)) as decoded:
        decoded=decoded.convert('RGBA')
        decoded.thumbnail((max_size,max_size),Image.Resampling.LANCZOS)
        buf=io.BytesIO(); decoded.convert('RGB').save(buf,format='JPEG',quality=85)
    width,height,fmt=identify_with_magick(path,magick)
    return width,height,fmt,buf.getvalue()

def iep_044_preview(path: Path, magick: str, max_size: int=512):
    # Mirrors IEP 0.4.4 image_engine._open_image: Pillow first; ImageMagick fallback
    # is invoked only for UnidentifiedImageError/OSError. Other exceptions are recorded
    # as baseline defects rather than silently hidden by the benchmark harness.
    try:
        with Image.open(path) as im:
            im.seek(0)
            width,height=im.size
            if width<=0 or height<=0 or width*height>MAX_PIXELS:
                raise ValueError('invalid dimensions or pixel limit')
            pillow_format=im.format or 'unknown'
            im.thumbnail((max_size,max_size),Image.Resampling.LANCZOS)
            preview=ImageOps.exif_transpose(im).copy()
            buf=io.BytesIO(); preview.convert('RGB').save(buf,format='JPEG',quality=85)
            return width,height,'Pillow',pillow_format,buf.getvalue()
    except (UnidentifiedImageError,OSError):
        width,height,fmt,preview=magick_preview(path,magick,max_size)
        return width,height,'ImageMagick',fmt,preview

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--root',required=True); ap.add_argument('--magick',default='magick'); ap.add_argument('--out',required=True)
    args=ap.parse_args(); root=Path(args.root); out=Path(args.out); out.mkdir(parents=True,exist_ok=True)
    magick=shutil.which(args.magick) or args.magick; register_formats()
    names=['sample.heic','sample.webp','sample.psd','sample.psb','Canon-5D-Mark-IV.CR2']
    results=[]
    for name in names:
        path=root/name; row={'file':name,'exists':path.is_file(),'bytes':path.stat().st_size if path.is_file() else 0}
        if not path.is_file():
            row.update(status='MISSING',error='fixture missing',magick_fallback_status='NOT_RUN'); results.append(row); continue
        started=time.perf_counter()
        try:
            width,height,decoder,codec_format,thumb=iep_044_preview(path,magick)
            (out/(path.stem+'_preview.jpg')).write_bytes(thumb)
            row.update(status='PASS',width=width,height=height,decoder=decoder,codec_format=codec_format,
                preview_bytes=len(thumb),elapsed_ms=round((time.perf_counter()-started)*1000,2))
        except Exception as exc:
            row.update(status='FAIL',error=f'{type(exc).__name__}: {exc}'[:1000],
                elapsed_ms=round((time.perf_counter()-started)*1000,2))
        # Independent probe: does the configured ImageMagick fallback itself decode this file?
        try:
            mw,mh,mfmt,mthumb=magick_preview(path,magick)
            row.update(magick_fallback_status='PASS',magick_width=mw,magick_height=mh,
                magick_format=mfmt,magick_preview_bytes=len(mthumb))
        except Exception as exc:
            row.update(magick_fallback_status='FAIL',magick_fallback_error=str(exc)[:700])
        if path.suffix.lower() in ('.psd','.psb'):
            try:
                from psd_tools import PSDImage
                psd=PSDImage.open(path)
                row['psd_layers']=len(list(psd))
                row['psd_version']=psd.version
                row['layer_api']='psd-tools'
            except Exception as exc:
                row['psd_layers']=None; row['layer_api_error']=str(exc)[:500]
        results.append(row)
    try:
        version=subprocess.run([magick,'-version'],capture_output=True,text=True,timeout=15).stdout.splitlines()[0]
    except Exception:
        version='unknown'
    report={'schema_version':2,
        'baseline':'ImageExplorerProfessional 0.4.4 image_engine._open_image behavior (Pillow first; Magick fallback only on UnidentifiedImageError/OSError)',
        'decoder_version':version,'results':results,
        'iep_044_passed':sum(x['status']=='PASS' for x in results),'magick_fallback_passed':sum(x.get('magick_fallback_status')=='PASS' for x in results),'total':len(results)}
    (out/'format-matrix.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    lines=['# Format matrix — IEP 0.4.4 and shared fallback','',
        f"IEP 0.4.4 path: {report['iep_044_passed']}/{report['total']} passed.",
        f"Independent ImageMagick fallback: {report['magick_fallback_passed']}/{report['total']} passed.",
        '','| Format | IEP 0.4.4 | Decoder | Codec | Magick fallback | Layers | Time ms |',
        '|---|---|---|---|---|---:|---:|']
    for r in results:
        lines.append(f"| {r['file']} | {r['status']} | {r.get('decoder','—')} | {r.get('codec_format','—')} | {r.get('magick_fallback_status','—')} | {r.get('psd_layers','—')} | {r.get('elapsed_ms','—')} |")
        if r.get('error'): lines.extend(['',f"**{r['file']} baseline error:** {r['error']}"])
        if r.get('layer_api_error'): lines.extend(['',f"**{r['file']} layer API error:** {r['layer_api_error']}"])
    (out/'format-matrix.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return 0
if __name__=='__main__': raise SystemExit(main())
