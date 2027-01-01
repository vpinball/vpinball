// license:GPLv3+

#pragma once

#include <cstdint>

#include "core/HeadlessSimSpec.h"

class PinTable;

// Display-less simulation runner: creates a HeadlessSim Player session on a virtual clock, executes timed actions,
// steps the session, and emits the vpxsim/1 JSON-lines protocol (lifecycle, actions, markers, script errors,
// collision/contact observations, sampled/final state snapshots, done summary).
class HeadlessSim final
{
public:
   explicit HeadlessSim(const HeadlessSimSpec& spec);

   // Returns the process exit code: 0 completed, 1 script/runtime failure or abort, 2 invalid spec/table/config,
   // 3 duration/step/timeout/event limit.
   int Run(PinTable* table);

private:
   const HeadlessSimSpec& m_spec;
};
