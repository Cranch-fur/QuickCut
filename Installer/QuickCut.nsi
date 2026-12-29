; The installer of QuickCut, made with NSIS 3 (https://nsis.sourceforge.io). Build.cmd starts everything that's needed for it.
; It installs for the current user, so nobody has to be an administrator.

Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"

; The same as in Updates.h and QuickCut.rc.
!define VERSION "1.0.0"
!ifndef PROGRAM
	!define PROGRAM "..\x64\Release"
!endif
!ifndef OUTPUT
	!define OUTPUT "QuickCut Setup.exe"
!endif
!define UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\QuickCut"

Name "QuickCut"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\QuickCut"
InstallDirRegKey HKCU "${UNINSTALL}" "InstallLocation"
RequestExecutionLevel user
SetCompressor /SOLID lzma
ManifestDPIAware true
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "QuickCut"
VIAddVersionKey "FileDescription" "QuickCut Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "CompanyName" "Cranch the Wolf"
VIAddVersionKey "LegalCopyright" "Copyright (c) 2026 Cranch the Wolf"

!define MUI_ICON "..\QuickCut\Resources\QuickCut.ico"
!define MUI_UNICON "..\QuickCut\Resources\QuickCut.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\QuickCut.exe"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"

LangString OldWindows ${LANG_ENGLISH} "QuickCut needs a 64-bit Windows 10 or newer."
LangString OldWindows ${LANG_RUSSIAN} "Для QuickCut нужна 64-разрядная Windows 10 или новее."
LangString StillRunning ${LANG_ENGLISH} "QuickCut is still running. Close it, then try again."
LangString StillRunning ${LANG_RUSSIAN} "QuickCut ещё работает. Закройте его и повторите."
LangString SectionProgram ${LANG_ENGLISH} "QuickCut"
LangString SectionProgram ${LANG_RUSSIAN} "QuickCut"
LangString SectionLibraries ${LANG_ENGLISH} "Upscaling, subtitles and cutting out (otherwise downloaded when needed)"
LangString SectionLibraries ${LANG_RUSSIAN} "Апскейлинг, субтитры и вырезание фона (иначе скачаются при необходимости)"
LangString SectionTranslator ${LANG_ENGLISH} "Translate subtitles (18 languages, needs 1 GB)"
LangString SectionTranslator ${LANG_RUSSIAN} "Перевод субтитров (18 языков, нужен 1 ГБ)"
LangString SectionDesktop ${LANG_ENGLISH} "Icon on the desktop"
LangString SectionDesktop ${LANG_RUSSIAN} "Значок на рабочем столе"
LangString SectionProjects ${LANG_ENGLISH} "Open projects with a double click"
LangString SectionProjects ${LANG_RUSSIAN} "Открывать проекты двойным щелчком"
LangString ProjectName ${LANG_ENGLISH} "QuickCut project"
LangString ProjectName ${LANG_RUSSIAN} "Проект QuickCut"


; After an update the old program may still be closing, so it gets some seconds before anyone is asked.
!macro WaitForProgram prefix
Function ${prefix}WaitForProgram
	StrCpy $1 0
	again:
	IfFileExists "$INSTDIR\QuickCut.exe" 0 free
	ClearErrors
	FileOpen $0 "$INSTDIR\QuickCut.exe" a
	IfErrors 0 closed
	Sleep 500
	IntOp $1 $1 + 1
	IntCmp $1 20 0 again 0
	MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(StillRunning)" /SD IDCANCEL IDRETRY again
	Abort
	closed:
	FileClose $0
	free:
FunctionEnd
!macroend
!insertmacro WaitForProgram ""
!insertmacro WaitForProgram "un."

Function .onInit
	!include "x64.nsh"
	!include "WinVer.nsh"
	${IfNot} ${RunningX64}
	${OrIfNot} ${AtLeastWin10}
		MessageBox MB_OK|MB_ICONSTOP "$(OldWindows)" /SD IDOK
		Abort
	${EndIf}
FunctionEnd


Section "$(SectionProgram)"
	SectionIn RO
	Call WaitForProgram
	SetOutPath "$INSTDIR"
	File "${PROGRAM}\QuickCut.exe"
	File /nonfatal "${PROGRAM}\msvcp140*.dll"
	File /nonfatal "${PROGRAM}\vcruntime140*.dll"
	SetOutPath "$INSTDIR\Resources"
	File /r "${PROGRAM}\Resources\*.*"
	SetOutPath "$INSTDIR\ffmpeg"
	File "${PROGRAM}\ffmpeg\ffmpeg.exe"
	File "${PROGRAM}\ffmpeg\ffprobe.exe"
	File /nonfatal "${PROGRAM}\ffmpeg\LICENSE.txt"
	SetOutPath "$INSTDIR\libraries\Licenses"
	File /nonfatal "${PROGRAM}\libraries\Licenses\*.txt"
	SetOutPath "$INSTDIR"

	WriteUninstaller "$INSTDIR\Uninstall.exe"
	CreateShortcut "$SMPROGRAMS\QuickCut.lnk" "$INSTDIR\QuickCut.exe"
	WriteRegStr HKCU "${UNINSTALL}" "DisplayName" "QuickCut"
	WriteRegStr HKCU "${UNINSTALL}" "DisplayVersion" "${VERSION}"
	WriteRegStr HKCU "${UNINSTALL}" "Publisher" "Cranch the Wolf"
	WriteRegStr HKCU "${UNINSTALL}" "DisplayIcon" "$INSTDIR\QuickCut.exe"
	WriteRegStr HKCU "${UNINSTALL}" "InstallLocation" "$INSTDIR"
	WriteRegStr HKCU "${UNINSTALL}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
	WriteRegStr HKCU "${UNINSTALL}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
	WriteRegDWORD HKCU "${UNINSTALL}" "NoModify" 1
	WriteRegDWORD HKCU "${UNINSTALL}" "NoRepair" 1
SectionEnd

; "Build.cmd small" leaves them out.
!ifndef SMALL
Section "$(SectionLibraries)"
	SetOutPath "$INSTDIR\libraries\Upscalers"
	File /nonfatal "${PROGRAM}\libraries\Upscalers\*.dll"
	SetOutPath "$INSTDIR\libraries\Subject"
	File /nonfatal "${PROGRAM}\libraries\Subject\*.*"
	SetOutPath "$INSTDIR\libraries\Speech"
	File /nonfatal "${PROGRAM}\libraries\Speech\*.bin"
	SetOutPath "$INSTDIR\libraries\Speech\Release"
	File /nonfatal "${PROGRAM}\libraries\Speech\Release\*.*"
	SetOutPath "$INSTDIR"
SectionEnd

Section "$(SectionTranslator)"
	SetOutPath "$INSTDIR\libraries\Translate"
	File /nonfatal /r "${PROGRAM}\libraries\Translate\*.*"
	SetOutPath "$INSTDIR"
SectionEnd
!endif

Section "-Size"
	${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
	WriteRegDWORD HKCU "${UNINSTALL}" "EstimatedSize" $0
SectionEnd

Section "$(SectionDesktop)"
	CreateShortcut "$DESKTOP\QuickCut.lnk" "$INSTDIR\QuickCut.exe"
SectionEnd

Section "$(SectionProjects)"
	WriteRegStr HKCU "Software\Classes\.qcproj" "" "QuickCut.Project"
	WriteRegStr HKCU "Software\Classes\QuickCut.Project" "" "$(ProjectName)"
	WriteRegStr HKCU "Software\Classes\QuickCut.Project\DefaultIcon" "" "$INSTDIR\QuickCut.exe,0"
	WriteRegStr HKCU "Software\Classes\QuickCut.Project\shell\open\command" "" '"$INSTDIR\QuickCut.exe" "%1"'
	System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd


; Only what was installed is taken away. Projects, settings and made files stay.
Section "Uninstall"
	Call un.WaitForProgram
	Delete "$INSTDIR\QuickCut.exe"
	Delete "$INSTDIR\msvcp140*.dll"
	Delete "$INSTDIR\vcruntime140*.dll"
	Delete "$INSTDIR\ffmpeg\ffmpeg.exe"
	Delete "$INSTDIR\ffmpeg\ffprobe.exe"
	Delete "$INSTDIR\ffmpeg\LICENSE.txt"
	RMDir "$INSTDIR\ffmpeg"
	Delete "$INSTDIR\Resources\sample.png"
	Delete "$INSTDIR\Resources\previews\city.png"
	Delete "$INSTDIR\Resources\previews\magenta.png"
	Delete "$INSTDIR\Resources\previews\sunny.png"
	RMDir "$INSTDIR\Resources\previews"
	Delete "$INSTDIR\Resources\transitions\from_colosseum.png"
	Delete "$INSTDIR\Resources\transitions\from_golden_hour.png"
	Delete "$INSTDIR\Resources\transitions\from_pink_city.png"
	Delete "$INSTDIR\Resources\transitions\from_waterfall.png"
	Delete "$INSTDIR\Resources\transitions\to_colosseum.png"
	Delete "$INSTDIR\Resources\transitions\to_golden_hour.png"
	Delete "$INSTDIR\Resources\transitions\to_pink_city.png"
	Delete "$INSTDIR\Resources\transitions\to_waterfall.png"
	RMDir "$INSTDIR\Resources\transitions"
	Delete "$INSTDIR\Resources\particles\smoke_1.png"
	Delete "$INSTDIR\Resources\particles\smoke_2.png"
	Delete "$INSTDIR\Resources\particles\smoke_3.png"
	Delete "$INSTDIR\Resources\particles\smoke_4.png"
	Delete "$INSTDIR\Resources\particles\smoke_5.png"
	Delete "$INSTDIR\Resources\particles\smoke_6.png"
	Delete "$INSTDIR\Resources\particles\smoke_7.png"
	RMDir "$INSTDIR\Resources\particles"
	RMDir "$INSTDIR\Resources"
	RMDir /r "$INSTDIR\libraries"
	Delete "$INSTDIR\Uninstall.exe"
	RMDir "$INSTDIR"
	Delete "$SMPROGRAMS\QuickCut.lnk"
	Delete "$DESKTOP\QuickCut.lnk"
	ReadRegStr $0 HKCU "Software\Classes\.qcproj" ""
	StrCmp $0 "QuickCut.Project" 0 +2
	DeleteRegKey HKCU "Software\Classes\.qcproj"
	DeleteRegKey HKCU "Software\Classes\QuickCut.Project"
	DeleteRegKey HKCU "${UNINSTALL}"
SectionEnd
