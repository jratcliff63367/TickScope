"""End-to-end test of the package. No external modules or browser needed."""
import json
import http.client
import os
import socket
import subprocess
import time
from pathlib import Path

def get(port, path, method='GET', origin=''):
    c=http.client.HTTPConnection('127.0.0.1',port,timeout=2)
    c.request(method,path,headers={'Origin':origin} if origin else {})
    r=c.getresponse()
    data=r.read()
    c.close()
    return r.status,data

def wait(test):
    for i in range(150):
        try:
            result=test()
            if result:return result
        except (ConnectionError,TimeoutError):
            pass
        time.sleep(.04)
    raise RuntimeError("Timed out waiting for stream")

def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1',0))
        return s.getsockname()[1]

source=free_port()
port=free_port()
while port==source:port=free_port()
directory=Path.cwd()
env=dict(os.environ,TS_SOURCE_PORT=str(source),TS_VIEWER_PORT=str(port))
stack=subprocess.Popen(['bash','start.sh'],env=env)
try:
    def batch():
        return json.loads(get(port,'/frames/0/0')[1])
    wait(lambda:batch()['online'])
    assert b'TickScope' in get(port,'/')[1]
    origin=f'http://127.0.0.1:{port}'
    assert get(port,'/control/mode/0','POST','http://localhost:81')[0]==404
    for k,v in [('players',41),('pressure',300),('allocs',8),('workers',2),('rate',50),('budget',7),('burst',1)]:
        assert get(port,f'/control/{k}/{v}','POST',origin)[0]==200
    wait(lambda:batch()['info']['status']['players']==41)
    frames=batch()['frames']
    events=[e for f in frames for _,lane in f['lanes'] for e in lane]
    assert any(e[1]=='Explosions' and e[6]==7 for e in events)
    assert any(e[1]=='Allocated bytes' and e[6]==32768 for e in events)
    assert any(e[1]=='Mutex wait' for e in events)
    print('PASS packaged launcher, sockets, control origin, worker contention, queue budget and allocation counters')
finally:
    stack.terminate()
    stack.wait(timeout=5)
