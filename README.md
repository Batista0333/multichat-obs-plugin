# MultiChat para OBS

**Português** · [English](README.en.md) · [Español](README.es.md)

Junta o chat da **Twitch, Kick, TikTok e YouTube** em um lugar só, dentro do OBS Studio. Grátis.

Site: https://multichat-ponte.onrender.com

## Como instalar

1. Baixe o **MultiChat-Instalador.exe** na [última versão](https://github.com/Batista0333/multichat-obs-plugin/releases/latest) (ou pelo botão "Baixar para Windows" na página de Downloads do site).
2. **Feche o OBS.**
3. Abra o instalador e clique em **Instalar**.
4. Abra o OBS. As docas **MultiChat** e **MultiChat: configurar** aparecem sozinhas.

Precisa de Windows 10 ou 11 (64 bits) e OBS 31 ou mais novo.

### Apareceu "O Windows protegeu o computador"?

É normal com programas novos que ainda não têm assinatura digital paga. O instalador não tem vírus e o código está todo aqui, aberto.
Veja o resultado de dezenas de antivírus no [VirusTotal](https://www.virustotal.com/gui/file/1264bc3d94af2017fd3b19207d97bd45c8bdd6ebb71936e5f13893f5b2bfdae4).
Clique em **Mais informações** e depois em **Executar assim mesmo**.

## Como usar

- **Canais:** coloque seus canais da Twitch, Kick, TikTok e YouTube. O chat aparece sozinho na doca MultiChat, sem copiar link.
- **Visual:** escolha o estilo, o tamanho e as cores. Muda na hora, com prévia.
- **Na tela:** ligue o chat na tela e o contador de espectadores na sua cena com um clique.
- **Conta da Twitch (opcional):** conecte para ver no chat quem seguiu, resgates de pontos, enquetes e palpites.

Fechou a doca de configurar? Ela volta em **Ferramentas → MultiChat: configurar**.

## O que mudou

Veja as novidades de cada versão em [CHANGELOG.md](CHANGELOG.md). O plugin avisa sozinho quando sai uma versão nova.

## Privacidade

O MultiChat não coleta nada. Suas escolhas e o login da Twitch ficam guardados **só no seu PC**, dentro do OBS.
Se você mandar o instalador para outra pessoa, nada da sua conta vai junto.

## Desinstalar

Painel de Controle → Programas → **MultiChat para OBS** → Desinstalar.

## Para quem programa

Baseado no [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). No Windows, com Visual Studio 2022 e CMake:

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

O instalador é feito com o [Inno Setup](https://jrsoftware.org/isinfo.php) a partir de `installer/multichat.iss`.

## Licença

GPL-2.0, como o OBS Studio. Veja [LICENSE](LICENSE).
