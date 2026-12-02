from pathlib import Path
import hashlib,json,re,struct,sys
sys.stdout.reconfigure(encoding='utf-8')
root=Path(__file__).resolve().parents[2];out=root/'result_analysis';audit=out/'_audit'
name='strata_inkling2_mini_sq10'
previous=[dict(file=p.name,sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in sorted(out.glob('analyse_*.md')) if p.stem.removeprefix('analyse_')!=name]
assert len(previous)==33
(audit/'before_strata_inkling2_2026_11_29.json').write_text(json.dumps(previous,indent=2),encoding='utf-8')
source=(root/'competitors'/name/'deye_fan.ino').read_text(encoding='utf-8')
checks=[]
def check(label,condition,detail):
    assert condition,label
    checks.append(dict(name=label,pass_=True,detail=detail))
def capture(samples,ratio=2):
    last=0;period=0;edges=0
    for now,high in samples:
        if high:
            if last!=0:period=int((now-last)/ratio)
            last=now;edges+=1
    return last,period,edges
last,period,edges=capture([(t,True) for t in range(100,10100,100)])
check('Plateau haut compté cent fois',edges==100 and period==50,dict(high_samples=100,recorded_edges=edges,output_period_us=period))
check('Tach 50 Hz ratio 2 comparé à la fausse mesure',1e6/period==20000 and 50*2==100,dict(expected_hz=100,requested_hz=1e6/period,error_factor=200))
last,period,edges=capture([(10000,True),(30000,True),(50000,False),(5000000,False)])
check('Perte LOW: ancienne consigne conservée',period==10000 and last==30000,dict(after_us=5000000,retained_period_us=period,last_sample=last))
ages=[100,1000,10000]
readings=[60e6/x for x in ages]
check('RPM calculés sur âge, pas période',readings==[600000,60000,6000],dict(ages_us=ages,rpm=readings))
check('PPR absent: affichage double à période 20 ms',60e6/20000==3000 and 60e6/20000/2==1500,dict(displayed=3000,expected_2PPR=1500))
level=True;target=0
if target>0:level=not level
check('Consigne nulle ne relâche pas une sortie haute',level is True,dict(period_us=target,output_high=level))
check('Demi-période impaire tronquée',2*(101//2)==100,dict(requested_period_us=101,effective_period_us=100))
def crc16(data):
    crc=0xFFFF
    for byte in data:
        crc^=byte<<8
        for _ in range(8):crc=(((crc<<1)^0x1021) if crc&0x8000 else (crc<<1))&0xFFFF
    return crc
check('CRC16 CCITT-FALSE connu',crc16(b'123456789')==0x29B1,dict(check_hex=hex(crc16(b'123456789'))))
memory=bytearray([255]*256)
memory[0:4]=struct.pack('<i',0xD1)
memory[2:6]=struct.pack('<i',1)
memory[3:5]=struct.pack('<H',2000)
memory[5:7]=struct.pack('<H',2000)
check('Recouvrement des int: lecture actuelle encore valide',struct.unpack_from('<H',memory,0)[0]==0xD1 and memory[2]==1 and struct.unpack_from('<H',memory,3)[0]==2000,dict(prefix=memory[:7].hex(),magic_write_bytes=4,version_write_bytes=4))
v12=12*100000/110000;v5=5*100000/110000
check('Diviseur 10k/100k hors cible',v12>10.9 and v5>4.5,dict(node_at_12V=v12,node_at_5V=v5,claimed_max=3.3))
check('Budget tick 1 MHz',80e6/1e6==80 and 160e6/1e6==160,dict(cycles_at_80MHz=80,cycles_at_160MHz=160,scope='budget théorique, pas profilage ISR'))
code=re.sub(r'//[^\n]*','',source)
check('Serveur sans démarrage ni routes',not re.search(r'\bserver\.(?:begin|on)\s*\(',code),dict(handleClient_present='server.handleClient()' in code,server_begin_present=False,routes_present=False))
sources=[dict(path=p.relative_to(root).as_posix(),sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in sorted((root/'competitors'/name).rglob('*')) if p.is_file()]
assert len(sources)==2
result=dict(scope='Modèles Python des chemins arithmétiques, de capture et arrêt ; contrôle statique du serveur. Aucun C++ compilé ni matériel mesuré. Pas de JavaScript dans la page.',checks=checks,sources=sources)
(audit/'strata_inkling2_mini_sq10_verification.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')

# Comparaison: générateur ne lisant que les analyses Markdown.
generator=(audit/'review_summary_2026_11_27.py').read_text(encoding='utf-8')
generator=generator.replace('27 novembre 2026','29 novembre 2026').replace('RECAPITULATIF_2026-11-27.md','RECAPITULATIF_2026-11-29.md').replace('METHODOLOGIE_2026-11-27.md','METHODOLOGIE_2026-11-29.md')
lines=generator.splitlines()
for i,line in enumerate(lines):
    if line.startswith("s+='**33 dossiers"):
        lines[i]="s+='**34 dossiers : 32 versions évaluées et deux dossiers vides.** Nouvel ajout : `strata_inkling2_mini_sq10`. Seules ses deux sources ont été analysées ; les 33 rapports précédents restent inchangés. [Classement précédent](RECAPITULATIF_2026-11-27.md). Le premier rang global exige un FPGA supplémentaire ; pour un **Wemos seul**, Claude_Opus_5.5_xhigh reste premier à 8,6/10.\\n\\n'"
    elif line.lstrip().startswith("was=r['name']"):
        lines[i]=" was=r['name']!='strata_inkling2_mini_sq10'"
    elif line.startswith("s+='Ces 30 rapports"):
        lines[i]="s+='Ces 33 rapports existaient avant cet ajout et sont conservés sans relecture des sources pour la comparaison. Les récapitulatifs précédents restent disponibles sous leurs dates.\\n\\n'"
    elif line.startswith("s+='Trois nouveaux rapports"):
        lines[i]=line.replace('Trois nouveaux rapports ont été créés','Un nouveau rapport a été créé')
    elif line.startswith("s+='Les 33 rapports individuels"):
        lines[i]="s+='Les 34 rapports individuels sont inventoriés ; 32 alimentent les classements chiffrés. Les deux constats N/A restent hors classement.\\n\\n'"
    elif line.startswith("s+='Aucune note existante modifiée"):
        lines[i]="s+='Aucune note existante modifiée, aucun astérisque. Comparaison exclusivement sur les rapports. [strata_inkling2_mini_sq10](analyse_strata_inkling2_mini_sq10.md) obtient 0,8/10 global et 2,8/10 code : son rapport établit une capture de niveaux au lieu de fronts, plusieurs APIs incompatibles, un serveur non démarré et une adaptation électrique incorrecte. Les rapports Bonsai (1,0/10 ; code 3,0/10) et Openfox Strata (2,0/10 ; code 4,8/10) servent de repères parmi les livraisons bloquées ; les responsabilités centrales supplémentaires manquantes justifient une note inférieure pour ce nouvel ajout. Aucun de ces constats ne remet en cause les leaders : gpt6.2_astra_medium reste premier global à 8,8/10 avec FPGA, Claude_Opus_5.5_xhigh reste le choix Wemos seul à 8,6/10.\\n\\n'"
generator='\n'.join(lines)+'\n'
marker="(OUT/'RECAPITULATIF_2026-11-29.md').write_text"
extra="s+='\\nPour strata_inkling2_mini_sq10, [12 vérifications supplémentaires](_audit/strata_inkling2_mini_sq10_verification.json) reproduisent les fausses captures, la conservation de consigne après perte, les RPM fondés sur un âge, le format EEPROM et les tensions du diviseur ; elles comprennent un contrôle statique du serveur. Pas de JavaScript fourni, aucun build ni essai physique. Les 33 rapports précédents et 90 empreintes de fichiers sources sont vérifiés par [le contrôle du corpus](_audit/report_validation_2026-11-29.json).\\n'\n"
generator=generator.replace(marker,extra+marker)
(audit/'review_summary_2026_11_29.py').write_text(generator,encoding='utf-8')
method=(out/'METHODOLOGIE_2026-11-27.md').read_text(encoding='utf-8').replace('jusqu’au 27 novembre 2026','jusqu’au 29 novembre 2026',1)
method+='''

## Ajout du 29 novembre 2026 — strata_inkling2_mini_sq10

La demande « nouveau competiteur » autorise la lecture et l’analyse du nouveau dossier, dans la continuité des ajouts précédents. Deux fichiers examinés : sketch et schéma Markdown. Aucun fichier source modifié. Le corpus comporte désormais 34 dossiers, 32 versions notées et deux constats N/A. Les 33 rapports précédents sont conservés octet pour octet, manifeste SHA-256 dans [_audit/before_strata_inkling2_2026_11_29.json](_audit/before_strata_inkling2_2026_11_29.json). La comparaison lit exclusivement les rapports. Aucun score antérieur ajusté ; notes nouvelles 0,8/10 global et 2,8/10 code.

Douze vérifications supplémentaires dans [_audit/strata_inkling2_mini_sq10_verification.json](_audit/strata_inkling2_mini_sq10_verification.json) : modèles de capture de niveau, rétention après perte, calcul d’âge/PPR, état de sortie, troncature de demi-période, CRC connu, écritures EEPROM de tailles incompatibles avec le plan, diviseur et budget de cycles, ainsi qu’un contrôle statique d’absence de démarrage/routes serveur. Le modèle EEPROM vérifie que les recouvrements ne détruisent pas nécessairement les valeurs finales actuelles : ce défaut est qualifié de fragilité de format, sans inventer un reset systématique. Les modèles traduisent les chemins examinés ; ils ne compilent pas le firmware. Aucune page JavaScript fournie. Les deux fichiers supplémentaires sont hachés ; contrôle global de 90 fichiers et conservation de 33 rapports.

Aucun arduino-cli, g++ ni clang++ détecté dans le PATH. Erreurs de build établies statiquement par confrontation au cœur standard ESP8266 3.1.2, sans diagnostic de compilateur exécuté. Les modèles de signal sont conditionnels à la correction de ces blocages. Pas de garantie de fréquence, de charge ISR, de tension mesurée ni de seuil d’alarme Deye. Le budget 80/160 cycles par microseconde est un calcul, pas un profilage. Les propriétés de boot des GPIO doivent être confirmées avec la révision physique exacte et la charge réellement câblée.

Références primaires : [Arduino.h et APIs timer](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/cores/esp8266/Arduino.h), [implémentation timer ESP8266](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/cores/esp8266/core_esp8266_timer.cpp), [EEPROM typée](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/libraries/EEPROM/EEPROM.h), [API WiFi STA](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/libraries/ESP8266WiFi/src/ESP8266WiFiSTA.h), [API AP](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/libraries/ESP8266WiFi/src/ESP8266WiFiAP.h), [TI SN74HC14](https://www.ti.com/lit/ds/symlink/sn74hc14.pdf). Le PPR=2 est l’hypothèse de projet commune aux analyses ; le document Noctua PWM déjà cité ne certifie pas à lui seul tous les paramètres des modèles FLX trois fils.
'''
(out/'METHODOLOGIE_2026-11-29.md').write_text(method,encoding='utf-8')
checker=(audit/'check_reports_2026_11_27.py').read_text(encoding='utf-8')
checker=checker.replace('len(reports)==33','len(reports)==34').replace('before_new_competitors_2026_11_27.json','before_strata_inkling2_2026_11_29.json').replace('len(previous)==30','len(previous)==33')
checker=checker.replace("'new_competitors_2026_11_27_verification.json']","'new_competitors_2026_11_27_verification.json','strata_inkling2_mini_sq10_verification.json']")
checker=checker.replace('RECAPITULATIF_2026-11-27.md','RECAPITULATIF_2026-11-29.md').replace('len(rows)==31','len(rows)==32').replace("quality,re.M))==31","quality,re.M))==32")
checker=checker.replace('reports=33,ranked=31','reports=34,ranked=32').replace('previous_reports_unchanged=30','previous_reports_unchanged=33').replace('new_checks=16','new_checks=12').replace('report_validation_2026-11-27.json','report_validation_2026-11-29.json')
checker=checker.replace("        assert (p.parent/target.split('#')[0]).resolve().exists(),(p.name,target)","        resolved=(p.parent/target.split('#')[0]).resolve()\n        if resolved==(audit/'report_validation_2026-11-29.json').resolve():\n            continue  # Vérifié après écriture.\n        assert resolved.exists(),(p.name,target)")
checker=checker.replace('print(json.dumps(result,ensure_ascii=False))',"assert (audit/'report_validation_2026-11-29.json').is_file()\nprint(json.dumps(result,ensure_ascii=False))")
(audit/'check_reports_2026_11_29.py').write_text(checker,encoding='utf-8')
print(json.dumps(dict(checks=len(checks),sources=len(sources),prior_reports=len(previous))))
