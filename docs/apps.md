# Apps

Cada app está em `apps/<app>/`, com `manifest.json`, ponto de entrada,
assets e um `build.sh` quando precisa compilar código nativo. Os pacotes
atuais usam arquivos no primeiro nível do TAR; mantenha os assets do app
nesse nível. O perfil define quais apps entram na imagem.

```bash
bash build/build-app.sh notes
bash build/build-app.sh doom
```

Os pacotes individuais saem em `artifacts/apps/`. O Doom requer a mesma
toolchain ARM do sistema e inclui o episódio shareware original no binário.

O manifesto pode declarar `"icon": "icon.png"` e `"tileColor": "e35a42"`.
O PNG RGBA 32×32 deve ficar na raiz do `.hlapp`; o runtime valida e decodifica
o asset uma vez ao iniciar. A UI só renderiza os pixels, sem manter desenhos
ou cores específicos por app. Apps antigos ou sem ícone válido usam um ícone
genérico.

O build completo embute os pacotes em `/apps` no ramdisk. Uma versão com
o mesmo ID instalada em `/home/apps` tem prioridade. Para transferir um
pacote avulso, use `build/install-app.ps1`; o empacotador PowerShell
existente também continua disponível.
