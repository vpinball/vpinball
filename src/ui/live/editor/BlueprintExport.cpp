// license:GPLv3+

#include "core/stdafx.h"

#include "BlueprintExport.h"

#include "BlueprintRenderContext.h"
#include "parts/EditorUIPart.h"

#include "math/ModelViewProj.h"
#include "parts/ball.h"
#include "parts/bumper.h"
#include "parts/decal.h"
#include "parts/gate.h"
#include "parts/kicker.h"
#include "parts/lightseq.h"
#include "parts/PartGroup.h"
#include "parts/pintable.h"
#include "parts/primitive.h"
#include "parts/ramp.h"
#include "parts/rubber.h"
#include "parts/surface.h"
#include "parts/timer.h"
#include "parts/trigger.h"
#include "renderer/Texture.h"
#include "renderer/ViewSetup.h"
#include "utils/color.h"

#ifdef __STANDALONE__
#define _WINDOWS_ // FreeImage then reuses the libwinevbs windows.h types
#endif
#include "FreeImage.h"

#include <charconv>
#include <unordered_set>

namespace VPX::EditorUI
{

namespace
{

   constexpr int kBlueprintSolidColor = RGB(0, 0, 0);

   struct ExportPen
   {
      int fillColor = -1;
      int borderColor = -1;
      float borderWidth = 0.f;
      bool borderDashed = false;
      int lineColor = -1;
      float lineWidth = 0.f;
      bool lineDashed = false;
   };

   enum class CommandType
   {
      Line,
      Rectangle,
      Ellipse,
      Polygon,
      Polyline,
      Lines
   };

   struct ExportCommand
   {
      CommandType type;
      vector<ImVec2> points;
      float radius = 0.f;
      ExportPen pen;
   };

   struct PartCommandRange
   {
      const IEditable* editable = nullptr;
      size_t begin = 0;
      size_t end = 0;
   };

   class VectorContext final : public BlueprintRenderContext
   {
   public:
      const vector<ExportCommand>& GetCommands() const { return m_commands; }

      void SetFillColor(const int rgb) const override { m_pen.fillColor = rgb; }

      void SetBorderColor(const int rgb, const bool dashed, const int width) const override
      {
         m_pen.borderColor = rgb;
         m_pen.borderWidth = rgb != -1 ? max(1.f, (float)width) * m_dpi : 0.f;
         m_pen.borderDashed = dashed;
      }

      void SetLineColor(const int rgb, const bool dashed, const int width) const override
      {
         m_pen.lineColor = rgb;
         m_pen.lineWidth = rgb != -1 ? max(1.f, (float)width) * m_dpi : 0.f;
         m_pen.lineDashed = dashed;
      }

      void SetObject(const EditorUIPart* part, const DragPoint* point = nullptr) const override { }

      void Line(const float x, const float y, const float x2, const float y2) const override
      {
         const ImVec2 p1 = SurfaceToScreen(Vertex2D(x, y));
         const ImVec2 p2 = SurfaceToScreen(Vertex2D(x2, y2));
         if (fabsf(p1.x - p2.x) < 0.001f && fabsf(p1.y - p2.y) < 0.001f)
            return;
         Add(CommandType::Line, { p1, p2 });
      }

      void Rectangle(const float x, const float y, const float x2, const float y2) const override
      {
         Add(CommandType::Rectangle, { SurfaceToScreen(Vertex2D(x, y)), SurfaceToScreen(Vertex2D(x2, y2)) });
      }

      void Ellipse(const float centerX, const float centerY, const float radius) const override
      {
         Add(CommandType::Ellipse, { SurfaceToScreen(Vertex2D(centerX, centerY)) }, radius * m_zoom);
      }

      void Polygon(const Vertex2D* const rgv, const int count) const override
      {
         if (rgv == nullptr || count < 3)
            return;
         vector<ImVec2> points(count);
         for (int i = 0; i < count; ++i)
            points[i] = SurfaceToScreen(rgv[i]);
         Add(CommandType::Polygon, std::move(points));
      }

      void Polygon(const vector<RenderVertex>& rgv) const override
      {
         if (rgv.size() < 3)
            return;
         vector<ImVec2> points(rgv.size());
         for (size_t i = 0; i < rgv.size(); ++i)
            points[i] = SurfaceToScreen(Vertex2D(rgv[i].x, rgv[i].y));
         Add(CommandType::Polygon, std::move(points));
      }

      void PolygonImage(const vector<RenderVertex>& rgv, Texture* image, const float left, const float top, const float right, const float bottom) const override { Polygon(rgv); }

      void TrianglesImage(const vector<RenderVertex>& rgv, Texture* image, const float left, const float top, const float right, const float bottom) const override
      {
         for (size_t i = 0; i + 2 < rgv.size(); i += 3)
         {
            vector<RenderVertex> triangle(rgv.begin() + (ptrdiff_t)i, rgv.begin() + (ptrdiff_t)i + 3);
            Polygon(triangle);
         }
      }

      void Polyline(const Vertex2D* const rgv, const int count) const override
      {
         if (rgv == nullptr || count < 2)
            return;
         vector<ImVec2> points(count);
         for (int i = 0; i < count; ++i)
            points[i] = SurfaceToScreen(rgv[i]);
         Add(CommandType::Polyline, std::move(points));
      }

      void Lines(const Vertex2D* const rgv, const int count) const override
      {
         if (rgv == nullptr || count < 1)
            return;
         vector<ImVec2> points;
         points.reserve(count * 2);
         std::set<std::pair<uint64_t, uint64_t>> uniqueEdges; // Mesh wireframes repeat shared triangle edges
         const auto packPoint = [](const ImVec2& p) { return ((uint64_t)float_as_uint(p.x) << 32) | float_as_uint(p.y); };
         for (int i = 0; i < count * 2; i += 2)
         {
            const ImVec2 p1 = SurfaceToScreen(rgv[i]);
            const ImVec2 p2 = SurfaceToScreen(rgv[i + 1]);
            if (fabsf(p1.x - p2.x) < 0.001f && fabsf(p1.y - p2.y) < 0.001f)
               continue;
            uint64_t a = packPoint(p1), b = packPoint(p2);
            if (b < a)
               std::swap(a, b);
            if (!uniqueEdges.emplace(a, b).second)
               continue;
            points.push_back(p1);
            points.push_back(p2);
         }
         if (!points.empty())
            Add(CommandType::Lines, std::move(points));
      }

      void Arc(const float x, const float y, const float radius, const Vertex2D& p1, const Vertex2D& p2) const override
      {
         if (radius <= 0.f)
            return;
         const float a1 = atan2f(p1.y - y, p1.x - x);
         const float a2 = atan2f(p2.y - y, p2.x - x);
         float span = a1 - a2;
         while (span < 0.f)
            span += 2.f * (float)M_PI;
         while (span >= 2.f * (float)M_PI)
            span -= 2.f * (float)M_PI;
         const float r = radius * m_zoom;
         const int n = max(4, (int)(span * r / 4.f) + 1);
         vector<ImVec2> points(n + 1);
         const ImVec2 c = SurfaceToScreen(Vertex2D(x, y));
         for (int i = 0; i <= n; ++i)
         {
            const float t = a1 - span + span * (float)i / (float)n;
            points[i] = ImVec2(c.x + r * cosf(t), c.y + r * sinf(t));
         }
         Add(CommandType::Polyline, std::move(points));
      }

      void Image(const float x, const float y, const float x2, const float y2, Texture* image) const override { }

      void Ellipse2(const float centerX, const float centerY, const float radius) const override { }

      void Rectangle2(const float x, const float y, const float x2, const float y2) const override { Add(CommandType::Rectangle, { ImVec2(x, y), ImVec2(x2, y2) }); }

   private:
      void Add(const CommandType type, vector<ImVec2>&& points, const float radius = 0.f) const
      {
         if (points.empty())
            return;
         m_commands.push_back(ExportCommand { type, std::move(points), radius, m_pen });
      }

      mutable ExportPen m_pen;
      mutable vector<ExportCommand> m_commands;
   };

   void SetPixel(BaseTexture& texture, const int x, const int y, const int rgb)
   {
      if (x < 0 || y < 0 || x >= (int)texture.width() || y >= (int)texture.height())
         return;
      uint8_t* const px = static_cast<uint8_t*>(texture.data()) + (size_t)y * texture.pitch() + (size_t)x * 3;
      px[0] = (uint8_t)(rgb & 0xFF);
      px[1] = (uint8_t)((rgb >> 8) & 0xFF);
      px[2] = (uint8_t)((rgb >> 16) & 0xFF);
   }

   void FillPolygon(BaseTexture& texture, const vector<ImVec2>& points, const int rgb)
   {
      if (points.size() < 3 || rgb == -1)
         return;
      float minY = points[0].y, maxY = points[0].y;
      for (const ImVec2& p : points)
      {
         minY = min(minY, p.y);
         maxY = max(maxY, p.y);
      }
      const int yBegin = max(0, (int)floorf(minY));
      const int yEnd = min((int)texture.height() - 1, (int)ceilf(maxY) - 1);
      vector<float> intersections;
      intersections.reserve(points.size());
      for (int y = yBegin; y <= yEnd; ++y)
      {
         const float scanY = (float)y + 0.5f;
         intersections.clear();
         for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
         {
            const float y1 = points[j].y, y2 = points[i].y;
            if ((y1 <= scanY && y2 > scanY) || (y2 <= scanY && y1 > scanY))
            {
               const float x1 = points[j].x, x2 = points[i].x;
               intersections.push_back(x1 + (scanY - y1) * (x2 - x1) / (y2 - y1));
            }
         }
         if (intersections.size() < 2)
            continue;
         std::sort(intersections.begin(), intersections.end());
         for (size_t i = 0; i + 1 < intersections.size(); i += 2)
         {
            const int xBegin = max(0, (int)ceilf(intersections[i] - 0.5f));
            const int xEnd = min((int)texture.width() - 1, (int)ceilf(intersections[i + 1] - 0.5f) - 1);
            uint8_t* row = static_cast<uint8_t*>(texture.data()) + (size_t)y * texture.pitch();
            for (int x = xBegin; x <= xEnd; ++x)
            {
               row[(size_t)x * 3 + 0] = (uint8_t)(rgb & 0xFF);
               row[(size_t)x * 3 + 1] = (uint8_t)((rgb >> 8) & 0xFF);
               row[(size_t)x * 3 + 2] = (uint8_t)((rgb >> 16) & 0xFF);
            }
         }
      }
   }

   void FillCircle(BaseTexture& texture, const ImVec2& center, const float radius, const int rgb)
   {
      if (rgb == -1 || radius <= 0.f)
         return;
      const int xBegin = max(0, (int)floorf(center.x - radius));
      const int xEnd = min((int)texture.width() - 1, (int)ceilf(center.x + radius) - 1);
      const int yBegin = max(0, (int)floorf(center.y - radius));
      const int yEnd = min((int)texture.height() - 1, (int)ceilf(center.y + radius) - 1);
      const float r2 = radius * radius;
      for (int y = yBegin; y <= yEnd; ++y)
      {
         const float dy = (float)y + 0.5f - center.y;
         const float halfChord = sqrtf(max(0.f, r2 - dy * dy));
         const int xa = max(xBegin, (int)ceilf(center.x - halfChord - 0.5f));
         const int xb = min(xEnd, (int)ceilf(center.x + halfChord - 0.5f) - 1);
         for (int x = xa; x <= xb; ++x)
            SetPixel(texture, x, y, rgb);
      }
   }

   void StrokeCircle(BaseTexture& texture, const ImVec2& center, const float radius, const int rgb, const float width)
   {
      if (rgb == -1 || radius <= 0.f || width <= 0.f)
         return;
      const float outer = radius + width * 0.5f;
      const float inner = max(0.f, radius - width * 0.5f);
      const int xBegin = max(0, (int)floorf(center.x - outer));
      const int xEnd = min((int)texture.width() - 1, (int)ceilf(center.x + outer) - 1);
      const int yBegin = max(0, (int)floorf(center.y - outer));
      const int yEnd = min((int)texture.height() - 1, (int)ceilf(center.y + outer) - 1);
      const float inner2 = inner * inner, outer2 = outer * outer;
      for (int y = yBegin; y <= yEnd; ++y)
      {
         const float dy = (float)y + 0.5f - center.y;
         for (int x = xBegin; x <= xEnd; ++x)
         {
            const float dx = (float)x + 0.5f - center.x;
            const float d2 = dx * dx + dy * dy;
            if (d2 >= inner2 && d2 <= outer2)
               SetPixel(texture, x, y, rgb);
         }
      }
   }

   void DrawSegment(BaseTexture& texture, const ImVec2& a, const ImVec2& b, const int rgb, const float width)
   {
      if (rgb == -1 || width <= 0.f)
         return;
      const ImVec2 d(b.x - a.x, b.y - a.y);
      const float len = sqrtf(d.x * d.x + d.y * d.y);
      if (len <= 1e-6f)
      {
         FillCircle(texture, a, width * 0.5f, rgb);
         return;
      }
      const float nx = -d.y / len * width * 0.5f;
      const float ny = d.x / len * width * 0.5f;
      const vector<ImVec2> quad { ImVec2(a.x + nx, a.y + ny), ImVec2(b.x + nx, b.y + ny), ImVec2(b.x - nx, b.y - ny), ImVec2(a.x - nx, a.y - ny) };
      FillPolygon(texture, quad, rgb);
      if (width > 1.f)
      {
         FillCircle(texture, a, width * 0.5f, rgb);
         FillCircle(texture, b, width * 0.5f, rgb);
      }
   }

   void DrawLine(BaseTexture& texture, const ImVec2& a, const ImVec2& b, const int rgb, const float width, const bool dashed)
   {
      if (!dashed)
      {
         DrawSegment(texture, a, b, rgb, width);
         return;
      }
      const ImVec2 d(b.x - a.x, b.y - a.y);
      const float len = sqrtf(d.x * d.x + d.y * d.y);
      if (len <= 1e-6f)
         return;
      const float step = 8.f;
      for (float t = 0.f; t < len; t += 2.f * step)
      {
         const float t1 = min(t + step, len);
         const ImVec2 p0(a.x + d.x * t / len, a.y + d.y * t / len);
         const ImVec2 p1(a.x + d.x * t1 / len, a.y + d.y * t1 / len);
         DrawSegment(texture, p0, p1, rgb, width);
      }
   }

   void DrawPolyline(BaseTexture& texture, const vector<ImVec2>& points, const int rgb, const float width, const bool dashed, const bool closed)
   {
      if (points.size() < 2)
         return;
      const size_t count = closed ? points.size() : points.size() - 1;
      for (size_t i = 0; i < count; ++i)
         DrawLine(texture, points[i], points[(i + 1) % points.size()], rgb, width, dashed);
   }

   void Rasterize(BaseTexture& texture, const vector<ExportCommand>& commands)
   {
      memset(texture.data(), 0xFF, (size_t)texture.pitch() * texture.height());
      for (const ExportCommand& command : commands)
      {
         switch (command.type)
         {
         case CommandType::Line:
            if (command.points.size() >= 2)
               DrawLine(texture, command.points[0], command.points[1], command.pen.lineColor, command.pen.lineWidth, command.pen.lineDashed);
            break;
         case CommandType::Rectangle:
         {
            if (command.points.size() < 2)
               break;
            const float x0 = min(command.points[0].x, command.points[1].x);
            const float x1 = max(command.points[0].x, command.points[1].x);
            const float y0 = min(command.points[0].y, command.points[1].y);
            const float y1 = max(command.points[0].y, command.points[1].y);
            const vector<ImVec2> rect { ImVec2(x0, y0), ImVec2(x1, y0), ImVec2(x1, y1), ImVec2(x0, y1) };
            FillPolygon(texture, rect, command.pen.fillColor);
            DrawPolyline(texture, rect, command.pen.borderColor, command.pen.borderWidth, command.pen.borderDashed, true);
            break;
         }
         case CommandType::Ellipse:
            FillCircle(texture, command.points[0], command.radius, command.pen.fillColor);
            StrokeCircle(texture, command.points[0], command.radius, command.pen.borderColor, command.pen.borderWidth);
            break;
         case CommandType::Polygon:
            FillPolygon(texture, command.points, command.pen.fillColor);
            DrawPolyline(texture, command.points, command.pen.borderColor, command.pen.borderWidth, command.pen.borderDashed, true);
            if (command.points.size() == 4 && command.pen.borderColor != -1)
            {
               DrawLine(texture, command.points[0], command.points[2], command.pen.borderColor, command.pen.borderWidth, command.pen.borderDashed);
               DrawLine(texture, command.points[1], command.points[3], command.pen.borderColor, command.pen.borderWidth, command.pen.borderDashed);
            }
            break;
         case CommandType::Polyline: DrawPolyline(texture, command.points, command.pen.lineColor, command.pen.lineWidth, command.pen.lineDashed, false); break;
         case CommandType::Lines:
            for (size_t i = 0; i + 1 < command.points.size(); i += 2)
               DrawLine(texture, command.points[i], command.points[i + 1], command.pen.lineColor, command.pen.lineWidth, command.pen.lineDashed);
            break;
         }
      }
   }

   string FormatNumber(const float v)
   {
      char buffer[64];
      const float rounded = fabsf(v) < 0.0005f ? 0.f : v;
      const auto result = std::to_chars(buffer, buffer + std::size(buffer), rounded, std::chars_format::fixed, 2);
      string value(buffer, result.ptr);
      while (!value.empty() && value.back() == '0')
         value.pop_back();
      if (!value.empty() && value.back() == '.')
         value.pop_back();
      return value.empty() ? "0" : value;
   }

   string FormatColor(const int rgb)
   {
      char buffer[8];
      snprintf(buffer, std::size(buffer), "#%02X%02X%02X", rgb & 0xFF, (rgb >> 8) & 0xFF, (rgb >> 16) & 0xFF);
      return buffer;
   }

   void AppendStroke(string& out, const int rgb, const float width, const bool dashed)
   {
      out += " stroke=\"" + FormatColor(rgb) + "\" stroke-width=\"" + FormatNumber(width) + "\" stroke-linecap=\"round\" stroke-linejoin=\"round\"";
      if (dashed)
         out += " stroke-dasharray=\"8 8\"";
   }

   string EscapeXML(const string& value)
   {
      string result;
      for (const char c : value)
      {
         switch (c)
         {
         case '&': result += "&amp;"; break;
         case '<': result += "&lt;"; break;
         case '>': result += "&gt;"; break;
         case '"': result += "&quot;"; break;
         case '\'': result += "&apos;"; break;
         default: result += c; break;
         }
      }
      return result;
   }

   class SVGIdAllocator
   {
   public:
      string Allocate(const string& fallback, const string& name)
      {
         const string base = !name.empty() ? name : fallback;
         string id = base;
         for (int suffix = 2; !m_used.insert(id).second; ++suffix)
            id = base + '-' + std::to_string(suffix);
         return id;
      }

   private:
      std::unordered_set<string> m_used;
   };

   struct SVGPathElement
   {
      string data;
      int fillColor = -1;
      bool fillEvenOdd = false;
      int strokeColor = -1;
      float strokeWidth = 0.f;
      bool strokeDashed = false;
   };

   void AppendMoveTo(string& data, const ImVec2& p)
   {
      if (!data.empty())
         data += ' ';
      data += 'M' + FormatNumber(p.x) + ' ' + FormatNumber(p.y);
   }

   void AppendLineTo(string& data, const ImVec2& p) { data += 'L' + FormatNumber(p.x) + ' ' + FormatNumber(p.y); }

   string FormatPolylinePath(const vector<ImVec2>& points, const bool closed)
   {
      if (points.empty())
         return "";
      string data;
      AppendMoveTo(data, points[0]);
      for (size_t i = 1; i < points.size(); ++i)
         AppendLineTo(data, points[i]);
      if (closed)
         data += 'Z';
      return data;
   }

   string FormatCirclePath(const ImVec2& center, const float radius)
   {
      const string r = FormatNumber(radius);
      const string left = FormatNumber(center.x - radius);
      const string right = FormatNumber(center.x + radius);
      const string y = FormatNumber(center.y);
      return 'M' + left + ' ' + y + "A" + r + ' ' + r + " 0 1 0 " + right + ' ' + y + "A" + r + ' ' + r + " 0 1 0 " + left + ' ' + y + 'Z';
   }

   void AddStrokeOnlyPath(vector<SVGPathElement>& elements, string&& data, const ExportPen& pen)
   {
      if (pen.lineColor != -1)
         elements.push_back(SVGPathElement { std::move(data), -1, false, pen.lineColor, pen.lineWidth, pen.lineDashed });
   }

   void AddShapePath(vector<SVGPathElement>& elements, string&& data, const ExportPen& pen, const bool evenOdd)
   {
      if (pen.fillColor != -1 || pen.borderColor != -1)
         elements.push_back(SVGPathElement { std::move(data), pen.fillColor, evenOdd, pen.borderColor, pen.borderWidth, pen.borderDashed });
   }

   vector<SVGPathElement> FormatCommandPaths(const ExportCommand& command)
   {
      vector<SVGPathElement> elements;
      switch (command.type)
      {
      case CommandType::Line:
      {
         string data;
         AppendMoveTo(data, command.points[0]);
         AppendLineTo(data, command.points[1]);
         AddStrokeOnlyPath(elements, std::move(data), command.pen);
         break;
      }
      case CommandType::Rectangle:
      {
         const float x0 = min(command.points[0].x, command.points[1].x);
         const float x1 = max(command.points[0].x, command.points[1].x);
         const float y0 = min(command.points[0].y, command.points[1].y);
         const float y1 = max(command.points[0].y, command.points[1].y);
         AddShapePath(elements, FormatPolylinePath({ ImVec2(x0, y0), ImVec2(x1, y0), ImVec2(x1, y1), ImVec2(x0, y1) }, true), command.pen, false);
         break;
      }
      case CommandType::Ellipse: AddShapePath(elements, FormatCirclePath(command.points[0], command.radius), command.pen, false); break;
      case CommandType::Polygon:
      {
         string data = FormatPolylinePath(command.points, true);
         if (command.points.size() == 4 && command.pen.borderColor != -1)
         {
            AppendMoveTo(data, command.points[0]);
            AppendLineTo(data, command.points[2]);
            AppendMoveTo(data, command.points[1]);
            AppendLineTo(data, command.points[3]);
         }
         AddShapePath(elements, std::move(data), command.pen, true);
         break;
      }
      case CommandType::Polyline: AddStrokeOnlyPath(elements, FormatPolylinePath(command.points, false), command.pen); break;
      case CommandType::Lines:
      {
         string data;
         for (size_t i = 0; i + 1 < command.points.size(); i += 2)
         {
            AppendMoveTo(data, command.points[i]);
            AppendLineTo(data, command.points[i + 1]);
         }
         AddStrokeOnlyPath(elements, std::move(data), command.pen);
         break;
      }
      }
      return elements;
   }

   bool HasSamePaint(const SVGPathElement& a, const SVGPathElement& b)
   {
      return a.fillColor == b.fillColor && (a.fillColor != -1 ? a.fillEvenOdd == b.fillEvenOdd : true) && a.strokeColor == b.strokeColor && a.strokeWidth == b.strokeWidth
         && a.strokeDashed == b.strokeDashed;
   }

   bool CanMergePaths(const SVGPathElement& a, const SVGPathElement& b) { return HasSamePaint(a, b) && a.fillColor == -1; }

   void WritePathElement(std::ofstream& file, const SVGPathElement& element, const string& indent, const string& id = "")
   {
      string output = "<path";
      if (!id.empty())
         output += " id=\"" + EscapeXML(id) + "\"";
      output += " d=\"" + element.data + "\"";
      output += element.fillColor != -1 ? " fill=\"" + FormatColor(element.fillColor) + "\"" : " fill=\"none\"";
      if (element.fillColor != -1 && element.fillEvenOdd)
         output += " fill-rule=\"evenodd\"";
      if (element.strokeColor != -1)
         AppendStroke(output, element.strokeColor, element.strokeWidth, element.strokeDashed);
      file << indent << output << "/>\n";
   }

   vector<SVGPathElement> FormatCommandRange(const vector<ExportCommand>& commands, const size_t begin, const size_t end)
   {
      vector<SVGPathElement> merged;
      for (size_t i = begin; i < end; ++i)
      {
         for (SVGPathElement& element : FormatCommandPaths(commands[i]))
         {
            if (!merged.empty() && CanMergePaths(merged.back(), element))
               merged.back().data += ' ' + element.data;
            else
               merged.push_back(std::move(element));
         }
      }
      return merged;
   }

   void WriteCommandRange(std::ofstream& file, const vector<ExportCommand>& commands, const size_t begin, const size_t end, const string& indent)
   {
      for (const SVGPathElement& element : FormatCommandRange(commands, begin, end))
         WritePathElement(file, element, indent);
   }

   struct SVGGroupNode
   {
      struct Entry
      {
         SVGGroupNode* group = nullptr;
         const PartCommandRange* part = nullptr;
      };

      const PartGroup* group = nullptr;
      vector<std::unique_ptr<SVGGroupNode>> children;
      vector<Entry> entries;

      SVGGroupNode* GetChild(const PartGroup* childGroup)
      {
         for (const auto& child : children)
            if (child->group == childGroup)
               return child.get();
         auto child = std::make_unique<SVGGroupNode>();
         child->group = childGroup;
         SVGGroupNode* const result = child.get();
         children.push_back(std::move(child));
         entries.push_back(Entry { result, nullptr });
         return result;
      }
   };

   void WriteSVGGroup(std::ofstream& file, const vector<ExportCommand>& commands, const SVGGroupNode& node, const size_t prologueEnd, SVGIdAllocator& ids, const string& indent)
   {
      const bool root = node.group == nullptr;
      string contentIndent = indent;
      if (!root)
      {
         const string name = node.group->GetName();
         file << indent << "<g id=\"" << EscapeXML(ids.Allocate("partgroup", name)) << "\">\n";
         contentIndent += "  ";
      }
      if (root && prologueEnd > 0)
         WriteCommandRange(file, commands, 0, prologueEnd, contentIndent);
      for (const SVGGroupNode::Entry& entry : node.entries)
      {
         if (entry.group != nullptr)
         {
            WriteSVGGroup(file, commands, *entry.group, prologueEnd, ids, contentIndent);
         }
         else if (entry.part != nullptr)
         {
            const IEditable* const editable = entry.part->editable;
            const string name = editable != nullptr ? editable->GetName() : "";
            const string id = ids.Allocate("part", name);
            const vector<SVGPathElement> elements = FormatCommandRange(commands, entry.part->begin, entry.part->end);
            if (elements.size() == 1)
            {
               WritePathElement(file, elements.front(), contentIndent, id);
            }
            else if (!elements.empty())
            {
               file << contentIndent << "<g id=\"" << EscapeXML(id) << "\">\n";
               for (const SVGPathElement& element : elements)
                  WritePathElement(file, element, contentIndent + "  ");
               file << contentIndent << "</g>\n";
            }
         }
      }
      if (!root)
         file << indent << "</g>\n";
   }

   bool WriteSVG(const std::filesystem::path& filename, const int width, const int height, const vector<ExportCommand>& commands, const size_t prologueEnd, const vector<PartCommandRange>& partRanges)
   {
      SVGGroupNode root;
      for (const PartCommandRange& partRange : partRanges)
      {
         vector<const PartGroup*> chain;
         for (const PartGroup* group = partRange.editable != nullptr ? partRange.editable->GetPartGroup() : nullptr; group != nullptr; group = group->GetPartGroup())
            chain.push_back(group);
         std::reverse(chain.begin(), chain.end());
         SVGGroupNode* node = &root;
         for (const PartGroup* group : chain)
            node = node->GetChild(group);
         node->entries.push_back(SVGGroupNode::Entry { nullptr, &partRange });
      }

      std::ofstream file(filename, std::ios::binary | std::ios::trunc);
      if (!file)
         return false;
      file << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
      file << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width << "\" height=\"" << height << "\" viewBox=\"0 0 " << width << ' ' << height << "\">\n";
      file << "<rect width=\"100%\" height=\"100%\" fill=\"#FFFFFF\"/>\n";
      SVGIdAllocator ids;
      WriteSVGGroup(file, commands, root, prologueEnd, ids, "  ");
      file << "</svg>\n";
      file.close(); // Flush, so a failed final write is caught too
      if (file.fail())
      {
         // Do not leave a truncated file behind, as SaveBitmap
         std::error_code ec;
         std::filesystem::remove(filename, ec);
         return false;
      }
      return true;
   }

   bool SaveBitmap(const std::filesystem::path& filename, const int width, const int height, const vector<ExportCommand>& commands)
   {
      std::shared_ptr<BaseTexture> texture = BaseTexture::Create((unsigned int)width, (unsigned int)height, BaseTexture::SRGB);
      if (texture == nullptr)
         return false;
      Rasterize(*texture, commands);

      FIBITMAP* const bitmap = FreeImage_Allocate(width, height, 24);
      if (bitmap == nullptr)
         return false;
      const unsigned int dstPitch = FreeImage_GetPitch(bitmap);
      uint8_t* const bits = static_cast<uint8_t*>(FreeImage_GetBits(bitmap));
      const unsigned int srcPitch = texture->pitch();
      const uint8_t* const srcBits = static_cast<const uint8_t*>(texture->datac());
      for (int y = 0; y < height; ++y)
      {
         const uint8_t* const src = srcBits + (size_t)y * srcPitch;
         uint8_t* const dst = bits + (size_t)(height - 1 - y) * dstPitch;
         for (int x = 0; x < width; ++x)
         {
            dst[(size_t)x * 3 + 0] = src[(size_t)x * 3 + 2];
            dst[(size_t)x * 3 + 1] = src[(size_t)x * 3 + 1];
            dst[(size_t)x * 3 + 2] = src[(size_t)x * 3 + 0];
         }
      }

      const string extension = lowerCase(PathToUTF8(filename.extension()));
      int flags = 0;
      if (extension == ".png")
         flags = PNG_Z_BEST_COMPRESSION;
      else if (extension == ".bmp")
         flags = BMP_SAVE_RLE;
#ifdef _WIN32
      const FREE_IMAGE_FORMAT format = FreeImage_GetFIFFromFilenameU(filename.c_str());
      const bool success = format != FIF_UNKNOWN && FreeImage_SaveU(format, bitmap, filename.c_str(), flags);
#else
      const string path = PathToUTF8(filename);
      const FREE_IMAGE_FORMAT format = FreeImage_GetFIFFromFilename(path.c_str());
      const bool success = format != FIF_UNKNOWN && FreeImage_Save(format, bitmap, path.c_str(), flags);
#endif
      FreeImage_Unload(bitmap);
      if (!success)
      {
         std::error_code ec;
         std::filesystem::remove(filename, ec);
      }
      return success;
   }

   void RenderBlueprintPart(const std::shared_ptr<EditorUIPart>& uiPart, const BlueprintRenderContext& ctx, const bool solid)
   {
      IEditable* const editable = uiPart->GetEditable();
      switch (editable->GetItemType())
      {
      case eItemBall:
      {
         const Ball* const ball = static_cast<const Ball*>(editable);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetObject(uiPart.get());
         ctx.Ellipse(ball->m_hitBall.m_d.m_pos.x, ball->m_hitBall.m_d.m_pos.y, ball->m_hitBall.m_d.m_radius);
         return;
      }
      case eItemBumper:
      {
         const Bumper* const bumper = static_cast<const Bumper*>(editable);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetObject(uiPart.get());
         ctx.SetObject(nullptr);
         const float radangle = ANGTORAD(bumper->m_d.m_orientation - 90.f);
         const float sn = sinf(radangle);
         const float cs = cosf(radangle);
         const float x1 = bumper->m_d.m_vCenter.x - cs * (bumper->m_d.m_radius + 10.f);
         const float y1 = bumper->m_d.m_vCenter.y - sn * (bumper->m_d.m_radius + 10.f);
         const float x2 = bumper->m_d.m_vCenter.x + cs * (bumper->m_d.m_radius + 10.f);
         const float y2 = bumper->m_d.m_vCenter.y + sn * (bumper->m_d.m_radius + 10.f);
         ctx.Ellipse(x1, y1, 10.0f);
         ctx.Ellipse(x2, y2, 10.0f);
         ctx.Ellipse(bumper->m_d.m_vCenter.x, bumper->m_d.m_vCenter.y, bumper->m_d.m_radius * 1.5f);
         ctx.Ellipse(bumper->m_d.m_vCenter.x, bumper->m_d.m_vCenter.y, bumper->m_d.m_radius);
         return;
      }
      case eItemDecal:
      {
         const Decal* const decal = static_cast<const Decal*>(editable);
         if (decal->m_desktopBackdrop && !decal->GetPTable()->GetDecalsEnabled())
            return;
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetObject(uiPart.get());
         ctx.SetObject(nullptr);
         Vertex2D rgv[4];
         decal->GetEditorQuad(rgv);
         ctx.Polygon(rgv, 4);
         return;
      }
      case eItemGate:
      case eItemLightSeq:
      case eItemPartGroup:
      case eItemTimer: return;
      case eItemKicker:
      {
         const Kicker* const kicker = static_cast<const Kicker*>(editable);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetObject(uiPart.get());
         const float radangle = ANGTORAD(kicker->m_d.m_orientation);
         constexpr float halflength = 50.0f;
         ctx.SetLineColor(RGB(255, 0, 0), false, 1);
         Vertex2D tmp;
         {
            const float sn = sinf(radangle);
            const float cs = cosf(radangle);
            constexpr float len1 = halflength * 0.5f;
            tmp.x = kicker->m_d.m_vCenter.x + sn * len1;
            tmp.y = kicker->m_d.m_vCenter.y - cs * len1;
         }
         ctx.Line(tmp.x, tmp.y, kicker->m_d.m_vCenter.x, kicker->m_d.m_vCenter.y);
         constexpr float len2 = halflength * 0.25f;
         for (const float offset : { 0.6f, -0.6f })
         {
            const float arrowang = radangle + offset;
            const float sn = sinf(arrowang);
            const float cs = cosf(arrowang);
            ctx.Line(tmp.x, tmp.y, kicker->m_d.m_vCenter.x + sn * len2, kicker->m_d.m_vCenter.y - cs * len2);
         }
         ctx.Ellipse(kicker->m_d.m_vCenter.x, kicker->m_d.m_vCenter.y, kicker->m_d.m_radius);
         ctx.Ellipse(kicker->m_d.m_vCenter.x, kicker->m_d.m_vCenter.y, kicker->m_d.m_radius * 0.75f);
         ctx.Ellipse(kicker->m_d.m_vCenter.x, kicker->m_d.m_vCenter.y, kicker->m_d.m_radius * 0.5f);
         ctx.Ellipse(kicker->m_d.m_vCenter.x, kicker->m_d.m_vCenter.y, kicker->m_d.m_radius * 0.25f);
         return;
      }
      case eItemPrimitive:
      {
         Primitive* const primitive = static_cast<Primitive*>(editable);
         primitive->RecalculateMatrices();
         primitive->TransformVertices();
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetLineColor(RGB(0, 0, 0), false, 1);
         ctx.SetObject(uiPart.get());
         if (solid && primitive->m_d.m_use3DMesh)
         {
            vector<Vertex2D> triangles;
            primitive->GetEditorTriangles(triangles);
            for (size_t i = 0; i + 2 < triangles.size(); i += 3)
               ctx.Polygon(&triangles[i], 3);
            return;
         }
         vector<Vertex2D> edges, polyline;
         primitive->GetEditorWireframe(edges, polyline);
         if (!edges.empty())
            ctx.Lines(edges.data(), (int)(edges.size() / 2));
         if (!polyline.empty())
            ctx.Polyline(polyline.data(), (int)polyline.size());
         return;
      }
      case eItemRamp:
      {
         Ramp* const ramp = static_cast<Ramp*>(editable);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetLineColor(RGB(0, 0, 0), false, 0);
         ctx.SetObject(uiPart.get());
         ctx.SetObject(nullptr);
         bool* pfCross;
         Vertex2D* middlePoints;
         int cvertex;
         const Vertex2D* const rgvLocal = ramp->GetRampVertex(cvertex, nullptr, &pfCross, nullptr, &middlePoints, HIT_SHAPE_DETAIL_LEVEL, false);
         ctx.Polygon(rgvLocal, cvertex * 2);
         if (ramp->IsHabitrail())
         {
            ctx.Polyline(middlePoints, cvertex - 1);
            if (ramp->m_d.m_type == RampType4Wire || ramp->m_d.m_type == RampType3WireRight)
            {
               ctx.SetLineColor(RGB(0, 0, 0), false, 3);
               ctx.Polyline(rgvLocal, cvertex);
            }
            if (ramp->m_d.m_type == RampType4Wire || ramp->m_d.m_type == RampType3WireLeft)
            {
               ctx.SetLineColor(RGB(0, 0, 0), false, 3);
               ctx.Polyline(&rgvLocal[cvertex], cvertex);
            }
         }
         for (int i = 0; i < cvertex; i++)
            if (pfCross[i])
               ctx.Line(rgvLocal[i].x, rgvLocal[i].y, rgvLocal[cvertex * 2 - i - 1].x, rgvLocal[cvertex * 2 - i - 1].y);
         delete[] rgvLocal;
         delete[] pfCross;
         delete[] middlePoints;
         return;
      }
      case eItemRubber:
      {
         const Rubber* const rubber = static_cast<const Rubber*>(editable);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetLineColor(RGB(0, 0, 0), false, 0);
         ctx.SetObject(uiPart.get());
         ctx.SetObject(nullptr);
         if (!rubber->m_d.m_showInEditor)
         {
            vector<Vertex2D> outline;
            vector<bool> crossFlags;
            rubber->GetEditorOutline(outline, &crossFlags, 4.0f * powf(10.0f, (10.0f - HIT_SHAPE_DETAIL_LEVEL) * (float)(1.0 / 1.5)));
            if (!outline.empty())
               ctx.Polygon(outline.data(), (int)outline.size());
            for (size_t i = 0; i < crossFlags.size(); i++)
               if (crossFlags[i])
                  ctx.Line(outline[i].x, outline[i].y, outline[outline.size() - i - 1].x, outline[outline.size() - i - 1].y);
         }
         return;
      }
      case eItemSurface:
      {
         Surface* const surface = static_cast<Surface*>(editable);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetObject(uiPart.get());
         ctx.SetObject(nullptr);
         vector<RenderVertex> vvertex;
         surface->m_curve.GetRgVertex(vvertex);
         ctx.Polygon(vvertex);
         return;
      }
      case eItemTrigger:
      {
         const Trigger* const trigger = static_cast<const Trigger*>(editable);
         ctx.SetFillColor(solid ? kBlueprintSolidColor : -1);
         ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
         ctx.SetObject(uiPart.get());
         ctx.Ellipse(trigger->m_d.m_vCenter.x, trigger->m_d.m_vCenter.y, trigger->m_d.m_radius);
         return;
      }
      default: uiPart->RenderBlueprint(ctx); return;
      }
   }

   void Render3DProjection(PinTable* const table, const BlueprintRenderContext& ctx)
   {
      if (table->GetParts().empty())
         return;
      const ViewSetupID mode = table->GetViewMode();
      ViewSetup viewSetup = table->GetViewSetup(mode);
      if (viewSetup.mMode == ViewLayoutMode::Window)
         viewSetup.SetWindowModeFromSettings(table);
      ModelViewProj mvp;
      viewSetup.ComputeMVP(table, (float)EDITOR_BG_WIDTH / (float)EDITOR_BG_HEIGHT, false, mode == ViewSetupID::Cabinet, mvp);

      Vertex3Ds rgvIn[8];
      rgvIn[0].x = table->m_left;
      rgvIn[0].y = table->m_top;
      rgvIn[0].z = 50.0f;
      rgvIn[1].x = table->m_left;
      rgvIn[1].y = table->m_top;
      rgvIn[1].z = table->m_glassTopHeight;
      rgvIn[2].x = table->m_right;
      rgvIn[2].y = table->m_top;
      rgvIn[2].z = table->m_glassTopHeight;
      rgvIn[3].x = table->m_right;
      rgvIn[3].y = table->m_top;
      rgvIn[3].z = 50.0f;
      rgvIn[4].x = table->m_right;
      rgvIn[4].y = table->m_bottom;
      rgvIn[4].z = 50.0f;
      rgvIn[5].x = table->m_right;
      rgvIn[5].y = table->m_bottom;
      rgvIn[5].z = table->m_glassBottomHeight;
      rgvIn[6].x = table->m_left;
      rgvIn[6].y = table->m_bottom;
      rgvIn[6].z = table->m_glassBottomHeight;
      rgvIn[7].x = table->m_left;
      rgvIn[7].y = table->m_bottom;
      rgvIn[7].z = 50.0f;

      Vertex2D rgvOut[8];
      RECT viewport;
      viewport.left = 0;
      viewport.top = 0;
      viewport.right = EDITOR_BG_WIDTH;
      viewport.bottom = EDITOR_BG_HEIGHT;
      mvp.GetModelViewProj(0).TransformVertices(rgvIn, nullptr, 8, rgvOut, viewport);

      ctx.SetFillColor(RGB(200, 200, 200));
      ctx.SetBorderColor(-1, false, 0);
      ctx.Polygon(rgvOut, 8);
   }

}

bool BlueprintExporter::Export(PinTable* const table, const vector<std::shared_ptr<EditorUIPart>>& parts, const std::filesystem::path& filename, const bool solid, const bool backdrop)
{
   if (table == nullptr)
      return false;
   float tablewidth, tableheight;
   Vertex2D center;
   if (backdrop)
   {
      tablewidth = (float)EDITOR_BG_WIDTH;
      tableheight = (float)EDITOR_BG_HEIGHT;
      center = Vertex2D(tablewidth * 0.5f, tableheight * 0.5f);
   }
   else
   {
      tablewidth = table->m_right - table->m_left;
      tableheight = table->m_bottom - table->m_top;
      center = Vertex2D(0.5f * (table->m_left + table->m_right), 0.5f * (table->m_top + table->m_bottom));
   }
   if (tablewidth <= 0.f || tableheight <= 0.f)
      return false;

   int bmwidth, bmheight;
   if (tableheight > tablewidth)
   {
      bmheight = 4096;
      bmwidth = (int)((tablewidth / tableheight) * (float)bmheight + 0.5f);
   }
   else
   {
      bmwidth = 4096;
      bmheight = (int)((tableheight / tablewidth) * (float)bmwidth + 0.5f);
   }
   if (bmwidth <= 0 || bmheight <= 0)
      return false;

   VectorContext ctx;
   ctx.Setup(AreaRect { 0.f, 0.f, (float)bmwidth, (float)bmheight }, (float)bmwidth / tablewidth, center, 1.f);
   ctx.SetFillColor(-1);
   ctx.SetBorderColor(RGB(0, 0, 0), false, 0);
   ctx.SetLineColor(RGB(0, 0, 0), false, 0);
   ctx.SetPass(BlueprintRenderContext::Pass::Outline);
   ctx.m_exportMode = true;

   if (backdrop)
      Render3DProjection(table, ctx);
   const size_t prologueEnd = ctx.GetCommands().size();

   vector<PartCommandRange> partRanges;
   for (const std::shared_ptr<EditorUIPart>& part : parts)
   {
      if (part == nullptr || part->GetEditable() == nullptr)
         continue;
      const size_t begin = ctx.GetCommands().size();
      RenderBlueprintPart(part, ctx, solid);
      ctx.SetObject(nullptr);
      const size_t end = ctx.GetCommands().size();
      if (end != begin)
         partRanges.push_back(PartCommandRange { part->GetEditable(), begin, end });
   }

   const string extension = lowerCase(PathToUTF8(filename.extension()));
   if (extension == ".svg")
      return WriteSVG(filename, bmwidth, bmheight, ctx.GetCommands(), prologueEnd, partRanges);
   return SaveBitmap(filename, bmwidth, bmheight, ctx.GetCommands());
}

}
