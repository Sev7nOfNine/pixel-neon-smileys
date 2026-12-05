; Pixel Neon Smileys installer (Inno Setup 6). Mel & Ada.
; Build the exe first (see README), then, from the repository root:
;   ISCC installer\PixelNeonSmileys.iss
; Output: dist\PixelNeonSmileys-Setup-<version>.exe

#define AppName "Pixel Neon Smileys"
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#define AppExe "PixelNeonSmileys.exe"
#define Build "..\build\PixelNeonSmileys"

[Setup]
AppId={{B2E7C4A9-3F18-4D6B-9A52-7C1E0D8F4A36}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Pixel Neon Lab (Mel & Ada)
AppPublisherURL=https://pixelneonlab.com
AppSupportURL=https://github.com/Pixel-Neon-Lab/pixel-neon-smileys
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=PixelNeonSmileys-Setup-{#AppVersion}
SetupIconFile=..\assets\icon\smileys.ico
UninstallDisplayIcon={app}\{#AppExe}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; A running app blocks install and uninstall: close it first
AppMutex=Local\PixelNeonSmileysApp
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#Build}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\THIRD-PARTY-NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
; Share Tech Mono is embedded in the exe: its license travels with it
Source: "..\assets\fonts\ShareTechMono-OFL.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\third_party\imgui\LICENSE.txt"; DestDir: "{app}\licenses"; DestName: "DearImGui-LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Registry]
; "Start with Windows" is set by the app; remove it with the app. User settings (%LOCALAPPDATA%) stay.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "{#AppName}"; Flags: uninsdeletevalue dontcreatekey
