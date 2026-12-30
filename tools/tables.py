"""Convert 1.17.2's tables to the server's JSON, using the game's own field numbers."""
import sys, os; sys.path.insert(0, os.path.join(os.environ.get('UNITE_ROOT') or os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')), 'tools')); import paths as _P
import re
import sys,re,json,struct,shutil,dataclasses
from pathlib import Path
S=Path(_P.R+'server/src'); O=Path(_P.S+'src/SpiritUnite.Core/Databin/Tables')
sys.path.insert(0,str(S/'tools')); import convert_databins as c
M={m[1]:{int(f[4]):(f[3],f[2].replace('SpiritUnite.',''),bool(f[1])) for f in re.finditer(r'^\s*(repeated )?(?:optional )?([\w.]+) (\w+) = (\d+)',m[2],re.M)} for m in re.finditer(r'^message (\w+) \{([^}]*)',open(S/c.DEFAULT_PROTO,encoding='utf8').read(),re.M)}; M.update({m:{int(n):f for n,f in v.items()} for m,v in json.load(open(_P.R+'tools/table-fields.json')).items()}); nz=lambda n:n.replace('_','').lower()
OTHER={m:{'StartTime':'RewardStartTime','EndTime':'RewardFinishTime'} for m in('pbReward_Pool','pbBadgeReward_Pool')}   # fields 1.26 renamed: {message: {1.26 name: 1.17.2 name}}
def remap(msg,f):
    b={nz(v[0]):(i,v) for i,v in M.get(msg,{}).items()}; r={}; lost=[]
    for n,x in f.items():
        g=b.get(nz(x.name)) or b.get(nz(OTHER.get(msg,{}).get(x.name,'')))
        if not g: lost.append(x.name); continue
        r[g[0]]=c.Field(x.name,x.type if g[1][1] not in('int32','int64','string','uint32','uint64') else g[1][1] if (g[1][1]=='string')!=(x.type=='string') else x.type,x.repeated or g[1][2])
    if lost: print('  ',msg,'has no',lost)
    return r
c.SERVER_FIELD_SUBSETS['pbActivity_Base'][-1]=c.Field('SpecialResID','int32')   # the coin an event pass counts its points in (matched by name below)
c.SERVER_FIELD_SUBSETS['pbActivity_Base'][-2]=c.Field('SpecialResNum','int32'); c.SERVER_FIELD_SUBSETS['pbActivity_Base'][-3]=c.Field('Parme','int32',True)   # prices and settings of the mini-games
for d in(c.LUA_ONLY_FIELDS,c.SERVER_FIELD_SUBSETS,c.NESTED_MESSAGE_FIELDS):
    for m in d: n=remap(m,d[m]); d[m].clear(); d[m].update(n)
def fill(old,rows):      # fields the server insists on
    if not old: return
    for k in set.intersection(*(set(r) for r in old)):
        z=next(r[k] for r in old); z=[] if isinstance(z,list) else False if isinstance(z,bool) else 0 if isinstance(z,(int,float)) else '0' if isinstance(z,str) and z.lstrip('-').isdigit() else ''
        for r in rows: r.setdefault(k,z)
    for k in {k for r in old for k in r if isinstance(r[k],list) and r[k] and isinstance(r[k][0],dict)}:
        fill([x for r in old for x in r.get(k,[])],[x for r in rows for x in r.get(k,[])])
P=c.read_proto_messages(S/c.DEFAULT_PROTO); I=Path(_P.R+'probe/tables'); I2=Path(_P.R+'probe/tables2'); done=kept=0
for msg in dict.fromkeys(t.message for t in c.TABLES.values()):
    rows=[];out=S/c.DEFAULT_OUTPUT/f'{msg}.json'; names=c.databins_of(msg)
    if not all((I/f'{n}.bin').is_file() for n in names):
        have=[n for n in names if (I/f'{n}.bin').is_file()]; print('not in 1.17.2, keeping the 1.26 rows:' if not have else 'partly there:',msg,names)
        if not have: shutil.copy(O/out.name,out); kept+=1; continue
        names=have
    try:
        for n in names:
            t=c.TABLES[n]; 
            if t.named_fields is None: t=dataclasses.replace(t)
            fields=dict(c.fields_of(t,P))
            for key,b in c.read_rows((I/f'{n}.bin').read_bytes()):
                r=c.convert_row(b,fields,True); rows.append(c.keep_server_fields(t,r))
        old=json.load(open(O/out.name,encoding='utf8')); done+=1
        fill(old,rows)
        if msg=='pbGlobal_Base':        # settings the server looks up that 1.17.2 does not have yet
            k=next(t.key_field for t in c.TABLES.values() if t.message==msg) or next(x for x in old[0] if x.lower().endswith('id')); h={r.get(k) for r in rows}; rows+=[r for r in old if r.get(k) not in h]; print(msg,'key',k,len(rows))
        c.write_rows(out,rows)
        ok={k for r in old for k in r}; nk={k for r in rows for k in r}
        if ok-nk: print(msg,len(rows),'rows (was',len(old),') missing fields:',sorted(ok-nk))
    except (c.ConversionError,struct.error) as e: print('FAILED',msg,n,e)
for n,msg in(('databin_BattlePassActivityOption','pbBattlePassActivityOption'),('databin_BattlePassActivityReward','pbBattlePassActivityReward')):   # tables 1.26's server never read
    f={k:c.Field(*v) for k,v in M[msg].items()}; rows=[c.convert_row(b,f,True) for _,b in c.read_rows((I/f'{n}.bin').read_bytes())]
    c.write_rows(S/c.DEFAULT_OUTPUT/f'{msg}.json',rows); done+=1; print(msg,len(rows),'rows')
def event_table(n):      # decoded on demand, straight from the game's archive
    p=I2/f'{n}.bin'
    if not p.is_file(): import databin as D; I2.mkdir(parents=True,exist_ok=True); p.write_bytes(D.dec(D.Z.read(f'{D.nh(n.encode())}.bytes'),n))
    return p.read_bytes()
def more_tables():      # Prize Machine ("ball lottery") and Weekly Log-In Bonus: the server had no answer for them
    from luaproto import flds
    def ints(v):
        o=[];x=s=0
        for q in v:
            x|=(q&127)<<s; s+=7
            if q<128: o.append(x); x=s=0
        return o
    def dec(m,b):
        r={n:[] if rep else '' if t=='string' else 0 for n,t,rep in M[m].values()}
        for k,v in flds(b):
            if k not in M[m]: continue
            n,t,rep=M[m][k]; v=v.decode() if t=='string' else dec(t,v) if t in M else ints(v) if rep and not isinstance(v,int) else v
            if rep: r[n]+=v if isinstance(v,list) else [v]
            else: r[n]=v
        return r
    for n,keep in(('BallLotteryAward',('AwardID','AwardResID','AwardResNum','AwardProgressScheme')),('BallLotteryPoolAward',('AwardPoolID','RrefreshIndex','AwardID')),('BallLotteryPoolOpen',('AwardPoolID','PeriodStartTime','PeriodEndTime')),('BallLotteryProgressScheme',('ProgressSchemeID','NeedProgress','AwardProgress')),
                  ('SerialLoginActivity',('ActivityID','MaxWeekReward','NotLoginDecWeek','NotLoginResetWeek')),('SerialLoginReward',('ActivityID','WeekNum','DropID'))):
        rows=[{k:v for k,v in dec('pb'+n,b).items() if k in keep} for _,b in c.read_rows((I/f'databin_{n}.bin').read_bytes())]
        json.dump(rows,open(S/c.DEFAULT_OUTPUT/f'pb{n}.json','w',newline='\n'),indent=1); print('pb'+n,len(rows),'rows')
    for n in('LightChristmasTreeActivity','SnowDrop','SnowLoginReward','SkyCityDraw','MonopolyActivity','MonopolyNode','MonopolyRegion','MonopolyFixedTask','MonopolyRandomTask','MonopolyTaskDifficulty','MonopolyDiscount','MonopolyDiceReset',
              'HeavenTrainActivityReward','ActivityHeavenTrainerRandom','PeriodChallengeHero','PeriodChallengeOption','AdventureInfo','AdventureAchievement','ActivityMultiStage','ScratchCardUseReward','SpecialActivity','Activity_LoginReward','WatchAndWinBigReward','WatchAndWinBigTime'):      # the old events' mini-games (MiniGames.cs)
        rows=[{k:v for k,v in dec('pb'+n,b).items() if not re.search('Icon|Pic|Desc|Tips|Title|Content|Stamp',k)} for _,b in c.read_rows(event_table(f'databin_{n}'))]
        json.dump(rows,open(S/c.DEFAULT_OUTPUT/f'pb{n}.json','w',newline='\n'),indent=1); print('pb'+n,len(rows),'rows',list(rows[0]))
    p=S/c.DEFAULT_OUTPUT/'pbActivity_Base.json'; t=p.read_text(encoding='utf8'); new=re.sub(r'("ActivityParam": )17407\b',r'\g<1>17089',t)      # Assist Crash Course, January 2025: the game's data has no missions for it, so it uses the previous run's (event_tables.py does the same for the game)
    p.write_text(new,encoding='utf8',newline='\n'); print('crash course missions',t!=new or '17089' in t)
sys.path.insert(0,_P.R+'tools'); more_tables(); done+=6
print(done,'converted',kept,'kept from 1.26')
import trim_mini      # the server refuses fields it does not name
import remove_pokemon; remove_pokemon.server(str(S/c.DEFAULT_OUTPUT).replace('\\','/')+'/',str((S/c.DEFAULT_OUTPUT).parent/'Names/en.json'))      # Duraludon is not in this game
