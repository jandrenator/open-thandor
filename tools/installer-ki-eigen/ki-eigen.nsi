; Open Thandor 1.0.8 + KI 18j - eigene Ausgabe (eigene KI, Mods zum Auswaehlen)
; Installiert in einen vorhandenen Thandor-Ordner (mit DATEN.PCK). Keine Spieldaten im Setup.
; Bauen: makensis ki-eigen.nsi (im Ordner mit stage\ und thandor.ico)

Unicode true
SetCompressor /SOLID lzma

!define PRODUKT "Open Thandor + KI 18j (eigene Ausgabe)"
!define VERSION "1.0.8.31"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenThandorKIeigen"
!define SICHERUNG "KI-Sicherung"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"

Name "${PRODUKT}"
OutFile "OpenThandor-KI-18j-eigen-Setup.exe"
InstallDir "$PROGRAMFILES32\Thandor"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show
BrandingText "Open Thandor + KI-Patch"

VIProductVersion "${VERSION}"
VIAddVersionKey /LANG=1031 "ProductName" "${PRODUKT}"
VIAddVersionKey /LANG=1031 "FileDescription" "${PRODUKT} Setup"
VIAddVersionKey /LANG=1031 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1031 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1031 "LegalCopyright" "Open Thandor: MIT-Lizenz (idkFoxes, Crankerer und Mitwirkende)"

!define MUI_ICON "thandor.ico"
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "${PRODUKT}"
!define MUI_WELCOMEPAGE_TEXT "Dieses Setup installiert Open Thandor 1.0.8 mit dem KI-Patch 18j in deinen Thandor-Ordner.$\r$\n$\r$\nVon 1.0.8 bleibt alles erhalten (Seite Erweitert, Kampagnenkarte, Autosave, Tastenbelegung). Die verbesserte Wegfindung von 1.0.8 ist wieder da, dazu gibt es die eigene Wegfindung und Fahrt (Linien, hintereinander, Kurven, Warten, Ankommen, Gleiter) die gezielte Wegsuche A*, die Erkennung unerreichbarer Ziele die Vorausschau mit mehreren Wegpunkten und das Ausweichen zwischen fahrenden Einheiten. Seit 18a: die Gegenseite - du spielst eine Kampagnen-Mission als Gegner von Ares (ab Werk aus, Schalter $\"Kampagne: Gegenseite spielen$\"). Seit 18b: die Schadensklappe unter dem THANDOR-Logo. Seit 18c: Gegenseite mit geschuetzten Gebaeuden in der Schonfrist und Sieg erst ueber alle Gegner, dazu der Zielplatz (Markierung am Ziel). Seit 18d: Friedensvertrag im Diplomatie-Menue (Rechtsklick beendet die Schonfrist einer Partei). Seit 18e: Countdown mit F ohne Leerzeichen, Huegelketten strenger (Pionierbasen, Mauern und Tuerme nicht ins Land des Nachbarn). Friedensvertrag-Zeichen als zwei graue Dreiecke (18f). Kein Eigenbeschuss (18g). Seit 18h: Mods. Seit 18i: die Hauptmod Jdnr (ohne sie laeuft alles wie Open Thandor 1.0.8) und Crankerers Wegfindung wieder waehlbar. 18j behebt den Titel ueber dem Stufen-Regler und blendet den Knopf Jdnr ohne Hauptmod ganz aus. Auf der naechsten Seite waehlst du Hauptmod, Computergegner und Mods; im Spiel unter Optionen, Jdnr. Die Stufe stellst du mit dem Regler in der Missionsbeschreibung ein. $\r$\n$\r$\nDie vorhandene thandor.exe wird gesichert und beim Deinstallieren wiederhergestellt. Deine ki.ini bleibt; beim ersten Start verteilt das Spiel ihre Werte auf die installierten Mods (die alte Datei bleibt als ki.ini.alt).$\r$\n$\r$\nBitte beende Thandor, bevor du fortfährst."
!insertmacro MUI_PAGE_WELCOME

!define MUI_DIRECTORYPAGE_TEXT_TOP "Wähle den Ordner, in dem Thandor installiert ist. Er muss DATEN.PCK enthalten, sonst geht es nicht weiter."
!insertmacro MUI_PAGE_DIRECTORY
!define MUI_COMPONENTSPAGE_TEXT_TOP "Ohne die Hauptmod Jdnr wirkt keine Mod und keine KI-Ausgabe. Abgewaehlte Mods werden entfernt, eine abgewaehlte ki.ini wird zu ki.ini.aus."
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES

!define MUI_FINISHPAGE_TEXT "Fertig. Thandor startest du wie bisher mit thandor.exe im Spielordner.$\r$\nIm Hauptmenü steht unten rechts $\"Open Thandor 1.0.8 + KI 18j-eigen$\"."
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\LIESMICH-KI-eigen.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "LIESMICH anzeigen"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "German"

; ---------------------------------------------------------------------------

Function PruefeOrdner
  ; $0 = Kandidat; setzt $INSTDIR, wenn dort DATEN.PCK liegt
  ${If} $0 != ""
  ${AndIf} ${FileExists} "$0\DATEN.PCK"
    StrCpy $INSTDIR $0
  ${EndIf}
FunctionEnd

Function .onInit
  SetRegView 32
  ; zuerst eine fruehere Installation dieser Ausgabe, dann die Eintraege des Originals
  ReadRegStr $0 HKLM "${UNINST_KEY}" "InstallLocation"
  Call PruefeOrdner
  ${IfNot} ${FileExists} "$INSTDIR\DATEN.PCK"
    ReadRegStr $0 HKLM "Software\Planet4\Thandor" "Pfad"
    Call PruefeOrdner
  ${EndIf}
  ${IfNot} ${FileExists} "$INSTDIR\DATEN.PCK"
    ReadRegStr $0 HKLM "Software\Thandor" "GamePath"
    Call PruefeOrdner
  ${EndIf}
FunctionEnd

Function .onVerifyInstDir
  ${IfNot} ${FileExists} "$INSTDIR\DATEN.PCK"
    Abort
  ${EndIf}
FunctionEnd

Function SichereDatei
  ; $1 = Dateiname im Spielordner
  ${If} ${FileExists} "$INSTDIR\$1"
    CopyFiles /SILENT "$INSTDIR\$1" "$INSTDIR\${SICHERUNG}\$1"
    DetailPrint "Gesichert: $1"
  ${EndIf}
FunctionEnd

Section "Programm (Open Thandor 1.0.8 mit KI-Ausgabe)" SEC_PROGRAMM
  SectionIn RO
  SetOutPath "$INSTDIR"

  ; laeuft Thandor noch? (die exe laesst sich dann nicht zum Schreiben oeffnen)
  ${If} ${FileExists} "$INSTDIR\thandor.exe"
    ClearErrors
    FileOpen $0 "$INSTDIR\thandor.exe" a
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "Thandor läuft noch (oder thandor.exe ist gesperrt).$\r$\nBitte das Spiel beenden und das Setup erneut starten."
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}

  ; einmalige Sicherung des Zustands vor der ersten Installation
  ${IfNot} ${FileExists} "$INSTDIR\${SICHERUNG}\gesichert.txt"
    CreateDirectory "$INSTDIR\${SICHERUNG}"
    StrCpy $1 "thandor.exe"
    Call SichereDatei
    StrCpy $1 "thandor.sym"
    Call SichereDatei
    StrCpy $1 "SDL3.dll"
    Call SichereDatei
    FileOpen $0 "$INSTDIR\${SICHERUNG}\gesichert.txt" w
    FileWrite $0 "Zustand vor der ersten Installation von ${PRODUKT}.$\r$\n"
    FileClose $0
  ${EndIf}

  ; Programm (immer ersetzen)
  SetOverwrite on
  File "stage\thandor.exe"
  File "stage\thandor.sym"
  File "stage\SDL3.dll"
  File "stage\LIESMICH-KI-eigen.txt"

  SetOutPath "$INSTDIR\OpenThandor"
  File "stage\OpenThandor\LICENSE-OpenThandor.txt"
  File "stage\OpenThandor\LICENSE-SDL3.txt"
  File "stage\OpenThandor\LICENSE-miniz.txt"
  File "stage\OpenThandor\LICENSE-ki_plaetze.txt"

  CreateDirectory "$INSTDIR\save"
  CreateDirectory "$INSTDIR\protokolle"

  ; Deinstallation
  WriteUninstaller "$INSTDIR\${SICHERUNG}\Deinstallieren.exe"
  SetRegView 32
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${PRODUKT}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "1.0.8 + KI 18j-eigen"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Open Thandor + KI-Patch"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\thandor.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\${SICHERUNG}\Deinstallieren.exe$\""
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
SectionEnd

; ---------------------------------------------------------------------------
; v18i: Hauptmod und Computergegner
Section "Hauptmod Jdnr (Knopf Jdnr, Fehlerbehebungen, Protokolle)" SEC_JDNR
  SetOutPath "$INSTDIR\mods"
  SetOverwrite off
  File "stage\mods\jdnr.ini"
  SetOverwrite on
  SetOutPath "$INSTDIR"
SectionEnd

Section "Computergegner (KI, ki.ini)" SEC_KI
  SetOutPath "$INSTDIR"
  ; eine frueher abgewaehlte ki.ini kommt zurueck
  ${If} ${FileExists} "$INSTDIR\ki.ini.aus"
  ${AndIfNot} ${FileExists} "$INSTDIR\ki.ini"
    Rename "$INSTDIR\ki.ini.aus" "$INSTDIR\ki.ini"
  ${EndIf}
  SetOverwrite off
  File "stage\ki.ini"
  File "stage\ki-werte.ini"
  SetOverwrite on
  File "stage\ki_plaetze.exe"
  ; Wege-Dateien der 55 Karten
  SetOutPath "$INSTDIR\ki-plaetze"
  File "stage\ki-plaetze\*.txt"
  SetOutPath "$INSTDIR"
SectionEnd

; ---------------------------------------------------------------------------
; Mods (v18h): je eine Datei mods\<name>.ini; vorhandene Dateien behalten ihre Werte
SectionGroup /e "Mods" SEC_MODS
  Section "KI-Module" SEC_MOD_KI_MODULE
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\ki-module.ini"
    SetOverwrite on
  SectionEnd
  Section "Wegfindung und Fahrt" SEC_MOD_WEGFINDUNG
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\wegfindung.ini"
    SetOverwrite on
  SectionEnd
  Section "Schadensklappe" SEC_MOD_SCHADENSKLAPPE
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\schadensklappe.ini"
    SetOverwrite on
  SectionEnd
  Section "Friedensvertrag" SEC_MOD_FRIEDENSVERTRAG
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\friedensvertrag.ini"
    SetOverwrite on
  SectionEnd
  Section "Zielplatz" SEC_MOD_ZIELPLATZ
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\zielplatz.ini"
    SetOverwrite on
  SectionEnd
  Section "Kein Eigenbeschuss" SEC_MOD_EIGENBESCHUSS
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\eigenbeschuss.ini"
    SetOverwrite on
  SectionEnd
  Section "Gegenseite" SEC_MOD_GEGENSEITE
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\gegenseite.ini"
    SetOverwrite on
  SectionEnd
  Section "Bauhilfen" SEC_MOD_BAUEN
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\bauen.ini"
    SetOverwrite on
  SectionEnd
  Section "Spielregeln" SEC_MOD_SPIELREGELN
    SetOutPath "$INSTDIR\mods"
    SetOverwrite off
    File "stage\mods\spielregeln.ini"
    SetOverwrite on
  SectionEnd
SectionGroupEnd

; abgewaehlte Mods entfernen
Section "-ModsAbgewaehlt"
  ${IfNot} ${SectionIsSelected} ${SEC_JDNR}
    Delete "$INSTDIR\mods\jdnr.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_KI}
  ${AndIf} ${FileExists} "$INSTDIR\ki.ini"
    Delete "$INSTDIR\ki.ini.aus"
    Rename "$INSTDIR\ki.ini" "$INSTDIR\ki.ini.aus"
  ${EndIf}
  ; 18h hatte die Mod Fehlerbehebungen, seit 18i steckt sie in der Hauptmod
  Delete "$INSTDIR\mods\fehlerbehebungen.ini"
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_KI_MODULE}
    Delete "$INSTDIR\mods\ki-module.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_WEGFINDUNG}
    Delete "$INSTDIR\mods\wegfindung.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_SCHADENSKLAPPE}
    Delete "$INSTDIR\mods\schadensklappe.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_FRIEDENSVERTRAG}
    Delete "$INSTDIR\mods\friedensvertrag.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_ZIELPLATZ}
    Delete "$INSTDIR\mods\zielplatz.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_EIGENBESCHUSS}
    Delete "$INSTDIR\mods\eigenbeschuss.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_GEGENSEITE}
    Delete "$INSTDIR\mods\gegenseite.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_BAUEN}
    Delete "$INSTDIR\mods\bauen.ini"
  ${EndIf}
  ${IfNot} ${SectionIsSelected} ${SEC_MOD_SPIELREGELN}
    Delete "$INSTDIR\mods\spielregeln.ini"
  ${EndIf}
  SetOutPath "$INSTDIR"
SectionEnd

; ---------------------------------------------------------------------------

Function un.StelleWiederHer
  ; $1 = Dateiname
  ${If} ${FileExists} "$INSTDIR\${SICHERUNG}\$1"
    Delete "$INSTDIR\$1"
    CopyFiles /SILENT "$INSTDIR\${SICHERUNG}\$1" "$INSTDIR\$1"
    DetailPrint "Wiederhergestellt: $1"
  ${EndIf}
FunctionEnd

Function un.onInit
  ; der Uninstaller liegt in <Spielordner>\KI-Sicherung
  GetFullPathName $INSTDIR "$INSTDIR\.."
FunctionEnd

Section "Uninstall"
  ${If} ${FileExists} "$INSTDIR\thandor.exe"
    ClearErrors
    FileOpen $0 "$INSTDIR\thandor.exe" a
    ${If} ${Errors}
      MessageBox MB_OK|MB_ICONSTOP "Thandor läuft noch. Bitte das Spiel beenden und erneut deinstallieren."
      Abort
    ${EndIf}
    FileClose $0
  ${EndIf}

  StrCpy $1 "thandor.exe"
  Call un.StelleWiederHer
  StrCpy $1 "thandor.sym"
  Call un.StelleWiederHer
  StrCpy $1 "SDL3.dll"
  Call un.StelleWiederHer
  Delete "$INSTDIR\LIESMICH-KI-eigen.txt"
  Delete "$INSTDIR\ki_plaetze.exe"
  Delete "$INSTDIR\OpenThandor\LICENSE-OpenThandor.txt"
  ; ki.ini, ki-werte.ini, mods, ki-plaetze, Spielstaende und Protokolle bleiben

  SetRegView 32
  DeleteRegKey HKLM "${UNINST_KEY}"
  Delete "$INSTDIR\${SICHERUNG}\*.*"
  RMDir "$INSTDIR\${SICHERUNG}"
SectionEnd
