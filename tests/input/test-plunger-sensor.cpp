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

   void Step(const float position)
   {
      m_timestampNs += 1000000ull;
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

} // namespace

TEST_CASE("Plunger sensor hit velocity")
{
   constexpr float restPos = 0.1666666f;

   SUBCASE("a hand-guided return is not mistaken for a release")
   {
      PositionOnlyPlungerSensor sensor;
      sensor.StepMs(200, 1.f);

      for (int i = 1; i <= 400; ++i)
      {
         sensor.Step(1.f - static_cast<float>(i) / 900.f);
         CHECK(sensor.GetHitVelocity(restPos) == 0.f);
      }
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
