# compare.py old|new scenario... : runs both firmwares, compares outputs sample by sample (10 ms)
# Folder WORK (environment variable) must hold: bench, v116.bin, v116swap.bin (key 3 version),
# old.bin and new.bin (this firmware built with 'make as116'), and run/preset.A.ee
import subprocess,sys,os
from concurrent.futures import ThreadPoolExecutor
H=os.path.join(os.environ['WORK'],'')
REF={'old':H+'v116.bin','new':H+'v116swap.bin'}
N=['(grp3)','(grp2)','pump','brew valve','steam heater','machine-on','hot water','fill valve']
def longest(a,b,mask):
    m=c=t=0;at=0
    for i,(x,y) in enumerate(zip(a,b)):
        if (x^y)&mask: 
            c+=1;t+=1
            if c>m:m=c;at=i
        else:c=0
    return m*10,t*10,at*10
def one(job):
    pad,sc,seed=job
    tag=f'{H}run/{pad}_{sc}_{seed}'
    o=[]
    for w,fw in (('A',REF[pad]),('B',f'{H}{pad}.bin')):
        r=subprocess.run([H+'bench',fw,pad,sc,str(seed),f'{tag}.{w}',H+'run/preset.A.ee'],capture_output=True,text=True)
        o.append(r.stdout.strip()+(f' EXIT{r.returncode}' if r.returncode else ''))
    A=open(tag+'.A','rb').read();B=open(tag+'.B','rb').read()
    res=[];cut=[int(x.split('UNPORTED ')[1].split()[0]) for x in o if 'UNPORTED' in x]
    if cut:A=A[:2*cut[0]];B=B[:2*cut[0]]
    for i,n in enumerate(N): res.append((n,)+longest(A[0::2],B[0::2],1<<i))
    res.append(('coffee heater',)+longest(A[1::2],B[1::2],0x80))
    res.append(('LEDs',)+longest(A[1::2],B[1::2],0x7f))
    ea=open(tag+'.A.ee','rb').read();eb=open(tag+'.B.ee','rb').read()
    ed=[] if cut else [(hex(i),ea[i],eb[i]) for i in range(1024) if ea[i]!=eb[i]]
    duty=[sum(1 for x in Z[0::2] if x&16)*1e2/max(1,len(Z)//2) for Z in(A,B)]+[sum(1 for x in Z[1::2] if x&128)*1e2/max(1,len(Z)//2) for Z in(A,B)]
    return job,len(A)//200,res,ed,[x for x in o if x],duty
if __name__=='__main__':
    pad=sys.argv[1];L=int(os.environ.get('LIM','200'));jobs=[]
    for s in sys.argv[2:]:
        if ':' in s: n,r=s.split(':');a,b=map(int,r.split('-'));jobs+=[(pad,n,k) for k in range(a,b+1)]
        else: jobs.append((pad,s,1))
    ok=0;worst=0;secs=0
    with ThreadPoolExecutor(max(1,os.cpu_count()-1)) as ex:
        for job,sec,res,ed,o,duty in ex.map(one,jobs):
            bad=[r for r in res if r[1]>L];secs+=sec
            worst=max(worst,max(r[1] for r in res if r[0]!='LEDs'))
            good=not bad and not ed and not any('STOP' in x or 'EXIT' in x for x in o);ok+=good
            print(f"{'PASS' if good else 'DIFF'} {job[1]}:{job[2]} {sec}s",'; '.join(f'{n}: longest {m}ms total {t}ms at {at/1000:.1f}s' for n,m,t,at in bad),('EEPROM '+str(ed[:8])) if ed else '',' | '.join(o),'' if good else 'duty steam %.1f/%.1f coffee %.1f/%.1f'%tuple(duty),flush=True)
    print(f'{ok}/{len(jobs)} identical within {L} ms; longest relay/heater timing difference {worst} ms; {secs} s of machine time per firmware')
