#!/bin/sh
# pfp_test.sh -- offline encoder/CLI sheet; Pillow is a test-only dependency.
set -eu
unset DISPLAY WAYLAND_DISPLAY
pfp=${PFP:-./pfp}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
"$pfp" --help > "$work/help"
for args in '-s 0' '-s 16385' '-s 12x' '-s 999999999999999999999999999' '-s NaN' '-s inf' '-n 0' '-n 1e3' '-d 0' '-d 65536' '--bogus' '-m unknown' '-m' '-o' 'operand' '-g paper' '-g white -m layers' '-g white -m depth' '-g white -m squares' '-g white -m squares-legible' '-g white -m heart' '-g white -m heart-z' '-g white -m heart-soft' '-g white -m heart-tone' '-g white -m heart-back' '-g white -m heart-gem' '-g white -m heart-midy' '-g white -m heart-sphere' '-g white -m heart-hoop' '-g white -m heart-eye' '-g white -m heart-tri' '-g white -m heart-pyramid' '-g white -m heart-body' '-g white -m heart-nested' '-g white --pfp heart-final' '-g white -m heart-final'; do
    if "$pfp" $args > "$work/out" 2> "$work/err"; then
        echo "FAIL accepted $args"; exit 1
    fi
    test ! -s "$work/out"
    test -s "$work/err"
done
if "$pfp" -s 16 -n 1 -o "$work/missing/file.gif" 2> "$work/err"; then exit 1; fi
if test -e /dev/full; then
    if "$pfp" -s 16 -n 1 -o /dev/full 2> "$work/err"; then exit 1; fi
fi
"$pfp" -s 128 -n 60 -d 5 -o "$work/a.gif"
"$pfp" -s 128 -n 60 -d 5 -o "$work/b.gif"
cmp "$work/a.gif" "$work/b.gif"
"$pfp" -m rings -s 128 -n 60 -d 5 -o "$work/explicit-rings.gif"
cmp "$work/a.gif" "$work/explicit-rings.gif"
"$pfp" -m layers -s 128 -n 60 -d 5 -o "$work/layers.gif"
"$pfp" -m layers -s 16 -o "$work/layers-default.gif"
"$pfp" -m rings -s 16 -o "$work/rings-default.gif"
"$pfp" -m phases -s 128 -n 60 -d 5 -o "$work/phases.gif"
"$pfp" -m phases -s 16 -o "$work/phases-default.gif"
"$pfp" -m motifs -s 128 -n 60 -d 5 -o "$work/motifs.gif"
"$pfp" -m motifs -s 16 -o "$work/motifs-default.gif"
"$pfp" -g white -m rings -s 48 -n 12 -d 5 -o "$work/white.gif"
"$pfp" -m rings -s 48 -n 12 -d 5 -o "$work/paper.gif"
"$pfp" -m depth -s 48 -n 12 -d 5 -o "$work/depth.gif"
"$pfp" -m depth -s 16 -o "$work/depth-default.gif"
"$pfp" -m squares -s 48 -n 12 -d 5 -o "$work/squares.gif"
"$pfp" -m squares -s 16 -o "$work/squares-default.gif"
"$pfp" -m squares-legible -s 48 -n 12 -d 5 -o "$work/legible.gif"
"$pfp" -m squares-legible -s 16 -o "$work/legible-default.gif"
"$pfp" -m squares -s 32 -n 1 -o "$work/sq32.gif"
"$pfp" -m squares -s 64 -n 1 -o "$work/sq64.gif"
"$pfp" -m squares -s 40 -n 1 -o "$work/sq40.gif"
"$pfp" -m heart -s 48 -n 12 -d 5 -o "$work/heart.gif"
"$pfp" -m heart -s 16 -o "$work/heart-default.gif"
"$pfp" -m heart-z -s 48 -n 12 -d 5 -o "$work/heartz.gif"
"$pfp" -m heart-z -s 16 -o "$work/heartz-default.gif"
"$pfp" -m heart-soft -s 48 -n 12 -d 5 -o "$work/soft.gif"
"$pfp" -m heart-soft -s 16 -o "$work/soft-default.gif"
"$pfp" -m heart-tone -s 48 -n 12 -d 5 -o "$work/tone.gif"
"$pfp" -m heart-tone -s 16 -o "$work/tone-default.gif"
"$pfp" -m heart-back -s 48 -n 12 -d 5 -o "$work/back.gif"
"$pfp" -m heart-back -s 16 -o "$work/back-default.gif"
"$pfp" -m heart-gem -s 48 -n 12 -d 5 -o "$work/gem.gif"
"$pfp" -m heart-gem -s 16 -o "$work/gem-default.gif"
"$pfp" -m heart-midy -s 48 -n 12 -d 5 -o "$work/midy.gif"
"$pfp" -m heart-midy -s 16 -o "$work/midy-default.gif"
"$pfp" -m heart-sphere -s 48 -n 12 -d 5 -o "$work/sphere.gif"
"$pfp" -m heart-sphere -s 16 -o "$work/sphere-default.gif"
"$pfp" -m heart-hoop -s 48 -n 12 -d 5 -o "$work/hoop.gif"
"$pfp" -m heart-eye -s 48 -n 12 -d 5 -o "$work/eye.gif"
"$pfp" -m heart-eye -s 16 -o "$work/eye-default.gif"
"$pfp" -m heart-tri -s 48 -n 12 -d 5 -o "$work/tri.gif"
"$pfp" -m heart-tri -s 16 -o "$work/tri-default.gif"
"$pfp" -m heart-pyramid -s 48 -n 12 -d 5 -o "$work/pyramid.gif"
"$pfp" -m heart-pyramid -s 16 -o "$work/pyramid-default.gif"
"$pfp" -m heart-body -s 48 -n 12 -d 5 -o "$work/body.gif"
"$pfp" -m heart-body -s 16 -o "$work/body-default.gif"
"$pfp" -m heart-nested -s 48 -n 12 -d 5 -o "$work/nested.gif"
"$pfp" -m heart-nested -s 16 -o "$work/nested-default.gif"
"$pfp" --pfp heart-final -s 48 -n 12 -d 5 -o "$work/final.gif"
"$pfp" -m heart-final -s 48 -n 12 -d 5 -o "$work/final-m.gif"
"$pfp" --pfp heart-final -s 16 -o "$work/final-default.gif"
cmp "$work/final.gif" "$work/final-m.gif"
"$pfp" -s 17 -n 1 -d 65535 -o "$work/odd.gif"
python3 - "$work" <<'PYTEST'
from PIL import Image, ImageChops, ImageStat
from pathlib import Path
import sys, statistics
p=Path(sys.argv[1])
im=Image.open(p/'a.gif')
assert im.format=='GIF' and im.size==(128,128) and im.n_frames==60
assert im.info['loop']==0
frames=[]
for i in range(im.n_frames):
    im.seek(i); im.load()
    assert im.info['duration']==50
    frame=im.convert('RGB'); frames.append(frame)
    for y in range(128):
        for x in range(128):
            if (x+.5-64)**2+(y+.5-64)**2 > (64-4)**2:
                assert frame.getpixel((x,y))==(250,250,250)
# A continuous green frame now lines the circular crop, not a tangent square.
    import math
    for angle in range(0,360,15):
        a=math.radians(angle)
        x=int(64+58*math.cos(a)); y=int(64+58*math.sin(a))
        pixels=[frame.getpixel((xx,yy)) for xx in range(x-1,x+2) for yy in range(y-1,y+2)]
        assert any(g>r+50 and g>b+50 for r,g,b in pixels)
assert len({f.tobytes() for f in frames})>50
# The seam is one regular step, not a duplicated terminal frame or a jump.
def diff(a,b): return sum(ImageStat.Stat(ImageChops.difference(a,b)).mean)
deltas=[diff(frames[i-1],frames[i]) for i in range(60)]
assert 0<deltas[0]<statistics.median(deltas)*2.5
layers=Image.open(p/'layers.gif')
assert layers.n_frames==60 and layers.size==(128,128) and layers.info['loop']==0
lf=[]
for i in range(60):
    layers.seek(i); layers.load(); assert layers.info['duration']==50
    lf.append(layers.convert('RGB'))
assert lf[0].tobytes()!=frames[0].tobytes()
assert len({f.tobytes() for f in lf})>30
ld=[diff(lf[i-1],lf[i]) for i in range(60)]
assert 0<ld[0]<statistics.median(ld)*3
default=Image.open(p/'layers-default.gif')
assert default.n_frames==240 and default.info['duration']==50 and default.info['loop']==0
original=Image.open(p/'rings-default.gif')
assert original.n_frames==120 and original.info['duration']==50
phases=Image.open(p/'phases.gif')
assert phases.n_frames==60 and phases.size==(128,128) and phases.info['loop']==0
pf=[]
for i in range(60):
    phases.seek(i); phases.load(); assert phases.info['duration']==50
    pf.append(phases.convert('RGB'))
assert pf[0].tobytes()!=lf[0].tobytes()
assert len({f.tobytes() for f in pf})>30
pd=[diff(pf[i-1],pf[i]) for i in range(60)]
assert 0<pd[0]<statistics.median(pd)*3
phased=Image.open(p/'phases-default.gif')
assert phased.n_frames==240 and phased.info['duration']==50 and phased.info['loop']==0
motifs=Image.open(p/'motifs.gif')
assert motifs.n_frames==60 and motifs.size==(128,128) and motifs.info['loop']==0
mf=[]
for i in range(60):
    motifs.seek(i); motifs.load(); assert motifs.info['duration']==50
    mf.append(motifs.convert('RGB'))
assert mf[0].tobytes()!=lf[0].tobytes() and mf[0].tobytes()!=pf[0].tobytes()
assert len({f.tobytes() for f in mf})>30
md=[diff(mf[i-1],mf[i]) for i in range(60)]
assert 0<md[0]<statistics.median(md)*3
motif_default=Image.open(p/'motifs-default.gif')
assert motif_default.n_frames==240 and motif_default.info['duration']==50 and motif_default.info['loop']==0
white=Image.open(p/'white.gif')
paper=Image.open(p/'paper.gif')
depth=Image.open(p/'depth.gif')
assert white.n_frames==12 and depth.n_frames==12 and paper.n_frames==12
wf=[]; df=[]; pf=[]
for im, bucket in ((white, wf), (depth, df), (paper, pf)):
    for i in range(12):
        im.seek(i); im.load(); assert im.info['duration']==50
        bucket.append(im.convert('RGB'))
assert wf[0].getpixel((0,0))==(255,255,255)
assert df[0].getpixel((0,0))==(255,255,255)
assert pf[0].getpixel((0,0))==(250,250,250)
assert wf[0].tobytes()!=pf[0].tobytes()
assert df[0].tobytes()!=wf[0].tobytes()
wd=[diff(wf[i-1],wf[i]) for i in range(12)]
dd=[diff(df[i-1],df[i]) for i in range(12)]
assert 0<wd[0]<statistics.median(wd)*3
assert 0<dd[0]<statistics.median(dd)*3
depth_default=Image.open(p/'depth-default.gif')
assert depth_default.n_frames==120 and depth_default.info['duration']==50 and depth_default.info['loop']==0
squares=Image.open(p/'squares.gif')
assert squares.n_frames==12 and squares.size==(48,48) and squares.info['loop']==0
pal=squares.getpalette()
assert pal is not None and any(pal[i:i+3]==[255,255,255] for i in range(0,len(pal),3))
sf=[]
for i in range(12):
    squares.seek(i); squares.load(); assert squares.info['duration']==50
    sf.append(squares.convert('RGB'))
assert sf[0].getpixel((0,0))==(255,255,255)
assert sf[0].tobytes()!=df[0].tobytes()
sd=[diff(sf[i-1],sf[i]) for i in range(12)]
assert 0<sd[0]<statistics.median(sd)*3
squares_default=Image.open(p/'squares-default.gif')
assert squares_default.n_frames==120 and squares_default.info['duration']==50 and squares_default.info['loop']==0
leg=Image.open(p/'legible.gif')
assert leg.n_frames==12 and leg.size==(48,48) and leg.info['loop']==0
lf=[]
for i in range(12):
    leg.seek(i); leg.load(); assert leg.info['duration']==50
    lf.append(leg.convert('RGB'))
assert lf[0].getpixel((0,0))==(255,255,255)
assert lf[0].tobytes()!=sf[0].tobytes()
ld=[diff(lf[i-1],lf[i]) for i in range(12)]
assert 0<ld[0]<statistics.median(ld)*3
leg_default=Image.open(p/'legible-default.gif')
assert leg_default.n_frames==120 and leg_default.info['duration']==50 and leg_default.info['loop']==0
native32=Image.open(p/'sq32.gif').convert('RGB')
native40=Image.open(p/'sq40.gif').convert('RGB')
native64=Image.open(p/'sq64.gif').convert('RGB')
assert native32.getpixel((0,0))==(255,255,255)
assert native40.getpixel((0,0))==(255,255,255)
down=native64.resize((32,32), Image.Resampling.BOX)
assert down.tobytes()!=native32.tobytes()
heart=Image.open(p/'heart.gif')
assert heart.n_frames==12 and heart.size==(48,48) and heart.info['loop']==0
hf=[]
for i in range(12):
    heart.seek(i); heart.load(); assert heart.info['duration']==50
    hf.append(heart.convert('RGB'))
assert hf[0].getpixel((0,0))==(255,255,255)
assert hf[0].tobytes()!=lf[0].tobytes()
hd=[diff(hf[i-1],hf[i]) for i in range(12)]
assert 0<hd[0]<statistics.median(hd)*3
heart_default=Image.open(p/'heart-default.gif')
assert heart_default.n_frames==120 and heart_default.info['duration']==50 and heart_default.info['loop']==0
hz=Image.open(p/'heartz.gif')
assert hz.n_frames==12 and hz.size==(48,48) and hz.info['loop']==0
hzf=[]
for i in range(12):
    hz.seek(i); hz.load(); assert hz.info['duration']==50
    hzf.append(hz.convert('RGB'))
assert hzf[0].getpixel((0,0))==(255,255,255)
assert hzf[0].tobytes()!=hf[0].tobytes()
assert hzf[0].tobytes()!=hzf[3].tobytes()
hzd=[diff(hzf[i-1],hzf[i]) for i in range(12)]
assert 0<hzd[0]<statistics.median(hzd)*3
hz_default=Image.open(p/'heartz-default.gif')
assert hz_default.n_frames==120 and hz_default.info['duration']==50 and hz_default.info['loop']==0
soft=Image.open(p/'soft.gif')
assert soft.n_frames==12 and soft.size==(48,48) and soft.info['loop']==0
sfz=[]
for i in range(12):
    soft.seek(i); soft.load(); assert soft.info['duration']==50
    sfz.append(soft.convert('RGB'))
assert sfz[0].getpixel((0,0))==(255,255,255)
assert sfz[0].tobytes()!=hzf[0].tobytes()
assert sfz[0].tobytes()!=sfz[3].tobytes()
sdz=[diff(sfz[i-1],sfz[i]) for i in range(12)]
assert 0<sdz[0]<statistics.median(sdz)*3
soft_default=Image.open(p/'soft-default.gif')
assert soft_default.n_frames==120 and soft_default.info['duration']==50 and soft_default.info['loop']==0
tone=Image.open(p/'tone.gif')
assert tone.n_frames==12 and tone.size==(48,48) and tone.info['loop']==0
tn=[]
for i in range(12):
    tone.seek(i); tone.load(); assert tone.info['duration']==50
    tn.append(tone.convert('RGB'))
assert tn[0].getpixel((0,0))==(255,255,255)
assert tn[0].tobytes()!=sfz[0].tobytes() and tn[0].tobytes()!=hzf[0].tobytes()
assert tn[0].tobytes()!=tn[3].tobytes()
tnd=[diff(tn[i-1],tn[i]) for i in range(12)]
assert 0<tnd[0]<statistics.median(tnd)*3
tone_default=Image.open(p/'tone-default.gif')
assert tone_default.n_frames==120 and tone_default.info['duration']==50 and tone_default.info['loop']==0
back=Image.open(p/'back.gif')
assert back.n_frames==12 and back.size==(48,48) and back.info['loop']==0
bf=[]
for i in range(12):
    back.seek(i); back.load(); assert back.info['duration']==50
    bf.append(back.convert('RGB'))
assert bf[0].getpixel((0,0))==(255,255,255)
assert bf[0].tobytes()!=tn[0].tobytes()
assert bf[0].tobytes()!=bf[1].tobytes()
bd=[diff(bf[i-1],bf[i]) for i in range(12)]
assert 0<bd[0]<statistics.median(bd)*3
back_default=Image.open(p/'back-default.gif')
assert back_default.n_frames==120 and back_default.info['duration']==50 and back_default.info['loop']==0
gem=Image.open(p/'gem.gif')
assert gem.n_frames==12 and gem.size==(48,48) and gem.info['loop']==0
gf=[]
for i in range(12):
    gem.seek(i); gem.load(); assert gem.info['duration']==50
    gf.append(gem.convert('RGB'))
assert gf[0].getpixel((0,0))==(255,255,255)
assert gf[0].tobytes()!=bf[0].tobytes()
assert gf[0].tobytes()!=gf[3].tobytes()
gd=[diff(gf[i-1],gf[i]) for i in range(12)]
assert 0<gd[0]<statistics.median(gd)*3
gem_default=Image.open(p/'gem-default.gif')
assert gem_default.n_frames==120 and gem_default.info['duration']==50 and gem_default.info['loop']==0
midy=Image.open(p/'midy.gif')
assert midy.n_frames==12 and midy.size==(48,48) and midy.info['loop']==0
mfy=[]
for i in range(12):
    midy.seek(i); midy.load(); assert midy.info['duration']==50
    mfy.append(midy.convert('RGB'))
assert mfy[0].getpixel((0,0))==(255,255,255)
assert mfy[0].tobytes()!=gf[0].tobytes()
assert mfy[3].tobytes()!=gf[3].tobytes()
myd=[diff(mfy[i-1],mfy[i]) for i in range(12)]
assert 0<myd[0]<statistics.median(myd)*3
midy_default=Image.open(p/'midy-default.gif')
assert midy_default.n_frames==120 and midy_default.info['duration']==50 and midy_default.info['loop']==0
sphere=Image.open(p/'sphere.gif')
assert sphere.n_frames==12 and sphere.size==(48,48) and sphere.info['loop']==0
spf=[]
for i in range(12):
    sphere.seek(i); sphere.load(); assert sphere.info['duration']==50
    spf.append(sphere.convert('RGB'))
assert spf[0].getpixel((0,0))==(255,255,255)
assert spf[0].tobytes()!=mfy[0].tobytes()
hoop=Image.open(p/'hoop.gif')
hoop.seek(0); hoop.load()
assert hoop.convert('RGB').tobytes()!=spf[0].tobytes()
sphere_default=Image.open(p/'sphere-default.gif')
assert sphere_default.n_frames==120 and sphere_default.info['duration']==50 and sphere_default.info['loop']==0
eye=Image.open(p/'eye.gif')
assert eye.n_frames==12 and eye.size==(48,48) and eye.info['loop']==0
ey=[]
for i in range(12):
    eye.seek(i); eye.load(); assert eye.info['duration']==50
    ey.append(eye.convert('RGB'))
assert ey[0].getpixel((0,0))==(255,255,255)
assert ey[0].tobytes()!=mfy[0].tobytes()
eye_default=Image.open(p/'eye-default.gif')
assert eye_default.n_frames==120 and eye_default.info['duration']==50 and eye_default.info['loop']==0
tri=Image.open(p/'tri.gif')
assert tri.n_frames==12 and tri.size==(48,48) and tri.info['loop']==0
tr=[]
for i in range(12):
    tri.seek(i); tri.load(); assert tri.info['duration']==50
    tr.append(tri.convert('RGB'))
assert tr[0].getpixel((0,0))==(255,255,255)
assert tr[0].tobytes()!=ey[0].tobytes()
tri_default=Image.open(p/'tri-default.gif')
assert tri_default.n_frames==120 and tri_default.info['duration']==50 and tri_default.info['loop']==0
pyramid=Image.open(p/'pyramid.gif')
assert pyramid.n_frames==12 and pyramid.size==(48,48) and pyramid.info['loop']==0
py=[]
for i in range(12):
    pyramid.seek(i); pyramid.load(); assert pyramid.info['duration']==50
    py.append(pyramid.convert('RGB'))
assert py[0].getpixel((0,0))==(255,255,255)
assert py[0].tobytes()!=tr[0].tobytes()
pyramid_default=Image.open(p/'pyramid-default.gif')
assert pyramid_default.n_frames==120 and pyramid_default.info['duration']==50 and pyramid_default.info['loop']==0
body=Image.open(p/'body.gif')
assert body.n_frames==12 and body.size==(48,48) and body.info['loop']==0
bd=[]
for i in range(12):
    body.seek(i); body.load(); assert body.info['duration']==50
    bd.append(body.convert('RGB'))
assert bd[0].getpixel((0,0))==(255,255,255)
assert bd[0].tobytes()!=py[0].tobytes()
body_default=Image.open(p/'body-default.gif')
assert body_default.n_frames==120 and body_default.info['duration']==50 and body_default.info['loop']==0
nested=Image.open(p/'nested.gif')
assert nested.n_frames==12 and nested.size==(48,48) and nested.info['loop']==0
ns=[]
for i in range(12):
    nested.seek(i); nested.load(); assert nested.info['duration']==50
    ns.append(nested.convert('RGB'))
assert ns[0].getpixel((0,0))==(255,255,255)
assert ns[0].tobytes()!=bd[0].tobytes()
nested_default=Image.open(p/'nested-default.gif')
assert nested_default.n_frames==120 and nested_default.info['duration']==50 and nested_default.info['loop']==0
final=Image.open(p/'final.gif')
assert final.n_frames==12 and final.size==(48,48) and final.info['loop']==0
fn=[]
for i in range(12):
    final.seek(i); final.load(); assert final.info['duration']==50
    fn.append(final.convert('RGB'))
assert fn[0].getpixel((0,0))==(255,255,255)
assert fn[0].tobytes()!=ns[0].tobytes()
final_default=Image.open(p/'final-default.gif')
assert final_default.n_frames==120 and final_default.info['duration']==50 and final_default.info['loop']==0
odd=Image.open(p/'odd.gif'); odd.load()
assert odd.size==(17,17) and odd.n_frames==1 and odd.info['duration']==655350
print('pfp: CLI, GIF decode, rings, layers, phases, motifs, seam, odd stride PASS')
PYTEST
