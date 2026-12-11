# MultiChat para OBS

Plugin do OBS Studio que junta o chat da **Twitch, Kick, TikTok e YouTube** em uma doca só.

Site: https://multichat-ponte.onrender.com

## O que ele faz

- Cria duas docas no OBS: **MultiChat** (o chat) e **MultiChat: configurar**.
- Você escolhe seus canais na doca de configurar e o chat aparece sozinho, sem copiar link.
- As docas carregam o site do MultiChat, então as novidades chegam sem baixar de novo.
- Se fechar a doca de configurar, ela volta em **Ferramentas → MultiChat: configurar**.

## Privacidade

O plugin não coleta nada. Suas escolhas e logins ficam guardados só no navegador do próprio OBS, no seu PC.

## Instalar

Baixe o instalador na página de Downloads do site. Por enquanto só para Windows (64 bits), OBS 31 ou mais novo.

## Compilar

Baseado no [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). No Windows, com Visual Studio 2022 e CMake:

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

## Licença

GPL-2.0, como o OBS Studio. Veja [LICENSE](LICENSE).
