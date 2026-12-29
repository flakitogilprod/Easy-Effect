[Setup]
AppName=EASY EFFECT
AppVersion=0.1.0
AppPublisher=Flakito Gil Prod
DefaultDirName={commoncf64}\VST3\EASY EFFECT.vst3
DisableDirPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=EasyEffect-Setup
OutputDir=salida
[Files]
Source: "build\EasyEffect_artefacts\Release\VST3\EASY EFFECT.vst3\*"; DestDir: "{app}"; Flags: recursesubdirs
