"""Make a mono test phrase for an external player, 48 kHz signed 16-bit."""
from math import sin,pi
import wave,struct
with wave.open('tests/fret-check.wav','wb') as f:
 f.setparams((1,2,48000,0,'NONE','NONE'))
 f.writeframes(bytes(48000))
 for notes in [(41,),(45,),(47,),(48,),(50,),(53,),(41,45),(45,52,60)]:
  pcm=bytearray()
  for j in range(28800):
   envelope=min(j/144,1,(28800-j)/144)
   value=sum(sin(2*pi*j*440*2**((n-69)/12)/48000) for n in notes)
   pcm.extend(struct.pack('<h',int(envelope*8200*value)))
  f.writeframes(pcm+bytes(19200))
