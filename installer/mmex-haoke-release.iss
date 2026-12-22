#define MyAppVersion "1.9.5-haoke.1"
#define MyAppPublisher "Haoke Tools (Based on Money Manager Ex)"
#define MyAppURL "https://haoke.org"
#define MyAppExeName "mmex.exe"
#ifndef StageDir
  #define StageDir "..\build-win64\install"
#endif
#ifndef OutDir
  #define OutDir "..\dist-win64"
#endif
#ifndef OutBaseName
  #define OutBaseName "资金管理器扩展版_1.9.5-haoke.1_Windows_x64_Setup"
#endif

[Setup]
AppId={{6D48A9E1-32C4-4E8B-9F72-5C81A04E3B19}
AppName={cm:AppDisplayName}
AppVersion={#MyAppVersion}
AppVerName={cm:AppDisplayName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\MoneyManagerEx-Haoke
DefaultGroupName={cm:AppDisplayName}
DisableProgramGroupPage=yes
LicenseFile=..\license.txt
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir={#OutDir}
OutputBaseFilename={#OutBaseName}
SetupIconFile=..\resources\mmex.ico
UninstallDisplayIcon={app}\bin\{#MyAppExeName}
UninstallDisplayName={cm:AppDisplayName} {#MyAppVersion}
Compression=lzma2/normal
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LanguageDetectionMethod=uilanguage
ShowLanguageDialog=no
VersionInfoVersion=1.9.5.1
VersionInfoDescription=Money Manager Ex (Haoke Edition)
VersionInfoProductName=Money Manager Ex

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[CustomMessages]
english.AppDisplayName=Money Manager Ex
chinesesimplified.AppDisplayName=资金管理器扩展版
english.LaunchApp=Launch Money Manager Ex
chinesesimplified.LaunchApp=启动 资金管理器扩展版

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{cm:AppDisplayName}"; Filename: "{app}\bin\{#MyAppExeName}"; IconFilename: "{app}\res\mmex.ico"
Name: "{group}\{cm:UninstallProgram,{cm:AppDisplayName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{cm:AppDisplayName}"; Filename: "{app}\bin\{#MyAppExeName}"; IconFilename: "{app}\res\mmex.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\{#MyAppExeName}"; Description: "{cm:LaunchApp}"; Flags: nowait postinstall skipifsilent
