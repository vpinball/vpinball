// license:GPLv3+

#include "ResURIResolver.h"

#include "simple-uri-parser/uri_parser.h"

#include <cassert>
#include <sstream>
#include <charconv>
#include <format>
using std::string;
using namespace std::string_literals;
using namespace std::string_view_literals;

namespace PinballPlugin
{

ResURIResolver::ResURIResolver(const MsgPluginAPI &msgAPI, unsigned int endpointId, bool trackDisplays, bool trackSegDisplays, bool trackStates)
   : m_msgAPI(msgAPI)
   , m_endpointId(endpointId)
{
   // Getters use the caches from any thread under the consumer list lock (inside With), so they are cleared under it too
   if (trackDisplays)
   {
      m_displaySources = std::make_unique<PinballPlugin::Controller::CtrlItemConsumer<DisplaySrcId>>(
         &m_msgAPI, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG,
         nullptr, // No filtering
         [this]() { m_displaySources->With([this](const auto &) { m_displayCache.clear(); }); },
         nullptr); // No setup
      m_displaySources->Subscribe();
   }
   if (trackSegDisplays)
   {
      m_segSources = std::make_unique<PinballPlugin::Controller::CtrlItemConsumer<SegSrcId>>(
         &m_msgAPI, endpointId, CTLPI_SEG_GET_SRC_MSG, CTLPI_SEG_ON_SRC_CHG_MSG,
         nullptr, // No filtering
         [this]()
         {
            m_segSources->With(
               [this](const auto &)
               {
                  m_segCache.clear();
                  m_subSegSources.clear();
               });
         },
         nullptr); // No setup
      m_segSources->Subscribe();
   }
   if (trackStates)
   {
      m_stateSources = std::make_unique<PinballPlugin::Controller::CtrlItemConsumer<StateSrcId>>(
         &m_msgAPI, endpointId, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG,
         nullptr, // No filtering
         [this]()
         {
            m_stateSources->With(
               [this](const auto &)
               {
                  m_floatCache.clear();
                  m_boolSetCache.clear();
               });
         },
         nullptr); // No setup
      m_stateSources->Subscribe();
   }
}

ResURIResolver::~ResURIResolver()
{
   if (m_displaySources)
      m_displaySources->Unsubscribe();
   if (m_segSources)
      m_segSources->Unsubscribe();
   if (m_stateSources)
      m_stateSources->Unsubscribe();
}

string ResURIResolver::trim_string(const string &str)
{
   size_t start = 0;
   size_t end = str.length();
   while (start < end && (str[start] == ' ' || str[start] == '\t' || str[start] == '\r' || str[start] == '\n'))
      ++start;
   while (end > start && (str[end - 1] == ' ' || str[end - 1] == '\t' || str[end - 1] == '\r' || str[end - 1] == '\n'))
      --end;
   return str.substr(start, end - start);
}

// trims leading whitespace or similar
bool ResURIResolver::try_parse_int(const string &str, int &value)
{
   const string tmp = trim_string(str);
   return (std::from_chars(tmp.c_str(), tmp.c_str() + tmp.length(), value).ec == std::errc { });
}

float ResURIResolver::GetFloatState(const string &link)
{
   float value = 0.f;
   TryGetFloatState(link, value);
   return value;
}

// The cache stores a null lambda for links that do not resolve to an existing float state
bool ResURIResolver::TryGetFloatState(const string &link, float &value)
{
   return m_stateSources->With(
      [this, &link, &value](const std::vector<StateSrcId> &sources)
      {
         if (const auto &cache = m_floatCache.find(link); cache != m_floatCache.end())
         {
            if (cache->second == nullptr)
               return false;
            value = cache->second(link);
            return true;
         }

         floatCacheLambda lambda = nullptr;
         if (const StateDef *def = FindStateDef(link, sources);
            def != nullptr && def->GetState != nullptr && def->dataFormat >= CTLPI_STATE_FORMAT_UINT8 && def->dataFormat <= CTLPI_STATE_FORMAT_DOUBLE)
            lambda = [d = *def](const string &)
            {
               float value;
               switch (d.dataFormat)
               {
               // Relative brightness is normalized to the positive data range of the format
               case CTLPI_STATE_FORMAT_UINT8:
               {
                  uint8_t v = 0;
                  d.GetState(d.callContext, &v);
                  value = (float)v;
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value /= 255.f;
                  break;
               }
               case CTLPI_STATE_FORMAT_UINT16:
               {
                  uint16_t v = 0;
                  d.GetState(d.callContext, &v);
                  value = (float)v;
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value /= 65535.f;
                  break;
               }
               case CTLPI_STATE_FORMAT_UINT32:
               {
                  uint32_t v = 0;
                  d.GetState(d.callContext, &v);
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value = (float)((double)v/4294967295.);
                  else
                     value = (float)v;

                  break;
               }
               case CTLPI_STATE_FORMAT_UINT64:
               {
                  uint64_t v = 0;
                  d.GetState(d.callContext, &v);
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value = (float)((double)v/18446744073709551615.);
                  else
                     value = (float)v;
                  break;
               }
               case CTLPI_STATE_FORMAT_INT8:
               {
                  int8_t v = 0;
                  d.GetState(d.callContext, &v);
                  value = (float)v;
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value /= 127.f;
                  break;
               }
               case CTLPI_STATE_FORMAT_INT16:
               {
                  int16_t v = 0;
                  d.GetState(d.callContext, &v);
                  value = (float)v;
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value /= 32767.f;
                  break;
               }
               case CTLPI_STATE_FORMAT_INT32:
               {
                  int32_t v = 0;
                  d.GetState(d.callContext, &v);
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value = (float)((double)v/2147483647.);
                  else
                     value = (float)v;
                  break;
               }
               case CTLPI_STATE_FORMAT_INT64:
               {
                  int64_t v = 0;
                  d.GetState(d.callContext, &v);
                  if (d.semanticType == CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS)
                     value = (float)((double)v/9223372036854775807.);
                  else
                     value = (float)v;
                  break;
               }
               case CTLPI_STATE_FORMAT_FLOAT:
               {
                  float v = 0.f;
                  d.GetState(d.callContext, &v);
                  value = v;
                  break;
               }
               case CTLPI_STATE_FORMAT_DOUBLE:
               {
                  double v = 0.;
                  d.GetState(d.callContext, &v);
                  value = (float)v;
                  break;
               }
               default: value = 0.f; break;
               }
               // Switch semantics are binary: non-zero means closed
               if (d.semanticType == CTLPI_STATE_TYPE_SWITCH)
                  value = (value != 0.f) ? 1.f : 0.f;
               return value;
            };
         m_floatCache[link] = lambda;
         if (lambda == nullptr)
            return false;
         value = lambda(link);
         return true;
      });
}

// The cache stores a null lambda for links that do not resolve to a writable state of a supported format
bool ResURIResolver::SetBoolState(const string &link, const bool value)
{
   return m_stateSources->With(
      [this, &link, value](const std::vector<StateSrcId> &sources)
      {
         if (const auto &cache = m_boolSetCache.find(link); cache != m_boolSetCache.end())
         {
            if (cache->second == nullptr)
               return false;
            cache->second(value);
            return true;
         }

         setBoolCacheLambda lambda = nullptr;
         if (const StateDef *def = FindStateDef(link, sources); def != nullptr && def->SetState != nullptr)
            lambda = [d = *def](bool value)
            {
               switch (d.dataFormat)
               {
               case CTLPI_STATE_FORMAT_UINT8:
               {
                  const uint8_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_UINT16:
               {
                  const uint16_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_UINT32:
               {
                  const uint32_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_UINT64:
               {
                  const uint64_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_INT8:
               {
                  const int8_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_INT16:
               {
                  const int16_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_INT32:
               {
                  const int32_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_INT64:
               {
                  const int64_t v = value ? 1 : 0;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_FLOAT:
               {
                  const float v = value ? 1.f : 0.f;
                  d.SetState(d.callContext, &v);
                  break;
               }
               case CTLPI_STATE_FORMAT_DOUBLE:
               {
                  const double v = value ? 1. : 0.;
                  d.SetState(d.callContext, &v);
                  break;
               }
               default: break;
               }
            };
         m_boolSetCache[link] = lambda;
         if (lambda == nullptr)
            return false;
         lambda(value);
         return true;
      });
}

const StateDef *ResURIResolver::FindStateDef(const string &link, const std::vector<StateSrcId> &sources) const
{
   const auto &uri = uri::parse_uri(link);

   unsigned int endpoint = 0;
   if (uri.error == uri::Error::None)
   {
      if (uri.scheme == "ctrl")
      {
         if (uri.authority.host == "default")
         {
            // Which definitions do we want to give for this (if any) ?
         }
         else
         {
            endpoint = m_msgAPI.GetPluginEndpoint(uri.authority.host.c_str());
         }
      }
   }
   if (endpoint == 0 || uri.path != "/state")
      return nullptr;

   const auto grpPart = uri.query.find("group"s);
   int group = 0;
   if (grpPart == uri.query.end() || !try_parse_int(grpPart->second, group))
      return nullptr;

   const auto stateBlock = std::ranges::find_if(sources.begin(), sources.end(), [endpoint, group](const StateSrcId &src) { return src.id.endpointId == endpoint && src.id.resId == group; });
   if (stateBlock == sources.end())
      return nullptr;

   int mapping = 0;
   if (const auto mappingPart = uri.query.find("mapping"s); mappingPart != uri.query.end() && try_parse_int(mappingPart->second, mapping))
   {
      // Select by group + mapping
      for (unsigned int i = 0; i < stateBlock->nStates; i++)
         if (const StateDef &def = stateBlock->stateDefs[i]; def.mappingId == mapping)
            return &def;
   }
   else if (const auto namePart = uri.query.find("name"s); namePart != uri.query.end())
   {
      // Select by group + name
      const string name = namePart->second;
      for (unsigned int i = 0; i < stateBlock->nStates; i++)
         if (const StateDef &def = stateBlock->stateDefs[i]; def.name != nullptr && string(def.name) == name)
            return &def;
   }
   return nullptr;
}

ResURIResolver::SegDisplayState ResURIResolver::GetSegDisplayState(const string &link)
{
   return m_segSources->With(
      [this, &link](const std::vector<SegSrcId> &sources)
      {
         if (const auto &cache = m_segCache.find(link); cache != m_segCache.end())
            return cache->second(link);

         const auto &uri = uri::parse_uri(link);

         unsigned int endpoint = 0;
         if (uri.error == uri::Error::None)
         {
            if (uri.scheme == "ctrl")
            {
               if (uri.authority.host == "default")
               {
                  // TODO We just get the first display in the list which highly depends on the setup. Implement something more stable based on the available displays.
                  if (!sources.empty())
                     endpoint = sources.back().groupId.endpointId;
               }
               else
               {
                  endpoint = m_msgAPI.GetPluginEndpoint(uri.authority.host.c_str());
               }
            }
         }
         if (endpoint == 0)
         {
            // PLOGE << "Invalid resource URI: " << link;
            m_segCache[link] = [](const string &) { return SegDisplayState { nullptr, { 0, nullptr } }; };
            return SegDisplayState { nullptr, { 0, nullptr } };
         }

         segCacheLambda lambda = nullptr;
         if (uri.path == "/seg")
         {
            int resId = 0;
            if (auto resIdPart = uri.query.find("id"s); resIdPart != uri.query.end() && try_parse_int(resIdPart->second, resId))
            {
               auto segSrc = std::ranges::find_if(sources.begin(), sources.end(), [endpoint, resId](const SegSrcId &src) { return src.id.endpointId == endpoint && src.id.resId == resId; });
               const SegSrcId *segSource = segSrc == sources.end() ? nullptr : std::to_address(segSrc);
               if (segSource)
               {
                  int subId = 0;
                  if (auto subIdPart = uri.query.find("sub"s); subIdPart != uri.query.end())
                  {
                     if (try_parse_int(subIdPart->second, subId) && subId >= 0 && subId < static_cast<int>(segSource->nElements))
                     {
                        SegSrcId &subSegSrc = m_subSegSources.emplace_back(*segSource);
                        subSegSrc.GetState = nullptr;
                        subSegSrc.nElements = 1;
                        subSegSrc.elementType[0] = segSource->elementType[subId];
                        lambda = [segSource, &subSegSrc, subId](const string &)
                        {
                           SegDisplayFrame state = segSource->GetState(segSource->callContext);
                           return SegDisplayState { &subSegSrc, { state.frameId, state.frame + subId * 16 } };
                        };
                     }
                  }
                  else
                  {
                     lambda = [segSource](const string &) { return SegDisplayState { segSource, segSource->GetState(segSource->callContext) }; };
                  }
               }
            }
         }

         if (lambda == nullptr)
            lambda = [](const string &) { return SegDisplayState { nullptr, { 0, nullptr } }; };
         m_segCache[link] = lambda;
         return lambda(link);
      });
}

std::string ResURIResolver::DumpDisplaySources() const
{
   return m_displaySources->With(
      [](const std::vector<DisplaySrcId> &items)
      {
         std::stringstream ss;
         for (const auto &source : items)
            ss << std::format("Id:{}.{} Override:{}.{} {}x{} {}\n", source.id.endpointId, source.id.resId, source.overrideId.endpointId, source.overrideId.resId, source.width, source.height,
               source.frameFormat);
         return ss.str();
      });
}

const DisplaySrcId *ResURIResolver::GetDefaultDisplaySource(const std::vector<DisplaySrcId> &sources)
{
   const DisplaySrcId *displaySource = nullptr;
   unsigned int dsSize = 0;
   for (const auto &source : sources)
   {
      const unsigned int sSize = source.width * source.height;
      if (
         // Priority 1: Find at least one display if any (size > 0)
         displaySource == nullptr
         // Priority 2: Favor the highest resolution display
         || (dsSize < sSize)
         // Priority 3: Favor color over monochrome
         || (dsSize == sSize && displaySource->frameFormat != source.frameFormat && displaySource->frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F)
         // Priority 4: Favor 8 bits per channel colour over other formats
         || (dsSize == sSize && displaySource->frameFormat != source.frameFormat && displaySource->frameFormat != CTLPI_DISPLAY_FORMAT_SRGB888 && displaySource->frameFormat != CTLPI_DISPLAY_FORMAT_SBGRA8888
            && (source.frameFormat == CTLPI_DISPLAY_FORMAT_SRGB888 || source.frameFormat == CTLPI_DISPLAY_FORMAT_SBGRA8888))
         // Priority 5: Favor the first source provided by an endpoint
         || (dsSize == sSize && displaySource->frameFormat == source.frameFormat && displaySource->id.resId > source.id.resId))
      {
         displaySource = &source;
         dsSize = sSize;
      }
   }
   return displaySource;
}

ResURIResolver::DisplayState ResURIResolver::GetDisplayState(const string &link)
{
   return m_displaySources->With(
      [this, &link](const std::vector<DisplaySrcId> &sources)
      {
         if (const auto &cache = m_displayCache.find(link); cache != m_displayCache.end())
            return cache->second(link);

         displayCacheLambda lambda = nullptr;
         if (const auto &uri = uri::parse_uri(link); uri.error != uri::Error::None)
         {
            // FIXME log PLOGE << "Invalid resource URI: " << link;
         }
         else if ((uri.scheme == "ctrl") && (uri.path == "/display"))
         {
            std::vector<DisplaySrcId> filteredSources;
            if (auto dmdOnlyPart = uri.query.find("dmd_only"s); dmdOnlyPart != uri.query.end())
            {
               // dmd_only selects the dot-matrix families, dmd_only=0 selects the CRT/LCD screens
               const bool dmdOnly = dmdOnlyPart->second != "0"s;
               std::copy_if(sources.begin(), sources.end(), std::back_inserter(filteredSources),
                  [dmdOnly](const DisplaySrcId &source)
                  {
                     const unsigned int family = source.hardware & CTLPI_DISPLAY_HARDWARE_FAMILY_MASK;
                     const bool isScreen = (family == CTLPI_DISPLAY_HARDWARE_CRT_DISPLAY) || (family == CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY);
                     return dmdOnly != isScreen;
                  });
            }
            else
               filteredSources = sources;

            const DisplaySrcId *displaySource = nullptr;
            bool walkDownOverrides = true;
            if (uri.authority.host == "default")
            {
               displaySource = GetDefaultDisplaySource(filteredSources);
            }
            else
            {
               const unsigned int plugin = m_msgAPI.GetPluginEndpoint(uri.authority.host.c_str());
               if (plugin)
               {
                  int resId = 0;
                  if (auto resIdPart = uri.query.find("id"s); resIdPart != uri.query.end() && try_parse_int(resIdPart->second, resId))
                  {
                     auto source = std::ranges::find_if(filteredSources, [plugin, resId](const DisplaySrcId &cd) { return cd.id.endpointId == plugin && cd.id.resId == resId; });
                     if (source != filteredSources.end())
                        displaySource = std::to_address(source);
                  }
                  else
                  {
                     // No id: select first source from selected endpoint
                     auto source = filteredSources.end();
                     uint32_t bestResId = UINT32_MAX;
                     for (auto it = filteredSources.begin(); it != filteredSources.end(); ++it)
                     {
                        if (it->id.endpointId == plugin && (source == filteredSources.end() || it->id.resId < bestResId))
                        {
                           source = it;
                           bestResId = it->id.resId;
                        }
                     }
                     if (source != filteredSources.end())
                        displaySource = std::to_address(source);
                  }
               }
            }

            // Select the tail of the override chain if any
            // TODO allow to enable/disable overrides & handle situations where a source has multiple overrides (add a selection heuristic)
            while (walkDownOverrides && displaySource != nullptr)
            {
               walkDownOverrides = false;
               for (auto &source : sources)
               {
                  if (source.overrideId.id == displaySource->id.id)
                  {
                     displaySource = &source;
                     walkDownOverrides = true;
                     break;
                  }
               }
            }

            if (displaySource != nullptr)
            {
               displaySource = std::to_address(std::ranges::find_if(sources, [displaySource](const DisplaySrcId &source) { return source.id.id == displaySource->id.id; }));
               // Walk up the override chain to the display it starts from (bounded, in case of a cycle)
               const DisplaySrcId *origin = displaySource;
               for (size_t i = 0; i < sources.size() && origin->overrideId.id != 0; i++)
               {
                  auto overridden = std::ranges::find_if(sources, [origin](const DisplaySrcId &source) { return source.id.id == origin->overrideId.id; });
                  if (overridden == sources.end())
                     break;
                  origin = std::to_address(overridden);
               }
               lambda = [displaySource, origin](const string &) { return DisplayState { displaySource, displaySource->GetRenderFrame(displaySource->callContext), origin }; };
            }
         }

         if (lambda == nullptr)
            lambda = [](const string &) { return DisplayState { nullptr, { 0, nullptr } }; };
         m_displayCache[link] = lambda;
         return lambda(link);
      });
}

};
