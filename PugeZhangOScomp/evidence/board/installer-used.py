from pathlib import Path
import hashlib,shutil,json,os
boot=Path('/boot'); payload=Path('/tmp/pgos-vf2.bin')
expected='258965ac178a0a32b1ab738434d3564bc7ee54cf2f7e08724c7b7d768fa7b117'
assert hashlib.sha256(payload.read_bytes()).hexdigest()==expected,'kernel digest mismatch'
conf=boot/'extlinux/extlinux.conf';env=boot/'uEnv.txt';dtb=boot/'dtb/starfive/jh7110-starfive-visionfive-2-v1.3b.dtb'
assert dtb.stat().st_size==37952,'unexpected device tree'
# Resume is allowed only while original configuration still matches its backup.
backup=boot/'pgos-original-boot-20261219'
if backup.exists():
    for p in (conf,env):assert p.read_bytes()==(backup/p.name).read_bytes(),'configuration changed after backup'
else:
    backup.mkdir()
    for p in (conf,env):shutil.copy2(p,backup/p.name)
manifest={str(p.relative_to(boot)):hashlib.sha256(p.read_bytes()).hexdigest() for p in (conf,env,dtb)}
(backup/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
pgos=boot/'pgos';pgos.mkdir(exist_ok=True)
shutil.copyfile(payload,pgos/'kernel-vf2.bin');shutil.copyfile(dtb,pgos/'vf2-v1.3b.dtb')
assert hashlib.sha256((pgos/'kernel-vf2.bin').read_bytes()).hexdigest()==expected
old=conf.read_text();assert 'default l0\n' in old and 'label l0\n' in old and 'label l0r\n' in old
new=old.replace('default l0\n','default pgos\n',1)
new+='\n# PugeZhangOS teaching kernel; original Linux entries retained above.\nlabel pgos\n\tmenu label PugeZhangOS (RAM filesystem)\n\tlinux /pgos/kernel-vf2.bin\n\tfdt /pgos/vf2-v1.3b.dtb\n\tappend pgos\n'
# Original menu content, apart from the default selection, remains byte for byte.
assert new.replace('default pgos\n','default l0\n',1).startswith(old)
oldenv=env.read_text();assert 'fdt_addr_r=0x46000000\n' in oldenv
newenv=oldenv.replace('fdt_addr_r=0x46000000\n','fdt_addr_r=0x50000000\n',1)
(pgos/'INSTALL.txt').write_text('PugeZhangOS RV64 kernel, booted via U-Boot extlinux.\nKernel SHA256 '+expected+'\nOriginal configuration backup ../pgos-original-boot-20261219/\nUbuntu entries remain l0 and l0r. Default is pgos.\nDTB load address changed to 0x50000000, outside kernel-managed 128 MiB.\nA Linux u-boot-update invocation may regenerate extlinux.conf. Reapply the custom entry after such updates.\n')
# Publish after data and backups have been flushed, then flush configuration.
os.sync()
for p,text in ((env,newenv),(conf,new)):
 tmp=p.with_name(p.name+'.pgos-new');tmp.write_text(text);os.replace(tmp,p)
os.sync()
print('PGOS_CARD_INSTALL_PASS')
print('kernel SHA256',hashlib.sha256((pgos/'kernel-vf2.bin').read_bytes()).hexdigest())
print('backup',backup)
print(conf.read_text())
print(env.read_text())
