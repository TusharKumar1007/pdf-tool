; TEMPLATE ONLY — 32-bit (x86) Windows Installer for PDF Studio
;
; IMPORTANT: Do NOT compile this with 64-bit build outputs.
; A separate 32-bit build requires compiling/obtaining:
;   - Qt 32-bit (x86) runtime (Qt 5.15 LTS for Win 8.1 or source-built Qt 6 x86 for Win 10)
;   - PDFium win-x86 binary
;   - QPDF msvc32 binary
; Point SourceDir below to the verified 32-bit portable folder before compiling.

#define MyAppName "PDF Studio (32-bit)"
#define MyAppVersion "2.0.0"
#define MyAppPublisher "PDF Studio"
#define MyAppExeName "PdfStudio.exe"
#define SourceDir "..\out\PdfStudio-v2.0.0-win32-portable"

[Setup]
AppId={{B4A1C2D3-7E8F-4A5B-8C9D-0E1F2A3B4C5D}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\PDF Studio
DefaultGroupName=PDF Studio
OutputDir=..\out
OutputBaseFilename=pdf_studio_setup_x86
SetupIconFile=..\assets\icons\app.ico
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x86compatible x64compatible
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\PDF Studio"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\PDF Studio"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon
