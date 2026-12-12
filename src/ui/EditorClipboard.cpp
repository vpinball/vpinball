// license:GPLv3+

#include "core/stdafx.h"
#include "ui/EditorClipboard.h"

#include "core/ieditable.h"
#include "utils/BiffWriter.h"
#include "utils/fileio.h"

#ifndef _WIN32
#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_init.h>
#endif

namespace VPX
{

namespace
{
   // Mime types under which the editor payloads are offered to the OS clipboard
   constexpr char partsMimeType[] = "application/x-vpx-parts";
   constexpr char pointMimeType[] = "application/x-vpx-point";

#ifdef _WIN32
   UINT GetWindowsClipboardFormat(const char *mimeType)
   {
      static const UINT partsFormat = RegisterClipboardFormatA(partsMimeType);
      static const UINT pointFormat = RegisterClipboardFormatA(pointMimeType);
      return strcmp(mimeType, partsMimeType) == 0 ? partsFormat : pointFormat;
   }

   BOOL CALLBACK FindThreadWindow(const HWND window, const LPARAM result)
   {
      *reinterpret_cast<HWND *>(result) = window;
      return FALSE;
   }

   bool OpenClipboardWithRetry()
   {
      for (int attempt = 0; attempt < 3; ++attempt)
      {
         HWND owner = nullptr;
         EnumThreadWindows(GetCurrentThreadId(), FindThreadWindow, reinterpret_cast<LPARAM>(&owner));
         if (OpenClipboard(owner))
            return true;
         Sleep(10);
      }
      return false;
   }

   bool OfferClipboardData(const char *mimeType, vector<uint8_t> &&data)
   {
      const UINT format = GetWindowsClipboardFormat(mimeType);
      if ((format == 0) || data.empty() || (data.size() > UINT32_MAX - sizeof(uint32_t)) || !OpenClipboardWithRetry())
         return false;
      bool result = false;
      if (EmptyClipboard())
      {
         const SIZE_T memSize = sizeof(uint32_t) + data.size();
         if (const HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, memSize); mem != nullptr)
         {
            if (uint8_t *const bytes = static_cast<uint8_t *>(GlobalLock(mem)); bytes != nullptr)
            {
               const uint32_t dataSize = static_cast<uint32_t>(data.size());
               memcpy(bytes, &dataSize, sizeof(dataSize));
               memcpy(bytes + sizeof(dataSize), data.data(), data.size());
               GlobalUnlock(mem);
               result = SetClipboardData(format, mem) != nullptr;
            }
            if (!result)
               GlobalFree(mem);
         }
      }
      CloseClipboard();
      return result;
   }

   bool HasClipboardData(const char *mimeType)
   {
      const UINT format = GetWindowsClipboardFormat(mimeType);
      return (format != 0) && IsClipboardFormatAvailable(format);
   }

   vector<uint8_t> GetClipboardData(const char *mimeType)
   {
      vector<uint8_t> result;
      const UINT format = GetWindowsClipboardFormat(mimeType);
      if ((format == 0) || !IsClipboardFormatAvailable(format) || !OpenClipboardWithRetry())
         return result;
      if (const HGLOBAL mem = ::GetClipboardData(format); mem != nullptr)
      {
         const SIZE_T memSize = GlobalSize(mem);
         if (const uint8_t *const bytes = static_cast<const uint8_t *>(GlobalLock(mem)); bytes != nullptr)
         {
            uint32_t dataSize = 0;
            if (memSize >= sizeof(dataSize))
               memcpy(&dataSize, bytes, sizeof(dataSize));
            if ((dataSize != 0) && (dataSize <= memSize - sizeof(dataSize)))
               result.assign(bytes + sizeof(dataSize), bytes + sizeof(dataSize) + dataSize);
            GlobalUnlock(mem);
         }
      }
      CloseClipboard();
      return result;
   }
#else
   const void *SDLCALL ClipboardDataCallback(void *userdata, const char *mimeType, size_t *size)
   {
      const vector<uint8_t> *const data = static_cast<const vector<uint8_t> *>(userdata);
      if (mimeType == nullptr) // The clipboard was cleared or replaced
      {
         *size = 0;
         return nullptr;
      }
      *size = data->size();
      return data->data();
   }

   void SDLCALL ClipboardCleanupCallback(void *userdata) { delete static_cast<vector<uint8_t> *>(userdata); }

   // SDL's clipboard is part of the video subsystem which may not be initialized yet (Win32 editor without a running player)
   bool EnsureClipboardAvailable() { return (SDL_WasInit(SDL_INIT_VIDEO) != 0) || SDL_InitSubSystem(SDL_INIT_VIDEO); }

   bool OfferClipboardData(const char *mimeType, vector<uint8_t> &&data)
   {
      if (!EnsureClipboardAvailable())
         return false;
      // SDL owns the data from here, even on failure: it already freed it through the cleanup callback, or keeps it and frees it later
      // (e.g. when another application holds the OS clipboard). Never delete it here
      const char *const mimeTypes[] = { mimeType };
      return SDL_SetClipboardData(ClipboardDataCallback, ClipboardCleanupCallback, new vector<uint8_t>(std::move(data)), mimeTypes, 1);
   }

   bool HasClipboardData(const char *mimeType) { return EnsureClipboardAvailable() && SDL_HasClipboardData(mimeType); }

   vector<uint8_t> GetClipboardData(const char *mimeType)
   {
      vector<uint8_t> result;
      if (!EnsureClipboardAvailable())
         return result;
      size_t size = 0;
      if (void *const data = SDL_GetClipboardData(mimeType, &size); data != nullptr)
      {
         const uint8_t *const bytes = static_cast<const uint8_t *>(data);
         result.assign(bytes, bytes + size);
         SDL_free(data);
      }
      return result;
   }
#endif
}

void EditorClipboard::CopyParts(const vector<IEditable *> &parts)
{
   if (parts.empty())
      return;
   vector<uint8_t> data;
   const auto write = [&data](const void *pv, const size_t size)
   {
      const uint8_t *const bytes = static_cast<const uint8_t *>(pv);
      data.insert(data.end(), bytes, bytes + size);
   };
   const uint32_t count = static_cast<uint32_t>(parts.size());
   write(&count, sizeof(count));
   for (IEditable *const part : parts)
   {
      InMemStream stream;
      const int type = part->GetItemType();
      stream.Write(&type, sizeof(int));
      BiffWriter writer(&stream, nullptr);
      part->Save(writer, false);
      const uint32_t size = static_cast<uint32_t>(stream.Size());
      write(&size, sizeof(size));
      write(stream.Data(), size);
   }
   OfferClipboardData(partsMimeType, std::move(data));
}

bool EditorClipboard::HasParts() { return HasClipboardData(partsMimeType); }

vector<vector<uint8_t>> EditorClipboard::GetParts()
{
   vector<vector<uint8_t>> parts;
   const vector<uint8_t> data = GetClipboardData(partsMimeType);
   size_t pos = 0;
   const auto read = [&data, &pos](void *pv, const size_t size)
   {
      if (pos + size > data.size())
         return false;
      memcpy(pv, data.data() + pos, size);
      pos += size;
      return true;
   };
   uint32_t count = 0;
   if (!read(&count, sizeof(count)))
      return parts;
   for (uint32_t i = 0; i < count; i++)
   {
      uint32_t size = 0;
      if (!read(&size, sizeof(size)) || pos + size > data.size())
         break;
      parts.emplace_back(data.begin() + pos, data.begin() + pos + size);
      pos += size;
   }
   return parts;
}

void EditorClipboard::CopyPoint(const Vertex3Ds &pos)
{
   vector<uint8_t> data(sizeof(Vertex3Ds));
   memcpy(data.data(), &pos, sizeof(Vertex3Ds));
   OfferClipboardData(pointMimeType, std::move(data));
}

bool EditorClipboard::HasPoint() { return HasClipboardData(pointMimeType); }

bool EditorClipboard::GetPoint(Vertex3Ds &pos)
{
   const vector<uint8_t> data = GetClipboardData(pointMimeType);
   if (data.size() != sizeof(Vertex3Ds))
      return false;
   memcpy(&pos, data.data(), sizeof(Vertex3Ds));
   return true;
}

}
