"""Run under WSL with the RISC-V toolchain on PATH. All builds are disposable."""
import subprocess as sp, shutil, tempfile, time, re, csv, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
base=Path(__file__).resolve().parent
out=Path(sys.argv[1]).resolve()
out.mkdir(parents=True,exist_ok=True)
names=['','RR','fifo','sjf','stride','priority_rr','hrrn','cfs']
def build(pair):
    i,j=pair
    d=root/('%s-%s'%pair)
    shutil.copytree(base/'code',d)
    test='schedbench' if j else 'priority'
    defs=f'-DLAB6_SCHED={i} -DBENCH_CASE={j or 1} -DTEST={test} -DTESTSTART=_binary_obj___user_{test}_out_start -DTESTSIZE=_binary_obj___user_{test}_out_size'
    log=sp.run(['make','-j3','DEFS='+defs],cwd=d,stdout=sp.PIPE,stderr=sp.STDOUT)
    if log.returncode: raise RuntimeError(log.stdout.decode(errors='replace')[-1600:])
    print('built',pair,flush=True)
    return d
def run(pair,n):
    i,j=pair
    d=root/('%s-%s'%pair)
    f=out/f'{i}-{j}-{n}.log'
    with f.open('wb') as w:
        p=sp.Popen(['qemu-system-riscv64','-machine','virt','-nographic','-bios','default','-device','loader,file=bin/ucore.img,addr=0x80200000'],cwd=d,stdin=sp.DEVNULL,stdout=w,stderr=sp.STDOUT)
        try:
            for k in range(300):
                time.sleep(.05)
                if b'init check memory pass' in f.read_bytes() or p.poll()!=None: break
        finally:
            p.terminate()
            p.wait(timeout=4)
    s=f.read_text(errors='replace')
    assert 'all user-mode processes have quit.' in s and 'init check memory pass' in s and names[i]+'_scheduler' in s,(pair,s[-1100:])
    if j:
        jobs=[dict((k,int(v)) for k,v in re.findall(r'(\w+)=(\d+)',line)) for line in s.splitlines() if line.startswith('BENCH case=')]
        assert sorted(x['job'] for x in jobs)==[0,1,2,3] and 'schedbench finished total=' in s,s[-1300:]
        for x in jobs:
            assert x['case']==j and 0<=x['response']<=x['wait_est']<=x['turnaround']
            rows.append(dict(policy=names[i],run=n,**x))
    else:
        assert 'sched result:' in s
    print('pass',pair,n,flush=True)
rows=[]
with tempfile.TemporaryDirectory() as t:
    root=Path(t)
    pairs=[(i,j) for j in (1,2,3,0) for i in range(1,8) if j or i in (1,4,7)]
    with ThreadPoolExecutor(5) as pool: list(pool.map(build,pairs))
    for n in range(1,4):
        for pair in pairs:
            if n==1 or pair[1]: run(pair,n)
    with (out/'metrics.csv').open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
