// license:GPLv3+

#include "core/stdafx.h"

#include "pole/pole.h"


void InMemStream::Write(const void *pv, const size_t count)
{
   if (count == 0)
      return;

   if (m_cSeek + count > m_data.size())
   {
      m_data.reserve(max(m_cSeek * 2, m_cSeek + count));
      m_data.resize(m_cSeek + count);
   }

   memcpy(m_data.data() + m_cSeek, pv, count);
   m_cSeek += count;
}


InMemStructuredStorage::~InMemStructuredStorage()
{
   for (const auto &stream : m_streams)
      delete stream.second;
}

InMemStream *InMemStructuredStorage::CreateStream(const string &name)
{
   // Same semantics as STGM_CREATE: creating over an existing name replaces it
   for (auto &entry : m_streams)
      if (entry.first == name)
      {
         delete entry.second;
         entry.second = new InMemStream();
         return entry.second;
      }
   InMemStream *const stream = new InMemStream();
   m_streams.emplace_back(name, stream);
   return stream;
}

bool InMemStructuredStorage::WriteToStorage(POLE::Storage &storage) const
{
   std::unique_ptr<POLE::Stream> last;
   for (const auto &entry : m_streams)
   {
      auto stream = std::make_unique<POLE::Stream>(&storage, entry.first, true);
      if (stream->fail() || stream->write(const_cast<unsigned char *>(entry.second->Data()), entry.second->Size()) != entry.second->Size())
         return false;
      last = std::move(stream);
   }
   if (last)
      last->flush(); // flushes the storage header, allocation tables and directory tree
   return true;
}

void RenameRetrying(const std::filesystem::path &from, const std::filesystem::path &to, std::error_code &ec)
{
   static constexpr uint32_t delaysMs[] = { 10, 20, 40, 80, 160, 250, 250, 250 };
   for (size_t attempt = 0;; ++attempt)
   {
      std::filesystem::rename(from, to, ec);
#ifdef _WIN32
      const bool held = ec && (ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION || ec.value() == ERROR_LOCK_VIOLATION);
#else
      const bool held = ec == std::errc::device_or_resource_busy;
#endif
      if (!held || attempt == std::size(delaysMs))
      {
         if (attempt > 0)
         {
            PLOGW << "Renaming " << PathToUTF8(from) << " to " << PathToUTF8(to) << (ec ? " still failed" : " succeeded") << " after " << attempt << " retries (held open by another process)";
         }
         return;
      }
      SDL_Delay(delaysMs[attempt]);
   }
}

bool ReplaceFileWith(const std::filesystem::path &target, const std::filesystem::path &tmpPath)
{
   std::error_code ec;
   RenameRetrying(tmpPath, target, ec);
   if (!ec)
      return true;
   // Renaming fails if target is held open without delete sharing
   PLOGW << "Failed to replace " << PathToUTF8(target) << " by renaming (" << ec.message() << "), overwriting it instead";
   std::filesystem::copy_file(tmpPath, target, std::filesystem::copy_options::overwrite_existing, ec);
   if (ec)
   {
      PLOGE << "Failed to write " << PathToUTF8(target) << " (" << ec.message() << "), the saved data is kept in " << PathToUTF8(tmpPath);
      return false;
   }
   std::filesystem::remove(tmpPath, ec);
   return true;
}
