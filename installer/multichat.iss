; Instalador do MultiChat para OBS (Windows)
; Gera: MultiChat-Instalador.exe — coloca o plugin na pasta de plugins do OBS
#define AppVersion "1.0.4"

[Setup]
AppId={{6C1F4E2A-8B7D-4C55-9E3A-4D2B6F1A7C90}
AppName=MultiChat para OBS
AppVersion={#AppVersion}
AppPublisher=Lume Labs
AppPublisherURL=https://multichat-ponte.onrender.com/
DefaultDirName={commonappdata}\obs-studio\plugins\multichat
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
OutputDir=..\build_x64\installer
OutputBaseFilename=MultiChat-Instalador
; sem compressão: o plugin é pequeno (64 KB) e arquivo compactado parece "embaralhado" para alguns antivírus
Compression=none
; dados do programa no próprio instalador (antivírus desconfiam de arquivo sem nome e sem empresa)
VersionInfoVersion={#AppVersion}
VersionInfoProductVersion={#AppVersion}
VersionInfoCompany=Lume Labs
VersionInfoDescription=Instalador do MultiChat para OBS
VersionInfoProductName=MultiChat para OBS
VersionInfoCopyright=(C) 2026 Lume Labs
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName=MultiChat para OBS
CloseApplications=no

[Languages]
Name: "pt"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"

[Files]
Source: "..\build_x64\RelWithDebInfo\multichat.dll"; DestDir: "{app}\bin\64bit"; Flags: ignoreversion

[CustomMessages]
pt.ObsOpen=O OBS está aberto. Feche o OBS e clique em OK para continuar.
en.ObsOpen=OBS is open. Close OBS and click OK to continue.
es.ObsOpen=OBS está abierto. Cierra OBS y haz clic en Aceptar para continuar.
pt.Done=Pronto! Abra o OBS: as docas do MultiChat aparecem sozinhas.
en.Done=Done! Open OBS: the MultiChat docks show up by themselves.
es.Done=¡Listo! Abre OBS: los paneles de MultiChat aparecen solos.

[Messages]
pt.FinishedLabel=O MultiChat foi instalado.%n%nAbra o OBS: as docas do MultiChat aparecem sozinhas.
en.FinishedLabel=MultiChat was installed.%n%nOpen OBS: the MultiChat docks show up by themselves.
es.FinishedLabel=MultiChat fue instalado.%n%nAbre OBS: los paneles de MultiChat aparecen solos.

[Code]
function ObsRunning(): Boolean;
var
  Wmi, Services, Found: Variant;
begin
  // pergunta ao próprio Windows (WMI) se o obs64.exe está aberto, sem abrir nenhum prompt escondido
  Result := False;
  try
    Wmi := CreateOleObject('WbemScripting.SWbemLocator');
    Services := Wmi.ConnectServer('.', 'root\CIMV2');
    Found := Services.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = ''obs64.exe''');
    Result := Found.Count > 0;
  except
    Result := False;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  // atualização automática (instalador escondido): espera o OBS terminar de fechar
  if WizardSilent() then
  begin
    while ObsRunning() do
      Sleep(1000);
    Exit;
  end;
  while ObsRunning() do
    if MsgBox(CustomMessage('ObsOpen'), mbInformation, MB_OKCANCEL) = IDCANCEL then
    begin
      Result := CustomMessage('ObsOpen');
      Exit;
    end;
end;
