# MultiChat para OBS

[Português](README.md) · [English](README.en.md) · **Español**

Junta el chat de **Twitch, Kick, TikTok y YouTube** en un solo lugar, dentro de OBS Studio. Gratis.

Sitio: https://multichat-ponte.onrender.com

## Cómo instalar

1. Descarga **MultiChat-Instalador.exe** en la [última versión](https://github.com/Batista0333/multichat-obs-plugin/releases/latest) (o con el botón "Descargar para Windows" en la página de Descargas del sitio).
2. **Cierra OBS.**
3. Abre el instalador y haz clic en **Instalar**.
4. Abre OBS. Los paneles **MultiChat** y **MultiChat: configurar** aparecen solos.

Necesitas Windows 10 u 11 (64 bits) y OBS 31 o más nuevo.

### ¿Apareció "Windows protegió su PC"?

Es normal en programas nuevos que todavía no tienen una firma digital de pago. El instalador no tiene virus y todo el código está aquí, abierto.
Mira el resultado de decenas de antivirus en [VirusTotal](https://www.virustotal.com/gui/file/94a7e6d99a56de095ebc4e6f23f0e8a562679dde469df7604528bb7640c545b9).
Haz clic en **Más información** y luego en **Ejecutar de todas formas**.

## Cómo usar

- **Canales:** pon tus canales de Twitch, Kick, TikTok y YouTube. El chat aparece solo en el panel MultiChat, sin copiar enlaces.
- **Visual:** elige el estilo, el tamaño y los colores. Cambia al instante, con vista previa.
- **En pantalla:** activa el chat en pantalla y el contador de espectadores en tu escena con un clic.
- **Cuenta de Twitch (opcional):** conéctala para ver en el chat quién te sigue, canjes de puntos del canal, encuestas y predicciones.

¿Cerraste el panel de configurar? Vuelve en **Herramientas → MultiChat: configurar**.

## Novedades

Mira lo que cambió en cada versión en [CHANGELOG.md](CHANGELOG.md). El plugin avisa solo cuando sale una versión nueva.

## Privacidad

MultiChat no recopila nada. Tus elecciones y el inicio de sesión de Twitch se guardan **solo en tu PC**, dentro de OBS.
Si le pasas el instalador a otra persona, nada de tu cuenta va con él.

## Desinstalar

Panel de control → Programas → **MultiChat para OBS** → Desinstalar.

## Para programadores

Basado en [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). En Windows, con Visual Studio 2022 y CMake:

```
cmake --preset windows-x64
cmake --build build_x64 --config RelWithDebInfo
```

El instalador se hace con [Inno Setup](https://jrsoftware.org/isinfo.php) a partir de `installer/multichat.iss`.

## Licencia

GPL-2.0, como OBS Studio. Mira [LICENSE](LICENSE).
