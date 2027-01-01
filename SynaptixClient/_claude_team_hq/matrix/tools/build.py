import json,re,os,collections,glob
S=r'D:\Apps\ClaudeTemp\claude\s\161217845111\scratchpad\matrix'
C=r'D:\Coding Zone\Synaptix_Project\SynaptixClient'
HQ=C+r'\_claude_team_hq'
d=json.load(open(S+r'\data.json'))
L={
1:"1=enter the world after login;6=return to character screen;8=see my character list;10=create a character;12=delete a character;14=choose a character;17=report tutorial progress;22=recover a deleted character;26=ask the server clock",
2:"1=GM: operator chat;2=say (near);3=whisper;5=party chat;6=race chat;7=GM command line;8=race chat (our variant);9=GM: staff whisper;10=map chat on/off;11=map chat;12=race leader chat;13=guild recruit shout;14=council (representation) chat;15=all-chat on/off;16=all chat;17=GM greeting;18=race greeting;19=guild greeting;20=trade chat;99=guild chat;101=whisper to several;104=race leader cry;105=GM notice",
3:"1=enter the map (spawn);3=load character base;5=load bag;7=load mastery (PT);9=load forces;11=load quests;13=load MAU and animus list;30=look at another player's body;37=revive;41=log out;46=load hotbars;49=load macros;54=load own mining machine",
4:"1=walk / run;2=report real position;19=stop;26=return to base portal;28=GM: go to player;31=switch walk and run;32=move info (no-op);33=player info (GM)",
5:"1=attack with weapon;2=attack with skill;3=attack with force;4=attack with MAU;5=attack test;55=siege attack",
7:"2=pick up a loot box;5=throw an item away;7=use a potion;9=equip;11=wear ring, amulet or ammunition;13=take off;15=make an item;17=upgrade with a talic;19=downgrade an upgrade;21=add a bag;26=use a lost-EXP item;28=combine items;30=exchange an item;32=combine (special);35=accept a Hero NPC result;37=use a firecracker;45=check set item;46=use the soccer ball;49=use a detector;51=radar character list;59=use an NPC call item;63=use a recall / teleport item;66=rename character with cash item;75=exchange talic crystals",
8:"1=use a portal;3=bind the return point;9=enter a return gate",
11:"6=choose a class;24=reset the class;26=ask class reset price;28=ask if a class can be chosen;33=PC room reward info",
12:"1=buy from NPC;4=sell to NPC;8=ask shop list;10=change Dalant into gold;11=change gold into Dalant;17=ask limited stock;19=talic recovery list;21=recover PvP cash points;23=PC room coupon",
13:"2=rearrange force list;4=rearrange animus list;6=split a resource stack;8=merge resource stacks;12=split potion slot;14=merge potion slot;16=move an item in the bag;17=put an entry on the link board;18=open PvP ranking;21=change combat mode;22=gesture;25=save window layout;26=select a target;28=release the target;30=block party invites;31=block whispers;32=block trade;35=block guild battle;36=save macros;37=guild ranking (all time);39=guild ranking (week);103=race leader sets the race cry;104=ask the race cry;106=set group target;108=release group target;113=set group map mark;115=council: punish a player;118=council: ask tax rate;120=council: change tax rate;127=set up the UI lock;129=unlock with the UI password;131=change UI lock settings;134=recover the UI password;145=ask logout time",
14:"1=start mining;3=stop mining;9=process ore;11=take ore result;13=finish ore processing;15=guild machine: open;17=guild machine: close;18=guild machine: start;19=guild machine: stop;20=guild machine: choose ore;21=guild machine: take ore;23=guild machine: move ore;24=guild machine: charge battery;26=guild machine: merge;42=own machine: make storage;44=own machine: place;46=own machine: remove;48=own machine: choose ore;50=own machine: insert battery;52=own machine: remove battery;56=own machine: collect ore;61=own machine: open window;63=own machine: close window",
16:"1=invite the target to the party;3=answer a party invite;4=ask to join a party;6=leader answers an applicant;9=leave the party;11=leader removes a member;13=leader disbands the party;15=leader hands over leadership;17=leader locks the party;28=leader changes the loot rule;31=invite by name;34=answer an invite by name",
17:"1=cast a force as buff;4=cast a skill as buff;7=cast a class skill;18=build a guard tower;20=take back a tower;27=lay a trap;34=answer a recall;38=take back a trap;40=recall by force;41=recall by skill;42=recall by class skill;99=throw a skill bullet;102=throw a unit bullet",
18:"1=ask to trade;4=answer a trade request;7=cancel the trade;10=lock my side;13=add an item;16=remove an item;19=set the money;22=confirm the trade",
20:"1=GM: ask an object position",
22:"1=summon animus;3=dismiss animus;5=animus command;7=animus target",
23:"1=buy a MAU frame;3=sell a MAU;5=tune MAU parts;7=repair a MAU;9=fill MAU ammunition;11=fill MAU pack;13=have the MAU delivered;15=return the MAU;17=board the MAU;19=leave the MAU;23=change MAU ammunition",
24:"3=choose a waiting quest;9=take quest reward;10=talk to a quest NPC;11=quest NPC watching;14=quest pass briefing;17=accept an NPC quest;20=ask an NPC's quest list;49=give up a quest",
25:"24=move to own chip map",
26:"1=propose a race vote;5=cast a race vote",
27:"1=found a guild;5=open guild data;6=apply to a guild;10=cancel my application;13=accept or refuse an applicant;16=leave the guild;19=start a guild vote;21=cancel a guild vote;25=vote in the guild;33=ask another guild's info;35=deposit guild money;47=list possible battle guilds;50=guild battle ranking;56=join the guild battle;58=guild battle schedule;62=current battle info;70=take the gravity stone;71=pick up the gravity stone;73=score at the goal;102=rent the guild room;104=enter the guild room;106=leave the guild room;108=ask remaining rent;111=guild honour list;113=set guild honour;115=guild list;118=next honour list;123=guild master manages (propose battle)",
28:"1=enter siege mode;4=leave siege mode",
29:"4=ask billing info",
30:"3=put an item in the auction;9=change auction price;11=take an offer back;23=ask auction tax;30=buy at auction;32=search the auction;34=re-register an offer",
31:"3=open buddy list;8=add a buddy;12=answer a buddy request;15=remove a buddy",
33:"5=renew ship ticket",
34:"1=open a bank (set password);3=open the bank;5=change bank password;7=extend the bank;9=move an item inside the bank;10=split a stack in the bank;12=split potions in the bank;14=deposit / withdraw an item;15=swap bank and bag item;16=merge bank stacks;18=deposit / withdraw money;20=ask password hint;22=answer password hint;24=ask if bank opening is free",
35:"201=open a dark hole;203=enter a dark hole;205=give up the dungeon;207=leave after clearing;210=answer re-entry",
52:"1=race leader SMS",
56:"1=election: ask state;3=apply as race leader candidate;4=vote for race leader;8=query appointment;10=appoint a council member;12=answer an appointment;15=dismiss a council member;16=election info",
57:"1=open cash shop list;3=buy in cash shop",
58:"1=send mail;3=open mailbox;5=read a mail;9=take mail item and money;11=delete mail;14=return mail",
60:"1=enable nuclear control;2=choose nuclear target",
}
LABEL={(m,int(k)):v for m,s in L.items() for k,v in (x.split('=',1) for x in s.split(';'))}
def system(a,b):
    if a==1: return 'character'
    if a==2: return 'chat'
    if a==3: return {30:'other_players',31:'other_players',32:'other_players',37:'combat',39:'other_players',41:'character'}.get(b,'character')
    if a==4: return 'movement_maps'
    if a==5: return 'combat'
    if a==7:
        if b<=6: return 'loot' if b<=4 else 'items'
        if b in(9,10,11,12,13,14): return 'equipment'
        if 15<=b<=20 or b==75: return 'upgrade'
        if 28<=b<=36 or 57<=b<=62: return 'crafting' if b!=59 and b!=60 else 'items'
        if b in(63,64): return 'movement_maps'
        return 'items'
    if a==8: return 'movement_maps'
    if a==11: return 'character'
    if a==12: return {19:'upgrade',20:'upgrade',21:'pvp_council',22:'pvp_council',23:'cash_shop'}.get(b,'npc_shop_bank')
    if a==13:
        if b<=16: return 'items'
        if b in(26,27,29,100,112): return 'combat'
        if b in(28,): return 'combat'
        if b in(106,107,108,109,110,111,113,114): return 'party'
        if b in(37,38,39,40): return 'guild'
        if b in(18,19,20,124,125,126,101,103,104,105,115,116,117,118,119,120,121,122,123): return 'pvp_council'
        return 'character'
    if a==14: return 'mining'
    if a==16: return 'party'
    if a==17:
        if b in(18,19,20,21,27,28,29,30,38,39): return 'towers_traps'
        if 32<=b<=35 or 40<=b<=42: return 'movement_maps'
        if 99<=b<=104: return 'combat'
        return 'skills_buffs'
    return {18:'trade',20:'character',22:'animus',23:'mau',24:'quests',25:'war',26:'pvp_council',27:'guild',28:'siege',29:'character',30:'auction',31:'buddies',33:'movement_maps',34:'bank',35:'dungeons',52:'pvp_council',55:'character',56:'pvp_council',57:'cash_shop',58:'mail',59:'events',60:'war',101:'character',102:'character'}.get(a,'events')
NAMES={'character':'Account and character','movement_maps':'Movement, maps, recall, ship','combat':'Combat, target, death','skills_buffs':'Skills, forces, buffs','loot':'Loot','items':'Items','equipment':'Equipment','upgrade':'Upgrade and talics','crafting':'Crafting','npc_shop_bank':'NPC shop and exchange','bank':'Bank','trade':'Trade','mail':'Mail','auction':'Auction','cash_shop':'Cash shop','chat':'Chat','other_players':'Other players','party':'Party','guild':'Guild and guild battle','buddies':'Buddies','quests':'Quests','mining':'Mining','animus':'Animus','mau':'MAU','siege':'Siege mode','towers_traps':'Towers and traps','pvp_council':'PvP, ranks, Archon, council, votes','war':'Chip War and nuclear','dungeons':'Dungeons','events':'Notices and events'}
_old=system
def system(a,b,way='C'):
    if way=='S':
        m={3:{16:'combat',17:'combat',24:'combat',25:'combat',23:'combat',40:'combat',48:'combat',58:'combat',18:'animus',26:'animus',19:'towers_traps',27:'towers_traps',208:'towers_traps',213:'towers_traps',20:'loot',28:'loot',21:'mau',29:'mau',35:'mau',22:'other_players',33:'other_players',34:'other_players',36:'other_players',61:'other_players',44:'items',60:'items',43:'character',51:'war',52:'war',53:'war',209:'war',210:'war',211:'war',212:'war',55:'mining'},
           11:{10:'pvp_council',11:'pvp_council',15:'pvp_council',30:'party',32:'events',34:'events',36:'events',37:'events'},
           13:{24:'pvp_council',33:'war',34:'war',99:'combat',102:'auction',133:'character',143:'events',144:'events',147:'events',149:'events',150:'events'}}
        if b in m.get(a,{}): return m[a][b]
    return _old(a,b)
MANUAL={(3,1):[2],(3,3):[4],(3,5):[6],(3,7):[8],(3,9):[10],(3,11):[12,57],(3,13):[14,15],(3,46):[45],(3,49):[50],(3,54):[55]}
for c_,l_ in MANUAL.items():
    for s in Ss if 'Ss' in globals() else []: pass
for a_,lst in ((16,range(19,27)),):
    for b_ in lst:
        if b_!=19: d['sends'].setdefault(f'16,{b_}',[['party.rs',923]])
d['sends'].setdefault('16,30',[['informs.rs',107]])
d['handlers']['2,2']=['dispatch_chat_packet','chat_and_gm.rs',328,328]
WIN={'character':'lobby screens; character_window','movement_maps':'portal, map_transition, map_window','combat':'target_frame, death_window','skills_buffs':'skill_force_window, quickbar_window','loot':'world boxes','items':'arsenal_window (no live bag)','equipment':'character_window, gear_slots','chat':'chat_console','party':'party_frame','guild':'guild_roster_window','animus':'animus_window, animus_frame','mail':'post_window','quests':'journal_window','buddies':'none','other_players':'world name plates'}
TEAM={'combat':'T7-4','movement_maps':'T7-4'}
WRONG={(2,5):'client sends party chat as [2,3] (whisper)',(2,99):'client sends guild chat as [2,4] (a server message)',(2,20):'client sends trade chat as [2,13] (guild recruit shout)',(2,1):'send_chat with sub 1 would lack byRaceCode (no UI path)'}
LIVE={(1,1),(1,8),(1,10),(1,12),(1,14),(3,1),(3,3),(3,5),(3,9),(3,37),(4,1),(4,2),(4,19),(8,1),(5,1),(5,2),(5,3),(7,2)}
AUTO={(1,1),(1,6),(1,8),(3,1),(3,3),(3,5),(3,7),(3,9),(3,11),(3,13),(3,46),(3,49),(3,54)}
key=lambda a,b:f'{a},{b}'
rows={(r['t0'],r['t1'],r['dir']):r for r in d['rows']}
Cs=[r for r in d['rows'] if r['dir']=='C']; Ss=[r for r in d['rows'] if r['dir']=='S']
def stem(n):
    n=re.sub(r'_(clzo|zocl|zone|clzn|zocl_udp|udp)$','',n.lower())
    return re.sub(r'(_request|_result|_report|_repart|_inform)','',n).strip('_')
pair={}
byC=collections.defaultdict(list)
for s in Ss:
    a,b=s['t0'],s['t1']; st=stem(s['name'])
    cand=[c for c in Cs if c['t0']==a and stem(c['name'])==st]
    if not cand and re.search('result|answer',s['name']):
        cand=[c for c in Cs if c['t0']==a and b-2<=c['t1']<b]
        cand=cand[-1:]
    if cand: byC[(a,cand[0]['t1'])].append(s); pair[(a,b)]=cand[0]['t1']
for c_,l_ in MANUAL.items():
    for s in Ss:
        if s['t0']==c_[0] and s['t1'] in l_ and (s['t0'],s['t1']) not in pair: byC[c_].append(s); pair[(s['t0'],s['t1'])]=c_[1]
evsig=d['ev_sig']; su=d['sig_users']
def consumed(evs):
    return any(any(su.get(sig) for sig in evsig.get(e,[])) for e in evs)
CORE_S={(1,2),(1,9),(1,11),(1,13),(1,15),(3,2),(3,4),(3,6),(3,10)}
def s_state(a,b):
    r=rows[(a,b,'S')]
    if r['server'].startswith('not sent'): return 'server does not send'
    ops=d['op_ev'].get(key(a,b))
    if ops:
        evs=[e for x in ops for e in x[2]]
        if any(x[0]=='items.rs' for x in ops): return 'wired'
        if any(x[0]=='actors.rs' for x in ops): return 'wired'
        if consumed(evs) or (a,b) in CORE_S: return 'wired'
        return 'decoded'
    if (a,b) in CORE_S: return 'wired'
    if a in(27,31,24,18): return 'decoded'
    return 'missing'
def s_client(a,b):
    ops=d['op_ev'].get(key(a,b))
    if ops:
        x=ops[0]; return f'{x[0]}:{x[1]}'+(f' {"/".join(x[2])}' if x[2] else '')
    if a in(27,31,24,18): return 'generic event (code only)'
    if a==16: return 'dropped by `(PARTY,_)`'
    return '-'
def site(a,b):
    v=d['sends'].get(key(a,b))
    return f'{v[0][0]}:{v[0][1]}' if v else 'site not found'
def c_row(r):
    a,b=r['t0'],r['t1']; k=key(a,b)
    h=d['handlers'].get(k)
    hs=f'`[{a},{b}]` {h[0]} {h[1]}:{h[2]}' if h else f'`[{a},{b}]` not handled by server'
    funcs=d['op_func'].get(k,[]); build=d['cli_build'].get(k,[])
    if a==2 and b in(2,3,6,7,11,99):
        funcs={3:['send_whisper'],99:['send_guild_chat']}.get(b,['send_chat'])
    if a==2 and b==8: funcs=['send_chat']
    if a==2 and b==12: funcs=[]
    users=sorted({u for f in funcs for u in d['func_users'].get(f,{}).get('users',[])})
    if a==2 and b in(2,6,7,8,11): users=['ui/windows/chat_console.gd']
    if a==2 and b==99: users=[]
    resp=byC.get((a,b),[])
    rs=[s_state(a,s['t1']) for s in resp]
    if (a,b) in WRONG: st='decoded, WRONG'
    elif (a,b) in LIVE: st='live'
    elif (a,b) in AUTO: st='wired' if not resp or 'wired' in rs else ('decoded' if 'decoded' in rs else 'missing')
    elif not funcs and not build: st='missing'
    elif not users: st='decoded'
    elif resp and not any(x=='wired' for x in rs) and a!=2: st='decoded'
    else: st='wired'
    if not h: st='missing'
    cl=[]
    if funcs: cl.append('bridge '+'/'.join(funcs[:2]))
    elif build: cl.append(build[0].split(' (')[0]+' (no bridge)' if (a,b) not in AUTO else 'built by bridge')
    else: cl.append('none')
    if users: cl.append('used by '+', '.join(u.split('/')[-1] for u in users[:2]))
    if resp: cl.append('answers: '+', '.join(f'[{a},{s["t1"]}] {s_state(a,s["t1"])}' for s in resp[:4]))
    wait=[]
    if (a,b) in WRONG: wait.append(WRONG[(a,b)])
    if not h: wait.append('Track 8')
    if any(x=='server does not send' for x in rs): wait.append('Track 8 for an unsent answer')
    return st,[NAMES[system(a,b)],LABEL.get((a,b),r['name']),'N '+r['n'],hs,'; '.join(cl),WIN.get(system(a,b),'none yet'),'not inventoried',st,'none','; '.join(wait) or '-']
HEAD='| System | Action | Native source | Server handler and packet | Client decode/send | Window or HUD | Icon, sound, effect | State | Test | Waits for |\n|---|---|---|---|---|---|---|---|---|---|\n'
per=collections.defaultdict(list); ev=collections.defaultdict(list)
cnt=collections.defaultdict(collections.Counter); scnt=collections.defaultdict(collections.Counter)
for r in Cs:
    sysk=system(r['t0'],r['t1']); st,row=c_row(r); cnt[sysk][st]+=1
    per[sysk].append('| '+' | '.join(x.replace('|','/') for x in row)+' |')
for r in Ss:
    a,b=r['t0'],r['t1']
    if (a,b) in pair: continue
    sysk=system(a,b,'S'); st=s_state(a,b); scnt[sysk][st]+=1
    nm=re.sub(r'_(zocl|clzo|zone|udp)$','',r['name'].strip('_')).strip('_').replace('_',' ')
    ev[sysk].append(f'| `[{a},{b}]` {nm} | N {r["n"]} | {site(a,b)} | {s_client(a,b)} | {st} |')
os.makedirs(HQ+r'\matrix',exist_ok=True)
for k,n in NAMES.items():
    if not per[k] and not ev[k]: continue
    with open(HQ+rf'\matrix\{k}.md','w',encoding='utf-8') as f:
        f.write(f'# {n}\n\nGenerated from the code on 1 January 2027 by [T7-4]. Index: `../SYSTEM_MATRIX.md`.\n\n## Player actions (one row per client request)\n\n')
        f.write(HEAD+'\n'.join(per[k])+'\n' if per[k] else 'No client request in this group.\n')
        if ev[k]:
            f.write('\n## Server messages that are not the direct answer of one request\n\n| Message | Native source | Server site | Client | State |\n|---|---|---|---|---|\n'+'\n'.join(ev[k])+'\n')
states=['missing','decoded','decoded, WRONG','wired','tested','live','server does not send']
tot=collections.Counter(); stot=collections.Counter()
lines=['| System | File | Actions | '+' | '.join(states[:6])+' | Server-only messages | of which missing |','|---|---|'+'---|'*9]
for k,n in NAMES.items():
    if not per[k] and not ev[k]: continue
    tot+=cnt[k]; stot+=scnt[k]
    lines.append(f'| {n} | `matrix/{k}.md` | {len(per[k])} | '+' | '.join(str(cnt[k][s]) for s in states[:6])+f' | {len(ev[k])} | {scnt[k]["missing"]} |')
lines.append(f'| **Total** | | **{sum(tot.values())}** | '+' | '.join(f'**{tot[s]}**' for s in states[:6])+f' | **{sum(stot.values())}** | **{stot["missing"]}** |')
allS=collections.Counter(s_state(r['t0'],r['t1']) for r in Ss)
json.dump(dict(table='\n'.join(lines),allS=allS,paired=len(pair),stot=stot,tot=tot),open(S+r'\sum.json','w'))
print('\n'.join(lines)); print('all S',dict(allS),'paired',len(pair),'server-only',dict(stot))
