; Launchme's Windows installer (Inno Setup 6.6 or newer), built by tools/build-installer.ps1:
;   ISCC /DAppVersion=<x.y.z> /DSourceDir=<cmake --install prefix> installer\launchme.iss
; Per user by default, no UAC: the program goes to %LOCALAPPDATA%\Programs\Launchme, a folder its own
; updater (src/platform/updater.hpp) can write to. "Install for all users" (or /ALLUSERS) asks for an
; administrator and uses Program Files; that copy updates by running the next Setup elevated.
; Settings and caches stay per user in %LOCALAPPDATA%\Launchme.
; Running it again over an installed copy upgrades it in place (same AppId).
; The person sees launchme's own window (installer/ui, /DUiDll=<its DLL>); Setup's wizard goes through its pages
; behind it. /CLASSIC=1, a screen reader, a high contrast theme or a Setup built without the DLL: the wizard itself.

#if Ver < EncodeVer(6, 6, 0)
  #error Inno Setup 6.6 or newer is needed (dark mode, WizardStyle=modern dynamic).
#endif
#ifndef AppVersion
  #error Pass /DAppVersion=<x.y.z> (the version in CMakeLists.txt's project()).
#endif
#ifndef AppNumbers
  #define AppNumbers AppVersion ; Without a pre-release's "-beta": a file version has only numbers.
#endif
#ifndef SourceDir
  #error Pass /DSourceDir=<folder> (cmake --install ... --component Runtime --prefix <folder>).
#endif
#ifndef OutputDir
  #define OutputDir "..\build\installer"
#endif

#define AppName "Launchme"
#define AppExe "launchme.exe"
; Never change: it ties upgrades and the uninstall entry together (also in updater.hpp).
#define AppGuid "97E152F6-543A-4A06-B825-E709B1738F2A"

[Setup]
AppId={{{#AppGuid}}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=uxandai
AppPublisherURL=https://uxandai.github.io/launchme-website/
AppSupportURL=https://github.com/uxandai/launchme/issues
AppUpdatesURL=https://github.com/uxandai/launchme/releases
AppCopyright=GPL-3.0-or-later
VersionInfoVersion={#AppNumbers}.0
VersionInfoProductVersion={#AppNumbers}
VersionInfoProductTextVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
; Windows 10/11, 64-bit (also x64 emulation on Arm64).
MinVersion=10.0
#if Ver >= EncodeVer(7, 0, 0)
; Inno Setup 7 builds a 32-bit Setup unless told otherwise.
SetupArchitecture=x64
#endif
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Per user unless Opcje (or /ALLUSERS) chooses all users.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
DefaultDirName={autopf}\{#AppName}
DisableDirPage=auto
DisableProgramGroupPage=yes
DefaultGroupName={#AppName}
UsePreviousAppDir=yes
UsePreviousTasks=yes
; The launcher still running is closed through the Restart Manager, not overwritten under it.
CloseApplications=yes
RestartApplications=no
SetupIconFile=..\res\launchme.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern dynamic
ShowLanguageDialog=no
Compression=lzma2/ultra64
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=launchme-{#AppVersion}-win64-setup
#ifdef Sign
; tools/build-installer.ps1 -Sign defines the "launchme" sign tool for ISCC (/S).
SignTool=launchme
SignedUninstaller=yes
#endif

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "pl"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

[CustomMessages]
en.RemoveData=Also remove your Launchme settings, accounts and caches?%n%n%1%n%nChoose No to keep them for a later install.
pl.RemoveData=Usunąć także ustawienia, konta i pamięć podręczną Launchme?%n%n%1%n%nWybierz Nie, aby zachować je na później.
ptbr.RemoveData=Remover também as configurações, contas e caches do Launchme?%n%n%1%n%nEscolha Não para mantê-los para uma instalação futura.
de.RemoveData=Auch die Einstellungen, Konten und Caches von Launchme entfernen?%n%n%1%n%nWähle Nein, um sie für eine spätere Installation zu behalten.
ru.RemoveData=Удалить также настройки, учётные записи и кэш Launchme?%n%n%1%n%nВыберите «Нет», чтобы сохранить их для следующей установки.
es.RemoveData=¿Eliminar también la configuración, las cuentas y la caché de Launchme?%n%n%1%n%nElige No para conservarlas para una instalación posterior.
en.CloseLaunchme=Launchme is running. Close it, then choose OK to continue.
pl.CloseLaunchme=Launchme jest uruchomiony. Zamknij go, a potem wybierz OK.
ptbr.CloseLaunchme=O Launchme está em execução. Feche-o e escolha OK para continuar.
de.CloseLaunchme=Launchme läuft gerade. Schließe es und wähle dann OK, um fortzufahren.
ru.CloseLaunchme=Launchme запущен. Закройте его, затем нажмите OK, чтобы продолжить.
es.CloseLaunchme=Launchme se está ejecutando. Ciérralo y elige Aceptar para continuar.
en.EnableSteamCef=Enable Steam live sync (creates .cef-enable-remote-debugging in Steam folder)
pl.EnableSteamCef=Włącz synchronizację na żywo ze Steam (tworzy .cef-enable-remote-debugging w folderze Steam)
ptbr.EnableSteamCef=Ativar sincronização ao vivo com o Steam (cria .cef-enable-remote-debugging na pasta do Steam)
de.EnableSteamCef=Steam-Live-Synchronisierung aktivieren (erstellt .cef-enable-remote-debugging im Steam-Ordner)
ru.EnableSteamCef=Включить живую синхронизацию со Steam (создаёт .cef-enable-remote-debugging в папке Steam)
es.EnableSteamCef=Activar sincronización en vivo con Steam (crea .cef-enable-remote-debugging en la carpeta de Steam)
fr.RemoveData=Supprimer aussi vos réglages, comptes et caches de Launchme ?%n%n%1%n%nChoisissez Non pour les garder pour une prochaine installation.
fr.CloseLaunchme=Launchme est en cours d'exécution. Fermez-le, puis choisissez OK pour continuer.
fr.EnableSteamCef=Activer la synchronisation en direct avec Steam (crée .cef-enable-remote-debugging dans le dossier de Steam)
; installer/ui: SetupUiText hands them over (TextsToWindow below).
en.UiTagline=All your games in one place
en.UiInstall=Install
en.UiUpdate=Update
en.UiOptions=Options
en.UiFewerOptions=Fewer options
en.UiFolder=Folder
en.UiChange=Change
en.UiDesktop=Desktop shortcut
en.UiDesktopAbout=launchme's icon beside your other programs
en.UiSteam=Live sync with Steam
en.UiSteamAbout=Collections and hidden games change at once
en.UiEveryone=For everyone on this computer
en.UiEveryoneAbout=Windows will ask for an administrator
en.UiCopying=Copying files
en.UiFinishing=Almost there
en.UiDone=Ready
en.UiDoneAbout=Have fun
en.UiStart=Start launchme
pl.UiTagline=Wszystkie Twoje gry w jednym miejscu
pl.UiInstall=Zainstaluj
pl.UiUpdate=Zaktualizuj
pl.UiOptions=Opcje
pl.UiFewerOptions=Mniej opcji
pl.UiFolder=Folder
pl.UiChange=Zmień
pl.UiDesktop=Skrót na pulpicie
pl.UiDesktopAbout=Ikona launchme obok innych programów
pl.UiSteam=Synchronizacja na żywo ze Steam
pl.UiSteamAbout=Kolekcje i ukryte gry zmieniają się od razu
pl.UiEveryone=Dla wszystkich na tym komputerze
pl.UiEveryoneAbout=Windows zapyta o administratora
pl.UiCopying=Kopiuję pliki
pl.UiFinishing=Już prawie
pl.UiDone=Gotowe
pl.UiDoneAbout=Miłego grania
pl.UiStart=Uruchom launchme
ptbr.UiTagline=Todos os seus jogos em um só lugar
ptbr.UiInstall=Instalar
ptbr.UiUpdate=Atualizar
ptbr.UiOptions=Opções
ptbr.UiFewerOptions=Menos opções
ptbr.UiFolder=Pasta
ptbr.UiChange=Alterar
ptbr.UiDesktop=Atalho na área de trabalho
ptbr.UiDesktopAbout=O ícone do launchme ao lado dos outros programas
ptbr.UiSteam=Sincronização ao vivo com o Steam
ptbr.UiSteamAbout=Coleções e jogos ocultos mudam na hora
ptbr.UiEveryone=Para todos neste computador
ptbr.UiEveryoneAbout=O Windows vai pedir um administrador
ptbr.UiCopying=Copiando arquivos
ptbr.UiFinishing=Quase lá
ptbr.UiDone=Pronto
ptbr.UiDoneAbout=Bom jogo
ptbr.UiStart=Abrir o launchme
es.UiTagline=Todos tus juegos en un solo lugar
es.UiInstall=Instalar
es.UiUpdate=Actualizar
es.UiOptions=Opciones
es.UiFewerOptions=Menos opciones
es.UiFolder=Carpeta
es.UiChange=Cambiar
es.UiDesktop=Acceso directo en el escritorio
es.UiDesktopAbout=El icono de launchme junto a tus otros programas
es.UiSteam=Sincronización en vivo con Steam
es.UiSteamAbout=Las colecciones y los juegos ocultos cambian al momento
es.UiEveryone=Para todos en este equipo
es.UiEveryoneAbout=Windows pedirá un administrador
es.UiCopying=Copiando archivos
es.UiFinishing=Ya casi está
es.UiDone=Listo
es.UiDoneAbout=A disfrutar
es.UiStart=Abrir launchme
de.UiTagline=Alle deine Spiele an einem Ort
de.UiInstall=Installieren
de.UiUpdate=Aktualisieren
de.UiOptions=Optionen
de.UiFewerOptions=Weniger Optionen
de.UiFolder=Ordner
de.UiChange=Ändern
de.UiDesktop=Desktop-Verknüpfung
de.UiDesktopAbout=Das launchme-Symbol neben deinen anderen Programmen
de.UiSteam=Live-Abgleich mit Steam
de.UiSteamAbout=Sammlungen und ausgeblendete Spiele ändern sich sofort
de.UiEveryone=Für alle an diesem Computer
de.UiEveryoneAbout=Windows fragt nach einem Administrator
de.UiCopying=Dateien werden kopiert
de.UiFinishing=Fast fertig
de.UiDone=Fertig
de.UiDoneAbout=Viel Spaß beim Spielen
de.UiStart=launchme starten
ru.UiTagline=Все ваши игры в одном месте
ru.UiInstall=Установить
ru.UiUpdate=Обновить
ru.UiOptions=Параметры
ru.UiFewerOptions=Меньше параметров
ru.UiFolder=Папка
ru.UiChange=Изменить
ru.UiDesktop=Ярлык на рабочем столе
ru.UiDesktopAbout=Значок launchme рядом с другими программами
ru.UiSteam=Живая синхронизация со Steam
ru.UiSteamAbout=Коллекции и скрытые игры меняются сразу
ru.UiEveryone=Для всех на этом компьютере
ru.UiEveryoneAbout=Windows запросит администратора
ru.UiCopying=Копирование файлов
ru.UiFinishing=Почти готово
ru.UiDone=Готово
ru.UiDoneAbout=Приятной игры
ru.UiStart=Запустить launchme
fr.UiTagline=Tous vos jeux au même endroit
fr.UiInstall=Installer
fr.UiUpdate=Mettre à jour
fr.UiOptions=Options
fr.UiFewerOptions=Moins d'options
fr.UiFolder=Dossier
fr.UiChange=Modifier
fr.UiDesktop=Raccourci sur le bureau
fr.UiDesktopAbout=L'icône de launchme à côté de vos autres programmes
fr.UiSteam=Synchronisation en direct avec Steam
fr.UiSteamAbout=Les collections et les jeux masqués changent aussitôt
fr.UiEveryone=Pour tous sur cet ordinateur
fr.UiEveryoneAbout=Windows demandera un administrateur
fr.UiCopying=Copie des fichiers
fr.UiFinishing=Presque fini
fr.UiDone=C'est prêt
fr.UiDoneAbout=Bon jeu
fr.UiStart=Lancer launchme

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "steamcef"; Description: "{cm:EnableSteamCef}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
; Exactly the release ZIP's contents (cmake --install, component Runtime).
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#ifdef UiDll
Source: "{#UiDll}"; DestName: "launchme-setup-ui.dll"; Flags: dontcopy
#endif

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; Let the desktop start the app. A per-user Setup passes RedirectionGuard to its children even with postinstall.
Filename: "{app}\{#AppExe}"; Parameters: "--from-setup"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
; The launcher's own update (/RELAUNCH=1): the new version starts again, as the user, not elevated.
Filename: "{app}\{#AppExe}"; Parameters: "--from-setup"; Flags: nowait runasoriginaluser; Check: Relaunch

[UninstallRun]
; The DualSense over Bluetooth bridge's service (registered only if the player set it up): stopped and removed,
; its pads revealed. Exits at once without a UAC prompt when there is no service.
Filename: "{app}\launchme_dualsense_bridge.exe"; Parameters: "--uninstall-service"; Flags: runhidden waituntilterminated skipifdoesntexist; RunOnceId: "LaunchmeDualSenseBridge"

[InstallDelete]
; An interrupted self-update's leftovers.
Type: filesandordirs; Name: "{app}\.update"
Type: files; Name: "{app}\*.update-old"

[UninstallDelete]
; Files a self-update brought in after this installer ran are not in its log.
Type: filesandordirs; Name: "{app}\assets"
Type: filesandordirs; Name: "{app}\plugin-packages"
Type: filesandordirs; Name: "{app}\.update"
Type: files; Name: "{app}\*.update-old"
Type: dirifempty; Name: "{app}"

[Code]
const
  WindowClass = 'LaunchmeNativeWindow'; // src/main.cpp's main window.

// Started by the launcher's update (src/app/updates.cpp), which closed itself for it.
function Relaunch: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

function DataFolder: String;
begin
  Result := ExpandConstant('{localappdata}\Launchme');
end;

#ifdef UiDll
// ---- launchme's own window (installer/ui/setup_ui.cpp) ----
procedure SetupUiText(Index: Integer; Text: String); external 'SetupUiText@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiStart(Title, OwnFolder, CommonFolder: String; Flags: Integer): Integer; external 'SetupUiStart@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiWait: Integer; external 'SetupUiWait@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiElevate(Setup, Arguments: String): Integer; external 'SetupUiElevate@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiOptions: Integer; external 'SetupUiOptions@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiFolder(Buffer: String; Size: Integer): Integer; external 'SetupUiFolder@files:launchme-setup-ui.dll stdcall delayload setuponly';
procedure SetupUiProgress(Share, Finishing: Integer); external 'SetupUiProgress@files:launchme-setup-ui.dll stdcall delayload setuponly';
procedure SetupUiHide(Form: HWND); external 'SetupUiHide@files:launchme-setup-ui.dll stdcall delayload setuponly';
procedure SetupUiNext(Button: HWND); external 'SetupUiNext@files:launchme-setup-ui.dll stdcall delayload setuponly';
function SetupUiDone: Integer; external 'SetupUiDone@files:launchme-setup-ui.dll stdcall delayload setuponly';
procedure SetupUiClose; external 'SetupUiClose@files:launchme-setup-ui.dll stdcall delayload setuponly';

const
  UiDesktop = 1; // SetupUiOptions
  UiSteam = 2;
  UiEveryone = 4;
  UiMoved = 8;

var
  UiShown: Boolean;   // The window is up and the wizard follows it.
  UiChoices: Integer;
  UiFolder: String;

procedure TextsToWindow(Update: Boolean);
var
  Names: TArrayOfString;
  I: Integer;
begin
  // In the order of setup_ui::Text (setup_screen.hpp).
  Names := ['Tagline', 'Install', 'Options', 'FewerOptions', 'Folder', 'Change', 'Desktop', 'DesktopAbout', 'Steam', 'SteamAbout',
            'Everyone', 'EveryoneAbout', 'Copying', 'Finishing', 'Done', 'DoneAbout', 'Start'];
  if Update then Names[1] := 'Update';
  for I := 0 to GetArrayLength(Names) - 1 do SetupUiText(I, CustomMessage('Ui' + Names[I]));
end;

// Where an installed copy is: this mode's own (Setup already runs as the earlier one did).
function InstalledValue(Name: String): String;
begin
  Result := '';
  if not RegQueryStringValue(HKEY_AUTO, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{' + '{#AppGuid}' + '}_is1', 'Inno Setup: ' + Name, Result) then Result := '';
end;

function InstalledFolder: String;
begin
  Result := RemoveBackslashUnlessRoot(Trim(InstalledValue('App Path')));
end;
#endif

function FindSteamDir: String;
begin
  Result := '';
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Software\Valve\Steam', 'SteamPath', Result) then
    if not RegQueryStringValue(HKEY_LOCAL_MACHINE, 'SOFTWARE\WOW6432Node\Valve\Steam', 'InstallPath', Result) then
      RegQueryStringValue(HKEY_LOCAL_MACHINE, 'SOFTWARE\Valve\Steam', 'InstallPath', Result);
  StringChangeEx(Result, '/', '\', True);
  Result := RemoveBackslashUnlessRoot(Trim(Result));
end;

#ifdef UiDll
function InitializeSetup: Boolean;
var
  Flags: Integer;
  Own, Earlier, Arguments: String;
begin
  Result := True;
  if WizardSilent or (ExpandConstant('{param:CLASSIC|0}') = '1') then Exit;
  try
    Earlier := InstalledFolder;
    Own := Earlier;
    if Own = '' then Own := ExpandConstant('{param:DIR|{autopf}\{#AppName}}');
    Flags := 0;
    if Earlier <> '' then Flags := Flags or 1;
    if FindSteamDir <> '' then Flags := Flags or 2;
    if IsAdminInstallMode then Flags := Flags or 4;
    if Pos('desktopicon', InstalledValue('Selected Tasks')) > 0 then Flags := Flags or 8;    // As chosen the last time.
    if Pos('steamcef', InstalledValue('Deselected Tasks')) > 0 then Flags := Flags or 16;
    TextsToWindow(Earlier <> '');
    if IsAdminInstallMode then UiShown := SetupUiStart('{#AppName} Setup', Own, Own, Flags) = 1
    else UiShown := SetupUiStart('{#AppName} Setup', Own, ExpandConstant('{commonpf}\{#AppName}'), Flags) = 1;
  except
    UiShown := False; // Without the window the wizard does as before.
  end;
  if not UiShown then Exit;
  UiChoices := StrToIntDef(ExpandConstant('{param:UICHOICES|-1}'), -1);
  if UiChoices >= 0 then
    UiFolder := Own // Started again for everyone: all was chosen already.
  else
    while True do
    begin
      if SetupUiWait = 0 then begin SetupUiClose; UiShown := False; Result := False; Exit; end;
      UiChoices := SetupUiOptions;
      UiFolder := StringOfChar(' ', 1024);
      SetLength(UiFolder, SetupUiFolder(UiFolder, 1024));
      if ((UiChoices and UiEveryone) = 0) or IsAdminInstallMode then Break;
      // For everyone: Setup again, as an administrator. Said no there: back to the page.
      Arguments := '/ALLUSERS /UICHOICES=' + IntToStr(UiChoices) + ' /LANG=' + ActiveLanguage;
      if (UiChoices and UiMoved) <> 0 then Arguments := Arguments + ' /DIR="' + UiFolder + '"';
      if SetupUiElevate(ExpandConstant('{srcexe}'), Arguments) = 1 then
      begin
        SetupUiClose; UiShown := False; Result := False; Exit;
      end;
    end;
  SetupUiProgress(0, 0);
end;

procedure InitializeWizard;
begin
  if UiShown then SetupUiHide(WizardForm.Handle);
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Tasks: String;
begin
  if not UiShown then Exit;
  case CurPageID of
    wpSelectDir: if UiFolder <> '' then WizardForm.DirEdit.Text := UiFolder;
    wpSelectTasks:
      begin
        if (UiChoices and UiDesktop) <> 0 then Tasks := 'desktopicon' else Tasks := '!desktopicon';
        if (UiChoices and UiSteam) <> 0 then Tasks := Tasks + ',steamcef' else Tasks := Tasks + ',!steamcef';
        WizardSelectTasks(Tasks);
      end;
    wpPreparing: WizardForm.PreparingYesRadio.Checked := True; // A launchme still running is closed.
    wpInstalling: begin SetupUiNext(0); Exit; end;
    wpFinished:
      begin
        if WizardForm.RunList.Items.Count > 0 then WizardForm.RunList.Checked[0] := SetupUiDone = 1 else SetupUiDone;
        SetupUiNext(WizardForm.NextButton.Handle);
        Exit;
      end;
  end;
  SetupUiNext(WizardForm.NextButton.Handle);
end;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
begin
  if UiShown and (MaxProgress > 0) then SetupUiProgress(Round(CurProgress / MaxProgress * 1000.0), 0);
end;

procedure DeinitializeSetup;
begin
  if UiShown then SetupUiClose;
end;
#endif

procedure CurStepChanged(CurStep: TSetupStep);
var
  SteamDir, FlagFile: String;
begin
#ifdef UiDll
  if (CurStep = ssPostInstall) and UiShown then SetupUiProgress(1000, 1);
#endif
  if (CurStep = ssPostInstall) and WizardIsTaskSelected('steamcef') then
  begin
    SteamDir := FindSteamDir;
    if (SteamDir <> '') and DirExists(SteamDir) then
    begin
      FlagFile := SteamDir + '\.cef-enable-remote-debugging';
      if not FileExists(FlagFile) then
        SaveStringToFile(FlagFile, '', False);
    end;
  end;
end;

// The uninstaller has no Restart Manager: it waits until the launcher is closed (a silent one gives up).
function InitializeUninstall: Boolean;
begin
  Result := True;
  while FindWindowByClassName(WindowClass) <> 0 do
    if UninstallSilent or (MsgBox(CustomMessage('CloseLaunchme'), mbInformation, MB_OKCANCEL) <> IDOK) then
    begin
      Result := False;
      Exit;
    end;
end;

// Personal data stays unless the person asks for it to go (never in a silent uninstall).
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent and DirExists(DataFolder) then
    if SuppressibleMsgBox(FmtMessage(CustomMessage('RemoveData'), [DataFolder]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES then
      DelTree(DataFolder, True, True, True);
end;
