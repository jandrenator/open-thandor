; ThJaNDoR (Open Thandor Jdnr) - komplettes Setup wie das originale Thandor-Setup, und ein kleines Update
;
; Setup  (Standard):  das ganze Spiel: alle Spieldaten (*.PCK, thandor.dat, Filme), das Programm ThJaNDoR.exe,
;                     alle Mods. Das Programm heisst ThJaNDoR.exe, damit es eine vorhandene thandor.exe (z. B.
;                     das originale Open Thandor 1.0.8) nie ueberschreibt, auch im selben Ordner nicht.
;                     Vorhandene Dateien (Spieldaten, thandor.exe, eigene Einstellungen) bleiben immer, wie sie sind.
; Patch (/DUPDATE):   ohne Spieldaten, wie der Patch von Open Thandor: ThJaNDoR.exe, ThJaNDoR.sym, Erklaerungen und
;                     Mods in einen vorhandenen Thandor-Ordner (mit DATEN.PCK) oder eine ThJaNDoR-Installation.
;                     Ein paar MB; darf auf GitHub (enthaelt keine Daten des Originalspiels).
;
; Bauen: tools/installer-jdnr/build.sh (DATEN=<Ordner mit den Spieldaten> fuer das Setup).
; Das Setup enthaelt die Daten des Originalspiels: nur fuer den eigenen Gebrauch, nicht weitergeben.

Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64
ManifestDPIAware true

!ifndef STAGE
  !define STAGE "stage"
!endif
!ifndef STAND
  !define STAND "18.12.2026"
!endif
!ifndef VERSION4
  !define VERSION4 "1.0.8.1218"
!endif
!ifndef UPDATE
  !ifndef DATEN
    !error "Setup braucht /DDATEN=<Ordner mit den Spieldaten>"
  !endif
!endif

!define PRODUKT "ThJaNDoR"
!define LANGNAME "ThJaNDoR (Open Thandor Jdnr)"
!define EXE "ThJaNDoR.exe"
!define SYM "ThJaNDoR.sym"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ThJaNDoR"
!define APP_KEY "Software\ThJaNDoR"
!define SETUPORDNER "ThJaNDoR-Setup"
!define DEINSTALLER "Deinstallieren.exe"
!define DATENMARKE "daten-vom-setup.txt"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
!include "nsDialogs.nsh"
!include "WinMessages.nsh"

!ifdef UPDATE
  Name "${PRODUKT} - Patch ${STAND}"
  OutFile "${OUTDIR}\ThJaNDoR-Patch-${STAND}.exe"
  BrandingText "${LANGNAME} - Patch ${STAND}"
!else
  Name "${PRODUKT}"
  OutFile "${OUTDIR}\ThJaNDoR-Setup-${STAND}.exe"
  BrandingText "${LANGNAME} - Stand ${STAND}"
!endif
Caption "$(^Name) Setup"
InstallDir "$PROGRAMFILES32\ThJaNDoR"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "${VERSION4}"
VIAddVersionKey /LANG=1031 "ProductName" "${LANGNAME}"
VIAddVersionKey /LANG=1031 "FileDescription" "$(^Name) Setup"
VIAddVersionKey /LANG=1031 "FileVersion" "${VERSION4}"
VIAddVersionKey /LANG=1031 "ProductVersion" "${VERSION4}"
VIAddVersionKey /LANG=1031 "LegalCopyright" "Open Thandor: MIT-Lizenz (idkFoxes und Mitwirkende); Spieldaten gehoeren den Rechteinhabern"

!define MUI_ICON "${STAGE}\setup\thjandor.ico"
!define MUI_UNICON "${STAGE}\setup\thjandor.ico"
!ifdef STIL
  !define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\stil\willkommen.bmp"
!else
  !define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\bild-gross.bmp"
!endif
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\bild-gross.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${STAGE}\setup\bild-kopf.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "${STAGE}\setup\bild-kopf.bmp"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_SMALLDESC

!ifdef STIL
  ; Thandor-Stil: keine weissen Seiten, goldene Thandor-Schrift auf Dunkel, Bilder aus dem Spiel,
  ; klassische Knoepfe wie unter Windows 95 (XPStyle off, siehe unten)
  !define STIL_TEXT "E8D8A8"
  !define STIL_GRUND "0E1114"
  !define STIL_FELD "1A1E22"
  !define MUI_BGCOLOR "${STIL_GRUND}"
  !define MUI_TEXTCOLOR "${STIL_TEXT}"
  !define MUI_FINISHPAGE_LINK_COLOR "${STIL_TEXT}"
  !define MUI_WELCOMEPAGE_TITLE_3LINES
  !define MUI_CUSTOMFUNCTION_GUIINIT StilInit
  !define MUI_CUSTOMFUNCTION_UNGUIINIT un.StilInit
  InstallColors ${STIL_TEXT} ${STIL_GRUND}
  InstProgressFlags smooth colored
  Var StilSchrift
  Var StilTitel
  Var StilKopf
  Var StilKopfB
  Var StilKopfH
  Var StilFertigBild
!endif

Var StartDlg
Var StartBild
Var StartBildHandle
Var Neuinstallation  ; 1 = im Zielordner gab es noch kein ThJaNDoR
Var DatenVorhanden   ; 1 = im Zielordner lagen schon Spieldaten (DATEN.PCK) vor der Installation

; ---------------------------------------------------------------------------
; Seiten

!ifdef UPDATE
  !define MUI_WELCOMEPAGE_TITLE "${PRODUKT}$\r$\nPatch ${STAND}"
  !define MUI_WELCOMEPAGE_TEXT "Dieser Patch macht eine vorhandene Thandor-Vollversion zu ${PRODUKT}: Open Thandor 1.0.8 mit der Jdnr-KI und allen Mods, oder bringt ${PRODUKT} auf den Stand vom ${STAND}.$\r$\n$\r$\nDas Programm kommt als ${EXE} dazu. thandor.exe, Spieldaten, Einstellungen, Spielstände und deine Mod-Werte bleiben, wie sie sind.$\r$\n$\r$\nBitte beende das Spiel, bevor du fortfährst."
!else
  !define MUI_WELCOMEPAGE_TITLE "${PRODUKT}$\r$\nStand ${STAND}"
  !define MUI_WELCOMEPAGE_TEXT "Dieses Setup installiert das komplette Spiel Thandor - Die Invasion mit allen Spieldaten, dazu Open Thandor 1.0.8 mit der Jdnr-KI und allen Mods.$\r$\n$\r$\nDas Programm heißt ${EXE}, damit eine vorhandene thandor.exe nie überschrieben wird. Vorhandene Spieldaten und Einstellungen bleiben ebenfalls.$\r$\n$\r$\nDas Spiel läuft von jedem Laufwerk (C:, D:, ...)."
!endif
; Startbild wie das Autostart-Fenster der Original-CD: Knoepfe auf dem Titelbild, fuellt das ganze Fenster
!ifdef STARTBMP
Page custom StartSeite StartSeiteVerlassen
!endif
!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW StilWillkommen
!endif
!insertmacro MUI_PAGE_WELCOME

!ifdef UPDATE
  !define MUI_PAGE_HEADER_TEXT "Thandor-Ordner wählen"
  !define MUI_PAGE_HEADER_SUBTEXT "Wo ist Thandor installiert?"
  !define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle den Ordner, in dem Thandor installiert ist (er enthält DATEN.PCK), oder deinen ThJaNDoR-Ordner. ${EXE} kommt dorthin, thandor.exe bleibt unberührt."
!else
  !define MUI_PAGE_HEADER_TEXT "Zielordner"
  !define MUI_PAGE_HEADER_SUBTEXT "Wohin soll ${PRODUKT} installiert werden?"
  !define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle den Ordner für ${PRODUKT}. Jedes Laufwerk geht. Ein neuer Ordner ist am saubersten. Wählst du einen Ordner, in dem schon Thandor liegt, kommt ${EXE} nur dazu: thandor.exe und die vorhandenen Spieldaten werden nicht angefasst."
!endif
!define MUI_DIRECTORYPAGE_TEXT_DESTINATION "Ordner für ${PRODUKT}"
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE PruefeZiel
!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW StilZiel
!endif
!insertmacro MUI_PAGE_DIRECTORY

!ifndef UPDATE
  !define MUI_COMPONENTSPAGE_TEXT_TOP "Spiel, Spieldaten und Mods werden immer installiert."
  !ifdef STIL
    !define MUI_PAGE_CUSTOMFUNCTION_SHOW StilAuswahl
  !endif
  !insertmacro MUI_PAGE_COMPONENTS
!endif

!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW StilInstallation
!endif
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "${PRODUKT} jetzt starten"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\LIESMICH-Jdnr.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "LIESMICH anzeigen"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_TITLE "Fertig!"
!define MUI_FINISHPAGE_BUTTON "Fertig"
!define MUI_FINISHPAGE_TEXT "${PRODUKT} ist installiert in$\r$\n$INSTDIR$\r$\nStart über Startmenü, Desktop oder ${EXE}."
!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW StilFertig
!endif
!insertmacro MUI_PAGE_FINISH

!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW un.StilDeinstallation
!endif
UninstallButtonText "Entfernen"
!define MUI_UNCONFIRMPAGE_TEXT_TOP "${PRODUKT} wird aus diesem Ordner entfernt. Ob Spielstände und Einstellungen bleiben sollen, fragt die Deinstallation gleich. Klicke auf Entfernen."
!define MUI_UNCONFIRMPAGE_TEXT_LOCATION "Ordner"
!insertmacro MUI_UNPAGE_CONFIRM
!ifdef STIL
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW un.StilDeinstallation
!endif
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "German"

!ifdef STIL
; MUI schaltet XP-Stil ein; klassische Knoepfe und Felder wie unter Windows 95 (und nur so nehmen Haekchen die Farben an)
XPStyle off

; ---------------------------------------------------------------------------
; Thandor-Stil

!macro StilFunktionen UN
Function ${UN}StilInit
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "${STAGE}\setup\stil\*.bmp"
  File "${STAGE}\setup\stil\thandor.ttf"
  ; Thandor-Schrift nur fuer dieses Programm (FR_PRIVATE); scharf bei 15 Pixel, ab 200 % Anzeige doppelt so gross
  System::Call 'gdi32::AddFontResourceExW(w "$PLUGINSDIR\thandor.ttf", i 0x10, p 0)'
  System::Call 'user32::GetDC(p 0) p .r1'
  System::Call 'gdi32::GetDeviceCaps(p r1, i 90) i .r2'
  System::Call 'user32::ReleaseDC(p 0, p r1)'
  IntOp $2 $2 + 24
  IntOp $2 $2 / 96
  ${If} $2 < 1
    StrCpy $2 1
  ${EndIf}
  IntOp $3 $2 * -15
  System::Call 'gdi32::CreateFontW(i r3, i 0, i 0, i 0, i 400, i 0, i 0, i 0, i 1, i 0, i 0, i 3, i 0, w "Thandor") p .r4'
  StrCpy $StilSchrift $4
  IntOp $3 $2 * -30
  System::Call 'gdi32::CreateFontW(i r3, i 0, i 0, i 0, i 400, i 0, i 0, i 0, i 1, i 0, i 0, i 3, i 0, w "Thandor") p .r4'
  StrCpy $StilTitel $4

  ; Fenster dunkel, Knoepfe und Schriftzug unten in der Thandor-Schrift
  SetCtlColors $HWNDPARENT ${STIL_TEXT} ${STIL_GRUND}
  SetCtlColors $mui.Branding.Text 77705E ${STIL_GRUND}
  SetCtlColors $mui.Branding.Background 77705E ${STIL_GRUND}
  SendMessage $mui.Branding.Text ${WM_SETFONT} $StilSchrift 0
  SendMessage $mui.Branding.Background ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 1
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 2
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 3
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0

  ; Kopfleiste: ein Bild (Szene aus dem Spiel mit Titel und Logo) ueber dem ganzen Kopfbereich
  System::Call '*(i,i,i,i) p .r1'
  System::Call 'user32::GetWindowRect(p $mui.Header.Background, p r1)'
  System::Call 'user32::MapWindowPoints(p 0, p $HWNDPARENT, p r1, i 2)'
  System::Call '*$1(i .r4, i .r5, i .r6, i .r7)'
  System::Free $1
  IntOp $StilKopfB $6 - $4
  IntOp $StilKopfH $7 - $5
  System::Call 'user32::CreateWindowExW(i 0, w "STATIC", w "", i 0x4000000E, i r4, i r5, i $StilKopfB, i $StilKopfH, p $HWNDPARENT, p 0, p 0, p 0) p .r0'
  StrCpy $StilKopf $0
  System::Call 'user32::SetWindowPos(p $StilKopf, p 0, i 0, i 0, i 0, i 0, i 0x13)'
FunctionEnd

; Kopfbild wechseln (Stack: Dateiname im Plugin-Ordner)
Function ${UN}StilKopfbild
  Exch $0
  Push $1
  Push $2
  System::Call 'user32::LoadImageW(p 0, w "$PLUGINSDIR\$0", i 0, i $StilKopfB, i $StilKopfH, i 0x10) p .r1'
  SendMessage $StilKopf 0x172 0 $1 $2
  ${If} $2 <> 0
    System::Call 'gdi32::DeleteObject(p r2)'
  ${EndIf}
  ShowWindow $StilKopf ${SW_SHOW}
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

; innere Seite einfaerben (Stack: Kopfbild)
Function ${UN}StilSeite
  Call ${UN}StilKopfbild
  Push $0
  Push $1
  Push $2
  ShowWindow $mui.Header.Text ${SW_HIDE}
  ShowWindow $mui.Header.SubText ${SW_HIDE}
  ShowWindow $mui.Header.Image ${SW_HIDE}
  ShowWindow $mui.Header.Background ${SW_HIDE}
  FindWindow $0 "#32770" "" $HWNDPARENT
  SetCtlColors $0 ${STIL_TEXT} ${STIL_GRUND}
  StrCpy $1 0
  ${Do}
    FindWindow $1 "" "" $0 $1
    ${If} $1 == 0
      ${ExitDo}
    ${EndIf}
    SendMessage $1 ${WM_SETFONT} $StilSchrift 1
    System::Call 'user32::GetClassNameW(p r1, w .r2, i 64)'
    ${If} $2 == "Edit"
      SetCtlColors $1 ${STIL_TEXT} ${STIL_FELD}
    ${ElseIf} $2 == "SysTreeView32"
      SendMessage $1 0x111D 0 0x00221E1A  ; TVM_SETBKCOLOR (BGR von STIL_FELD)
      SendMessage $1 0x111E 0 0x00A8D8E8  ; TVM_SETTEXTCOLOR (BGR von STIL_TEXT)
    ${ElseIf} $2 == "SysListView32"
      SendMessage $1 0x1001 0 0x00141110  ; LVM_SETBKCOLOR (BGR von STIL_GRUND)
      SendMessage $1 0x1026 0 0x00141110  ; LVM_SETTEXTBKCOLOR
      SendMessage $1 0x1024 0 0x00A8D8E8  ; LVM_SETTEXTCOLOR
    ${ElseIf} $2 == "msctls_progress32"
      SendMessage $1 0x0409 0 0x0040A0C8  ; PBM_SETBARCOLOR: Thandor-Gold
      SendMessage $1 0x2001 0 0x00221E1A  ; PBM_SETBKCOLOR
    ${Else}
      SetCtlColors $1 ${STIL_TEXT} ${STIL_GRUND}
    ${EndIf}
  ${Loop}
  Pop $2
  Pop $1
  Pop $0
FunctionEnd
!macroend
!insertmacro StilFunktionen ""
!insertmacro StilFunktionen "un."

Function StilWillkommen
  ShowWindow $StilKopf ${SW_HIDE}
  SendMessage $mui.WelcomePage.Title ${WM_SETFONT} $StilTitel 1
  SendMessage $mui.WelcomePage.Text ${WM_SETFONT} $StilSchrift 1
FunctionEnd

Function StilZiel
!ifdef UPDATE
  Push "kopf-patchziel.bmp"
!else
  Push "kopf-ziel.bmp"
!endif
  Call StilSeite
FunctionEnd

!ifndef UPDATE
Function StilAuswahl
  Push "kopf-auswahl.bmp"
  Call StilSeite
FunctionEnd
!endif

Function StilInstallation
!ifdef UPDATE
  Push "kopf-patchinstall.bmp"
!else
  Push "kopf-install.bmp"
!endif
  Call StilSeite
FunctionEnd

; am Ende der Installation (aus dem letzten Abschnitt)
Function StilInstallationFertig
!ifdef UPDATE
  Push "kopf-patchfertig.bmp"
!else
  Push "kopf-fertig.bmp"
!endif
  Call StilKopfbild
FunctionEnd

Function StilFertig
  ShowWindow $StilKopf ${SW_HIDE}
  SendMessage $mui.FinishPage.Title ${WM_SETFONT} $StilTitel 1
  SendMessage $mui.FinishPage.Text ${WM_SETFONT} $StilSchrift 1
  SendMessage $mui.FinishPage.Run ${WM_SETFONT} $StilSchrift 1
  SendMessage $mui.FinishPage.ShowReadme ${WM_SETFONT} $StilSchrift 1
  ${NSD_SetStretchedImage} $mui.FinishPage.Image "$PLUGINSDIR\fertig.bmp" $StilFertigBild
FunctionEnd

Function un.StilDeinstallation
  Push "kopf-deinstall.bmp"
  Call un.StilSeite
FunctionEnd
!endif

!ifdef STARTBMP
; ---------------------------------------------------------------------------
; Startbild

!macro StartKnopf X1 Y1 X2 Y2 FUNKTION
  ; Koordinaten im Bild (799x580), umgerechnet auf die Fenstergroesse $R8 x $R9
  IntOp $R0 $R8 * ${X1}
  IntOp $R0 $R0 / 799
  IntOp $R1 $R9 * ${Y1}
  IntOp $R1 $R1 / 580
  IntOp $R2 ${X2} - ${X1}
  IntOp $R2 $R2 * $R8
  IntOp $R2 $R2 / 799
  IntOp $R3 ${Y2} - ${Y1}
  IntOp $R3 $R3 * $R9
  IntOp $R3 $R3 / 580
  ${NSD_CreateLabel} $R0 $R1 $R2 $R3 ""
  Pop $R4
  SetCtlColors $R4 "" transparent
  ${NSD_OnClick} $R4 ${FUNKTION}
!macroend

Function StartSeite
  nsDialogs::Create 1044
  Pop $StartDlg
  ${If} $StartDlg == error
    Abort
  ${EndIf}
  ; das ganze Fenster: Knoepfe, Linie und Schriftzug unten ausblenden, Seite ueber den Innenraum legen
  GetDlgItem $0 $HWNDPARENT 1
  ShowWindow $0 ${SW_HIDE}
  GetDlgItem $0 $HWNDPARENT 2
  ShowWindow $0 ${SW_HIDE}
  GetDlgItem $0 $HWNDPARENT 3
  ShowWindow $0 ${SW_HIDE}
  ShowWindow $mui.Branding.Background ${SW_HIDE}
  ShowWindow $mui.Branding.Text ${SW_HIDE}
  ShowWindow $mui.Line.Standard ${SW_HIDE}
  ShowWindow $mui.Line.FullWindow ${SW_HIDE}
  ShowWindow $mui.Header.Text ${SW_HIDE}
  ShowWindow $mui.Header.SubText ${SW_HIDE}
  ShowWindow $mui.Header.Image ${SW_HIDE}
  ShowWindow $mui.Header.Background ${SW_HIDE}
  GetDlgItem $0 $HWNDPARENT 1036
  ShowWindow $0 ${SW_HIDE}
!ifdef STIL
  ShowWindow $StilKopf ${SW_HIDE}
!endif
  System::Call '*(i,i,i,i) p .r1'
  System::Call 'user32::GetClientRect(p $HWNDPARENT, p r1)'
  System::Call '*$1(i,i,i .R8,i .R9)'
  System::Free $1
  System::Call 'user32::SetWindowPos(p $StartDlg, p 0, i 0, i 0, i R8, i R9, i 0x0040)'

  File "/oname=$PLUGINSDIR\start.bmp" "${STARTBMP}"
  File "/oname=$PLUGINSDIR\LIESMICH.txt" "${STAGE}\LIESMICH-Jdnr.txt"
  ; erst die Knoepfe, dann das Bild (es liegt darunter)
  !insertmacro StartKnopf 95 11 270 43 StartInstallieren
  !insertmacro StartKnopf 95 68 270 99 StartLiesmich
  !insertmacro StartKnopf 290 68 465 99 StartNetz
  !insertmacro StartKnopf 290 126 465 159 StartBeenden
  ${NSD_CreateBitmap} 0 0 $R8 $R9 ""
  Pop $StartBild
  ${NSD_SetStretchedImage} $StartBild "$PLUGINSDIR\start.bmp" $StartBildHandle
  nsDialogs::Show
  ${NSD_FreeImage} $StartBildHandle
FunctionEnd

Function StartSeiteZurueck
  GetDlgItem $0 $HWNDPARENT 1
  ShowWindow $0 ${SW_SHOW}
  GetDlgItem $0 $HWNDPARENT 2
  ShowWindow $0 ${SW_SHOW}
  GetDlgItem $0 $HWNDPARENT 3
  ShowWindow $0 ${SW_SHOW}
  ShowWindow $mui.Branding.Background ${SW_SHOW}
  ShowWindow $mui.Branding.Text ${SW_SHOW}
  ShowWindow $mui.Header.Background ${SW_SHOW}
  ShowWindow $mui.Header.Text ${SW_SHOW}
  ShowWindow $mui.Header.SubText ${SW_SHOW}
  ShowWindow $mui.Header.Image ${SW_SHOW}
  ShowWindow $mui.Line.Standard ${SW_SHOW}
  GetDlgItem $0 $HWNDPARENT 1036
  ShowWindow $0 ${SW_SHOW}
FunctionEnd

Function StartSeiteVerlassen
  Call StartSeiteZurueck
FunctionEnd

Function StartInstallieren
  Pop $0
  SendMessage $HWNDPARENT 0x408 1 0
FunctionEnd

Function StartLiesmich
  Pop $0
  ExecShell "open" "$PLUGINSDIR\LIESMICH.txt"
FunctionEnd

Function StartNetz
  Pop $0
  ExecShell "open" "https://github.com/jandrenator/open-thandor"
FunctionEnd

Function StartBeenden
  Pop $0
  Quit
FunctionEnd

!endif

; ---------------------------------------------------------------------------
; Hilfen

!macro IstThJaNDoROrdner ORDNER ERGEBNIS
  StrCpy ${ERGEBNIS} 0
  ${If} ${FileExists} "${ORDNER}\${SETUPORDNER}\${DEINSTALLER}"
    StrCpy ${ERGEBNIS} 1
  ${EndIf}
!macroend

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "${PRODUKT} braucht ein 64-Bit-Windows (Windows 10 oder 11)." /SD IDOK
    Abort
  ${EndIf}
  ; eine fruehere Installation vorschlagen (ein mit /D= gegebener Ordner gilt)
  ${If} $INSTDIR == "$PROGRAMFILES32\ThJaNDoR"
    SetRegView 64
    ReadRegStr $0 HKLM "${APP_KEY}" "Ordner"
    ${If} $0 != ""
    ${AndIf} ${FileExists} "$0\${SETUPORDNER}\${DEINSTALLER}"
      StrCpy $INSTDIR $0
    ${EndIf}
!ifdef UPDATE
    ; Patch ohne ThJaNDoR: der Ordner des originalen Setups (32-Bit-Ansicht)
    ${IfNot} ${FileExists} "$INSTDIR\${EXE}"
      SetRegView 32
      ReadRegStr $0 HKLM "Software\Planet4\Thandor" "Pfad"
      SetRegView 64
      StrCpy $1 $0 1 -1
      ${If} $1 == "\"
        StrCpy $0 $0 -1
      ${EndIf}
      ${If} ${FileExists} "$0\DATEN.PCK"
        StrCpy $INSTDIR $0
      ${ElseIf} ${FileExists} "$PROGRAMFILES32\Thandor\DATEN.PCK"
        StrCpy $INSTDIR "$PROGRAMFILES32\Thandor"
      ${EndIf}
    ${EndIf}
!endif
  ${EndIf}
FunctionEnd

Function PruefeZiel
!ifdef UPDATE
  ${IfNot} ${FileExists} "$INSTDIR\${EXE}"
  ${AndIfNot} ${FileExists} "$INSTDIR\DATEN.PCK"
    MessageBox MB_OK|MB_ICONEXCLAMATION "Im Ordner$\r$\n$INSTDIR$\r$\nliegt weder Thandor (DATEN.PCK) noch ${EXE}.$\r$\nBitte wähle den Ordner, in dem Thandor installiert ist." /SD IDOK
    Abort
  ${EndIf}
!else
  ; der Ordner darf nicht der Windows- oder Programme-Ordner selbst sein
  ${If} $INSTDIR == $WINDIR
  ${OrIf} $INSTDIR == $PROGRAMFILES32
  ${OrIf} $INSTDIR == $PROGRAMFILES64
    MessageBox MB_OK|MB_ICONEXCLAMATION "Bitte wähle einen eigenen Ordner für ${PRODUKT}." /SD IDOK
    Abort
  ${EndIf}
!endif
FunctionEnd

Function PruefeLaeuft
  ${If} ${FileExists} "$INSTDIR\${EXE}"
    ClearErrors
    FileOpen $0 "$INSTDIR\${EXE}" a
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "${PRODUKT} läuft noch (${EXE} ist gesperrt).$\r$\nBitte das Spiel beenden und das Setup erneut starten." /SD IDOK
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}
FunctionEnd

; ---------------------------------------------------------------------------
; Abschnitte

Section "Spiel ${LANGNAME}" SEC_PROGRAMM
  SectionIn RO
  ${If} ${Silent}
    Call PruefeZiel
  ${EndIf}
  Call PruefeLaeuft
  !insertmacro IstThJaNDoROrdner $INSTDIR $1
  ${If} $1 == 1
    StrCpy $Neuinstallation 0
  ${Else}
    StrCpy $Neuinstallation 1
  ${EndIf}
  StrCpy $DatenVorhanden 0
  ${If} ${FileExists} "$INSTDIR\DATEN.PCK"
    StrCpy $DatenVorhanden 1
  ${EndIf}

  SetOutPath "$INSTDIR"
  CreateDirectory "$INSTDIR\${SETUPORDNER}"

  ; bisherige ThJaNDoR.exe sichern (nur die letzte); eine thandor.exe wird nie angefasst
  ${If} ${FileExists} "$INSTDIR\${EXE}"
    Delete "$INSTDIR\${SETUPORDNER}\ThJaNDoR-vorher.exe"
    CopyFiles /SILENT "$INSTDIR\${EXE}" "$INSTDIR\${SETUPORDNER}\ThJaNDoR-vorher.exe"
    DetailPrint "Bisherige ${EXE} gesichert: ${SETUPORDNER}\ThJaNDoR-vorher.exe"
  ${EndIf}

  ; Programm: immer ersetzen
  SetOverwrite on
  File "/oname=${EXE}" "${STAGE}\thandor.exe"
  File "/oname=${SYM}" "${STAGE}\thandor.sym"
  File "${STAGE}\Jdnr-Erklaerungen.txt"
  File "${STAGE}\LIESMICH-Jdnr.txt"
  SetOutPath "$INSTDIR\${SETUPORDNER}"
  File "/oname=ThJaNDoR.ico" "${STAGE}\setup\thjandor.ico"
  File "${STAGE}\OpenThandorJdnr\LICENSE-OpenThandor.txt"
  File /nonfatal "${STAGE}\OpenThandorJdnr\LICENSE-SDL3.txt"
  File "${STAGE}\OpenThandorJdnr\LICENSE-miniz.txt"
  File "${STAGE}\OpenThandorJdnr\stand.txt"
  ; SDL3.dll: nur wenn keine da ist (eine vorhandene gehoert vielleicht zu einer thandor.exe daneben)
  SetOutPath "$INSTDIR"
  SetOverwrite off
  File "${STAGE}\SDL3.dll"
  File "${STAGE}\setup\thandor.ico"
  SetOverwrite on

  CreateDirectory "$INSTDIR\save"
  CreateDirectory "$INSTDIR\protokolle"
  CreateDirectory "$INSTDIR\mods"
SectionEnd

!ifndef UPDATE
Section "Spieldaten (alle PCK-Dateien, Filme)" SEC_DATEN
  SectionIn RO
  ; vorhandene Dateien bleiben (eigene oder veraenderte PCKs, z. B. vom Karteneditor)
  ${If} $DatenVorhanden == 1
    DetailPrint "Im Ordner liegen schon Spieldaten; es kommen nur fehlende Dateien dazu."
  ${Else}
    FileOpen $0 "$INSTDIR\${SETUPORDNER}\${DATENMARKE}" w
    FileWrite $0 "Die Spieldaten in diesem Ordner hat das Setup von ${PRODUKT} installiert; die Deinstallation entfernt sie.$\r$\n"
    FileClose $0
  ${EndIf}
  SetOverwrite off
  SetOutPath "$INSTDIR"
  File /r "${DATEN}\*.*"
  SetOverwrite on
SectionEnd
!endif

; Mods und KI-Dateien des Pakets: nur, was noch fehlt (eigene Werte werden nie ueberschrieben)
Section "-Mod-Dateien" SEC_MODS
  SetOverwrite off
  SetOutPath "$INSTDIR\mods"
  File "${STAGE}\mods\*.ini"
  SetOutPath "$INSTDIR\ki-plaetze"
  File "${STAGE}\ki-plaetze\*.txt"
  SetOutPath "$INSTDIR"
  File "${STAGE}\ki-werte.ini"
  ; ki.ini nur in einem Ordner ohne thandor.ini: das Spiel uebernimmt sie beim ersten Start in thandor.ini [ki]
  ; und loescht sie; sonst wuerde sie die eigenen KI-Einstellungen ersetzen
  ${If} $Neuinstallation == 1
  ${AndIfNot} ${FileExists} "$INSTDIR\thandor.ini"
    File "${STAGE}\ki.ini"
  ${EndIf}
  SetOverwrite on
SectionEnd

Section "Verknüpfung im Startmenü" SEC_STARTMENUE
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\${PRODUKT}"
  SetOutPath "$INSTDIR"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\${PRODUKT}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\${SETUPORDNER}\ThJaNDoR.ico" 0
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\Jdnr-Erklärungen.lnk" "$INSTDIR\Jdnr-Erklaerungen.txt"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\LIESMICH.lnk" "$INSTDIR\LIESMICH-Jdnr.txt"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\Spielordner.lnk" "$INSTDIR"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\${PRODUKT} deinstallieren.lnk" "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
SectionEnd

Section "Verknüpfung auf dem Desktop" SEC_DESKTOP
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  CreateShortcut "$DESKTOP\${PRODUKT}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\${SETUPORDNER}\ThJaNDoR.ico" 0
SectionEnd

Section "-Abschluss"
  ; Ein 64-Bit-Programm bekommt keine UAC-Dateivirtualisierung: das Spiel schreibt thandor.ini, Protokolle und
  ; Spielstaende neben sich. Darum duerfen Benutzer den Spielordner aendern (wie beim Patch-Installer von 1.0.8).
  DetailPrint "Gebe dem Spielordner Schreibrechte für Benutzer ..."
  nsExec::ExecToLog 'icacls "$INSTDIR" /grant *S-1-5-32-545:(OI)(CI)M /T /C /Q'
  Pop $0

  WriteUninstaller "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
  SetRegView 64
  WriteRegStr HKLM "${APP_KEY}" "Ordner" "$INSTDIR"
  WriteRegStr HKLM "${APP_KEY}" "Stand" "${STAND}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${LANGNAME}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "1.0.8 Jdnr, Stand ${STAND}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Open Thandor Jdnr"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${SETUPORDNER}\ThJaNDoR.ico"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\${SETUPORDNER}\${DEINSTALLER}$\""
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
!ifdef STIL
  ${IfNot} ${Silent}
    Call StilInstallationFertig
  ${EndIf}
!endif
SectionEnd

!ifndef UPDATE
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_PROGRAMM} "${EXE} (64 Bit, Vulkan/DirectX 12), Erklärungen und alle Mods: Jdnr, Gefecht, Grafik, Sandkasten, Spielhilfen, Wegfindung."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DATEN} "Alle Spieldaten von Thandor. Dateien, die schon im Ordner liegen, bleiben."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_STARTMENUE} "Startmenü-Ordner ${PRODUKT} mit Spiel, Erklärungen und Deinstallation."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DESKTOP} "Symbol ${PRODUKT} auf dem Desktop."
!insertmacro MUI_FUNCTION_DESCRIPTION_END
!endif

; ---------------------------------------------------------------------------
; Deinstallation: entfernt nur, was ThJaNDoR gehoert; eine thandor.exe und fremde Spieldaten bleiben.

Section "Uninstall"
  GetFullPathName $0 "$INSTDIR\.."
  StrCpy $INSTDIR $0
  ${IfNot} ${FileExists} "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
    MessageBox MB_OK|MB_ICONSTOP "Der Spielordner wurde nicht gefunden." /SD IDOK
    Abort
  ${EndIf}
  ClearErrors
  FileOpen $1 "$INSTDIR\${EXE}" a
  ${If} ${Errors}
    MessageBox MB_OK|MB_ICONSTOP "${PRODUKT} läuft noch. Bitte das Spiel beenden." /SD IDOK
    Abort
  ${EndIf}
  FileClose $1

  Delete "$INSTDIR\${EXE}"
  Delete "$INSTDIR\${SYM}"
  Delete "$INSTDIR\Jdnr-Erklaerungen.txt"
  Delete "$INSTDIR\LIESMICH-Jdnr.txt"

  ; Spieldaten nur, wenn das Setup sie in einen leeren Ordner gelegt hat und keine thandor.exe daneben liegt
  ${If} ${FileExists} "$INSTDIR\${SETUPORDNER}\${DATENMARKE}"
  ${AndIfNot} ${FileExists} "$INSTDIR\thandor.exe"
    MessageBox MB_YESNO|MB_ICONQUESTION "Spielstände, Einstellungen und Mod-Werte behalten?$\r$\n$\r$\nJa: save\, thandor.ini, mods\ und die Protokolle bleiben im Ordner$\r$\n$INSTDIR$\r$\nNein: der ganze Ordner wird geleert." /SD IDYES IDYES behalten
      RMDir /r "$INSTDIR\save"
      RMDir /r "$INSTDIR\mods"
      RMDir /r "$INSTDIR\protokolle"
      RMDir /r "$INSTDIR\ki-plaetze"
      Delete "$INSTDIR\thandor.ini"
      Delete "$INSTDIR\thandor.ini.tmp"
      Delete "$INSTDIR\ki.ini"
      Delete "$INSTDIR\ki.ini.alt"
      Delete "$INSTDIR\ki-werte.ini"
      Delete "$INSTDIR\thandor.log"
    behalten:
    Delete "$INSTDIR\*.pck"
    Delete "$INSTDIR\thandor.dat"
    Delete "$INSTDIR\SDL3.dll"
    RMDir /r "$INSTDIR\flm"
    RMDir /r "$INSTDIR\shots"
  ${EndIf}
  RMDir /r "$INSTDIR\${SETUPORDNER}"

  SetShellVarContext all
  Delete "$DESKTOP\${PRODUKT}.lnk"
  RMDir /r "$SMPROGRAMS\${PRODUKT}"

  SetRegView 64
  DeleteRegKey HKLM "${UNINST_KEY}"
  DeleteRegKey HKLM "${APP_KEY}"
  RMDir "$INSTDIR"
SectionEnd
