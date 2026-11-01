# ref/archive

Reference PNGs from building backdrop, moved here from `ref/` and renamed.
The PNGs are not tracked (`*.png` is ignored); only this README is.

Names are `what-it-is-WxH-YYYYMMDD-HHMM.png`. The stamp is the file's mtime
(America/Chicago, 2026-10-31), and the move kept it. `nN` is the frame number
and `seedS` the seed. "The original" is the wallpaper `~/.config/background`
(3840x2400; checksum in `restore/original.sha256`). Sizes are bytes. Recipes
are in the next section; each was checked against its file, pixel for pixel,
on 2026-11-01.

## Files

1. `original-wallpaper-1280x800-20261031-2005.png`
   - shows: the whole original wallpaper, scaled down
   - was: `original-1280.png`, 231267 bytes
   - regenerate: (a)
2. `original-wallpaper-crop-x1920-y300-960x800-20261031-2005.png`
   - shows: a 1:1 crop of the original, top right: outer rings and dial detail
   - was: `crop_a.png`, 338933 bytes
   - regenerate: (b)
3. `original-wallpaper-crop-x1200-y1000-1000x700-20261031-2005.png`
   - shows: a 1:1 crop of the original around its centre: the innermost shapes
   - was: `crop_b.png`, 365850 bytes
   - regenerate: (c)
4. `frame-seed0-n0-1920x1200-20261031-2011.png`
   - shows: backdrop frame 0, seed 0, full size
   - was: `f0.png`, 6913793 bytes
   - regenerate: (d)
5. `frame-seed0-n0-1024x640-20261031-2011.png`
   - shows: the same frame, scaled down
   - was: `f0_small.png`, 178241 bytes
   - regenerate: (e) from file 4
6. `frame-seed0-n300-1920x1200-20261031-2011.png`
   - shows: frame 300, seed 0, full size: the shapes have turned from frame 0
   - was: `f300.png`, 6913793 bytes
   - regenerate: (d)
7. `frame-seed0-n300-1024x640-20261031-2011.png`
   - shows: the same frame, scaled down
   - was: `f300_small.png`, 206452 bytes
   - regenerate: (e) from file 6
8. `frame-seed5-n0-1920x1200-20261031-2011.png`
   - shows: frame 0 with seed 5
   - was: `s5.png`, 6913793 bytes
   - regenerate: (d)
9. `frame-seed0-n300-1280x800-20261031-2149.png`
   - shows: frame 300, seed 0, drawn directly at 1280x800
   - was: `frame-300-1280x800.png`, 169035 bytes
   - regenerate: (f)

## How to regenerate

Run from `~/code/backdrop` after `make`. Only the frames come from a script
(`backdrop` with `p6png`). The scaled and cropped files have no script; the
one-liners use Pillow (`PIL`) and reproduce them exactly.

- (a), (b), (c), with `O` the original opened by Pillow:

      from PIL import Image
      O = Image.open('/home/jp7r/.config/background').convert('RGB')
      O.resize((1280, 800), Image.BICUBIC).save('a.png')
      O.crop((1920, 300, 2880, 1100)).save('b.png')
      O.crop((1200, 1000, 2200, 1700)).save('c.png')

- (d) `./backdrop -S SEED -n N | ./p6png > out.png` (SEED 0 or 5, N 0 or 300).
  The default `p6png` writes stored, uncompressed PNG, which is why these
  files are 6.9 MB. The scene was edited after they were made (commits
  003c897 and 4f6936c), so today's output is the same picture except a
  square at the centre, about 220 to 250 pixels wide. Not byte for byte.
- (e) `Image.open('FULL.png').resize((1024, 640), Image.LANCZOS).save('out.png')`,
  where FULL is file 4 or 6.
- (f) `./backdrop -n 300 -s 1280x800 | ./p6png -z 6 > out.png`. Byte for byte
  identical to the file today.
