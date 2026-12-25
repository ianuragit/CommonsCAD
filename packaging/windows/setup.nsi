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
  CreateShortcut "$SMPROGRAMS\CommonsCAD.lnk" "$INSTDIR\cadapp.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD" "DisplayName" "CommonsCAD"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD" "UninstallString" '"$INSTDIR\Uninstall.exe"'
SectionEnd
Section "Uninstall"
  Delete "$SMPROGRAMS\CommonsCAD.lnk"
  !include "remove-files.nsh"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CommonsCAD"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
