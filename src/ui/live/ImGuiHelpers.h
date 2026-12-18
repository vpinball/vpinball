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

// Width of the left column reserved for the check tick of MenuItemCheckColumn items (imgui's checkmark_w)
inline float MenuCheckColumnWidth() { return ImGui::GetFontSize() * 1.20f; }

// Menu item with a win32-style check toggle: the tick is drawn in a reserved left column instead of ImGui's
// far right mark column, where a lone tick reads as a radio mark rather than a checkbox. Plain items of a
// menu mixing check toggles and plain items should go through it too (with checked = false), and custom
// items should indent their labels by MenuCheckColumnWidth(), so all the labels share the same left edge.
inline bool MenuItemCheckColumn(const char *label, const bool checked, const bool enabled = true, const char *shortcut = nullptr)
{
   const float checkCol = MenuCheckColumnWidth();
   const float labelX = ImGui::GetCursorPosX() + checkCol;
   ImGui::PushID(label);
   const bool pressed = ImGui::MenuItem("##checkcolumn", shortcut, false, enabled);
   ImGui::PopID();
   const ImVec2 itemMin = ImGui::GetItemRectMin();
   const ImVec2 itemMax = ImGui::GetItemRectMax();
   ImGui::SameLine(0.f, 0.f);
   ImGui::SetCursorPosX(labelX);
   if (checked)
   {
      const float fontSize = ImGui::GetFontSize();
      const float sz = fontSize * 0.866f; // imgui's checkmark size
      const float x = ImGui::GetCursorScreenPos().x - checkCol + (checkCol - sz) * 0.5f;
      const float y = itemMin.y + (itemMax.y - itemMin.y - sz) * 0.5f;
      ImGui::RenderCheckMark(ImGui::GetWindowDrawList(), ImVec2(x, y), ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled), sz);
   }
   if (enabled)
      ImGui::TextUnformatted(label);
   else
      ImGui::TextDisabled("%s", label);
   return pressed;
}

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

inline ImVec2 FitRectInside(const ImVec2 &pos, const ImVec2 &size, const float aspect)
{
   const float scale = ImMin(size.x / aspect, size.y);
   const ImVec2 fitted(aspect * scale, scale);
   return ImVec2(pos.x + (size.x - fitted.x) * 0.5f, pos.y + (size.y - fitted.y) * 0.5f);
}

inline void DrawOutputAspectFrame(
   ImDrawList *const dl, const ImVec2 &pos, const ImVec2 &size, const float aspect, const ImU32 color, const char *const label, const int labelCorner, const float scale = 1.f)
{
   const ImVec2 framePos = FitRectInside(pos, size, aspect);
   const float frameScale = ImMin(size.x / aspect, size.y);
   const ImVec2 frameSize(aspect * frameScale, frameScale);
   if (frameSize.x < 8.f || frameSize.y < 8.f)
      return;
   dl->AddRect(framePos, framePos + frameSize, color, 0.f, 0, 2.f * scale);
   ImFont *const font = ImGui::GetFont();
   const float fontSize = ImMin(ImGui::GetFontSize() * 0.9f * scale, ImMax(10.f * scale, frameSize.y * 0.16f));
   const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, label);
   ImVec2 textPos;
   if (labelCorner == 0) // top left
      textPos = framePos + ImVec2(5.f * scale, 4.f * scale);
   else if (labelCorner == 1) // bottom right
      textPos = framePos + frameSize - textSize - ImVec2(5.f * scale, 4.f * scale);
   else // centered
      textPos = framePos + (frameSize - textSize) * 0.5f;
   dl->AddText(font, fontSize, textPos, color, label);
}

inline void DrawOutputTestCard(ImDrawList *const dl, const ImVec2 &pos, const ImVec2 &size, const bool enabled, const float scale = 1.f, const int backgroundAlpha = 255)
{
   if (backgroundAlpha > 0)
      dl->AddRectFilled(pos, pos + size, IM_COL32(0, 0, 0, backgroundAlpha));
   dl->AddRect(pos, pos + size, IM_COL32(0, 220, 0, enabled ? 255 : 110), 0.f, 0, 2.5f * scale);
   const int alpha = enabled ? 255 : 90;
   DrawOutputAspectFrame(dl, pos, size, 4.f / 3.f, IM_COL32(255, 220, 0, alpha), "4:3 Backglass", 0, scale);
   DrawOutputAspectFrame(dl, pos, size, 16.f / 9.f, IM_COL32(255, 40, 40, alpha), "16:9 Video", 1, scale);
   DrawOutputAspectFrame(dl, pos, size, 4.f, IM_COL32(0, 230, 255, alpha), "4:1 DMD", 2, scale);
   if (!enabled)
   {
      const char *text = "Output disabled";
      const float fontSize = ImGui::GetFontSize() * scale;
      const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.f, text);
      dl->AddRectFilled(pos + (size - textSize) * 0.5f - ImVec2(6.f * scale, 4.f * scale), pos + (size + textSize) * 0.5f + ImVec2(6.f * scale, 4.f * scale), IM_COL32(0, 0, 0, 190));
      dl->AddText(ImGui::GetFont(), fontSize, pos + (size - textSize) * 0.5f, IM_COL32(255, 255, 255, 220), text);
   }
}
