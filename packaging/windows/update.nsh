; SPDX-FileCopyrightText: 2026 Baris Altuncay
; SPDX-License-Identifier: GPL-3.0-or-later
;
; Lets QSatIP update itself with "/S /RESTART": no questions, the choices of
; the last installation stay, and QSatIP starts again at the end.
; CMakeLists.txt puts the macros into CPack's template.

!include FileFunc.nsh

; The folder of the last installation
InstallDirRegKey HKLM "Software\Baris Altuncay\qsatip" ""

!define QSATIP_UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\qsatip"
Var OLD_DESKTOP
Var OLD_MENU
Var WAITED

; Before the old version is uninstalled
!macro QSATIP_READ_CHOICES
  ReadRegStr $OLD_DESKTOP HKLM "${QSATIP_UNINSTALL}" "InstallToDesktop"
  ReadRegStr $OLD_MENU HKLM "${QSATIP_UNINSTALL}" "StartMenu"

  ; Files in use would be skipped without a word, so wait until QSatIP is closed.
  IfSilent 0 qsatip_closed
  StrCpy $WAITED 0
  qsatip_wait:
    IfFileExists "$INSTDIR\bin\qsatip.exe" 0 qsatip_closed
    ClearErrors
    FileOpen $0 "$INSTDIR\bin\qsatip.exe" a
    IfErrors qsatip_running
    FileClose $0
    Goto qsatip_closed
  qsatip_running:
    IntOp $WAITED $WAITED + 1
    IntCmp $WAITED 120 0 +3 0
      SetErrorLevel 3
      Abort
    Sleep 500
    Goto qsatip_wait
  qsatip_closed:
!macroend

; After the options page is unpacked
!macro QSATIP_KEEP_CHOICES
  StrCmp $OLD_DESKTOP "" qsatip_no_choices
    !insertmacro MUI_INSTALLOPTIONS_WRITE "NSIS.InstallOptions.ini" "Field 1" "State" $OLD_DESKTOP
    IfSilent 0 qsatip_no_choices
    StrCpy $STARTMENU_FOLDER $OLD_MENU
  qsatip_no_choices:
!macroend

Function .onInstSuccess
  IfSilent 0 done
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/RESTART" $1
  IfErrors done
  ; Through Explorer, so it doesn't run as admin.
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\bin\qsatip.exe"'
  done:
FunctionEnd
