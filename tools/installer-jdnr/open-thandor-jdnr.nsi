; Open Thandor Jdnr - Installationsprogramm (Setup) und kleines Update (Patch)
;
; Setup  (Standard):        legt einen EIGENEN Spielordner an. Die Spieldaten (*.PCK, thandor.dat, Filme, Karten)
;                           werden aus einer vorhandenen Thandor-Installation KOPIERT. Der alte Ordner (z. B. das
;                           originale Open Thandor 1.0.8) wird nur gelesen, nie veraendert.
; Update (/DUPDATE):        nur Programm, Erklaerungen und neue Mod-Dateien in einen Ordner, den das Setup
;                           angelegt hat. Ein paar MB, wie ein Patch.
;
; Bauen: tools/installer-jdnr/build.sh (stellt stage\ zusammen und ruft makensis zweimal auf).
; Im Setup stecken keine Spieldaten des Originals.

Unicode true
SetCompressor /SOLID lzma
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

!define PRODUKT "Open Thandor Jdnr"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenThandorJdnr"
!define APP_KEY "Software\Open Thandor Jdnr"
!define SETUPORDNER "OpenThandorJdnr"
!define DEINSTALLER "Deinstallieren.exe"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"

!ifdef UPDATE
  Name "${PRODUKT} - Update ${STAND}"
  OutFile "${OUTDIR}\Open-Thandor-Jdnr-Update-${STAND}.exe"
  BrandingText "${PRODUKT} - Update ${STAND}"
!else
  Name "${PRODUKT}"
  OutFile "${OUTDIR}\Open-Thandor-Jdnr-Setup-${STAND}.exe"
  BrandingText "${PRODUKT} - Stand ${STAND}"
!endif
Caption "$(^Name) Setup"
InstallDir "$PROGRAMFILES32\Open Thandor Jdnr"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "${VERSION4}"
VIAddVersionKey /LANG=1031 "ProductName" "${PRODUKT}"
VIAddVersionKey /LANG=1031 "FileDescription" "$(^Name) Setup"
VIAddVersionKey /LANG=1031 "FileVersion" "${VERSION4}"
VIAddVersionKey /LANG=1031 "ProductVersion" "${VERSION4}"
VIAddVersionKey /LANG=1031 "LegalCopyright" "Open Thandor: MIT-Lizenz (idkFoxes und Mitwirkende); Spieldaten gehoeren den Rechteinhabern"

!define MUI_ICON "${STAGE}\setup\thandor.ico"
!define MUI_UNICON "${STAGE}\setup\thandor.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\bild-gross.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "${STAGE}\setup\bild-gross.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${STAGE}\setup\bild-kopf.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "${STAGE}\setup\bild-kopf.bmp"
!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_SMALLDESC

!ifndef UPDATE
Var QuellOrdner      ; Setup: Thandor-Ordner, aus dem die Spieldaten kopiert werden
!endif
Var Neuinstallation  ; 1 = im Zielordner gab es noch kein Open Thandor Jdnr

; ---------------------------------------------------------------------------
; Seiten

!ifdef UPDATE
  !define MUI_WELCOMEPAGE_TITLE "${PRODUKT}$\r$\nUpdate ${STAND}"
  !define MUI_WELCOMEPAGE_TEXT "Dieses kleine Update bringt eine vorhandene Installation von ${PRODUKT} auf den Stand vom ${STAND}.$\r$\n$\r$\nErsetzt werden nur das Programm (thandor.exe, thandor.sym, SDL3.dll) und die Erklärungen. Neue Mod-Dateien kommen dazu; deine eigenen Einstellungen in thandor.ini und mods\*.ini, deine Spielstände und die Spieldaten bleiben, wie sie sind. Die bisherige thandor.exe wird gesichert.$\r$\n$\r$\nBitte beende Thandor, bevor du fortfährst."
!else
  !define MUI_WELCOMEPAGE_TITLE "${PRODUKT}$\r$\nStand ${STAND}"
  !define MUI_WELCOMEPAGE_TEXT "Dieses Setup installiert ${PRODUKT} (Open Thandor 1.0.8 mit der Jdnr-KI und allen Mods) in einen EIGENEN Ordner.$\r$\n$\r$\nDie Spieldaten werden aus deiner vorhandenen Thandor-Installation kopiert. Dieser Ordner wird dabei nur gelesen: dein originales Thandor bzw. Open Thandor 1.0.8 bleibt unverändert und lässt sich weiter spielen.$\r$\n$\r$\nDu brauchst rund 1 GB freien Platz. Das Spiel läuft auf jedem Laufwerk (C:, D:, ...).$\r$\n$\r$\nBitte beende Thandor, bevor du fortfährst."
!endif
!insertmacro MUI_PAGE_WELCOME

!ifndef UPDATE
  ; 1. Quelle: die vorhandene Thandor-Installation
  !define MUI_PAGE_HEADER_TEXT "Vorhandenes Thandor"
  !define MUI_PAGE_HEADER_SUBTEXT "Woher sollen die Spieldaten kommen?"
  !define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle den Ordner deiner vorhandenen Thandor-Installation (mit DATEN.PCK). Aus ihm werden die Spieldaten, auf Wunsch auch Spielstände und Einstellungen, KOPIERT. Der Ordner selbst wird nicht verändert."
  !define MUI_DIRECTORYPAGE_TEXT_DESTINATION "Ordner der vorhandenen Thandor-Installation"
  !define MUI_DIRECTORYPAGE_VARIABLE $QuellOrdner
  !define MUI_PAGE_CUSTOMFUNCTION_LEAVE PruefeQuelle
  !insertmacro MUI_PAGE_DIRECTORY
!endif

; 2. Ziel
!ifdef UPDATE
  !define MUI_PAGE_HEADER_TEXT "Installation wählen"
  !define MUI_PAGE_HEADER_SUBTEXT "Welche Installation von ${PRODUKT} soll aktualisiert werden?"
  !define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle den Ordner, in den das Setup von ${PRODUKT} installiert hat."
!else
  !define MUI_PAGE_HEADER_TEXT "Zielordner"
  !define MUI_PAGE_HEADER_SUBTEXT "Wohin soll ${PRODUKT} installiert werden?"
  !define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle einen eigenen, neuen Ordner für ${PRODUKT}. Jedes Laufwerk geht. Ein Ordner mit einer anderen Thandor-Installation wird abgelehnt, damit nichts überschrieben wird. Liegt hier schon ${PRODUKT}, wird es aktualisiert."
!endif
!define MUI_DIRECTORYPAGE_TEXT_DESTINATION "Ordner für ${PRODUKT}"
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE PruefeZiel
!insertmacro MUI_PAGE_DIRECTORY

!ifndef UPDATE
  !define MUI_COMPONENTSPAGE_TEXT_TOP "Programm, Mods und Spieldaten werden immer installiert. Übernommen wird nur, was es im neuen Ordner noch nicht gibt."
  !insertmacro MUI_PAGE_COMPONENTS
!endif

!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_RUN "$INSTDIR\thandor.exe"
!define MUI_FINISHPAGE_RUN_TEXT "${PRODUKT} jetzt starten"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\LIESMICH-Jdnr.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "LIESMICH anzeigen"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_TEXT "${PRODUKT} ist installiert in$\r$\n$INSTDIR$\r$\n$\r$\nDu startest es ueber das Startmenü (Open Thandor Jdnr) oder mit thandor.exe in diesem Ordner. Alle Schalter findest du im Spiel unter Optionen > Jdnr, erklaert in Jdnr-Erklaerungen.txt."
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "German"

; ---------------------------------------------------------------------------
; Hilfen

; $0 = Ordner. $1 = 1, wenn dort ein von diesem Setup angelegtes Open Thandor Jdnr liegt
!macro IstJdnrOrdner ORDNER ERGEBNIS
  StrCpy ${ERGEBNIS} 0
  ${If} ${FileExists} "${ORDNER}\${SETUPORDNER}\${DEINSTALLER}"
    StrCpy ${ERGEBNIS} 1
  ${EndIf}
!macroend

Function WaehleStandardordner
  ; ein mit /D= gegebener Ordner gilt
  ${If} $INSTDIR != "$PROGRAMFILES32\Open Thandor Jdnr"
    Return
  ${EndIf}
  SetRegView 64
  ReadRegStr $0 HKLM "${APP_KEY}" "Ordner"
  ${If} $0 != ""
  ${AndIf} ${FileExists} "$0\${SETUPORDNER}\${DEINSTALLER}"
    StrCpy $INSTDIR $0
  ${EndIf}
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "${PRODUKT} braucht ein 64-Bit-Windows (Windows 10 oder 11)." /SD IDOK
    Abort
  ${EndIf}
  Call WaehleStandardordner
!ifndef UPDATE
  ; Quelle vorschlagen: zuerst die Eintraege des originalen Setups (32-Bit-Ansicht), dann der uebliche Ordner
  SetRegView 32
  ReadRegStr $0 HKLM "Software\Planet4\Thandor" "Pfad"
  ${If} ${FileExists} "$0\DATEN.PCK"
    StrCpy $QuellOrdner $0
  ${Else}
    ReadRegStr $0 HKLM "Software\Thandor" "GamePath"
    ${If} ${FileExists} "$0\DATEN.PCK"
      StrCpy $QuellOrdner $0
    ${Else}
      StrCpy $QuellOrdner "$PROGRAMFILES32\Thandor"
    ${EndIf}
  ${EndIf}
  SetRegView 64
  ; stilles Setup (/S): /QUELLE=<Ordner> gibt die vorhandene Installation an
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/QUELLE=" $1
  ${IfNot} ${Errors}
    StrCpy $QuellOrdner $1
  ${EndIf}
  ; "Pfad" kann mit \ enden
  ${If} $QuellOrdner != ""
    StrCpy $1 $QuellOrdner 1 -1
    ${If} $1 == "\"
      StrCpy $QuellOrdner $QuellOrdner -1
    ${EndIf}
  ${EndIf}
!endif
FunctionEnd

!ifndef UPDATE
Function PruefeQuelle
  ${IfNot} ${FileExists} "$QuellOrdner\DATEN.PCK"
    MessageBox MB_OK|MB_ICONEXCLAMATION "Im Ordner$\r$\n$QuellOrdner$\r$\nliegt keine DATEN.PCK. Bitte wähle den Ordner, in dem Thandor installiert ist." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd
!endif

Function PruefeZiel
  !insertmacro IstJdnrOrdner $INSTDIR $1
!ifdef UPDATE
  ${If} $1 != 1
    MessageBox MB_OK|MB_ICONEXCLAMATION "Im Ordner$\r$\n$INSTDIR$\r$\nwurde keine Installation von ${PRODUKT} gefunden (das Setup legt den Unterordner ${SETUPORDNER} an).$\r$\nFür eine neue Installation nimm bitte das Setup." /SD IDOK
    Abort
  ${EndIf}
!else
  ; nie in den Quellordner und nie in eine andere Thandor-Installation
  ${If} $INSTDIR == $QuellOrdner
    MessageBox MB_OK|MB_ICONEXCLAMATION "Der Zielordner ist der Ordner deiner vorhandenen Thandor-Installation. Bitte wähle einen eigenen Ordner, damit dort nichts überschrieben wird." /SD IDOK
    Abort
  ${EndIf}
  ${If} $1 != 1
  ${AndIf} ${FileExists} "$INSTDIR\DATEN.PCK"
    MessageBox MB_OK|MB_ICONEXCLAMATION "Im Ordner$\r$\n$INSTDIR$\r$\nliegt schon eine andere Thandor-Installation. Bitte wähle einen eigenen, neuen Ordner, damit dort nichts überschrieben wird." /SD IDOK
    Abort
  ${EndIf}
  ${If} $1 != 1
  ${AndIf} ${FileExists} "$INSTDIR\thandor.exe"
    MessageBox MB_OK|MB_ICONEXCLAMATION "Im Ordner$\r$\n$INSTDIR$\r$\nliegt schon eine thandor.exe. Bitte wähle einen eigenen, neuen Ordner." /SD IDOK
    Abort
  ${EndIf}
!endif
FunctionEnd

Function PruefeLaeuft
  ${If} ${FileExists} "$INSTDIR\thandor.exe"
    ClearErrors
    FileOpen $0 "$INSTDIR\thandor.exe" a
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "Thandor läuft noch (thandor.exe ist gesperrt).$\r$\nBitte das Spiel beenden und das Setup erneut starten." /SD IDOK
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}
FunctionEnd

!ifndef UPDATE
; $R0 = Muster relativ zum Quellordner (z. B. "*.pck"), $R1 = Unterordner im Ziel ("" = Spielordner).
; Kopiert jede passende Datei, die es im Ziel noch nicht gibt.
Function KopiereFehlende
  ${If} $R1 == ""
    StrCpy $R3 "$INSTDIR"
    StrCpy $R4 "$QuellOrdner"
  ${Else}
    StrCpy $R3 "$INSTDIR\$R1"
    StrCpy $R4 "$QuellOrdner\$R1"
    CreateDirectory "$R3"
  ${EndIf}
  ClearErrors
  FindFirst $R5 $R6 "$R4\$R0"
  ${DoWhile} $R6 != ""
    ${If} $R6 != "."
    ${AndIf} $R6 != ".."
    ${AndIfNot} ${FileExists} "$R4\$R6\*.*"
      ${IfNot} ${FileExists} "$R3\$R6"
        DetailPrint "Kopiere $R1\$R6"
        ClearErrors
        CopyFiles /SILENT /FILESONLY "$R4\$R6" "$R3"
        ${If} ${Errors}
          DetailPrint "  FEHLER beim Kopieren von $R4\$R6"
          StrCpy $R9 1
        ${EndIf}
      ${EndIf}
    ${EndIf}
    FindNext $R5 $R6
  ${Loop}
  FindClose $R5
FunctionEnd
!endif

; ---------------------------------------------------------------------------
; Abschnitte

Section "Programm und Mods (Open Thandor Jdnr)" SEC_PROGRAMM
  SectionIn RO
  ${If} ${Silent}
!ifndef UPDATE
    Call PruefeQuelle
!endif
    Call PruefeZiel
  ${EndIf}
  Call PruefeLaeuft
  !insertmacro IstJdnrOrdner $INSTDIR $1
  ${If} $1 == 1
    StrCpy $Neuinstallation 0
  ${Else}
    StrCpy $Neuinstallation 1
  ${EndIf}

  SetOutPath "$INSTDIR"
  CreateDirectory "$INSTDIR\${SETUPORDNER}"

  ; bisherige exe einmal je Update sichern (nur die letzte)
  ${If} ${FileExists} "$INSTDIR\thandor.exe"
    Delete "$INSTDIR\${SETUPORDNER}\thandor-vorher.exe"
    CopyFiles /SILENT "$INSTDIR\thandor.exe" "$INSTDIR\${SETUPORDNER}\thandor-vorher.exe"
    DetailPrint "Bisherige thandor.exe gesichert: ${SETUPORDNER}\thandor-vorher.exe"
  ${EndIf}

  ; Programm: immer ersetzen
  SetOverwrite on
  File "${STAGE}\thandor.exe"
  File "${STAGE}\thandor.sym"
  File "${STAGE}\SDL3.dll"
  File "${STAGE}\Jdnr-Erklaerungen.txt"
  File "${STAGE}\LIESMICH-Jdnr.txt"
  File "${STAGE}\setup\thandor.ico"
  SetOutPath "$INSTDIR\${SETUPORDNER}"
  File "${STAGE}\${SETUPORDNER}\LICENSE-OpenThandor.txt"
  File /nonfatal "${STAGE}\${SETUPORDNER}\LICENSE-SDL3.txt"
  File "${STAGE}\${SETUPORDNER}\LICENSE-miniz.txt"
  File "${STAGE}\${SETUPORDNER}\stand.txt"

  CreateDirectory "$INSTDIR\save"
  CreateDirectory "$INSTDIR\protokolle"
  CreateDirectory "$INSTDIR\mods"
SectionEnd

!ifndef UPDATE
Section "Spieldaten aus dem vorhandenen Thandor kopieren" SEC_DATEN
  SectionIn RO
  StrCpy $R9 0
  DetailPrint "Kopiere die Spieldaten aus $QuellOrdner (das kann ein paar Minuten dauern) ..."
  StrCpy $R1 ""
  StrCpy $R0 "*.pck"
  Call KopiereFehlende
  StrCpy $R0 "thandor.dat"
  Call KopiereFehlende
  StrCpy $R0 "thandor.url"
  Call KopiereFehlende
  ; ungekuerzte Filme der CD, Karteneditor-Karten, eigene Level
  ${If} ${FileExists} "$QuellOrdner\flm\*.*"
    StrCpy $R1 "flm"
    StrCpy $R0 "*.*"
    Call KopiereFehlende
  ${EndIf}
  ${If} ${FileExists} "$QuellOrdner\maps\*.*"
    StrCpy $R1 "maps"
    StrCpy $R0 "*.*"
    Call KopiereFehlende
  ${EndIf}
  ${If} ${FileExists} "$QuellOrdner\level\*.*"
    StrCpy $R1 "level"
    StrCpy $R0 "*.*"
    Call KopiereFehlende
  ${EndIf}
  ${IfNot} ${FileExists} "$INSTDIR\DATEN.PCK"
    MessageBox MB_OK|MB_ICONSTOP "DATEN.PCK konnte nicht kopiert werden. Ist auf dem Ziellaufwerk genug Platz?" /SD IDOK
    Abort
  ${EndIf}
  ${If} $R9 == 1
    MessageBox MB_OK|MB_ICONEXCLAMATION "Nicht alle Dateien ließen sich kopieren (siehe Liste). Ist auf dem Ziellaufwerk genug Platz?" /SD IDOK
  ${EndIf}
SectionEnd

Section "Spielstände übernehmen (Kopie)" SEC_SPIELSTAENDE
  StrCpy $R1 "save"
  StrCpy $R0 "*.*"
  Call KopiereFehlende
SectionEnd

Section "Einstellungen und Mod-Werte übernehmen (Kopie)" SEC_EINSTELLUNGEN
  StrCpy $R1 ""
  StrCpy $R0 "thandor.ini"
  Call KopiereFehlende
  StrCpy $R0 "ki.ini"
  Call KopiereFehlende
  StrCpy $R0 "ki-werte.ini"
  Call KopiereFehlende
  ${If} ${FileExists} "$QuellOrdner\mods\*.ini"
    StrCpy $R1 "mods"
    StrCpy $R0 "*.ini"
    Call KopiereFehlende
  ${EndIf}
  ${If} ${FileExists} "$QuellOrdner\ki-plaetze\*.txt"
    StrCpy $R1 "ki-plaetze"
    StrCpy $R0 "*.txt"
    Call KopiereFehlende
  ${EndIf}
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
  ; ki.ini nur bei einem neuen Ordner ohne eigene thandor.ini: das Spiel uebernimmt sie beim ersten Start in
  ; thandor.ini [ki] und loescht sie; bei einem Update wuerde sie die eigenen KI-Einstellungen ersetzen
  ${If} $Neuinstallation == 1
  ${AndIfNot} ${FileExists} "$INSTDIR\thandor.ini"
    File "${STAGE}\ki.ini"
  ${EndIf}
  SetOverwrite on
SectionEnd

!ifndef UPDATE
Section "Verknüpfung im Startmenü" SEC_STARTMENUE
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\${PRODUKT}"
  SetOutPath "$INSTDIR"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\${PRODUKT}.lnk" "$INSTDIR\thandor.exe" "" "$INSTDIR\thandor.exe" 0
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\Jdnr-Erklaerungen.lnk" "$INSTDIR\Jdnr-Erklaerungen.txt"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\LIESMICH.lnk" "$INSTDIR\LIESMICH-Jdnr.txt"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\Spielordner.lnk" "$INSTDIR"
  CreateShortcut "$SMPROGRAMS\${PRODUKT}\${PRODUKT} deinstallieren.lnk" "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
SectionEnd

Section "Verknüpfung auf dem Desktop" SEC_DESKTOP
  SetShellVarContext all
  SetOutPath "$INSTDIR"
  CreateShortcut "$DESKTOP\${PRODUKT}.lnk" "$INSTDIR\thandor.exe" "" "$INSTDIR\thandor.exe" 0
SectionEnd
!endif

Section "-Abschluss"
  ; Ein 64-Bit-Programm bekommt keine UAC-Dateivirtualisierung: das Spiel schreibt thandor.ini, Protokolle und
  ; Spielstaende neben sich. Darum duerfen Benutzer den Spielordner aendern (wie beim Patch-Installer von 1.0.8).
  DetailPrint "Gebe dem Spielordner Schreibrechte für Benutzer ..."
  nsExec::ExecToLog 'icacls "$INSTDIR" /grant *S-1-5-32-545:(OI)(CI)M /T /C /Q'
  Pop $0

  WriteUninstaller "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
  SetRegView 64
!ifndef UPDATE
  WriteRegStr HKLM "${APP_KEY}" "Quelle" "$QuellOrdner"
!endif
  WriteRegStr HKLM "${APP_KEY}" "Ordner" "$INSTDIR"
  WriteRegStr HKLM "${APP_KEY}" "Stand" "${STAND}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${PRODUKT}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "1.0.8 Jdnr, Stand ${STAND}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Open Thandor Jdnr"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\thandor.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\${SETUPORDNER}\${DEINSTALLER}$\""
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

!ifndef UPDATE
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_PROGRAMM} "thandor.exe (64 Bit, Vulkan/DirectX 12), Erklärungen und alle Mods: Jdnr, Gefecht, Grafik, Sandkasten, Spielhilfen, Wegfindung."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DATEN} "Kopiert *.PCK, thandor.dat, Filme und Karten aus dem vorhandenen Thandor. Dort wird nichts verändert."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_SPIELSTAENDE} "Kopiert save\ (Spielstände, Kampagnenfortschritt) in den neuen Ordner."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_EINSTELLUNGEN} "Kopiert thandor.ini (Grafik, Tasten, KI) und deine mods\*.ini. Ohne Haken startet das Spiel mit den Werten des Pakets."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_STARTMENUE} "Startmenü-Ordner Open Thandor Jdnr mit Spiel, Erklärungen und Deinstallation."
  !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DESKTOP} "Symbol Open Thandor Jdnr auf dem Desktop."
!insertmacro MUI_FUNCTION_DESCRIPTION_END
!endif

; ---------------------------------------------------------------------------
; Deinstallation: entfernt nur den Ordner von Open Thandor Jdnr; das originale Thandor bleibt unberuehrt.

Section "Uninstall"
  ; $INSTDIR ist hier der Unterordner OpenThandorJdnr
  GetFullPathName $0 "$INSTDIR\.."
  StrCpy $INSTDIR $0
  ${IfNot} ${FileExists} "$INSTDIR\${SETUPORDNER}\${DEINSTALLER}"
    MessageBox MB_OK|MB_ICONSTOP "Der Spielordner wurde nicht gefunden." /SD IDOK
    Abort
  ${EndIf}
  ClearErrors
  FileOpen $1 "$INSTDIR\thandor.exe" a
  ${If} ${Errors}
    MessageBox MB_OK|MB_ICONSTOP "Thandor läuft noch. Bitte das Spiel beenden." /SD IDOK
    Abort
  ${EndIf}
  FileClose $1

  MessageBox MB_YESNO|MB_ICONQUESTION "Spielstände, Einstellungen und Mod-Werte behalten?$\r$\n$\r$\nJa: save\, thandor.ini, mods\ und die Protokolle bleiben im Ordner$\r$\n$INSTDIR$\r$\nNein: alles von ${PRODUKT} wird gelöscht." /SD IDYES IDYES behalten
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

  ; Programm
  Delete "$INSTDIR\thandor.exe"
  Delete "$INSTDIR\thandor.sym"
  Delete "$INSTDIR\SDL3.dll"
  Delete "$INSTDIR\Jdnr-Erklaerungen.txt"
  Delete "$INSTDIR\LIESMICH-Jdnr.txt"
  Delete "$INSTDIR\thandor.ico"
  ; die kopierten Spieldaten (Kopien, das Original liegt im alten Ordner)
  Delete "$INSTDIR\*.pck"
  Delete "$INSTDIR\thandor.dat"
  Delete "$INSTDIR\thandor.url"
  RMDir /r "$INSTDIR\flm"
  RMDir /r "$INSTDIR\level"
  RMDir /r "$INSTDIR\maps"
  RMDir /r "$INSTDIR\shots"
  RMDir /r "$INSTDIR\${SETUPORDNER}"

  SetShellVarContext all
  Delete "$DESKTOP\${PRODUKT}.lnk"
  RMDir /r "$SMPROGRAMS\${PRODUKT}"

  SetRegView 64
  DeleteRegKey HKLM "${UNINST_KEY}"
  DeleteRegKey HKLM "${APP_KEY}"
  ; nur wenn leer
  RMDir "$INSTDIR"
SectionEnd
