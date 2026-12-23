"""Generate amiiguitar framebuffer textures. Run from project root with Pillow."""
from PIL import Image,ImageDraw,ImageFont
import math,re
from pathlib import Path
S=3
def start(w,h,bg):
 global im,d
 im=Image.new('RGB',(w*S,h*S),bg)
 d=ImageDraw.Draw(im)
def save():
 return im.resize((im.width//S,im.height//S),Image.Resampling.LANCZOS)
def box(x,y,w,h,r,c,outline=None,t=1):
 d.rounded_rectangle(tuple(int(a*S) for a in (x-w/2,y-h/2,x+w/2,y+h/2)),r*S,c,outline,t*S)
def text(x,y,label,n,c,b=0):
 f=ImageFont.truetype('romfs/NotoSans-Regular.ttf',n*S)
 d.text((x*S,y*S),label,font=f,anchor='mm',fill=c,stroke_width=b)
mint='#61efd1';white='#edf4ff';muted='#94acc8';bg='#0c1524';panel='#121f33';key='#22344e'
start(1280,720,bg)
for y in range(720):
 v=int(8*math.cos(y/720*math.pi))
 d.line((0,y*S,3840,y*S),(14+v,24+v,41+v),S)
box(640,41,1280,82,0,bg)
def logo(x,y,u):
 for i,h in enumerate([16,32,24,12]):box(x+(i-1.5)*9*u,y,5*u,h*u,2*u,mint)
logo(50,41,1)
text(150,40,'amiiguitar',27,white,2)
box(290,41,99,35,17,'#153b42')
text(290,40,'PRO  1',17,mint,1)
text(640,111,'AUDIO GATE',14,muted,1)
for x,y in ((182,337),(902,524)):
 for r,c in [(120,'#3b5471'),(118,'#101d31'),(101,'#243950'),(99,'#0a1423')]:box(x,y,2*r,2*r,r,c)
 for a in range(32):
  t=math.pi*a/16
  box(x+110*math.cos(t),y+110*math.sin(t),5 if not a%8 else 2,5 if not a%8 else 2,1,mint if not a%8 else muted)
buttons=re.findall(r'\{(G_\w+|\w+_KEY),(\d+),(\d+),(\d+),(\d+)\}',Path('source/relay.c').read_text())
assert len(buttons)==23
for k,x,y,w,h in buttons:
 x,y,w,h=map(int,(x,y,w,h))
 label={'MIC_KEY':'','SOFT_KEY':'-','HARD_KEY':'+','G_MINUS':'-','G_PLUS':'+','G_LS':'L3','G_RS':'R3','HOME_KEY':'HOME','CAP_KEY':'CAPTURE','EXIT_KEY':'Hold to exit','SCAN_KEY':'Find guitar','G_UP':'▲','G_DOWN':'▼','G_LEFT':'◀','G_RIGHT':'▶'}.get(k,k[2:])
 color={'G_A':'#ff897e','G_B':'#ffcf76','G_Y':'#70e9bc','G_X':'#8cbcff'}.get(k,white)
 face=k in ('G_A','G_B','G_X','G_Y')
 arrow=k in ('G_LEFT','G_RIGHT','G_UP','G_DOWN')
 r=47 if face else 18
 box(x,y+4,w-4,h-4,r,'#060e1a')
 box(x,y,w-4,h-6,r,key if not k.endswith('KEY') else panel,color if face else '#3c5572',2 if face else 1)
 if arrow:
  a=['G_RIGHT','G_DOWN','G_LEFT','G_UP'].index(k)*math.pi/2
  d.polygon([((x+16*math.cos(a+i*2.094))*S,(y+16*math.sin(a+i*2.094))*S) for i in range(3)],white)
 else:text(x,y-2,label,37 if face or len(label)==1 else 17 if len(label)>3 else 24,mint if k=='SCAN_KEY' else color,2 if len(label)<=3 else 1)
box(367,526,83,84,13,key)
box(367,526,28,28,14,panel)
box(640,305,395,130,26,bg,'#354964')
text(640,270,'W I I    G U I T A R',15,muted,1)
text(640,657,'INPUT LEVEL     /     GATE',13,muted,1)
box(640,686,364,18,8,bg,'#354964')
for i,c in enumerate(['#52eb98','#ff665c','#ffd65e','#589fff','#ff994a']):
 box(552+i*44,516,34,12,6,'#172334',c)
save().convert('RGBA').save('/tmp/deck.png')
Path('romfs/deck.bin').write_bytes(save().convert('RGBA').tobytes())
labels=['Starting','Pairing','Connected','Radio error','Paused']+re.findall('"([^"]+)"',Path('source/guitar.c').read_text().split('labels[]={')[1].split('};')[0])
with open('romfs/states.bin','wb') as f:
 for i,l in enumerate(labels):
  start(360,60,bg)
  text(180,28,'Switch  /  '+l if i<4 else l,23,mint if l in ('Live','Connected') else white,1)
  f.write(save().convert('RGBA').tobytes())
start(256,256,bg);logo(128,128,5);save().save('amiiguitar-icon.jpg',quality=96,subsampling=0)
print(labels)

with open('romfs/audio.bin','wb') as f:
 for i,label in enumerate(['Audio off  >','AUX mic  >','Line-in  >','USB-C mic  >','AUX error  >','Line error  >','USB error  >','Opening...']):
  start(244,48,panel)
  text(122,23,label,21,white if i==0 else '#ff897e' if i in (4,5,6) else mint,1)
  f.write(save().convert('RGBA').tobytes())
 for i in range(-60,-5):
  start(80,44,bg)
  text(40,21,str(i)+' dB',16,white,1)
  f.write(save().convert('RGBA').tobytes())
