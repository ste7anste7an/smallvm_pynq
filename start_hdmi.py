from pynq.overlays.base import BaseOverlay
from pynq.lib.video import *

base = BaseOverlay("base.bit")
hdmi_out = base.video.hdmi_out
hdmi_out.configure(VideoMode(640,480,24))
hdmi_out.start()

frame = hdmi_out.newframe()
# frame is a numpy-like buffer; write pixels into it
hdmi_out.writeframe(frame)
print(hex(frame.physical_address))
while 1:
   pass
