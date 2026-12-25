Unicode true
Name "CommonsCAD"
OutFile "..\..\dist\${PACKAGE}-setup.exe"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\CommonsCAD"
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles
Section
  SetOutPath "$INSTDIR"
  File /r "..\..\stage\release\*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\Classes\CommonsCAD.Drawing" "" "CommonsCAD Drawing"
  WriteRegStr HKCU "Software\Classes\CommonsCAD.Drawing\shell\open\command" "" '"$INSTDIR\cadapp.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.cad2d\OpenWithProgids" "CommonsCAD.Drawing" ""
  CreateShortcut "$SMPROGRAMS\CommonsCAD.lnk" "$INSTDIR\cadapp.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD" "DisplayName" "CommonsCAD"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD" "UninstallString" '"$INSTDIR\Uninstall.exe"'
SectionEnd
Section "Uninstall"
  Delete "$SMPROGRAMS\CommonsCAD.lnk"
  !include "remove-files.nsh"
  ReadRegStr $0 HKCU "Software\Classes\CommonsCAD.Drawing\shell\open\command" ""
  StrCmp $0 '"$INSTDIR\cadapp.exe" "%1"' 0 association_done
  DeleteRegValue HKCU "Software\Classes\.cad2d\OpenWithProgids" "CommonsCAD.Drawing"
  DeleteRegKey /ifempty HKCU "Software\Classes\.cad2d\OpenWithProgids"
  DeleteRegKey /ifempty HKCU "Software\Classes\.cad2d"
  DeleteRegKey HKCU "Software\Classes\CommonsCAD.Drawing"
  association_done:
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
