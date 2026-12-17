# DaUmBlock Mini — instalador para M5StickC Basic

Projeto experimental independente para M5StickC Basic (ESP32).

## Corrigir “Failed to download manifest”

O instalador procura `manifest.json` na mesma pasta da página. O manifesto aponta
para `firmware/daumblock-mini-merged.bin`. Ambos precisam estar publicados no
GitHub Pages. Abrir `index.html` diretamente (`file://`) não funciona: Web Serial
exige HTTPS ou localhost.

## Publicar

1. Crie um repositório GitHub vazio.
2. Envie todos os arquivos desta pasta para a branch `main`, mantendo a estrutura.
3. Em **Settings → Pages**, escolha **GitHub Actions** como fonte.
4. Abra **Actions → Build and publish DaUmBlock Mini → Run workflow**.
5. Aguarde a compilação e a publicação terminarem com sucesso.
6. Abra a URL de Pages indicada em **Settings → Pages**.

O workflow compila com PlatformIO, combina bootloader, partições, boot_app0 e
aplicação em um binário completo e publica a página com o manifesto e firmware.

## Atenção

- O firmware é experimental e ainda precisa de teste físico.
- Configure `WIFI_SSID` e `WIFI_PASS` em `src/main.cpp` antes de usar.
- Teste primeiro com um aparelho; não configure a rede inteira de imediato.
- Não bloqueia necessariamente todos os anúncios. Alguns apps e anúncios podem
  usar DNS próprio ou o mesmo domínio do conteúdo.
- Não instale se o GitHub Actions indicar falha.
