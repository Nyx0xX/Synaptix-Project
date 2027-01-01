import re,json,os,glob,collections
R=r'D:\Coding Zone\Synaptix_Project'
Z=R+r'\SynaptixZoneServer'; C=R+r'\SynaptixClient'
S=r'D:\Apps\ClaudeTemp\claude\s\161217845111\scratchpad\matrix'
read=lambda p:open(p,encoding='utf-8-sig',errors='replace').read()
# 1 contract rows
rows=[];grp={}
for line in read(Z+r'\docs\contract\PACKETS.md').splitlines():
    m=re.match(r'## (\d+): (.*)',line)
    if m: grp[int(m[1])]=m[2]
    m=re.match(r'\| `\[(\d+), (\d+)\]` \| (C→S|S→C) \| `([^`]*)` \| ([^|]*)\| (.*) \| ([^|]*) \| ([^|]*) \|\s*$',line)
    if m: rows.append(dict(t0=int(m[1]),t1=int(m[2]),dir='C' if m[3]=='C→S' else 'S',name=m[4],size=m[5].strip(),fields=m[6].strip(),server=m[7].strip(),n=m[8].strip()))
# 2 server sources (non-test)
srv={}
for p in glob.glob(Z+r'\crates\zs-sim\src\*.rs'):
    b=os.path.basename(p)
    if b.endswith('_tests.rs') or b in('test_support.rs','soak_m10.rs'): continue
    t=read(p)
    cut=t.find('#[cfg(test)]\nmod tests')
    srv[b]=t[:cut] if cut>0 else t
fndef={}
for f,t in srv.items():
    for i,l in enumerate(t.split('\n'),1):
        m=re.match(r'\s*(?:pub(?:\(crate\))? )?fn (\w+)',l)
        if m: fndef.setdefault(m[1],(f,i))
def dispatch(file,start_pat):
    L=srv[file].split('\n'); out={}
    s=next(i for i,l in enumerate(L) if start_pat in l)
    ind=len(L[s])-len(L[s].lstrip())
    i=s+1; cur=None; body=[]
    arms=[]
    while i<len(L):
        l=L[i]
        if l.startswith(' '*ind+'}'): break
        if len(l)-len(l.lstrip())==ind+4 and '=>' in l or (len(l)-len(l.lstrip())==ind+4 and l.lstrip().startswith(('(','|'))):
            arms.append([i+1,l])
        elif arms: arms[-1][1]+='\n'+l
        i+=1
    return arms
arms=dispatch('lobby_and_spawn.rs','match (frame.type0, frame.type1) {')
def handler_of(body,file,line):
    for m in re.finditer(r'(?:self\.|Self::|crate::\w+::)(\w+)\s*\(',body):
        n=m[1]
        if n in('send_to',) or n.startswith('close_'): continue
        if n in fndef: return n,fndef[n]
    return '(inline)',(file,line)
handlers={};odd=[]
def expand(pat):
    out=[]
    for m in re.finditer(r'\((\d+),\s*([^)]*)\)',pat):
        a=int(m[1]); s=m[2].strip()
        for part in s.split('|'):
            part=part.strip()
            r=re.match(r'(?:\w+ @ )?\(?(\d+)\s*\.\.=\s*(\d+)\)?$',part)
            if r: out+= [(a,x) for x in range(int(r[1]),int(r[2])+1)]
            elif part.isdigit(): out.append((a,int(part)))
            else: out.append((a,'*'))
    return out
for line,text in arms:
    pat,_,body=text.partition('=>')
    ks=expand(pat)
    if not ks: odd.append(text[:80]);continue
    for k in ks:
        handlers[k]=handler_of(body,'lobby_and_spawn.rs',line)+(line,)
# pre-match
handlers[(1,1)]=('handle_enter_world_request',fndef['handle_enter_world_request'],0)
# sub dispatchers  (major,'*') -> function with match on sub
for (a,b),(n,(f,ln),al) in list(handlers.items()):
    if b=='*':
        L=srv[f].split('\n')
        depth=0;i=ln-1;started=False;blk=[]
        while i<len(L):
            depth+=L[i].count('{')-L[i].count('}')
            if '{' in L[i]: started=True
            blk.append((i+1,L[i]))
            if started and depth<=0: break
            i+=1
        for j,(no,l) in enumerate(blk):
            m=re.match(r'\s*((?:\d+(?:\s*\.\.=\s*\d+)?)(?:\s*\|\s*\d+(?:\s*\.\.=\s*\d+)?)*)(?:\s+if [^{]*?)?\s*=>\s*(?:[^\n]*)',l)
            if m:
                body=' '.join(x for _,x in blk[j:j+6]).split('=>',1)[1]
                h=handler_of(body,f,no)
                for part in m[1].split('|'):
                    r=part.split('..=')
                    for x in range(int(r[0]),int(r[-1])+1): handlers[(a,x)]=h+(no,)

consts={}
for f,t in srv.items():
    for m in re.finditer(r'const (MSG_TYPE\w*|MSG_\w+): u8 = (\d+);',t): consts[m[1]]=int(m[2])
for p in glob.glob(Z+r'\crates\zs-protocol\src\**\*.rs',recursive=True):
    for m in re.finditer(r'const (MSG_TYPE\w*|MSG_\w+): u8 = (\d+);',read(p)): consts[m[1]]=int(m[2])
# guild and minor dispatchers
def find_line(file,pos): return srv[file].count('\n',0,pos)+1
g=srv['guild.rs']; s=g.index('pub(crate) fn guild_request'); e=g.index('unknown guild request',s)
gm=consts.get('MSG_TYPE_GUILD',27)
for m in re.finditer(r'^\s+(\d+) => ([^\n]*)',g[s:e],re.M):
    ln=find_line('guild.rs',s+m.start()+1); handlers[(gm,int(m[1]))]=handler_of(m[2],'guild.rs',ln)+(ln,)
mr=srv['minor_requests.rs']; s=mr.index('pub(crate) fn minor_request'); e=mr.index('_ => return false',s)
for m in re.finditer(r'^\s+\((\d+), (\d+)\) => ([^\n]*)',mr[s:e],re.M):
    ln=find_line('minor_requests.rs',s+m.start()+1); handlers[(int(m[1]),int(m[2]))]=handler_of(m[3],'minor_requests.rs',ln)+(ln,)
handlers_extra=1
e_=srv['patriarch.rs']
for mn in(1,3,4,8,10,12,15,16):
    i=e_.index('fn election_request'); ln=e_.count('\n',0,i)+1; handlers[(56,mn)]=('election_request',('patriarch.rs',ln),ln)
i_=srv['lobby_and_spawn.rs']
for pat_,mins_,name_,file_ in((r'(14, minor @ (15',[15,17,18,19,20,21,23,24,26],'automine_request','automine.rs'),):
    for mn in mins_: handlers[(14,mn)]=(name_,fndef[name_],i_.count('\n',0,i_.index(pat_))+1)
for mn in range(42,64): handlers[(14,mn)]=('personal_automine_request',fndef['personal_automine_request'],919)
handlers[(13,37)]=('[13,37] guild rank',('guild.rs',1638),1638)
# 3 server sends
sends=collections.defaultdict(list)
for f,t in srv.items():
    for m in re.finditer(r'(?:RfFrame::new|\bframe|informs?\w*)\(\s*(\d+|MSG_\w+)\s*,\s*(\d+)\s*[,)]',t):
        a=consts.get(m[1]) if m[1].startswith('M') else int(m[1])
        if a is not None: sends[(a,int(m[2]))].append((f,t.count('\n',0,m.start())+1))
for r in rows:
    k=(r['t0'],r['t1'])
    if r['dir']=='S' and k not in sends and r['name'].startswith('_'):
        for f,t in srv.items():
            i=t.find(r['name']+' {')
            if i<0: i=t.find(r['name']+'::')
            if i<0:
                m_=re.search(r'\b'+r['name']+r'\b',t); i=m_.start() if m_ else -1
            if i>=0: sends[k].append((f,t.count('\n',0,i)+1)); break
for p in glob.glob(Z+r'\crates\zs-protocol\src\**\*.rs',recursive=True):
    t=read(p)
    for m in re.finditer(r'(?:RfFrame::new|\bframe)\(\s*(\d+|MSG_\w+)\s*,\s*(\d+)\s*[,)]',t):
        a=consts.get(m[1]) if m[1].startswith('M') else int(m[1])
        if a is not None: sends[(a,int(m[2]))].append((os.path.basename(p),t.count('\n',0,m.start())+1))
# 4 client
P=C+r'\gdext\crates\synaptix-protocol\src'
pk=read(P+r'\packets.rs'); ad=read(P+r'\adapter.rs'); it=read(P+r'\items.rs'); ac=read(P+r'\actors.rs')
mt={m[1]:int(m[2]) for m in re.finditer(r'pub const (\w+): u8 = (\d+);',pk[pk.find('pub mod msg_type'):pk.find('}',pk.find('pub mod msg_type'))])}
def num(x): 
    x=x.replace('packets::','').replace('msg_type::','').strip()
    return int(x) if x.isdigit() else mt.get(x)
def fn_bodies(t):
    out={}
    ms=list(re.finditer(r'^\s*(?:pub(?:\(crate\))? )?fn (\w+)',t,re.M))
    for i,m in enumerate(ms):
        out[m[1]]=(t[m.start():ms[i+1].start() if i+1<len(ms) else len(t)],t.count('\n',0,m.start())+1)
    return out
builders={}  # fn -> set ops
allfn={}
for name,t in(('packets.rs',pk),('adapter.rs',ad),('items.rs',it),('actors.rs',ac)):
    for fn,(b,ln) in fn_bodies(t).items():
        allfn.setdefault(fn,(name,b,ln))
NEW=r'WireMessage::new\(\s*([\w:]+)\s*,\s*(\d+)'
def ops_in(body,depth=0,seen=()):
    o={(num(m[1]),int(m[2])) for m in re.finditer(NEW,body) if num(m[1]) is not None}
    if depth<3:
        for m in re.finditer(r'\b((?:build|send|queue|request|pc)_?\w*)\s*\(',body):
            f=m[1]
            if f in allfn and f not in seen and (f.startswith('build') ):
                o|=ops_in(allfn[f][1],depth+1,seen+(f,))
    return o
cli_build=collections.defaultdict(list)
for fn,(file,body,ln) in allfn.items():
    if fn.startswith('build_'):
        for k in ops_in(body): cli_build[k].append(f'{fn} ({file}:{ln})')
# commands -> ops
cmd_ops={}
ms=list(re.finditer(r'^( {12,16})ClientCommand::(\w+)',ad,re.M))
for i,m in enumerate(ms):
    ind=len(m[1]); start=m.start()
    nx=re.compile(r'^ {0,%d}(ClientCommand::\w+|\}\n)'%ind,re.M).search(ad,m.end())
    body=ad[start:nx.start() if nx else start+1500]
    o=ops_in(body)
    for x in re.finditer(r'self\.(\w+)\(',body):
        if x[1] in allfn: o|=ops_in(allfn[x[1]][1])
    cmd_ops.setdefault(m[2],set()).update(o)
lib=read(C+r'\gdext\crates\synaptix-gdext\src\lib.rs')
funcs={}
for m in re.finditer(r'#\[func\]\s*(?:pub )?fn (\w+)',lib):
    nx=lib.find('#[func]',m.end()); body=lib[m.end():nx if nx>0 else len(lib)]
    o=set()
    for c in re.findall(r'ClientCommand::(\w+)',body): o|=cmd_ops.get(c,set())
    funcs[m[1]]=o
op_func=collections.defaultdict(list)
for f,o in funcs.items():
    for k in o: op_func[k].append(f)
# decoders: match arms in adapter/items/actors
op_ev=collections.defaultdict(list); 
for name,t in(('adapter.rs',ad),('items.rs',it),('actors.rs',ac)):
    t2=t[:t.find('#[cfg(test)]')] if '#[cfg(test)]' in t else t
    ms=list(re.finditer(r'^(\s+)\(([\w:]+),\s*([\d| .=]+)\)([^\n]*?)=>',t2,re.M))
    for i,m in enumerate(ms):
        a=num(m[2]); 
        if a is None: continue
        end=ms[i+1].start() if i+1<len(ms) else m.end()+800
        body=t2[m.end():min(end,m.end()+2500)]
        evs=re.findall(r'NetworkEvent::(\w+)',body)
        evs=[e for e in evs if e!='ProtocolWarning']
        ln=t2.count('\n',0,m.start())+1
        for part in m[3].split('|'):
            r=part.split('..=')
            for x in range(int(r[0]),int(r[-1])+1):
                op_ev[(a,x)].append((name,ln,sorted(set(evs))))
# 5 scripts
gd={os.path.relpath(p,C+r'\godot\scripts').replace('\\','/'):read(p) for p in glob.glob(C+r'\godot\scripts\**\*.gd',recursive=True)}
cs=gd['core/client_session.gd']
ev_sig={}
parts=re.split(r'(?=ev\.has\("\w+"\))',cs)
for seg in parts:
    m=re.match(r'ev\.has\("(\w+)"\)',seg)
    if m: ev_sig[m[1]]=sorted(set(re.findall(r'(\w+)\.emit\(',seg.split('\nfunc ')[0])))
sig_users={}
for sigs in ev_sig.values():
    for s in sigs:
        sig_users[s]=sorted(f for f,t in gd.items() if re.search(r'\b'+s+r'\.connect\(',t))
# wrappers in client_session
wr={}
for fn,(b,ln) in {m[1]:(None,0) for m in re.finditer(r'^func (\w+)',cs,re.M)}.items(): pass
ms=list(re.finditer(r'^(?:static )?func (\w+)',cs,re.M))
for i,m in enumerate(ms):
    body=cs[m.start():ms[i+1].start() if i+1<len(ms) else len(cs)]
    for f in funcs:
        if re.search(r'["\.&]'+f+r'\b',body): wr.setdefault(f,[]).append(m[1])
func_users={}
for f in funcs:
    users=set()
    for file,t in gd.items():
        if file!='core/client_session.gd' and re.search(r'["\.&]'+f+r'\b',t): users.add(file)
    for w in wr.get(f,[]):
        for file,t in gd.items():
            if file!='core/client_session.gd' and re.search(r'ClientSession\.'+w+r'\b|session\.'+w+r'\b|["&]'+w+r'"',t): users.add(file)
    func_users[f]=dict(wrappers=wr.get(f,[]),users=sorted(users))
K=lambda d:{f'{a},{b}':v for (a,b),v in d.items()}
json.dump(dict(rows=rows,grp=grp,handlers=K({k:(v[0],v[1][0],v[1][1],v[2]) for k,v in handlers.items() if k[1]!='*'}),
 sends=K(sends),cli_build=K(cli_build),op_func=K(op_func),op_ev=K(op_ev),ev_sig=ev_sig,sig_users=sig_users,func_users=func_users,
 funcs=K({}) ,func_ops={f:sorted(map(list,o)) for f,o in funcs.items()}),open(S+r'\data.json','w'),indent=0)
C_=[r for r in rows if r['dir']=='C']; Sx=[r for r in rows if r['dir']=='S']
print('rows',len(rows),'C',len(C_),'S',len(Sx))
print('server status C',collections.Counter(r['server'] for r in C_))
print('server status S',collections.Counter(r['server'] for r in Sx))
print('handlers',len(handlers),'C without handler',[(r['t0'],r['t1']) for r in C_ if (r['t0'],r['t1']) not in handlers][:60])
print('S without send site',sum((r['t0'],r['t1']) not in sends for r in Sx))
print('client build ops',len(cli_build),'func ops',len(op_func),'decoded ops',len(op_ev),'events',len(ev_sig),'funcs',len(funcs))
print('funcs with ops',sum(1 for o in funcs.values() if o),'odd',odd[:5])
