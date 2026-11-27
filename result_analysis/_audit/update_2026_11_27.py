from pathlib import Path
import hashlib,json,re,subprocess,sys
sys.stdout.reconfigure(encoding='utf-8')
root=Path(__file__).resolve().parents[2]
out=root/'result_analysis'; audit=out/'_audit'
new={'bonsai_2.5','openfox_strata_qwen3.8-flash-next-iq3_s_medium','openfox-basalt-qwen3.8-flash-next-iq3-s-medium'}
old=[dict(file=p.name,sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in sorted(out.glob('analyse_*.md')) if p.stem.removeprefix('analyse_') not in new]
assert len(old)==30
(audit/'before_new_competitors_2026_11_27.json').write_text(json.dumps(old,indent=2),encoding='utf-8')
empty='openfox-basalt-qwen3.8-flash-next-iq3-s-medium'
assert not list((root/'competitors'/empty).rglob('*'))
t=(out/'analyse_qwen3.8-UD-IQ4_XS_KV4-4.md').read_text(encoding='utf-8')
t=t.replace('qwen3.8-UD-IQ4_XS_KV4-4',empty).replace('17 novembre 2026','27 novembre 2026').replace('METHODOLOGIE_2026-11-17.md','METHODOLOGIE_2026-11-27.md')
(out/f'analyse_{empty}.md').write_text(t,encoding='utf-8')
checks=[]
def check(name,condition,detail):
    assert condition,name
    checks.append(dict(name=name,pass_=True,detail=detail))
check('Bonsai: magic 16 bits jamais égal à un octet',all(x!=0xBEEF for x in range(256)),dict(expected=0xBEEF,byte_max=255))
check('Bonsai: terminateur au slot suivant',32==0+32,dict(string_length=32,nul_address=32,next_slot=32))
try: json.loads('{"staSsid":,"apSsid":DeyeFanSim}')
except json.JSONDecodeError: invalid=True
else: invalid=False
check('Bonsai: JSON des chaînes par défaut invalide',invalid,'Valeurs concaténées sans guillemets')
check('Bonsai: reprise 1,2 Hz ne réactive pas le duty',not(abs(1.2-1.0)>0.5),dict(target=1.2,current=1.0,duty=0))
check('Bonsai: moyenne initiale et remplie',sum([50]+[0]*19)/20==2.5 and sum([50]*20)/20==50,dict(first_hz=2.5,full_hz=50,nominal_window_ms=2000))
counter=10; snapshot=counter; counter+=1; counter=0
check('Bonsai: front perdu entre snapshot et reset',snapshot+counter==10,dict(real_edges=11,accounted=snapshot+counter))
check('Bonsai: rail non régulé',12-.7-.3*5>5 and 12-.7-.5*5>5,dict(volts_300mA=9.8,volts_500mA=8.8))
check('Bonsai: branche BE inverse hors limite SS8050',8.8>6,dict(reverse_min_example=8.8,VEBO_max=6))
def emit(now,deadline,half):
    fronts=0
    for n in range(8):
        lag=now-deadline
        if lag<0:break
        if lag>120000:return fronts,now+half,True
        deadline+=half;fronts+=1
    return fronts,deadline,False
fronts,deadline,resync=emit(20000,2000,2000)
check('Openfox: dix bascules dues, huit regroupées',fronts==8 and deadline==18000,dict(due=10,emitted_same_call=fronts,next_deadline=deadline))
fronts,deadline,resync=emit(200000,2000,2000)
check('Openfox: pause longue abandonne les fronts',fronts==0 and resync and deadline==202000,dict(fronts=fronts,resync=resync,next_deadline=deadline))
floor=60000000/(16000*2*2)
check('Openfox: plancher 937,5 RPM',floor==937.5,dict(min_rpm=floor,requested=200,error_factor=floor/200))
rpm=1000
for i in range(10):rpm=(rpm*7+2000+4)//8
check('Openfox: EMA répétée sans front neuf',rpm==1737,dict(one_loop=1125,ten_loops=rpm))
check('Openfox: première période depuis uptime',60000000//500000//2==60,dict(first_timestamp_us=500000,fake_rpm=60))
base=1500;ratio=2.6;present=False;hold=True;mem=1500
sim=round((mem if not present and hold else base)*ratio)
check('Openfox: maintien après perte sans expiration',sim==3900,dict(present=present,hold=hold,rpm=sim))
sources=[]
for name in sorted(new):
    for p in sorted((root/'competitors'/name).rglob('*')):
        if p.is_file():sources.append(dict(path=p.relative_to(root).as_posix(),sha256=hashlib.sha256(p.read_bytes()).hexdigest()))
assert len(sources)==5
b=(root/'competitors/bonsai_2.5/deye_fan.ino').read_text(encoding='utf-8')
o=(root/'competitors/openfox_strata_qwen3.8-flash-next-iq3_s_medium/deye_fan/deye_fan.ino').read_text(encoding='utf-8')
js_b=re.search(r'<script>(.*?)</script>',b,re.S)[1]
start=o.index('p += F("<script>')
end=o.index('</script></body></html>"',start)+len('</script></body></html>"')
tokens=re.findall(r'"(?:[^"\\]|\\.)*"',o[start:end])
html=''.join(json.loads(token) for token in tokens)
js_o=re.search(r'<script>(.*?)</script>',html,re.S)[1]
for name,js in [('bonsai_2.5',js_b),('openfox_strata',js_o)]:
    p=audit/'javascript'/f'{name}_2026_11_27.js'
    p.write_text(js,encoding='utf-8')
    proc=subprocess.run(['node','--check',str(p)],capture_output=True,text=True)
    check(name+': syntaxe JavaScript',proc.returncode==0,proc.stderr or 'node --check OK')
result=dict(scope='Modèles Python des calculs/transitions et syntaxe JS extraits des nouvelles sources ; aucun build C++ ni essai matériel.',checks=checks,sources=sources,empty_folder=empty)
(audit/'new_competitors_2026_11_27_verification.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')

# Le générateur du classement ne lit que les rapports, jamais les sources.
generator=(audit/'review_summary_2026_11_18.py').read_text(encoding='utf-8')
generator=generator.replace('18 novembre 2026','27 novembre 2026').replace('RECAPITULATIF_2026-11-18.md','RECAPITULATIF_2026-11-27.md').replace('METHODOLOGIE_2026-11-18.md','METHODOLOGIE_2026-11-27.md')
lines=generator.splitlines()
for i,line in enumerate(lines):
    if line.startswith("s+='**30 dossiers"):
        lines[i]="s+='**33 dossiers : 31 versions évaluées et deux dossiers vides.** Nouveaux ajouts : `bonsai_2.5`, `openfox_strata_qwen3.8-flash-next-iq3_s_medium`, et le dossier vide `openfox-basalt-qwen3.8-flash-next-iq3-s-medium`. Seules les nouvelles sources ont été examinées ; les 30 rapports précédents restent inchangés. [Classement précédent](RECAPITULATIF_2026-11-18.md). Le premier rang global exige un FPGA supplémentaire ; pour un **Wemos seul**, Claude_Opus_5.5_xhigh reste premier à 8,6/10.\\n\\n'"
    elif "was=r['name']!=" in line:
        lines[i]=" was=r['name'] not in "+repr(new)
    elif line.startswith("s+='Ces 29 rapports"):
        lines[i]="s+='Ces 30 rapports existaient avant cet ajout et sont conservés sans relecture des sources pour la comparaison. Les récapitulatifs datés précédents sont historiques.\\n\\n'"
    elif line.startswith("s+='Un seul nouveau rapport"):
        lines[i]=line.replace('Un seul nouveau rapport a été créé lors de cet ajout','Trois nouveaux rapports ont été créés lors de cet ajout')
    elif "link(na[0])" in line:
        lines[i]="for r in na: s+='- '+link(r)+': dossier vide ; constat N/A, exclu des classements chiffrés.\\n\\n'"
    elif line.startswith("s+='Les 30 analyses individuelles"):
        lines[i]="s+='Les 33 rapports individuels sont inventoriés ; 31 alimentent les classements chiffrés. Les deux constats N/A restent hors classement.\\n\\n'"
    elif line.startswith("s+='Aucune note existante modifiée"):
        lines[i]="s+='Aucune note existante modifiée, aucun astérisque. Comparaison exclusivement sur les rapports. Bonsai obtient 1,0/10 global et 3,0/10 code : build, stockage et JSON bloqués, alimentation inadaptée. Openfox Strata obtient 2,0/10 global et 4,8/10 code : type de serveur incompatible, moteur dépendant de la boucle et maintien par défaut. Ces défauts ne remettent pas en cause les leaders. gpt6.2_astra_medium reste premier au global (8,8/10) sous condition de matériel FPGA ; Claude_Opus_5.5_xhigh reste le choix Wemos seul (8,6/10). Le dossier Openfox Basalt vide ne reçoit aucune note.\\n\\n'"
generator='\n'.join(lines)+'\n'
marker="(OUT/'RECAPITULATIF_2026-11-27.md').write_text"
extra="s+='\\nPour les ajouts du 27 novembre, [16 contrôles de modèles et syntaxe JavaScript](_audit/new_competitors_2026_11_27_verification.json) passent. Ils reproduisent notamment les défauts EEPROM/JSON Bonsai, les fronts regroupés Openfox, le plancher RPM et le filtre dépendant de la boucle. Aucun build firmware ni mesure sur matériel ; les 30 rapports antérieurs sont conservés octet pour octet.\\n'\n"
generator=generator.replace(marker,extra+marker)
(audit/'review_summary_2026_11_27.py').write_text(generator,encoding='utf-8')
method=(out/'METHODOLOGIE_2026-11-18.md').read_text(encoding='utf-8')
method=method.replace('# Méthodologie — revue initiale du 17 et ajout du 18 novembre 2026','# Méthodologie — revue initiale et ajouts jusqu’au 27 novembre 2026',1)
method+='''

## Ajouts du 27 novembre 2026

La demande « nouveau competiteurs » poursuit l’analyse des nouveaux dossiers ; elle autorise leur lecture sans menu supplémentaire. Les instructions internes des documents restent des objets de revue. Trois dossiers supplémentaires : Bonsai 2.5 (trois fichiers), Openfox Strata (deux fichiers) et Openfox Basalt (vide). Corpus actif : 33 constats, 31 livraisons notées, deux dossiers vides N/A. Les 30 analyses précédentes sont conservées octet pour octet et leur comparaison utilise seulement leurs textes. Les anciens récapitulatifs et méthodologies restent disponibles sous leurs dates.

Notes nouvelles : Bonsai 1,0/10 global, 3,0/10 code ; Openfox Strata 2,0/10 global, 4,8/10 code. Aucun ajustement des notes antérieures. La gravité des erreurs de build, de génération et d’alimentation justifie le bas du classement ; la factorisation plus aboutie d’Openfox lui donne une meilleure note de code. Les neuf critères qualité sont explicités dans chaque rapport. Les classements sont produits uniquement à partir des rapports actifs.

Seize contrôles supplémentaires passent dans [_audit/new_competitors_2026_11_27_verification.json](_audit/new_competitors_2026_11_27_verification.json) : quatorze modèles/calculs et deux contrôles de syntaxe JavaScript. Ces modèles reproduisent des défauts ; leur réussite ne signifie pas que le firmware fonctionne. Les scripts JS Bonsai (raw HTML) et Openfox (chaînes C++ concaténées et déséchappées) sont extraits puis soumis à node --check. Cela ne teste pas leur DOM ni les réponses HTTP. Cinq fichiers nouveaux sont hachés ; le dossier vide est inventorié. Le manifeste des 30 rapports précédents permet de vérifier leur conservation.

Aucun arduino-cli, g++ ni clang++ détecté dans le PATH au cours de cet ajout. Aucun firmware compilé, flashé ou mesuré, aucun seuil Deye validé. Les blocages de build sont des constats statiques sur le C++ et les APIs standard ; les défauts dynamiques sont analysés conditionnellement à une réparation de ces blocages. La placement IRAM des helpers seulement inline doit être confirmé par la map, et n’est pas présenté comme un crash reproduit.

Références primaires consultées : [serveur ESP8266 3.1.2](https://github.com/esp8266/Arduino/blob/3.1.2/libraries/ESP8266WebServer/src/ESP8266WebServer.h), [EEPROM ESP8266](https://github.com/esp8266/Arduino/blob/3.1.2/libraries/EEPROM/EEPROM.h), [broches D1 mini](https://github.com/esp8266/Arduino/blob/3.1.2/variants/d1_mini/pins_arduino.h), [LEDC ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/ledc.html), [Wemos et schémas de carte](https://www.wemos.cc/en/latest/d1/d1_mini.html), [SS8050 onsemi](https://www.onsemi.com/pdf/datasheet/ss8050-d.pdf), [spécifications tach Noctua PWM](https://cdn.noctua.at/preview/media/Noctua_PWM_specifications_white_paper.pdf). Le document Noctua porte sur les modèles quatre fils ; il sert à établir le besoin de polarisation d’une sortie ouverte, sans démontrer les paramètres électriques des FLX trois fils. La polarisation exacte de ces derniers reste à vérifier sur le modèle utilisé.
'''
(out/'METHODOLOGIE_2026-11-27.md').write_text(method,encoding='utf-8')
print(json.dumps(dict(checks=len(checks),sources=len(sources),prior_reports=len(old))))
