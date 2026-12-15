from pathlib import Path
import zipfile
with zipfile.ZipFile("build/Inbetween-02-desktop-src.zip","w",zipfile.ZIP_DEFLATED) as z:
 for name in ['CMakeLists.txt','README.md','LIMITATIONS.md','.gitignore','src','ui','tools','tests','deps','package.json','package-lock.json','build/Inbetween-02.html']:
  root=Path(name)
  for p in ([root] if root.is_file() else sorted(root.rglob('*'))):
   if p.is_file():z.write(p,'inbetween/'+str(p))
with zipfile.ZipFile("build/Inbetween-02-desktop-src.zip") as z:
 assert z.testzip() is None
 print(len(z.namelist()),'files')
