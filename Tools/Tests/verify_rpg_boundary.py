"""Static responsibility gate: the generic runtime must not contain example quest IDs."""
from pathlib import Path
root=Path(__file__).resolve().parents[2]
runtime=root/'Plugins/AkUGCCore/Source/AkUGCCore/Private/Rpg/AkUGCRpgRuntime.cpp'
text=runtime.read_text(encoding='utf-8')
for identifier in ['quest_state','quest_giver','wolf_1','wolf_2','wolf_3','token','gold']:
 assert ('TEXT("'+identifier+'")') not in text, 'Example mechanism leaked into runtime: '+identifier
assert 'EAkUGCRpgEventType' in text
print('RPG responsibility gate passed: generic runtime contains no example quest identifiers.')
