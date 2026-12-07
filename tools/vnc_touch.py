#!/usr/bin/env python3
"""Send touch gestures to the Pebble emulator over VNC (pebble ... --vnc).

The emulator maps the VNC pointer to the touchscreen once the client asks
for absolute pointer events (QEMU pseudo-encoding -257). Port: see
`ss -ltnp | grep qemu` (5901 on the development machine).
"""
import socket, struct, sys, time
# usage: vnctouch.py port tap x y | swipe x1 y1 x2 y2 [ms]
port=int(sys.argv[1]); s=socket.create_connection(('127.0.0.1',port))
def rx(n):
    b=b''
    while len(b)<n:
        c=s.recv(n-len(b))
        if not c: raise SystemExit('closed')
        b+=c
    return b
ver=rx(12); s.sendall(b'RFB 003.008\n')
n=rx(1)[0]; types=rx(n)
s.sendall(bytes([1])); res=struct.unpack('>I',rx(4))[0]
s.sendall(bytes([1]))
w,h=struct.unpack('>HH',rx(4)); rx(16); nl=struct.unpack('>I',rx(4))[0]; name=rx(nl)
print('server',ver.strip(),w,h,name)
s.sendall(struct.pack('>BBHii',2,0,2,0,-257))
def ptr(mask,x,y): s.sendall(struct.pack('>BBHH',5,mask,x,y))
cmd=sys.argv[2]
if cmd=='tap':
    x,y=int(sys.argv[3]),int(sys.argv[4]); ptr(1,x,y); time.sleep(0.04); ptr(1,x+1,y); time.sleep(0.04); ptr(0,x+1,y)
else:
    x1,y1,x2,y2=map(int,sys.argv[3:7]); ms=int(sys.argv[7]) if len(sys.argv)>7 else 150
    steps=10; ptr(1,x1,y1)
    for i in range(1,steps+1):
        time.sleep(ms/1000/steps); ptr(1,x1+(x2-x1)*i//steps,y1+(y2-y1)*i//steps)
    ptr(0,x2,y2)
time.sleep(0.3); s.close()
