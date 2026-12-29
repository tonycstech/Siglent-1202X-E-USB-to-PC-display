"""Pretend scope on the network. Usage: fake_net.py framesdir bytes_per_second"""
import socket, sys, time, os
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(('127.0.0.1', 5025)); s.listen(1)
F = [open(f'{sys.argv[1]}/f{i}.raw', 'rb').read() for i in range(24)]; n = 0
while True:
    c, _ = s.accept()
    while True:
        q = c.recv(100)
        if not q: break
        if q.startswith(b'*IDN'): c.sendall(b'Siglent Technologies,SDS1202X-E,SDSMMEBX0R0000,1.3.27\n')
        elif q.startswith(b'SCDP'): time.sleep(len(F[0]) / float(sys.argv[2])); c.sendall(F[n % 24]); n += 1
