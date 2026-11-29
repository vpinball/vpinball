// license:GPLv3+

#pragma once

#include <atomic>

class VPXFileFeedback
{
   public:
      virtual ~VPXFileFeedback() {}

      virtual void SetProgress(unsigned int progress) { };
      virtual void SetLength(unsigned int length) { };
};

class AtomicVPXFileFeedback final : public VPXFileFeedback
{
public:
   std::atomic<unsigned int> progress { 0 };
   std::atomic<unsigned int> length { 0 };

   void SetProgress(unsigned int value) override { progress = value; }
   void SetLength(unsigned int value) override { length = value; }
};
