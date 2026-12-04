[Setup]
AppId=KapoySticky.Desktop
AppName=Kapoy Sticky
AppVersion=1.6.2
DefaultDirName={localappdata}\Programs\KapoySticky
DefaultGroupName=Kapoy Sticky
PrivilegesRequired=lowest
CloseApplications=yes
RestartApplications=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\installer-output
OutputBaseFilename=KapoySticky-Setup
Compression=lzma2
SolidCompression=yes
SetupIconFile=..\assets\kapoy.ico
UninstallDisplayIcon={app}\KapoySticky.exe
[Files]
Source: "..\publish\KapoySticky.exe"; DestDir: "{app}"; Flags: ignoreversion
[Icons]
Name: "{group}\Kapoy Sticky"; Filename: "{app}\KapoySticky.exe"; IconFilename: "{app}\KapoySticky.exe"; AppUserModelID: "Kapoy.Sticky.Desktop"
[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked
[Icons]
Name: "{autodesktop}\Kapoy Sticky"; Filename: "{app}\KapoySticky.exe"; Tasks: desktopicon; IconFilename: "{app}\KapoySticky.exe"; AppUserModelID: "Kapoy.Sticky.Desktop"
[Run]
Filename: "{app}\KapoySticky.exe"; Description: "Launch Kapoy Sticky"; Flags: nowait postinstall skipifsilent
