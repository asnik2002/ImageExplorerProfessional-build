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

def decode_preview(path: Path, magick: str, max_size: int=512):
    try:
        with Image.open(path) as im:
            im.seek(0); width,height=im.size
            if width<=0 or height<=0 or width*height>MAX_PIXELS: raise ValueError('invalid dimensions or pixel limit')
            im.load(); im.thumbnail((max_size,max_size),Image.Resampling.LANCZOS)
            preview=ImageOps.exif_transpose(im).convert('RGB').copy()
            buf=io.BytesIO(); preview.save(buf,format='JPEG',quality=85)
            return width,height,'Pillow',buf.getvalue()
    except (UnidentifiedImageError,OSError,ValueError,RuntimeError):
        command=[magick,'-limit','memory','256MiB','-limit','map','512MiB','-limit','area',str(MAX_PIXELS),'-limit','time','60',str(path),'-auto-orient','-thumbnail',f'{max_size}x{max_size}','jpeg:-']
        proc=subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=90,check=False)
        if proc.returncode!=0 or not proc.stdout:
            raise RuntimeError(proc.stderr.decode('utf-8','replace')[-800:] or 'ImageMagick decoder returned no pixels')
        # Obtain source dimensions using the same ImageMagick fallback used by IEP's inspect_file.
        ident=subprocess.run([magick,'identify','-ping','-format','%w|%h|%m',str(path)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=45,check=False)
        if ident.returncode!=0: raise RuntimeError(ident.stderr.decode('utf-8','replace')[-800:] or 'identify failed')
        parts=ident.stdout.decode('utf-8','replace').split('|')
        return int(parts[0]),int(parts[1]),'ImageMagick',proc.stdout

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--root',required=True); ap.add_argument('--magick',default='magick'); ap.add_argument('--out',required=True)
    args=ap.parse_args(); root=Path(args.root); out=Path(args.out); out.mkdir(parents=True,exist_ok=True)
    magick=shutil.which(args.magick) or args.magick; register_formats()
    names=['sample.heic','sample.webp','sample.psd','sample.psb','Canon-5D-Mark-IV.CR2']
    results=[]
    for name in names:
        path=root/name; row={'file':name,'exists':path.is_file(),'bytes':path.stat().st_size if path.is_file() else 0}
        if not path.is_file(): row.update(status='MISSING',error='fixture missing'); results.append(row); continue
        started=time.perf_counter()
        try:
            width,height,decoder,thumb=decode_preview(path,magick)
            (out/(path.stem+'_preview.jpg')).write_bytes(thumb)
            row.update(status='PASS',width=width,height=height,decoder=decoder,preview_bytes=len(thumb),elapsed_ms=round((time.perf_counter()-started)*1000,2))
            if path.suffix.lower() in ('.psd','.psb'):
                try:
                    from psd_tools import PSDImage
                    psd=PSDImage.open(path)
                    row['psd_layers']=len(list(psd))
                    row['psd_version']=psd.version
                    row['layer_api']='psd-tools'
                except Exception as exc:
                    row['psd_layers']=None; row['layer_api_error']=str(exc)[:500]
        except Exception as exc:
            row.update(status='FAIL',error=str(exc)[:1000],elapsed_ms=round((time.perf_counter()-started)*1000,2))
        results.append(row)
    report={'schema_version':1,'baseline':'ImageExplorerProfessional 0.4.4 image_engine.py decode strategy: Pillow first, ImageMagick fallback; pillow-heif registered when installed','decoder_version':subprocess.run([magick,'-version'],capture_output=True,text=True,timeout=15).stdout.splitlines()[0] if shutil.which(magick) else 'unknown','results':results,'passed':sum(x['status']=='PASS' for x in results),'total':len(results)}
    (out/'format-matrix.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    lines=['# Format matrix — IEP 0.4.4 decoder path','',f"Passed: {report['passed']}/{report['total']}",'','| Format | Status | Dimensions | Decoder | Preview | Time ms |','|---|---|---:|---|---:|---:|']
    for r in results:
        dims=f"{r.get('width','—')}×{r.get('height','—')}" if r.get('width') else '—'
        lines.append(f"| {r['file']} | {r['status']} | {dims} | {r.get('decoder','—')} | {r.get('preview_bytes','—')} | {r.get('elapsed_ms','—')} |")
        if r.get('error'): lines.extend(['',f"**{r['file']} error:** {r['error']}"])
    (out/'format-matrix.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2))
    return 0
if __name__=='__main__': raise SystemExit(main())
