// Shared ImGui helpers for the live UI.
//
// ImGui sizes text and buttons on the *layout box*: CalcTextSize covers glyph advances
// and the font's line height. The merged icon glyphs are painted a bit larger than that
// box, so widgets sized on it let the icon ink overflow (toolbar buttons touching the
// pane border, status bar key chips). TextInkBounds measures what is really painted so
// widgets can be sized and offset to contain it.
#pragma once

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h" // ImFontBaked, ImTextCharFromUtf8

// Output raster pixels a UI-space length covers. ImGui lays out in DisplaySize units, but the
// renderer rasterizes scaled by io.DisplayFramebufferScale (2x on Retina/HiDPI): a length in
// logical units covers scale-times more device pixels. Texture decode bounds must be requested
// in output pixels — a logical-unit bound decodes at half resolution on Retina and the image
// then upscales blurry. Rounds up and never returns 0 (a valid decode bound must be positive).
inline unsigned int UiToOutputPixels(const float uiSize, const float framebufferScale) { return static_cast<unsigned int>(ImMax(1.f, ceilf(uiSize * framebufferScale))); }

// Ink bounds of a text run, relative to the text origin, as (x0, y0, x1, y1). The bounds
// union the visible glyphs' boxes with the origin point, so a run without ink is {0,0,0,0}.
inline ImVec4 TextInkBounds(const char *text, const char *textEnd = nullptr)
{
   if (textEnd == nullptr)
      textEnd = text + strlen(text);
   ImFontBaked *const baked = ImGui::GetFontBaked(); // FindGlyph is non-const in this ImGui version
   float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
   float penX = 0.f;
   for (const char *s = text; s < textEnd;)
   {
      unsigned int c = 0;
      s += ImTextCharFromUtf8(&c, s, textEnd);
      const ImFontGlyph *const glyph = c != 0 ? baked->FindGlyph(static_cast<ImWchar>(c)) : nullptr;
      if (glyph == nullptr)
         continue;
      if (glyph->Visible)
      {
         x0 = ImMin(x0, penX + glyph->X0);
         x1 = ImMax(x1, penX + glyph->X1);
         y0 = ImMin(y0, glyph->Y0);
         y1 = ImMax(y1, glyph->Y1);
      }
      penX += glyph->AdvanceX;
   }
   return ImVec4(x0, y0, x1, y1);
}

// Frame size an IconButtonInk takes for the given run (the layout box or the ink, whichever
// is bigger, plus the frame padding). Use this to pre-measure icon buttons for alignment.
inline ImVec2 IconButtonInkSize(const char *icon)
{
   const ImGuiStyle &style = ImGui::GetStyle();
   const ImVec4 ink = TextInkBounds(icon);
   const ImVec2 box = ImGui::CalcTextSize(icon);
   return ImVec2(ImMax(box.x, ink.z - ink.x) + style.FramePadding.x * 2.f, ImMax(box.y, ink.w - ink.y) + style.FramePadding.y * 2.f);
}

// Icon button sized on the glyph's ink bounds (its ink is drawn centered inside the frame
// instead of overflowing it, as ImGui::Button(icon) does when the glyph exceeds the line
// box). `id` is the widget id (typically "##Name"), `icon` the glyph(s) drawn inside.
inline bool IconButtonInk(const char *icon, const char *id)
{
   const ImVec4 ink = TextInkBounds(icon);
   const ImVec2 size = IconButtonInkSize(icon);
   const bool pressed = ImGui::Button(id, size);
   const ImVec2 min = ImGui::GetItemRectMin();
   ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + (size.x - (ink.z - ink.x)) * 0.5f - ink.x, min.y + (size.y - (ink.w - ink.y)) * 0.5f - ink.y), ImGui::GetColorU32(ImGuiCol_Text), icon);
   return pressed;
}

// Square icon button of a text frame's height (e.g. a widget trailing a field), with the
// glyph ink centered inside the frame like IconButtonInk.
inline bool SquareIconButtonInk(const char *icon, const char *id)
{
   const ImVec4 ink = TextInkBounds(icon);
   const float side = ImGui::GetFrameHeight();
   const bool pressed = ImGui::Button(id, ImVec2(side, side));
   const ImVec2 min = ImGui::GetItemRectMin();
   ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + (side - (ink.z - ink.x)) * 0.5f - ink.x, min.y + (side - (ink.w - ink.y)) * 0.5f - ink.y), ImGui::GetColorU32(ImGuiCol_Text), icon);
   return pressed;
}

// Window padding for menu popups (context menus, pickers, dropdown lists, popup dialogs). The
// editor panes run with WindowPadding 0 and popup windows opened inside them capture that at
// Begin time, leaving menu items glued to the window edge. Declare before the BeginPopup /
// BeginPopupContextItem / BeginCombo / BeginPopupModal call; the popup window keeps the padding
// for its whole content (sub menus included). Sized on the (DPI scaled) frame padding so menus
// keep the base style's proportions.
struct MenuPopupPadding
{
   MenuPopupPadding()
   {
      const ImGuiStyle &style = ImGui::GetStyle();
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(style.FramePadding.x * 2.5f, style.FramePadding.y * 2.f));
   }
   ~MenuPopupPadding() { ImGui::PopStyleVar(); }
};

// Compact variant of IconButtonInk matching ImGui::SmallButton (no vertical frame padding).
inline bool SmallIconButtonInk(const char *icon, const char *id)
{
   ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, 0.f);
   const bool pressed = IconButtonInk(icon, id);
   ImGui::PopStyleVar();
   return pressed;
}

// Icon button for a bar row (menu bar, toolbar): the frame matches the text frame height of
// the row's other items while the glyph ink is drawn centered in it — the icon ink overshoots
// the line box, so a plain Button(icon) would clip it or stick out of the row.
inline bool BarIconButtonInk(const char *icon, const char *id)
{
   const ImVec4 ink = TextInkBounds(icon);
   const ImVec2 size(IconButtonInkSize(icon).x, ImGui::GetFrameHeight());
   const bool pressed = ImGui::Button(id, size);
   const ImVec2 min = ImGui::GetItemRectMin();
   ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + (size.x - (ink.z - ink.x)) * 0.5f - ink.x, min.y + (size.y - (ink.w - ink.y)) * 0.5f - ink.y), ImGui::GetColorU32(ImGuiCol_Text), icon);
   return pressed;
}

// Letter-spaced text (like the LOADING caption), measured then drawn char by char
inline float SpacedTextWidth(ImFont *const font, const float fontSize, const char *const text, const float tracking)
{
   float width = -tracking;
   for (const char *c = text; *c; c++)
      width += font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, c, c + 1).x + tracking;
   return width;
}

inline void DrawSpacedText(ImDrawList *const drawList, ImFont *const font, const float fontSize, const ImVec2 &pos, const float tracking, const ImU32 col, const char *const text)
{
   ImVec2 pen = pos;
   for (const char *c = text; *c; c++)
   {
      drawList->AddText(font, fontSize, pen, col, c, c + 1);
      pen.x += font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, c, c + 1).x + tracking;
   }
}

// Centered variant of DrawSpacedText
inline void DrawCenteredSpacedText(ImDrawList *const drawList, ImFont *const font, const float fontSize, const ImVec2 &center, const float tracking, const ImU32 col, const char *const text)
{
   DrawSpacedText(drawList, font, fontSize, ImVec2(center.x - SpacedTextWidth(font, fontSize, text, tracking) * 0.5f, center.y), tracking, col, text);
}
