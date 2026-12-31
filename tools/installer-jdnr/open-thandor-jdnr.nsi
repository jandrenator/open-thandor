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
!define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\bild-gross.bmp"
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
  Var StilVoll
  Var StilFortschritt
  Var StilPinselAlt
  Var StilPinselAlt2
  Var StilBildAlt
  Var StilBildAlt2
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
  !define MUI_WELCOMEPAGE_TEXT "Dieser Patch macht eine vorhandene Thandor-Vollversion zu ${PRODUKT}: Open Thandor 1.0.8 mit der Jdnr-KI und allen Mods.$\r$\n$\r$\n${EXE} kommt dazu. thandor.exe, Spieldaten, Einstellungen und deine Mod-Werte bleiben, wie sie sind."
!else
  !define MUI_WELCOMEPAGE_TITLE "${PRODUKT}$\r$\nStand ${STAND}"
  !define MUI_WELCOMEPAGE_TEXT "Dieses Setup installiert das komplette Spiel Thandor - Die Invasion mit allen Spieldaten, dazu Open Thandor 1.0.8 mit der Jdnr-KI und allen Mods.$\r$\n$\r$\nDas Programm heißt ${EXE}, eine vorhandene thandor.exe wird nie überschrieben. Läuft von jedem Laufwerk."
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
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW un.StilBestaetigen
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
; Thandor-Stil: jede Seite hat ein Bild aus dem Spiel als ganzen Hintergrund (Kopf, Seite und Knopfleiste aus einem
; Bild). Das Bild wird als Muster-Pinsel des Fensters und der Seite eingesetzt (NSIS-Farbstruktur von SetCtlColors:
; text, bkc, lbStyle, bkb, bkmode, flags; ohne CC_BKB gibt NSIS bkb unveraendert zurueck), Texte liegen
; durchsichtig darauf. Texte, die sich aendern, bekommen ein dunkles Feld (sonst bleiben alte Buchstaben stehen).

!macro StilFunktionen UN
Function ${UN}StilInit
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "${STAGE}\setup\stil\*.bmp"
  File "${STAGE}\setup\stil\thandor.ttf"
  ; Thandor-Schrift nur fuer dieses Programm (FR_PRIVATE), geglaettet, mit der Anzeige-Skalierung
  System::Call 'gdi32::AddFontResourceExW(w "$PLUGINSDIR\thandor.ttf", i 0x10, p 0)'
  System::Call 'user32::GetDC(p 0) p .r1'
  System::Call 'gdi32::GetDeviceCaps(p r1, i 90) i .r2'
  System::Call 'user32::ReleaseDC(p 0, p r1)'
  System::Call 'kernel32::MulDiv(i -16, i r2, i 96) i .r3'
  System::Call 'gdi32::CreateFontW(i r3, i 0, i 0, i 0, i 400, i 0, i 0, i 0, i 1, i 0, i 0, i 5, i 0, w "Thandor") p .r4'
  StrCpy $StilSchrift $4
  System::Call 'kernel32::MulDiv(i -32, i r2, i 96) i .r3'
  System::Call 'gdi32::CreateFontW(i r3, i 0, i 0, i 0, i 400, i 0, i 0, i 0, i 1, i 0, i 0, i 5, i 0, w "Thandor") p .r4'
  StrCpy $StilTitel $4

  ; eigene Farbwerte: NSIS legt gleiche SetCtlColors-Angaben in eine gemeinsame Struktur, das Fenster und die Seite
  ; brauchen je eine eigene (fuer ihren Muster-Pinsel)
  SetCtlColors $HWNDPARENT ${STIL_TEXT} 0E1113
  SetCtlColors $mui.Branding.Text 9A927C transparent
  SetCtlColors $mui.Branding.Background 9A927C transparent
  SendMessage $mui.Branding.Text ${WM_SETFONT} $StilSchrift 0
  SendMessage $mui.Branding.Background ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 1
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 2
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0
  GetDlgItem $0 $HWNDPARENT 3
  SendMessage $0 ${WM_SETFONT} $StilSchrift 0
FunctionEnd

; Muster-Pinsel in die Farbstruktur eines Fensters setzen ($R0 Fenster, $R1 Pinsel; vorher SetCtlColors)
Function ${UN}StilPinselSetzen
  System::Call 'user32::GetWindowLongW(p R0, i -21) i .r9'
  ${If} $9 <> 0
    IntOp $9 $9 + 12
    System::Call '*$9(i R1, i 2, i 1)'
  ${EndIf}
FunctionEnd

; Hintergrund setzen. Stack: Bilddatei im Plugin-Ordner, Seite (Fenster ueber dem Innenraum, 0 = innere Seite suchen)
Function ${UN}StilHintergrund
  Exch $R2  ; Seite
  Exch
  Exch $R3  ; Bild
  Push $R0
  Push $R1
  Push $R4
  Push $R5
  Push $R6
  Push $R7
  Push $5
  Push $6
  Push $7
  Push $8
  Push $9
  ${If} $R2 == 0
    FindWindow $R2 "#32770" "" $HWNDPARENT
  ${EndIf}
  ; das ganze Bild auf die Fenstergroesse
  System::Call '*(i,i,i,i) p .r5'
  System::Call 'user32::GetClientRect(p $HWNDPARENT, p r5)'
  System::Call '*$5(i, i, i .R4, i .R5)'
  System::Call 'user32::LoadImageW(p 0, w "$PLUGINSDIR\$R3", i 0, i R4, i R5, i 0x10) p .R6'
  ; Ausschnitt fuer die Seite
  System::Call 'user32::GetWindowRect(p R2, p r5)'
  System::Call 'user32::MapWindowPoints(p 0, p $HWNDPARENT, p r5, i 2)'
  System::Call '*$5(i .r6, i .r7, i .r8, i .r9)'
  System::Free $5
  ; bis zum unteren rechten Fensterrand (falls die Seite spaeter groesser wird, passt das Muster trotzdem)
  IntOp $8 $R4 - $6
  IntOp $9 $R5 - $7
  System::Call 'user32::GetDC(p 0) p .r5'
  System::Call 'gdi32::CreateCompatibleDC(p r5) p .R0'
  System::Call 'gdi32::CreateCompatibleDC(p r5) p .R1'
  System::Call 'gdi32::CreateCompatibleBitmap(p r5, i r8, i r9) p .R7'
  System::Call 'user32::ReleaseDC(p 0, p r5)'
  System::Call 'gdi32::SelectObject(p R0, p R6) p .r5'
  System::Call 'gdi32::SelectObject(p R1, p R7) p .s'
  System::Call 'gdi32::BitBlt(p R1, i 0, i 0, i r8, i r9, p R0, i r6, i r7, i 0x00CC0020)'
  Pop $6
  System::Call 'gdi32::SelectObject(p R1, p r6)'
  System::Call 'gdi32::SelectObject(p R0, p r5)'
  System::Call 'gdi32::DeleteDC(p R0)'
  System::Call 'gdi32::DeleteDC(p R1)'
  ; Pinsel: Fenster (Kopf und Knopfleiste) und Seite; die vorigen freigeben
  System::Call 'gdi32::CreatePatternBrush(p R6) p .r5'
  System::Call 'gdi32::CreatePatternBrush(p R7) p .r6'
  StrCpy $R0 $HWNDPARENT
  StrCpy $R1 $5
  Call ${UN}StilPinselSetzen
  SetCtlColors $R2 ${STIL_TEXT} 0E1112
  StrCpy $R0 $R2
  StrCpy $R1 $6
  Call ${UN}StilPinselSetzen
  ${If} $StilPinselAlt <> 0
    System::Call 'gdi32::DeleteObject(p $StilPinselAlt)'
    System::Call 'gdi32::DeleteObject(p $StilPinselAlt2)'
    System::Call 'gdi32::DeleteObject(p $StilBildAlt)'
    System::Call 'gdi32::DeleteObject(p $StilBildAlt2)'
  ${EndIf}
  StrCpy $StilPinselAlt $5
  StrCpy $StilPinselAlt2 $6
  StrCpy $StilBildAlt $R6
  StrCpy $StilBildAlt2 $R7
  System::Call 'user32::InvalidateRect(p $HWNDPARENT, p 0, i 1)'
  Pop $9
  Pop $8
  Pop $7
  Pop $6
  Pop $5
  Pop $R7
  Pop $R6
  Pop $R5
  Pop $R4
  Pop $R1
  Pop $R0
  Pop $R3
  Pop $R2
FunctionEnd

; innere Seite: Kopf ausblenden (der Titel ist im Bild), Hintergrund, Schrift und Farben der Felder (Stack: Bild)
Function ${UN}StilSeite
  ShowWindow $mui.Line.Standard ${SW_HIDE}
  ShowWindow $mui.Header.Text ${SW_HIDE}
  ShowWindow $mui.Header.SubText ${SW_HIDE}
  ShowWindow $mui.Header.Image ${SW_HIDE}
  ShowWindow $mui.Header.Background ${SW_HIDE}
  Push 0
  Call ${UN}StilHintergrund
  Push $0
  Push $1
  Push $2
  Push $3
  FindWindow $0 "#32770" "" $HWNDPARENT
  StrCpy $1 0
  ${Do}
    FindWindow $1 "" "" $0 $1
    ${If} $1 == 0
      ${ExitDo}
    ${EndIf}
    SendMessage $1 ${WM_SETFONT} $StilSchrift 1
    System::Call 'user32::GetClassNameW(p r1, w .r2, i 64)'
    System::Call 'user32::GetDlgCtrlID(p r1) i .r3'
    ${If} $2 == "Edit"
      SetCtlColors $1 ${STIL_TEXT} ${STIL_FELD}
    ${ElseIf} $2 == "SysTreeView32"
      SendMessage $1 0x111D 0 0x00221E1A  ; TVM_SETBKCOLOR (BGR von STIL_FELD)
      SendMessage $1 0x111E 0 0x00A8D8E8  ; TVM_SETTEXTCOLOR (BGR von STIL_TEXT)
    ${ElseIf} $2 == "SysListView32"
      SendMessage $1 0x1001 0 0x00221E1A  ; LVM_SETBKCOLOR
      SendMessage $1 0x1026 0 0x00221E1A  ; LVM_SETTEXTBKCOLOR
      SendMessage $1 0x1024 0 0x00A8D8E8  ; LVM_SETTEXTCOLOR
    ${ElseIf} $2 == "msctls_progress32"
      SendMessage $1 0x0409 0 0x0040A0C8  ; PBM_SETBARCOLOR: Thandor-Gold
      SendMessage $1 0x2001 0 0x00221E1A  ; PBM_SETBKCOLOR
    ${ElseIf} $3 == 1006  ; Fortschrittstext (nur auf der Installationsseite)
    ${AndIf} $StilFortschritt == 1
      SetCtlColors $1 ${STIL_TEXT} ${STIL_FELD}
    ${ElseIf} $3 == 1023  ; benoetigter Speicher
    ${OrIf} $3 == 1024    ; verfuegbarer Speicher
    ${OrIf} $3 == 1043    ; Beschreibung der Komponente
      SetCtlColors $1 ${STIL_TEXT} ${STIL_FELD}
    ${Else}
      SetCtlColors $1 ${STIL_TEXT} transparent
    ${EndIf}
  ${Loop}
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd
!macroend
!insertmacro StilFunktionen ""
!insertmacro StilFunktionen "un."

; Fenster-Teil einer Vollbild-Seite setzen: Stack x y b h in Tausendsteln der Seite
!macro StilLage HWND X Y B H
  System::Call '*(i,i,i,i) p .r5'
  System::Call 'user32::GetClientRect(p $StilVoll, p r5)'
  System::Call '*$5(i, i, i .r6, i .r7)'
  System::Free $5
  IntOp $8 $6 * ${X}
  IntOp $8 $8 / 1000
  IntOp $9 $7 * ${Y}
  IntOp $9 $9 / 1000
  IntOp $6 $6 * ${B}
  IntOp $6 $6 / 1000
  IntOp $7 $7 * ${H}
  IntOp $7 $7 / 1000
  System::Call 'user32::SetWindowPos(p ${HWND}, p 0, i r8, i r9, i r6, i r7, i 0x14)'
!macroend

Function StilWillkommen
  StrCpy $StilVoll $mui.WelcomePage
  ShowWindow $mui.Line.FullWindow ${SW_HIDE}
  ShowWindow $mui.WelcomePage.Image ${SW_HIDE}
  ShowWindow $mui.WelcomePage.Title ${SW_HIDE}
  Push "bild-willkommen.bmp"
  Push $mui.WelcomePage
  Call StilHintergrund
  SetCtlColors $mui.WelcomePage.Text ${STIL_TEXT} transparent
  SendMessage $mui.WelcomePage.Text ${WM_SETFONT} $StilSchrift 1
  !insertmacro StilLage $mui.WelcomePage.Text 30 575 660 420
FunctionEnd

Function StilZiel
  StrCpy $StilFortschritt 0
!ifdef UPDATE
  Push "bild-patchziel.bmp"
!else
  Push "bild-ziel.bmp"
!endif
  Call StilSeite
FunctionEnd

!ifndef UPDATE
Function StilAuswahl
  StrCpy $StilFortschritt 0
  Push "bild-auswahl.bmp"
  Call StilSeite
FunctionEnd
!endif

Function StilInstallation
  StrCpy $StilFortschritt 1
!ifdef UPDATE
  Push "bild-patchinstall.bmp"
!else
  Push "bild-install.bmp"
!endif
  Call StilSeite
FunctionEnd

Function StilFertig
  StrCpy $StilVoll $mui.FinishPage
  ShowWindow $mui.Line.FullWindow ${SW_HIDE}
  ShowWindow $mui.FinishPage.Image ${SW_HIDE}
  Push "bild-fertig.bmp"
  Push $mui.FinishPage
  Call StilHintergrund
  SetCtlColors $mui.FinishPage.Title ${STIL_TEXT} transparent
  SetCtlColors $mui.FinishPage.Text ${STIL_TEXT} transparent
  SetCtlColors $mui.FinishPage.Run ${STIL_TEXT} transparent
  SetCtlColors $mui.FinishPage.ShowReadme ${STIL_TEXT} transparent
  SendMessage $mui.FinishPage.Title ${WM_SETFONT} $StilTitel 1
  SendMessage $mui.FinishPage.Text ${WM_SETFONT} $StilSchrift 1
  SendMessage $mui.FinishPage.Run ${WM_SETFONT} $StilSchrift 1
  SendMessage $mui.FinishPage.ShowReadme ${WM_SETFONT} $StilSchrift 1
  !insertmacro StilLage $mui.FinishPage.Title 30 450 900 120
  !insertmacro StilLage $mui.FinishPage.Text 30 580 900 200
  !insertmacro StilLage $mui.FinishPage.Run 30 800 600 70
  !insertmacro StilLage $mui.FinishPage.ShowReadme 30 880 600 70
FunctionEnd

Function un.StilBestaetigen
  StrCpy $StilFortschritt 0
  Push "bild-deinstall.bmp"
  Call un.StilSeite
FunctionEnd

Function un.StilDeinstallation
  StrCpy $StilFortschritt 1
  Push "bild-deinstall.bmp"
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
  File "${STAGE}\SPRACHE-Diplomatie.txt"
  File "${STAGE}\Thandor-Kampfrechner.html"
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
!ifdef FILME
  SetOutPath "$INSTDIR\mods\diplomatie"
  File "${STAGE}\mods\diplomatie\*.flm"
!endif
  SetOutPath "$INSTDIR\ki-plaetze"
  File "${STAGE}\ki-plaetze\*.txt"
  SetOutPath "$INSTDIR"
  File "${STAGE}\ki-werte.ini"
  ; ki.ini (die Computergegner mit den Stufen 0 bis 10), solange thandor.ini [ki] sie nicht als installiert fuehrt:
  ; das Spiel uebernimmt sie beim ersten Start in thandor.ini [ki] und loescht sie. Stehen dort schon Werte (z. B.
  ; nach einer Deinstallation), bleiben sie und gelten wieder. Frueher kam sie nur in Ordner ohne thandor.ini, so
  ; fehlten die Computergegner beim Patch auf eine vorhandene Thandor- oder Open-Thandor-Installation.
  ReadINIStr $0 "$INSTDIR\thandor.ini" "ki" "installiert"
  ${If} $0 != "an"
    SetOverwrite on
    File "${STAGE}\ki.ini"
    DetailPrint "Computergegner (ki.ini) eingerichtet: das Spiel übernimmt sie beim nächsten Start."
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
  Delete "$INSTDIR\SPRACHE-Diplomatie.txt"
  Delete "$INSTDIR\Thandor-Kampfrechner.html"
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
