#!/usr/bin/env python3
# make check-moves-fuzz: "these files moved" against real renames.
#
#   moves-fuzz.py said|new|del|all|tail|mid|cut SEED RUNS [LOW-HIGH [FOLDER]]
#
# A run makes a small tree of files and folders in a scratch folder, moves
# things about by real renames, LOW to HIGH of them, and writes the list an
# app's keeper would write (src/movedlist.h). Then the list is read, folded
# and proven as the launcher does it (tools/moves-fuzz-shim.c), and each
# thing that had a place at the start is asked: is its mark where the thing
# is now? "said": every move is said. "new", "del", "all": files are also
# made and deleted without a word. "tail", "mid": a line of the list is
# lost. "cut": the list is cut short at every byte, and each byte changed
# once; a list that is not whole must say nothing.
#
# It ends with 1 where a "said" run has a mark at a wrong place or a thing
# that is not followed, or a "cut" list says something. A thing that is gone
# from the card may have its mark anywhere.
import ctypes, os, random, shutil, sys, collections
S=os.path.dirname(os.path.abspath(__file__)); L=ctypes.CDLL(os.path.abspath(os.environ.get('MOVES_FUZZ_LIB', S+'/go.dylib')))
mode, seed, N = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]); LEN=tuple(map(int,sys.argv[4].split("-"))) if len(sys.argv)>4 else (1,7); random.seed(seed)
W=f'{os.path.abspath(sys.argv[5]) if len(sys.argv)>5 else S}/w-{mode}-{seed}'; out=ctypes.create_string_buffer(1<<20); lb=ctypes.create_string_buffer(4096)
NM='abcd'
def held(p,q): return q==p or q.startswith(p+'/')
stat=collections.Counter(); shown=collections.Counter()
for it in range(N):
    shutil.rmtree(W,ignore_errors=True); os.makedirs(W); R=W
    ids={}; kind={}; nid=0            # path -> id for all things
    def add(p,k):
        global nid
        ids[p]=nid; kind[nid]=k; nid+=1
        if k=='d': os.mkdir(R+'/'+p)
        else: open(R+'/'+p,'w').close()
    def parent_ok(p): 
        d=os.path.dirname(p); return not d or (d in ids and kind[ids[d]]=='d')
    def rndpath(): return '/'.join(random.choice(NM) for _ in range(random.choice((1,2,2,3))))
    for _ in range(14):
        p=rndpath()
        if p not in ids and parent_ok(p): add(p,random.choice('ddf') if p.count('/')<2 else 'f')
    first=dict(ids); log=[]; lines=[]
    for _ in range(random.randint(*LEN)):
        op=random.random()
        if op<.2 and mode in('new','all'):
            p=rndpath()
            if p not in ids and parent_ok(p): add(p,random.choice('df') if p.count('/')<2 else 'f'); log.append('new '+p)
            continue
        if op<.35 and mode in('del','all'):
            fs=[p for p in ids if kind[ids[p]]=='f']
            if fs: p=random.choice(fs); os.remove(R+'/'+p); del ids[p]; log.append('del '+p)
            continue
        if not ids: break
        a=random.choice(list(ids)); b=rndpath()
        if held(a,b) or held(b,a) or not parent_ok(b): continue
        k=kind[ids[a]]
        if b in ids and not (k=='f' and kind[ids[b]]=='f'): continue
        os.rename(R+'/'+a,R+'/'+b); ids.pop(b,None)
        for p in [p for p in ids if held(a,p)]: ids[b+p[len(a):]]=ids.pop(p)
        log.append(f'{a}>{b}'); n=L.line(lb,4096,k=='d',(R+'/'+a).encode(),(R+'/'+b).encode()); lines.append(lb.raw[:n])
    if mode=='tail' and lines: lines.pop(); log.append('(last not kept)')
    if mode=='mid' and len(lines)>1: j=random.randrange(len(lines)-1); lines.pop(j); log.append(f'(line {j+1} not kept)')
    said_n=len(lines)+(1 if mode in('tail','mid') and '(l' in log[-1:][0:1].__str__() else 0)
    n=L.head(lb,4096); hd=lb.raw[:n]; n=L.tail(lb,4096,said_n); whole=hd+b''.join(lines)+lb.raw[:n]
    def ask(b): open(W+'.list','wb').write(b); return L.go((W+'.list').encode(),R.encode(),b'',1,out,1<<20)
    if mode=='cut' and it<60:
        for k in range(1,len(whole)):                       # each cut; and each byte changed
            stat['cut, said something']+=ask(whole[:k])!=-2; stat['cuts']+=1
            stat['changed, said something']+=ask(whole[:k-1]+bytes([whole[k-1]^1])+whole[k:])!=-2
    n=ask(whole); stat['not whole' if n==-2 else 'whole']+=1
    parts=collections.OrderedDict()
    for l in out.value.decode().splitlines(): q,a,b=l.split('\t'); parts.setdefault(q,[]).append((a[len(R)+1:],b[len(R)+1:]))
    now={i:p for p,i in ids.items()}; bad=None
    stat['runs']+=1
    for p,i in first.items():
        r=p
        for g in parts.values():
            for a,b in g:
                if held(a,r): r=b+r[len(a):]; break
        t=now.get(i)
        if r==t: stat['right']+=1
        elif t is None: stat['gone, stays' if r==p else 'gone, to an empty place' if r not in ids else 'GONE, to another thing']+=1; bad=bad or ('G' if r!=p and r in ids else None)
        elif r==p: stat['not followed'+(' (its place is taken)' if p in ids else '')]+=1; bad=bad or 'N'
        else: stat['WRONG, '+('to another thing' if r in ids else 'to an empty place')]+=1; bad='W'
        if bad and shown[bad]<(4 if bad!='N' else 5) and len(log)<=(4 if LEN[1]<9 else 9):
            shown[bad]+=1; print(f'  {bad} {p}: said at {r}, is at {t} | {"  ".join(log)} | go {list(parts.values())}')
        bad=None
print(mode,seed,dict(stat)); shutil.rmtree(W); os.remove(W+'.list')
# With every move said each thing is found; a list that is cut or changed says nothing
bad={'said':('WRONG','not followed'),'cut':('WRONG','cut, said','changed, said')}.get(mode,('WRONG',))
sys.exit(any(v and k.startswith(bad) for k,v in stat.items()))
