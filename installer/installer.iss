; Inno Setup Script for PDF Studio v2.0.0 (Windows 10 1809+ / Windows 11 x64)
; Output: out\pdf_studio_setup.exe
;
; Prerequisite: run scripts\package.ps1 first so out\PdfStudio-v2.0.0-win64-portable\
; contains PdfStudio.exe, Qt 6 DLLs, plugins, pdfium.dll, qpdf29.dll, and licenses.
;
; NOTE ON 32-BIT vs 64-BIT:
; This installer bundles 64-bit binaries (Qt 6.8.2 x64 + PDFium win-x64 + QPDF msvc64),
; so it strictly targets 64-bit Windows (x64compatible). A 64-bit executable cannot
; run on a 32-bit OS. See installer_x86_legacy_template.iss for a future x86 build.

#define MyAppName "PDF Studio"
#define MyAppVersion "2.0.0"
#define MyAppPublisher "PDF Studio"
#define MyAppExeName "PdfStudio.exe"
#define SourceDir "..\out\PdfStudio-v2.0.0-win64-portable"

[Setup]
AppId={{8E92D6B4-5C1F-4F2A-9B3C-6F4A2D1E7C90}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} v{#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
LicenseFile=..\THIRD_PARTY_LICENSES.txt
OutputDir=..\out
OutputBaseFilename=pdf_studio_setup
SetupIconFile=..\assets\icons\app.ico
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
