# MultiChat for OBS

[Português](README.md) · **English** · [Español](README.es.md)

Brings **Twitch, Kick, TikTok and YouTube** chat together in one place, right inside OBS Studio. Free.

Website: https://multichat-ponte.onrender.com

## How to install

1. Download **MultiChat-Instalador.exe** from the [latest release](https://github.com/Batista0333/multichat-obs-plugin/releases/latest) (or with the "Download for Windows" button on the website's Downloads page).
2. **Close OBS.**
3. Open the installer and click **Install**.
4. Open OBS. The **MultiChat** and **MultiChat: configurar** docks show up by themselves.

Requires Windows 10 or 11 (64-bit) and OBS 31 or newer.

### Seeing "Windows protected your PC"?

This is normal for new programs that don't have a paid digital signature yet. The installer has no viruses and all the code is open, right here.
See the result from dozens of antivirus engines on [VirusTotal](https://www.virustotal.com/gui/file/94a7e6d99a56de095ebc4e6f23f0e8a562679dde469df7604528bb7640c545b9).
Click **More info** and then **Run anyway**.

## How to use

- **Channels:** add your Twitch, Kick, TikTok and YouTube channels. The chat shows up by itself in the MultiChat dock, no link copying.
- **Look:** pick the style, size and colors. Changes right away, with a preview.
- **On screen:** turn the on-screen chat and the viewer counter on in your scene with one click.
- **Twitch account (optional):** connect it to see who followed, channel point redemptions, polls and predictions in the chat.

Closed the settings dock? Bring it back from **Tools → MultiChat: configurar**.

## What's new

See what changed in each version in [CHANGELOG.md](CHANGELOG.md). The plugin tells you by itself when a new version comes out.

## Privacy

MultiChat collects nothing. Your choices and your Twitch login are saved **only on your PC**, inside OBS.
If you send the installer to someone else, nothing from your account goes with it.

## Uninstall

Control Panel → Programs → **MultiChat para OBS** → Uninstall.

## For developers

Based on [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). On Windows, with Visual Studio 2022 and CMake:

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

The installer is built with [Inno Setup](https://jrsoftware.org/isinfo.php) from `installer/multichat.iss`.

## License

GPL-2.0, like OBS Studio. See [LICENSE](LICENSE).
