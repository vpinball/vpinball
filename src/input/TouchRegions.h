// license:GPLv3+

#pragma once

#include <algorithm>
#include <functional>

enum class TouchLayout
{
   Classic,
   Extended,
};

enum class TouchOverlayStyle
{
   Outlines,
   Labeled,
};

struct TouchRegionDef
{
   RECT region; // In percent of the playfield view, oriented as the UI (see LiveUI::GetUIOrientation)
   unsigned int actionId;
   string label; // Empty for a region sharing the area of a labeled one
};

class TouchRegions final
{
public:
   explicit TouchRegions(std::function<void(unsigned int actionId, bool isPressed)> onActionChanged)
      : m_onActionChanged(std::move(onActionChanged))
   {
   }

   void SetRegions(vector<TouchRegionDef> regions)
   {
      ReleaseAll();
      m_regions = std::move(regions);
   }

   const vector<TouchRegionDef>& GetRegions() const { return m_regions; }

   bool IsActionPressed(unsigned int actionId) const
   {
      return std::ranges::any_of(m_fingers, [actionId](const Finger& finger) { return std::ranges::find(finger.actionIds, actionId) != finger.actionIds.end(); });
   }

   void Press(uint64_t touchId, uint64_t fingerId, float u, float v)
   {
      Release(touchId, fingerId);
      Finger finger { touchId, fingerId, {} };
      for (const TouchRegionDef& def : m_regions)
      {
         const RECT& rc = def.region;
         if (u >= static_cast<float>(rc.left) && u <= static_cast<float>(rc.right) && v >= static_cast<float>(rc.top) && v <= static_cast<float>(rc.bottom))
            finger.actionIds.push_back(def.actionId);
      }
      if (finger.actionIds.empty())
         return;
      vector<unsigned int> pressed;
      std::ranges::copy_if(finger.actionIds, std::back_inserter(pressed), [this](unsigned int actionId) { return !IsActionPressed(actionId); });
      m_fingers.push_back(std::move(finger));
      for (const unsigned int actionId : pressed)
         m_onActionChanged(actionId, true);
   }

   void Release(uint64_t touchId, uint64_t fingerId)
   {
      const auto it = std::ranges::find_if(m_fingers, [touchId, fingerId](const Finger& finger) { return finger.touchId == touchId && finger.fingerId == fingerId; });
      if (it == m_fingers.end())
         return;
      const vector<unsigned int> actionIds = std::move(it->actionIds);
      m_fingers.erase(it);
      for (const unsigned int actionId : actionIds)
         if (!IsActionPressed(actionId))
            m_onActionChanged(actionId, false);
   }

   void ReleaseAll()
   {
      while (!m_fingers.empty())
         Release(m_fingers.back().touchId, m_fingers.back().fingerId);
   }

private:
   struct Finger
   {
      uint64_t touchId;
      uint64_t fingerId;
      vector<unsigned int> actionIds;
   };

   const std::function<void(unsigned int, bool)> m_onActionChanged;
   vector<TouchRegionDef> m_regions;
   vector<Finger> m_fingers;
};
