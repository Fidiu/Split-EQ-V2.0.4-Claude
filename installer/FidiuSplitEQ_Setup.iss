; Fidiu Split EQ V2.0.4 — Windows x64 VST3 Installer (Inno Setup 6)
; Automatically installs "Fidiu Split EQ.vst3" into:
;   C:\Program Files\Common Files\VST3\Fidiu Split EQ.vst3

#define MyAppName "Fidiu Split EQ"
#define MyAppVersion "2.0.4"
#define MyAppPublisher "Fidiu Audio"
#define MyAppURL "https://fidiuaudio.com"
#define Vst3SourceDir "..\build\FidiuSplitEQ_artefacts\Release\VST3\Fidiu Split EQ.vst3"

[Setup]
AppId={{8D4F62C1-4A1E-4D7A-9C35-F1D105B17E01}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} V{#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={commoncf64}\VST3\Fidiu Split EQ.vst3
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
OutputDir=..\build\Installer
OutputBaseFilename=Fidiu-Split-EQ-V2.0.4-Windows-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#MyAppName} V{#MyAppVersion} (VST3)

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "romanian"; MessagesFile: "compiler:Default.isl,Languages\Romanian.isl"

[CustomMessages]
english.Vst3Component=Fidiu Split EQ V2.0.4 (64-bit VST3 Plugin -> Common Files\VST3)
romanian.Vst3Component=Fidiu Split EQ V2.0.4 (Plugin VST3 pe 64-bit -> Common Files\VST3)

[Types]
Name: "full"; Description: "Full Installation"

[Components]
Name: "vst3"; Description: "{cm:Vst3Component}"; Types: full; Flags: fixed

[Files]
Source: "{#Vst3SourceDir}\*"; DestDir: "{app}"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Fidiu_Split_EQ_Manual_RO_EN.pdf"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
