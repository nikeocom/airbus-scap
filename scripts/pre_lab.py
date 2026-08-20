#!/usr/bin/env python3
"""Lab: parse OCTOPUS .pre neural bank and probe inference conventions."""
import math, re, sys, itertools

def parse_pre(path):
    data = open(path,'rb').read().decode('latin1')
    lines = data.split('\r\n')
    def is_int_line(l):
        t=l.split()
        return len(t)>=1 and all(re.fullmatch(r'-?\d+',x) for x in t)
    def is_2float(l):
        t=l.split()
        return len(t)==2 and all(('.' in x or 'E' in x) for x in t)
    def is_1float(l):
        t=l.split()
        return len(t)==1 and ('.' in t[0] or 'E' in t[0])
    N=len(lines)
    header = dict(fmt=int(lines[0]), cksum=lines[1].strip(), acid=lines[2].strip())
    nets=[]; groups=[]; cur=[]
    i=66
    while i<N:
        l=lines[i]
        if is_int_line(l):
            if len(l.split())==1:
                j=i+1; c=0
                while j<N and is_2float(lines[j]): j+=1; c+=1
                if c>=4 and j+2<N and is_1float(lines[j]) and is_int_line(lines[j+1]) and is_int_line(lines[j+2]):
                    nl=int(lines[j+1]); topo=[int(x) for x in lines[j+2].split()]
                    if len(topo)==nl and nl>=2:
                        ranges=[tuple(map(float,lines[k].split())) for k in range(i+1,j)]
                        nets.append(dict(id=int(l), ranges=ranges, tol=float(lines[j]), topo=topo))
                        if cur: groups.append(dict(first=len(nets)-1, meta=cur)); cur=[]
                        i=j+3
                        continue
            cur.append([int(x) for x in l.split()]); i+=1; continue
        break
    # weights
    w=[]
    for j in range(i,N):
        w.extend(float(x) for x in lines[j].split())
    pos=0
    for n in nets:
        t=n['topo']; need=sum((a+1)*b for a,b in zip(t,t[1:]))
        n['w']=w[pos:pos+need]; pos+=need
    assert pos==len(w), (pos,len(w))
    return header, groups, nets

def evaluate(net, x, act='tanh', norm='pm1', bias='last', last_linear=True, outnorm=None):
    topo=net['topo']; nin=topo[0]
    rin=net['ranges'][:nin]
    rout=net['ranges'][nin]
    if outnorm: rout=outnorm
    def nrm(v,lo,hi):
        if hi==lo: return 0.0
        t=(v-lo)/(hi-lo)
        return 2*t-1 if norm=='pm1' else t
    a=[nrm(v,lo,hi) for v,(lo,hi) in zip(x,rin)]
    W=net['w']; pos=0
    f = math.tanh if act=='tanh' else (lambda z: 1.0/(1.0+math.exp(-max(-60,min(60,z)))))
    for li,(ni,no) in enumerate(zip(topo,topo[1:])):
        out=[]
        for k in range(no):
            ws=W[pos:pos+ni+1]; pos+=ni+1
            if bias=='last':
                z=sum(wi*ai for wi,ai in zip(ws[:ni],a))+ws[ni]
            else:
                z=ws[0]+sum(wi*ai for wi,ai in zip(ws[1:],a))
            islast = (li==len(topo)-2)
            out.append(z if (islast and last_linear) else f(z))
        a=out
    y=a[0]
    lo,hi=rout
    if norm=='pm1':
        return lo+(y+1)/2*(hi-lo)
    return lo+y*(hi-lo)

if __name__=='__main__':
    header, groups, nets = parse_pre('Data/xe214g02.pre')
    print(header, "nets:", len(nets), "groups:", len(groups))
