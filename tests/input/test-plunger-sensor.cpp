// license:GPLv3+

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "input/PhysicsSensor.h"
#include "input/PlungerHandler.h"

#include "doctest.h"

namespace
{

class PositionOnlyPlungerSensor final
{
public:
   PositionOnlyPlungerSensor()
      : m_sensor(nullptr)
   {
      m_sensor.GetPositionSensor()->SetMapping(SensorMapping::Create(1, 0, SensorMapping::Type::Position));
   }

   void Step(const float position, const bool newSample = true)
   {
      m_timestampNs += 1000000ull;
      if (newSample)
         m_sensor.GetPositionSensor()->GetMapping().SetAxisPosition(m_timestampNs, position);
      m_sensor.StepOneMillisecond();
   }

   void StepMs(const int count, const float position)
   {
      for (int i = 0; i < count; ++i)
         Step(position);
   }

   float GetHitVelocity(const float restPos) const { return m_sensor.GetHitVelocity(restPos); }

private:
   PlungerSensor m_sensor;
   uint64_t m_timestampNs = 0;
};

class VelocityPlungerSensor final
{
public:
   VelocityPlungerSensor()
      : m_sensor(nullptr)
   {
      m_sensor.GetPositionSensor()->SetMapping(SensorMapping::Create(1, 0, SensorMapping::Type::Position));
      m_sensor.GetVelocitySensor()->SetMapping(SensorMapping::Create(1, 1, SensorMapping::Type::Velocity));
      m_sensor.GetVelocitySensor()->GetMapping().SetScale(12.5f);
   }

   void Step(const float position, const float velocity)
   {
      m_timestampNs += 1000000ull;
      m_sensor.GetPositionSensor()->GetMapping().SetAxisPosition(m_timestampNs, position);
      m_sensor.GetVelocitySensor()->GetMapping().SetAxisPosition(m_timestampNs, velocity / 12.5f);
      m_sensor.StepOneMillisecond();
   }

   void StepMs(const int count, const float position, const float velocity)
   {
      for (int i = 0; i < count; ++i)
         Step(position, velocity);
   }

   float GetHitVelocity(const float restPos) const { return m_sensor.GetHitVelocity(restPos); }
   bool IsReleaseInProgress() const { return m_sensor.IsReleaseInProgress(); }

private:
   PlungerSensor m_sensor;
   uint64_t m_timestampNs = 0;
};

} // namespace

TEST_CASE("Plunger sensor hit velocity")
{
   constexpr float restPos = 0.1666666f;

   SUBCASE("a hand-guided return is not mistaken for a release")
   {
      PositionOnlyPlungerSensor sensor;
      sensor.StepMs(200, 1.f);

      for (int i = 1; i <= 850; ++i)
      {
         sensor.Step(1.f - static_cast<float>(i) / 900.f);
         CHECK(sensor.GetHitVelocity(restPos) == 0.f);
      }
   }

   SUBCASE("a hand-guided return sampled at 38Hz is not mistaken for a release")
   {
      PositionOnlyPlungerSensor sensor;
      sensor.StepMs(200, 1.f);

      for (int sample = 1; sample <= 34; ++sample)
      {
         for (int subSample = 0; subSample < 26; ++subSample)
         {
            const int timeMs = (sample - 1) * 26 + subSample + 1;
            sensor.Step(1.f - static_cast<float>(timeMs) / 900.f, subSample == 0);
            CHECK(sensor.GetHitVelocity(restPos) == 0.f);
         }
      }
   }

   SUBCASE("a free release sampled at 38Hz is detected")
   {
      constexpr float pull = 1.f;
      PositionOnlyPlungerSensor sensor;
      sensor.StepMs(200, pull);

      for (int timeMs = 1; timeMs <= 90; ++timeMs)
      {
         const float position = pull * (1.f - min(1.f, static_cast<float>(timeMs) / 50.f));
         sensor.Step(position, timeMs % 26 == 0);
      }

      const float expected = -(lerp(restPos, 1.f, pull) - restPos) * (100.f / 13.f);
      CHECK(sensor.GetHitVelocity(restPos) == doctest::Approx(expected).epsilon(0.05));
   }

   SUBCASE("free release hit velocity still uses the pull distance")
   {
      for (const float pull : { 0.25f, 0.5f, 0.75f, 1.f })
      {
         CAPTURE(pull);
         PositionOnlyPlungerSensor sensor;
         sensor.StepMs(200, pull);

         for (int i = 1; i <= 50; ++i)
            sensor.Step(pull * (1.f - static_cast<float>(i) / 50.f));
         sensor.StepMs(10, 0.f);

         const float expected = -(lerp(restPos, 1.f, pull) - restPos) * (100.f / 13.f);
         CHECK(sensor.GetHitVelocity(restPos) == doctest::Approx(expected).epsilon(0.05));
      }
   }
}

TEST_CASE("Plunger sensor release detection with velocity input")
{
   constexpr float restPos = 0.1666666f;

   SUBCASE("hand-guided speed is not a release")
   {
      VelocityPlungerSensor sensor;
      sensor.StepMs(200, 1.f, 0.f);

      for (int i = 1; i <= 300; ++i)
      {
         sensor.Step(1.f - static_cast<float>(i) / 900.f, -1.f);
         CHECK(sensor.GetHitVelocity(restPos) == doctest::Approx(-(1.f - restPos)));
         CHECK(!sensor.IsReleaseInProgress());
      }
   }

   SUBCASE("a fast forward motion after a hold is a release")
   {
      VelocityPlungerSensor sensor;
      sensor.StepMs(200, 1.f, 0.f);

      for (int i = 1; i <= 50; ++i)
         sensor.Step(1.f - static_cast<float>(i) / 50.f, -8.f);
      sensor.StepMs(10, 0.f, -8.f);

      CHECK(sensor.IsReleaseInProgress());
   }

   SUBCASE("a fast position release is detected even when reported speed is weak")
   {
      VelocityPlungerSensor sensor;
      sensor.StepMs(200, 1.f, 0.f);

      for (int i = 1; i <= 50; ++i)
         sensor.Step(1.f - static_cast<float>(i) / 50.f, -1.f);
      sensor.StepMs(10, 0.f, -1.f);

      CHECK(sensor.IsReleaseInProgress());
   }

   SUBCASE("sustained forward motion is not a release even at high reported speed")
   {
      VelocityPlungerSensor sensor;
      sensor.StepMs(200, 1.f, 0.f);

      for (int i = 1; i <= 260; ++i)
      {
         sensor.Step(1.f - static_cast<float>(i) / 300.f, -8.f);
         if (i > 200)
            CHECK(!sensor.IsReleaseInProgress());
      }
   }
}
