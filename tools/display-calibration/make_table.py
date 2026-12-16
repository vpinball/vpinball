"""Generates the display calibration test table, tests/assets/display-calibration.vpz, from src/assets/strippedTable.vpz.

Usage: python tools/display-calibration/make_table.py [repository root]
The generated table replaces any previous one (edit this script rather than the table, then regenerate it).
"""
import json
import shutil
import sys
from pathlib import Path

root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
src = root / 'src/assets/strippedTable.vpz'
dst = root / 'tests/assets/display-calibration.vpz'
if dst.exists():
    shutil.rmtree(dst)
shutil.copytree(src, dst)
for path in dst.rglob('*.json'):  # Like the files written below, end with a newline
    data = path.read_bytes()
    if not data.endswith(b'\n'):
        path.write_bytes(data + b'\r\n')


def write_json(path, data):
    path.write_bytes((json.dumps(data, indent=2, ensure_ascii=False) + '\n').replace('\n', '\r\n').encode('utf-8'))


def flasher(x1, y1, x2, y2, backdrop, render_mode, render_style, link='', height=1.0):
    def point(x, y):
        return {'center': {'x': float(x), 'y': float(y)}, 'ui_locked': False, 'ui_visible': True, 'position_z': 0.0, 'smooth': False, 'slingshot': False,
                'auto_texture': True, 'texture_coordinate': 0.0}
    return {
        '$type': 'flasher', 'timer_enabled': False, 'timer_interval': 100, 'ui_locked': False, 'ui_visible': True,
        'legacy_layer': 1, 'named_layer': '1', 'part_group': '1',
        'dragpoints': [point(x1, y1), point(x1, y2), point(x2, y2), point(x2, y1)],
        'add_blend': 0, 'alignment': 1, 'desktop_backdrop': backdrop, 'color': 16777215, 'ui_show_texture': True, 'alpha': 100, 'height': height,
        'filter_amount': 100, 'filter_type': 2, 'depth_bias': 0.0, 'rotation_x': 0.0, 'rotation_y': 0.0, 'rotation_z': 0.0, 'visible': True,
        'glass_ambient': 0, 'glass_pad_bottom': 0.0, 'glass_pad_left': 0.0, 'glass_roughness': 0.0, 'glass_pad_right': 0.0, 'glass_pad_top': 0.0,
        'image_b': '', 'image': '', 'image_src_link': link, 'lightmap': '',
        'modulate_vs_add': 1.0,  # Opaque display
        'render_mode': render_mode, 'render_style': render_style, 'state_src_link': ''}


def label(x1, y1, x2, y2, text):
    return {
        '$type': 'textbox', 'timer_enabled': False, 'timer_interval': 100, 'ui_locked': False, 'ui_visible': True,
        'legacy_layer': 1, 'named_layer': '1', 'part_group': '1', 'alignment': 1, 'back_color': 0, 'font_color': 0xE0E0E0,
        'font': {'name': 'Lucida Sans Unicode', 'size': 100000, 'weight': 700, 'charset': 0, 'italic': False, 'underline': False, 'strikethrough': False},
        'dmd': False, 'intensity_scale': 1.0, 'text': text, 'transparent': True, 'v1': {'x': float(x1), 'y': float(y1)}, 'v2': {'x': float(x2), 'y': float(y2)}}


DMD, DISPLAY, ALPHASEG = 1, 2, 3
# DMD profiles: 0 Legacy, 1 Neon Plasma, 2 Red LED, 3 Green LED, 4 Yellow LED, 5 Generic Plasma, 6 Generic LED
# Segment profiles (render style % 8): 0 Neon Plasma, 1 Blue VFD, ... / Display (CRT) styles: 0 Pixelated, 1 Smoothed, 2 CRT
SEG_TOP = 'ctrl://FlexDMD/seg?id=0&sub={}'  # First FlexDMD created by the script (id 0), segment display 0 (top row), character sub
SEG_BOTTOM = 'ctrl://FlexDMD/seg?id=1&sub={}'  # Segment display 1 (bottom row)
CRT = 'ctrl://FlexDMD/display'  # The only FlexDMD drawing a display (the second one, in RGB mode)

# Desktop backdrop: 1000 x 750 units stretched to the screen (1.92 x 1.44 pixels per unit on a 1920 x 1080 screen). The items use the
# columns beside the playfield of the desktop view, as segments are drawn with max blending (unlit ones only show over darker pixels)
L, R, W = 8, 670, 322  # Column left edges and width
H = 107  # Height giving a 4:1 display on a 16:9 screen
parts = {
    'BdDmdLegacy': flasher(L, 70, L + W, 70 + H, True, DMD, 0),
    'BdDmdPlasma': flasher(L, 225, L + W, 225 + H, True, DMD, 1),
    'BdDmdRedLED': flasher(R, 70, R + W, 70 + H, True, DMD, 2),
    'BdDmdColorLED': flasher(R, 225, R + W, 225 + H, True, DMD, 6),
    'BdCrt': flasher(R, 380, R + W, 380 + H, True, DISPLAY, 1, CRT),
    # Playfield (table units): part of the scene, tonemapped with it
    'PfDmdPlasma': flasher(40, 1000, 460, 1105, False, DMD, 1),
    'PfDmdColorLED': flasher(492, 1000, 912, 1105, False, DMD, 6),
    'PfCrt': flasher(492, 1140, 912, 1245, False, DISPLAY, 0, CRT),
    'PfDmdLegacy': flasher(40, 1280, 460, 1385, False, DMD, 0),
}
# Segment displays: a flasher renders one character, 8 per row
for i in range(8):
    parts['BdSegPlasma%d' % i] = flasher(L + 40 * i, 380, L + 36 + 40 * i, 460, True, ALPHASEG, 0, SEG_TOP.format(i))
    parts['BdSegVFD%d' % i] = flasher(L + 40 * i, 470, L + 36 + 40 * i, 550, True, ALPHASEG, 1, SEG_BOTTOM.format(i))
    parts['PfSegPlasma%d' % i] = flasher(40 + 52 * i, 1130, 84 + 52 * i, 1205, False, ALPHASEG, 0, SEG_TOP.format(i))
# Labels: a textbox whose text contains 'DMD' is drawn as a DMD (VP10.0 legacy), and its text area is reduced by a border sized in window
# pixels while its texture is sized in backdrop units, hence the wording and the height
parts.update({
    'LblDmdLegacy': label(L, 180, L + W, 214, 'Legacy renderer (dot matrix)'),
    'LblDmdPlasma': label(L, 335, L + W, 369, 'Neon Plasma (dot matrix)'),
    'LblDmdRedLED': label(R, 180, R + W, 214, 'Red LED (dot matrix)'),
    'LblDmdColorLED': label(R, 335, R + W, 369, 'Generic LED, RGB frame (dot matrix)'),
    'LblSeg': label(L, 555, L + W, 589, 'Segments: Neon Plasma, Blue VFD'),
    'LblCrt': label(R, 492, R + W, 526, 'Display: Smoothed (RGB test card)'),
})
# Timer animating the segments
parts['DisplayTestTimer'] = {'$type': 'timer', 'center': {'x': 900.0, 'y': 60.0}, 'timer_enabled': False, 'timer_interval': 500, 'ui_locked': False,
                             'ui_visible': True, 'legacy_layer': 1, 'named_layer': '1', 'part_group': '1', 'desktop_backdrop': False}
for name, data in parts.items():
    write_json(dst / 'parts' / (name + '.json'), data)

table_path = dst / 'table.json'
table = json.loads(table_path.read_text(encoding='utf-8'))
table['parts'] += list(parts.keys())
table['table_name'] = 'Display Calibration Test'
table['blurb'] = 'DMD, segment and CRT display renderers on the desktop backdrop and the playfield, with linear test levels'
write_json(table_path, table)

manifest_path = dst / 'manifest.json'
manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
manifest['name'] = 'Display Calibration Test'
manifest['description'] = table['blurb']
write_json(manifest_path, manifest)

script_path = dst / 'script.vbs'
script = script_path.read_bytes().decode('utf-8')
header = """'*****************************************************************************************************
' DISPLAY CALIBRATION TEST (BGFX)
' Generated by tools/display-calibration/make_table.py: edit that script, not this table
'
' Shows the same content on the display renderers, on the desktop backdrop (tonemapped by the display shader
' in SDR, at calibrated brightness in HDR) and on the playfield (tonemapped with the scene), to check the
' calibrated display brightness (1.0 = SDR white) and the linear reproduction of the display levels.
'
' Backdrop, left:  DMD Legacy renderer, DMD Neon Plasma (luminance frame), segments Neon Plasma and Blue VFD
' Backdrop, right: DMD Red LED (luminance frame), DMD Generic LED (RGB frame), smoothed display (RGB test card)
' Playfield:       DMD Neon Plasma, DMD Generic LED (RGB frame), segments Neon Plasma, pixelated display, DMD Legacy
' (a segment flasher renders one character, linked with ctrl://FlexDMD/seg?id=<display>&sub=<character>)
'
' Luminance frame: top half 16 bands of linear levels 0/15 .. 15/15, bottom half 4 bands 0, 1/3, 2/3, 1
' RGB frame:       top half 8 saturated colors, bottom half 16 bands of linear gray levels 0/15 .. 15/15
' Segments and test card are drawn by FlexDMD (its plugin must be enabled). The segment flashers link to the
' FlexDMD instances by creation order: if they stay dark after reloading the table, restart the player.
'
' Expected: the bands step evenly (no crowding towards white), a fully lit dot/segment shows the profile tint,
' colors keep their hue. Left/Right MagnaSave scale all display intensities (x0.25 .. x8): on the backdrop,
' levels above 0.8 roll off to reach white at 4 in SDR, and keep rising in HDR (up to the display peak).
' The display profiles (brightness, tint, unlit color) can be changed live in the in-game UI.
'*****************************************************************************************************

"""
code = """

'*****Display calibration test
Const DmdW = 128
Const DmdH = 32
Dim DisplayScales : DisplayScales = Array(0.25, 0.5, 1, 2, 4, 8)
Dim DisplayScaleIndex : DisplayScaleIndex = 2
Dim FlexSeg, FlexCrt, FlexMissing

Function LinearToSRGB(v)
	If v <= 0.0031308 Then
		LinearToSRGB = 12.92 * v
	Else
		LinearToSRGB = 1.055 * (v ^ (1 / 2.4)) - 0.055
	End If
End Function

Function GrayRGB(level)
	Dim g : g = CInt(255 * LinearToSRGB(level))
	GrayRGB = RGB(g, g, g)
End Function

' DMDPixels takes VPinMAME's legacy brightness percentage, which is gamma (sRGB) encoded
Function LuminanceFrame()
	Dim px(), x, y, level
	ReDim px(DmdW * DmdH - 1)
	For y = 0 To DmdH - 1
		For x = 0 To DmdW - 1
			If y < DmdH \\ 2 Then
				level = (x \\ 8) / 15
			Else
				level = (x \\ 32) / 3
			End If
			px(y * DmdW + x) = CInt(100 * LinearToSRGB(level))
		Next
	Next
	LuminanceFrame = px
End Function

' DMDColoredPixels takes sRGB colors
Function ColoredFrame()
	Dim px(), x, y, colors
	colors = Array(RGB(255, 0, 0), RGB(255, 128, 0), RGB(255, 255, 0), RGB(0, 255, 0), RGB(0, 255, 255), RGB(0, 0, 255), RGB(255, 0, 255), RGB(255, 255, 255))
	ReDim px(DmdW * DmdH - 1)
	For y = 0 To DmdH - 1
		For x = 0 To DmdW - 1
			If y < DmdH \\ 2 Then
				px(y * DmdW + x) = colors(x \\ 16)
			Else
				px(y * DmdW + x) = GrayRGB((x \\ 8) / 15)
			End If
		Next
	Next
	ColoredFrame = px
End Function

Sub SetDmdFrame(dmd, frame, colored)
	dmd.DMDWidth = DmdW
	dmd.DMDHeight = DmdH
	If colored Then
		dmd.DMDColoredPixels = frame
	Else
		dmd.DMDPixels = frame
	End If
End Sub

Sub AddBar(flex, name, x, y, w, h, color)
	Dim bar : Set bar = flex.NewFrame(name)
	bar.Thickness = 0
	bar.Fill = True
	bar.FillColor = color
	bar.SetBounds x, y, w, h
	flex.Stage.AddActor bar
End Sub

Sub InitDisplayTest()
	Dim lum, colored, d
	lum = LuminanceFrame()
	colored = ColoredFrame()
	For Each d In Array(BdDmdLegacy, BdDmdPlasma, BdDmdRedLED, PfDmdPlasma, PfDmdLegacy)
		SetDmdFrame d, lum, False
	Next
	For Each d In Array(BdDmdColorLED, PfDmdColorLED)
		SetDmdFrame d, colored, True
	Next

	On Error Resume Next
	Set FlexSeg = CreateObject("FlexDMD.FlexDMD")
	If Err.Number <> 0 Then
		FlexMissing = True
		Exit Sub
	End If
	On Error Goto 0

	' First FlexDMD (id 0): 2x16 alphanumeric segments (see UpdateSegments)
	FlexSeg.GameName = "DisplayCalibration"
	FlexSeg.RenderMode = 3
	FlexSeg.Run = True
	UpdateSegments

	' Second FlexDMD: RGB test card, same layout as the RGB DMD frame
	Set FlexCrt = CreateObject("FlexDMD.FlexDMD")
	FlexCrt.GameName = "DisplayCalibration"
	FlexCrt.Width = DmdW
	FlexCrt.Height = DmdH
	FlexCrt.RenderMode = 2
	FlexCrt.LockRenderThread
	Dim colors, i
	colors = Array(RGB(255, 0, 0), RGB(255, 128, 0), RGB(255, 255, 0), RGB(0, 255, 0), RGB(0, 255, 255), RGB(0, 0, 255), RGB(255, 0, 255), RGB(255, 255, 255))
	For i = 0 To 7
		AddBar FlexCrt, "Color" & i, i * 16, 0, 16, DmdH \\ 2, colors(i)
	Next
	For i = 0 To 15
		AddBar FlexCrt, "Gray" & i, i * 8, DmdH \\ 2, 8, DmdH \\ 2, GrayRGB(i / 15)
	Next
	FlexCrt.UnlockRenderThread
	FlexCrt.Run = True

	DisplayTestTimer.Enabled = True
End Sub

' Characters 0 to 3 of each row fully lit, one of characters 4 to 7 cycling, the others unlit
Dim SegPhase : SegPhase = 0
Sub UpdateSegments()
	Dim segs(31), i
	For i = 0 To 31
		If (i Mod 16) < 4 Then
			segs(i) = &H3FFF
		ElseIf (i Mod 16) < 8 And ((i Mod 16) - 4) = (SegPhase Mod 4) Then
			segs(i) = &H3FFF
		Else
			segs(i) = 0
		End If
	Next
	FlexSeg.Segments = segs
	SegPhase = SegPhase + 1
End Sub

Sub DisplayTestTimer_Timer()
	UpdateSegments
End Sub

Sub ApplyDisplayScale()
	Dim d, scale
	scale = DisplayScales(DisplayScaleIndex)
	For Each d In Array(BdDmdLegacy, BdDmdPlasma, BdDmdRedLED, BdDmdColorLED, BdCrt, PfDmdPlasma, PfDmdColorLED, PfCrt, PfDmdLegacy)
		d.IntensityScale = scale
	Next
	Dim i, n
	For i = 0 To 7
		For Each n In Array("BdSegPlasma", "BdSegVFD", "PfSegPlasma")
			Set d = Eval(n & i)
			d.IntensityScale = scale
		Next
	Next
	ScoreText.Text = "Display x" & scale
	If FlexMissing Then ScoreText.Text = ScoreText.Text & " (no FlexDMD)"
End Sub

Sub Table1_Exit()
	If Not IsEmpty(FlexSeg) Then FlexSeg.Run = False
	If Not IsEmpty(FlexCrt) Then FlexCrt.Run = False
End Sub
"""
assert script.startswith('Option Explicit\r\n')
script = 'Option Explicit\r\n\r\n' + header.replace('\n', '\r\n') + script[len('Option Explicit\r\n'):]
script = script.replace('Sub Table1_KeyDown(ByVal keycode)\r\n', 'Sub Table1_KeyDown(ByVal keycode)\r\n'
                        '\tIf keycode = LeftMagnaSave And DisplayScaleIndex > 0 Then DisplayScaleIndex = DisplayScaleIndex - 1 : ApplyDisplayScale\r\n'
                        '\tIf keycode = RightMagnaSave And DisplayScaleIndex < UBound(DisplayScales) Then DisplayScaleIndex = DisplayScaleIndex + 1 : ApplyDisplayScale\r\n\r\n', 1)
script = script.replace('Sub Table1_Init()\r\n', 'Sub Table1_Init()\r\n\tInitDisplayTest\r\n\tApplyDisplayScale\r\n', 1)
script += code.replace('\n', '\r\n')
script_path.write_bytes(script.encode('utf-8'))
print('written', dst)
