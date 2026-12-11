; Inno Setup script for the EverCad Windows installer (Inno Setup 6, https://jrsoftware.org/isinfo.php).
; Do not compile this by hand: scripts\make_installer.ps1 builds the program, gathers it with its Qt and
; Visual C++ runtime files into a staging folder and then runs the compiler with AppVersion and StageDir set.

#ifndef AppVersion
  #error Run scripts\make_installer.ps1 (AppVersion is not defined)
#endif
#ifndef StageDir
  #error Run scripts\make_installer.ps1 (StageDir is not defined)
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
; Keep AppId the same in every release: it is how a newer installer finds and replaces an older install.
AppId={{CD16077C-B456-410D-B8BE-9F8D85C15438}
AppName=EverCad
AppVersion={#AppVersion}
AppVerName=EverCad {#AppVersion}
AppPublisher=EverCad
AppPublisherURL=https://github.com/tojoon884-gif/evercad
AppSupportURL=https://github.com/tojoon884-gif/evercad/issues
AppUpdatesURL=https://github.com/tojoon884-gif/evercad/releases
DefaultDirName={autopf}\EverCad
DefaultGroupName=EverCad
DisableProgramGroupPage=yes
; Installs for the current user without an administrator prompt; the first page offers "all users" too.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\LICENSE
SetupIconFile=..\resources\evercad.ico
UninstallDisplayIcon={app}\evercad.exe
UninstallDisplayName=EverCad {#AppVersion}
OutputDir={#OutputDir}
OutputBaseFilename=EverCad-{#AppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "assocevc"; Description: "Open EverCad models (.evc) with EverCad"; GroupDescription: "File types:"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\EverCad"; Filename: "{app}\evercad.exe"
Name: "{autodesktop}\EverCad"; Filename: "{app}\evercad.exe"; Tasks: desktopicon

[Registry]
; .evc -> EverCad. HKA is the current user's or the machine's classes, matching the install mode.
Root: HKA; Subkey: "Software\Classes\.evc"; Flags: uninsdeletekeyifempty; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\.evc\OpenWithProgids"; Flags: uninsdeletekeyifempty; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\.evc\OpenWithProgids"; ValueType: string; ValueName: "EverCad.Model"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\EverCad.Model"; ValueType: string; ValueName: ""; ValueData: "EverCad model"; Flags: uninsdeletekey; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\EverCad.Model\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\evercad.exe,0"; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\EverCad.Model\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\evercad.exe"" ""%1"""; Tasks: assocevc
Root: HKA; Subkey: "Software\Classes\Applications\evercad.exe"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\evercad.exe\SupportedTypes"; ValueType: string; ValueName: ".evc"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\evercad.exe\SupportedTypes"; ValueType: string; ValueName: ".skp"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\evercad.exe\SupportedTypes"; ValueType: string; ValueName: ".obj"; ValueData: ""

[Run]
Filename: "{app}\evercad.exe"; Description: "{cm:LaunchProgram,EverCad}"; Flags: nowait postinstall skipifsilent
