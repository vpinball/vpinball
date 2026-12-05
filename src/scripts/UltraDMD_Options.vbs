'*******************************************************************************************************************


'***UltraDMD_Options.vbs version 1.1***'
'
'by ninuzzu
'
'This script loads UltraDMD and exposes its settings as VPX table options.
'Use it for all your UDMD based original tables!
'
'--------
'USAGE
'--------
'Copy this script in your VP Scripts folder
'Add this code at the very beginning of your table script, so the table loads it:
'
'On Error Resume Next
'ExecuteGlobal GetTextFile("UltraDMD_Options.vbs")
'If Err Then MsgBox "Unable to open UltraDMD_Options.vbs. Ensure that it is placed in the Scripts folder"
'On Error Goto 0
'
'
'Now define the name for your table(this is NOT the table name you find in the Properties window of the VP Editor,
'this is a unique name and it's used to save the settings inside the VPReg.stg, and by the B2S aswell), e.g.:
'
'Const cGameName = "uefa_cl"
'
'Define the UltraDMD Project folder name (the folder that contains dmd assets, only the name, without the .UltraDMD)
'
'Const cAssetsFolder="ChampionsLeague"
'
'Add the default text color to use with your table (right click on UDMD window to get the color list). e.g.:
'
'Const cDefaultDMDColor = "PowderBlue"
'
'In order to initialize the options and load UltraDMD, add in table_init:
'
'InitUltraDMD cAssetsFolder,cGameName
'
'For example:
'
'Sub table1_init
'InitUltraDMD cAssetsFolder,cGameName
'....
'End Sub
'
'
'Lastly, on table exit, add
'
'ExitUltraDMD
'
'So the options will reset and DMD will close correctly when you exit the table:
'
'Sub table1_exit
'ExitUltraDMD
'....
'End Sub
'
'When you are ingame, the options are available from VPX's in-game UI in the
'
'"Table Options" page. ShowDMDOptions is kept for compatibility with existing tables
'
'and only points the user to this page (it does not open a custom dialog anymore).
'
'--------
'INFO
'--------
'There are 4 groups of options you can change in the table options UI:
'1)The 1st option sets the DMD to render scenes in Full Color, valid only with ultradmd 1.4 and above
'2)The 2nd changes the DMD text color
'3)The 3rd group optionally overrides the DMD size
'4)The 4th group optionally overrides the DMD position




Option Explicit

Dim UltraDMD,TableShowOptions,UDMDOptions,DMDOldColor,DMDOldFullColor
Dim optOpenAtStart,optUseFullColor,optDMDColorChange,optDMDColorType,optDMDSizeChange,optDMDPosChange,optUDMDWidth,optUDMDHeight,optDMDPosX,optDMDPosY
Dim UltraDMDTableOptName,udmdOptionsNotifId
Dim UDMDRegSaved,DMDOldColorExists,DMDOldFullColorExists,DMDOldWidthExists,DMDOldHeightExists,DMDOldXExists,DMDOldYExists,DMDOldHideVDMDExists
Dim DMDOldWidth,DMDOldHeight,DMDOldX,DMDOldY,DMDOldHideVDMD
Dim udmdOptionHandlerInstalled,udmdExistingVpmOptionEvent

Const UltraDMD_VideoMode_Stretch=0, UltraDMD_VideoMode_Top = 1, UltraDMD_VideoMode_Middle = 2, UltraDMD_VideoMode_Bottom = 3
Const UltraDMD_Animation_FadeIn = 0, UltraDMD_Animation_FadeOut = 1, UltraDMD_Animation_ZoomIn = 2, UltraDMD_Animation_ZoomOut = 3
Const UltraDMD_Animation_ScrollOffLeft = 4, UltraDMD_Animation_ScrollOffRight = 5, UltraDMD_Animation_ScrollOnLeft = 6, UltraDMD_Animation_ScrollOnRight = 7,_
UltraDMD_Animation_ScrollOffUp = 8,UltraDMD_Animation_ScrollOffDown = 9,UltraDMD_Animation_ScrollOnUp = 10,UltraDMD_Animation_ScrollOnDown = 11,UltraDMD_Animation_None = 14

'Function to initialize dmd options and load UltraDMD
Function InitUltraDMD(ProjectFolderName,TableOptName)
	UltraDMDTableOptName = TableOptName
	InstallUltraDMDOptionHandler
	GetDMDOptions TableOptName
	LoadUltraDMD ProjectFolderName,TableOptName
End Function

'Function to initialize UltraDMD
Function LoadUltraDMD(ProjectFolderName,TableOptName)
	Set UltraDMD = CreateObject("UltraDMD.DMDObject")
	' A Major version change indicates the version is no longer backward compatible
	If Not UltraDMD.GetMajorVersion = 1 Then
		MsgBox "Incompatible Version of UltraDMD found."
		QuitPlayer:Exit Function
	End If
	'Check if UMD v1.4 is running
	If UltraDMD.GetMinorVersion<4 AND optUseFullColor=1 Then
		MsgBox "Full Color not supported. Please upgrade to UltraDMD v1.4" & VbCrLf & "Exiting so changes will take effect..."
		Dim WshShell:Set WshShell = CreateObject("WScript.Shell")
		WshShell.RegWrite "HKCU\Software\UltraDMD\fullcolor","False","REG_SZ"
		SaveValue TableOptName, "DMD Options", 0
		QuitPlayer:Exit Function
	End If
	UltraDMD.Init
	'Sets the project folder and video stretch mode
	Dim fso,curDir
	Set fso = CreateObject("Scripting.FileSystemObject")
	curDir = fso.GetAbsolutePathName(".")
	UltraDMD.SetProjectFolder curDir & "\"& ProjectFolderName &".UltraDMD"
	If NOT fso.FolderExists(curDir & "\"& ProjectFolderName &".UltraDMD") Then
		MsgBox ProjectFolderName & ".UltraDMD" & " not found." & VbCrLf & "Please copy it in the same folder as this table" & VbCrLf & "DMD animations can't be shown!!"
	End If
	UltraDMD.SetVideoStretchMode UltraDMD_VideoMode_Middle
End Function

'Function to reset the DMD settings and close UltraDMD on table exit
Function ExitUltraDMD
	On Error Resume Next
	If IsObject(UltraDMD) Then
		If UltraDMD.IsRendering Then UltraDMD.CancelRendering
	End If
	If UDMDRegSaved Then
		Dim WshShell:Set WshShell = CreateObject("WScript.Shell")
		RestoreUDMDRegValue WshShell, "color", DMDOldColor, DMDOldColorExists, "REG_SZ"
		RestoreUDMDRegValue WshShell, "fullcolor", DMDOldFullColor, DMDOldFullColorExists, "REG_SZ"
		RestoreUDMDRegValue WshShell, "w", DMDOldWidth, DMDOldWidthExists, "REG_DWORD"
		RestoreUDMDRegValue WshShell, "h", DMDOldHeight, DMDOldHeightExists, "REG_DWORD"
		RestoreUDMDRegValue WshShell, "x", DMDOldX, DMDOldXExists, "REG_DWORD"
		RestoreUDMDRegValue WshShell, "y", DMDOldY, DMDOldYExists, "REG_DWORD"
		RestoreUDMDRegValue WshShell, "hideVDMD", DMDOldHideVDMD, DMDOldHideVDMDExists, "REG_SZ"
	End If
	UltraDMD = Null
End Function

'Compatibility entry point used by existing tables (usually bound to F6). The custom
'mshta dialog was replaced by the standard table options page of the in-game UI.
Function ShowDMDOptions(TableOptName)
	GetDMDOptions TableOptName
	TableShowOptions = True
	On Error Resume Next
	udmdOptionsNotifId = PushNotification("UltraDMD options are available in the in-game UI (Table Options)", 6000, udmdOptionsNotifId)
	If Err.Number <> 0 Then Err.Clear
	On Error Goto 0
End Function

'Read the legacy values as defaults, register the table options through the IDL API,
'then apply their current values to UltraDMD's registry based setup.
Function GetDMDOptions(TableOptName)
	UltraDMDTableOptName = TableOptName
	SaveUDMDRegistryState
	LoadLegacyDMDOptions TableOptName

	Dim colors,colorDefaultIndex,colorIndex,v
	colors = UltraDMDColorNames()
	If optDMDColorChange=1 Then colorDefaultIndex = UltraDMDColorIndex(optDMDColorType) Else colorDefaultIndex = 0

	On Error Resume Next
	v = ActiveTable.Option("UltraDMD Full Color", 0, 1, 1, optUseFullColor, 0, Array("Off", "On"))
	If Err.Number = 0 Then optUseFullColor = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD Text Color", 0, UBound(colors), 1, colorDefaultIndex, 0, colors)
	If Err.Number = 0 Then
		colorIndex = CLng(v)
	Else
		colorIndex = colorDefaultIndex
		Err.Clear
	End If
	v = ActiveTable.Option("UltraDMD Custom Size", 0, 1, 1, optDMDSizeChange, 0, Array("Off", "On"))
	If Err.Number = 0 Then optDMDSizeChange = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD Width", 1, 4096, 1, optUDMDWidth, 0)
	If Err.Number = 0 Then optUDMDWidth = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD Height", 1, 2048, 1, optUDMDHeight, 0)
	If Err.Number = 0 Then optUDMDHeight = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD Custom Position", 0, 1, 1, optDMDPosChange, 0, Array("Off", "On"))
	If Err.Number = 0 Then optDMDPosChange = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD X Position", -4096, 8192, 1, optDMDPosX, 0)
	If Err.Number = 0 Then optDMDPosX = CLng(v) Else Err.Clear
	v = ActiveTable.Option("UltraDMD Y Position", -4096, 8192, 1, optDMDPosY, 0)
	If Err.Number = 0 Then optDMDPosY = CLng(v) Else Err.Clear
	On Error Goto 0

	If colorIndex < 0 Then colorIndex = 0
	If colorIndex > UBound(colors) Then colorIndex = 0
	If colorIndex = 0 Then
		optDMDColorChange = 0
		optDMDColorType = cDefaultDMDColor
	Else
		optDMDColorChange = 1
		optDMDColorType = colors(colorIndex)
	End If

	ApplyUDMDRegistryOptions
	optOpenAtStart = 0
	UDMDoptions = optDMDColorChange*2^1 + optUseFullColor*2^2
End Function

'Apply changes made in the table options page. core.vbs forwards vpmOptionEvent
'to this handler when it is present; the fallback installed below covers tables
'which do not load core.vbs.
Sub UltraDMDOptionEvent(ByVal eventId)
	If UltraDMDTableOptName = "" Then Exit Sub
	If eventId = 0 Or eventId = 1 Or eventId = 3 Then GetDMDOptions UltraDMDTableOptName
End Sub

'Load the pre-table-options values once, to use them as defaults for the new options.
Sub LoadLegacyDMDOptions(TableOptName)
	Dim WshShell:Set WshShell = CreateObject("WScript.Shell")
	Dim tmp,value

	UDMDoptions = LoadValue(TableOptName,"DMD Options")
	If IsEmpty(UDMDoptions) Or UDMDoptions = "" Or Not IsNumeric(UDMDoptions) Then UDMDoptions = 4
	tmp = CLng(UDMDoptions) And 6 ' bit 0 was the legacy "show menu on next start" flag
	optUseFullColor=Int(tmp/2^2)
	tmp=tmp mod 2^2
	optDMDColorChange=Int(tmp/2)
	If optDMDColorChange=1 Then
		value = LoadValue(TableOptName, "DMD Color")
		If IsEmpty(value) Or value = "" Then value = cDefaultDMDColor
		optDMDColorType = value
	Else
		optDMDColorType = cDefaultDMDColor
	End If

	Dim widthExists,heightExists,xExists,yExists
	value = ReadUDMDRegValue(WshShell, "w", widthExists)
	If widthExists Then optUDMDWidth = value Else optUDMDWidth = 512
	value = ReadUDMDRegValue(WshShell, "h", heightExists)
	If heightExists Then optUDMDHeight = value Else optUDMDHeight = 128
	value = ReadUDMDRegValue(WshShell, "x", xExists)
	If xExists Then optDMDPosX = value Else optDMDPosX = 20
	value = ReadUDMDRegValue(WshShell, "y", yExists)
	If yExists Then optDMDPosY = value Else optDMDPosY = 20
	If widthExists Or heightExists Then optDMDSizeChange = 1 Else optDMDSizeChange = 0
	If xExists Or yExists Then optDMDPosChange = 1 Else optDMDPosChange = 0
End Sub

'Write the current table option values to the registry keys consumed by the legacy
'UltraDMD COM object. The original values are restored by ExitUltraDMD.
Sub ApplyUDMDRegistryOptions
	Dim WshShell:Set WshShell = CreateObject("WScript.Shell")
	If optUseFullColor=1 Then
		WshShell.RegWrite "HKCU\Software\UltraDMD\fullcolor","True","REG_SZ"
	Else
		WshShell.RegWrite "HKCU\Software\UltraDMD\fullcolor","False","REG_SZ"
	End If
	WshShell.RegWrite "HKCU\Software\UltraDMD\color",optDMDColorType,"REG_SZ"
	If optDMDSizeChange=1 Then
		WshShell.RegWrite "HKCU\Software\UltraDMD\w",optUDMDWidth,"REG_DWORD"
		WshShell.RegWrite "HKCU\Software\UltraDMD\h",optUDMDHeight,"REG_DWORD"
	Else
		DeleteUDMDRegValue WshShell, "w"
		DeleteUDMDRegValue WshShell, "h"
	End If
	If optDMDPosChange=1 Then
		WshShell.RegWrite "HKCU\Software\UltraDMD\x",optDMDPosX,"REG_DWORD"
		WshShell.RegWrite "HKCU\Software\UltraDMD\y",optDMDPosY,"REG_DWORD"
	Else
		DeleteUDMDRegValue WshShell, "x"
		DeleteUDMDRegValue WshShell, "y"
	End If
	If IsObject(UltraDMD) Then
		On Error Resume Next
		UltraDMD.LoadSetup
		If Err.Number <> 0 Then Err.Clear
		On Error Goto 0
	End If
End Sub

Sub DeleteUDMDRegValue(WshShell, valueName)
	On Error Resume Next
	WshShell.RegDelete "HKCU\Software\UltraDMD\" & valueName
	If Err.Number <> 0 Then Err.Clear
	On Error Goto 0
End Sub

'Capture the user's global UltraDMD registry state before overriding it for this table.
Sub SaveUDMDRegistryState
	If UDMDRegSaved Then Exit Sub
	Dim WshShell:Set WshShell = CreateObject("WScript.Shell")
	UDMDRegSaved = True
	DMDOldColor = ReadUDMDRegValue(WshShell, "color", DMDOldColorExists)
	DMDOldFullColor = ReadUDMDRegValue(WshShell, "fullcolor", DMDOldFullColorExists)
	DMDOldWidth = ReadUDMDRegValue(WshShell, "w", DMDOldWidthExists)
	DMDOldHeight = ReadUDMDRegValue(WshShell, "h", DMDOldHeightExists)
	DMDOldX = ReadUDMDRegValue(WshShell, "x", DMDOldXExists)
	DMDOldY = ReadUDMDRegValue(WshShell, "y", DMDOldYExists)
	DMDOldHideVDMD = ReadUDMDRegValue(WshShell, "hideVDMD", DMDOldHideVDMDExists)
	' Keep the initialization performed by the legacy script when UltraDMD was never configured.
	If Not DMDOldHideVDMDExists Then WshShell.RegWrite "HKCU\Software\UltraDMD\hideVDMD","False","REG_SZ"
End Sub

Function ReadUDMDRegValue(WshShell, valueName, ByRef exists)
	On Error Resume Next
	Dim value
	value = WshShell.RegRead("HKCU\Software\UltraDMD\" & valueName)
	If Err.Number = 0 Then
		exists = True
	Else
		exists = False
		value = ""
	End If
	Err.Clear
	On Error Goto 0
	ReadUDMDRegValue = value
End Function

Sub RestoreUDMDRegValue(WshShell, valueName, value, exists, valueType)
	On Error Resume Next
	If exists Then
		WshShell.RegWrite "HKCU\Software\UltraDMD\" & valueName, value, valueType
	Else
		WshShell.RegDelete "HKCU\Software\UltraDMD\" & valueName
	End If
	If Err.Number <> 0 Then Err.Clear
	On Error Goto 0
End Sub

'vpmOptionEvent is the shared notification entry point called by VPX for core scripts.
'When core.vbs is loaded, its vpmOptionEvent implementation forwards the notification to
'UltraDMDOptionEvent. Some UltraDMD tables do not load core.vbs, so install a minimal
'fallback when no vpmOptionEvent handler exists yet. If core.vbs is loaded afterward,
'its implementation replaces this fallback and performs the same forwarding.
Sub InstallUltraDMDOptionHandler
	If udmdOptionHandlerInstalled Then Exit Sub
	udmdOptionHandlerInstalled = True
	On Error Resume Next
	Err.Clear
	Set udmdExistingVpmOptionEvent = GetRef("vpmOptionEvent")
	If Err.Number <> 0 Then
		Err.Clear
		ExecuteGlobal "Sub vpmOptionEvent(eventId)" & vbCrLf & _
			"UltraDMDOptionEvent eventId" & vbCrLf & _
			"End Sub"
		If Err.Number <> 0 Then Err.Clear
	End If
	On Error Goto 0
End Sub

Function UltraDMDColorIndex(color)
	Dim colors,ii
	colors = UltraDMDColorNames()
	For ii = 1 To UBound(colors)
		If StrComp(colors(ii),CStr(color),1)=0 Then UltraDMDColorIndex = ii:Exit Function
	Next
	UltraDMDColorIndex = 0
End Function

Function UltraDMDColorNames()
	Dim colorNames
	colorNames = "Table Default|AliceBlue|AntiqueWhite|Aqua|Aquamarine|Azure|Beige|Bisque|BlanchedAlmond|Blue|BlueViolet|Brown"
	colorNames = colorNames & "|BurlyWood|CadetBlue|Chartreuse|Chocolate|Coral|CornflowerBlue|Cornsilk|Crimson|Cyan|DarkBlue|DarkCyan|DarkGoldenrod"
	colorNames = colorNames & "|DarkGray|DarkGreen|DarkKhaki|DarkMagenta|DarkOliveGreen|DarkOrange|DarkOrchid|DarkRed|DarkSalmon|DarkSeaGreen|DarkSlateBlue|DarkSlateGray"
	colorNames = colorNames & "|DarkTurquoise|DarkViolet|DeepPink|DeepSkyBlue|DimGray|DodgerBlue|Firebrick|FloralWhite|ForestGreen|Fuchsia|Gainsboro|GhostWhite"
	colorNames = colorNames & "|Gold|Goldenrod|Gray|Green|GreenYellow|Honeydew|HotPink|IndianRed|Indigo|Ivory|Khaki|Lavender"
	colorNames = colorNames & "|LavenderBlush|LawnGreen|LemonChiffon|LightBlue|LightCoral|LightCyan|LightGoldenrodYellow|LightGray|LightGreen|LightPink|LightSalmon|LightSeaGreen"
	colorNames = colorNames & "|LightSkyBlue|LightSlateGray|LightSteelBlue|LightYellow|Lime|LimeGreen|Linen|Magenta|Maroon|MediumAquamarine|MediumBlue|MediumOrchid"
	colorNames = colorNames & "|MediumPurple|MediumSeaGreen|MediumSlateBlue|MediumSpringGreen|MediumTurquoise|MediumVioletRed|MidnightBlue|MintCream|MistyRose|Moccasin|NavajoWhite|Navy"
	colorNames = colorNames & "|OldLace|Olive|OliveDrab|Orange|OrangeRed|Orchid|PaleGoldenrod|PaleGreen|PaleTurquoise|PaleVioletRed|PapayaWhip|PeachPuff"
	colorNames = colorNames & "|Peru|Pink|Plum|PowderBlue|Purple|Red|RosyBrown|RoyalBlue|SaddleBrown|Salmon|SandyBrown|SeaGreen"
	colorNames = colorNames & "|SeaShell|Sienna|Silver|SkyBlue|SlateBlue|SlateGray|Snow|SpringGreen|SteelBlue|Tan|Teal|Thistle"
	colorNames = colorNames & "|Tomato|Transparent|Turquoise|Violet|Wheat|White|WhiteSmoke|Yellow|YellowGreen"
	UltraDMDColorNames = Split(colorNames,"|")
End Function
