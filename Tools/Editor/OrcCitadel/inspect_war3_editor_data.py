"""Read selected editor definitions from the authorized local installation; never executes War3."""
import sys,json,hashlib,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'Intermediate/Tools/War3Research'))
import mpyq
BASE=Path('C:/Warcraft3/Warcraft3')
OUT=ROOT/'Saved/War3EditorResearch';OUT.mkdir(parents=True,exist_ok=True)
names=['UI\\TriggerData.txt','UI\\TriggerStrings.txt','UI\\WorldEditData.txt','Units\\UnitMetaData.slk','Units\\AbilityMetaData.slk','Scripts\\common.j','Scripts\\Blizzard.j']
result={'mode':'static-local-read-only','archives':[],'members':[],'limitations':[]}
for filename in ['War3Patch.mpq','War3x.mpq','war3.mpq']:
 path=BASE/filename
 try:
  mpq=mpyq.MPQArchive(str(path),listfile=False)
  result['archives'].append({'path':str(path),'header':mpq.header})
 except Exception as e:
  result['limitations'].append({'archive':filename,'error':str(e)});continue
 for name in names:
  if any(x['member']==name for x in result['members']):continue
  try:
   data=mpq.read_file(name)
   if data is None:continue
   dst=OUT/(name.replace('\\','__'))
   dst.write_bytes(data)
   result['members'].append({'archive':filename,'member':name,'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'output':str(dst)})
  except Exception as e:result['limitations'].append({'archive':filename,'member':name,'error':str(e)})
(OUT/'inventory.json').write_text(json.dumps(result,ensure_ascii=False,indent=2,default=str),encoding='utf-8')
print(json.dumps(result,ensure_ascii=False,default=str))
