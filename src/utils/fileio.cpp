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

bool FilesContentEqual(const std::filesystem::path &a, const std::filesystem::path &b)
{
   std::error_code ec;
   const auto sizeA = std::filesystem::file_size(a, ec);
   if (ec)
      return false;
   const auto sizeB = std::filesystem::file_size(b, ec);
   if (ec || sizeA != sizeB)
      return false;
   std::ifstream inA(a, std::ios::binary);
   std::ifstream inB(b, std::ios::binary);
   if (!inA || !inB)
      return false;
   std::vector<char> bufA(64 * 1024), bufB(64 * 1024);
   while (inA && inB)
   {
      inA.read(bufA.data(), static_cast<std::streamsize>(bufA.size()));
      inB.read(bufB.data(), static_cast<std::streamsize>(bufB.size()));
      const std::streamsize count = inA.gcount();
      if (count != inB.gcount())
         return false;
      if (count == 0)
         return true;
      if (memcmp(bufA.data(), bufB.data(), static_cast<size_t>(count)) != 0)
         return false;
   }
   return inA.eof() && inB.eof();
}

bool SameFolder(const std::filesystem::path &a, const std::filesystem::path &b)
{
   std::error_code ec;
   if (!std::filesystem::equivalent(a, b, ec) || ec)
   {
      // The identity check needs both entries to exist: fall back to a normalized lexical compare
      ec.clear();
      const std::filesystem::path absA = std::filesystem::absolute(a, ec).lexically_normal();
      const std::filesystem::path absB = std::filesystem::absolute(b, ec).lexically_normal();
#ifdef _WIN32
      return lowerCase(PathToUTF8(absA)) == lowerCase(PathToUTF8(absB));
#else
      return absA == absB;
#endif
   }
   return true;
}

bool IsReparsePoint(const std::filesystem::path &p)
{
#ifdef _WIN32
   const DWORD attrs = GetFileAttributesW(p.c_str());
   return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
   std::error_code ec;
   return std::filesystem::is_symlink(p, ec);
#endif
}

bool CopyFileReplacing(const std::filesystem::path &target, const std::filesystem::path &source)
{
   std::error_code ec;
   std::filesystem::path tmpPath = target;
   tmpPath += ".tmp";
   std::filesystem::copy_file(source, tmpPath, std::filesystem::copy_options::overwrite_existing, ec);
   if (ec)
   {
      PLOGE << "Failed to copy " << PathToUTF8(source) << " to " << PathToUTF8(target) << " (" << ec.message() << ')';
      return false;
   }
   RenameRetrying(tmpPath, target, ec);
   if (!ec)
      return true;
   // Renaming fails if target is held open without delete sharing
   PLOGW << "Failed to replace " << PathToUTF8(target) << " by renaming (" << ec.message() << "), overwriting it instead";
   std::filesystem::copy_file(tmpPath, target, std::filesystem::copy_options::overwrite_existing, ec);
   if (ec)
   {
      PLOGE << "Failed to write " << PathToUTF8(target) << " (" << ec.message() << "), the saved copy is kept in " << PathToUTF8(tmpPath);
      return false;
   }
   std::filesystem::remove(tmpPath, ec);
   return true;
}

bool LinkOrCopyFile(const std::filesystem::path &target, const std::filesystem::path &source)
{
   std::error_code ec;
   std::filesystem::create_directories(target.parent_path(), ec);
   std::filesystem::create_hard_link(source, target, ec);
   if (!ec)
      return true;
   ec.clear();
   std::filesystem::copy_file(source, target, ec);
   if (ec)
   {
      PLOGW << "Failed to copy " << PathToUTF8(source) << " to " << PathToUTF8(target) << " (" << ec.message() << ')';
      return false;
   }
   return true;
}
