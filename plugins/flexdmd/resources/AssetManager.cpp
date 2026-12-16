#include "AssetManager.h"
#include "Font.h"

#include <filesystem>

#include "common.h"

#include "DotFilter.h"
#include "PadFilter.h"
#include "AdditiveFilter.h"
#include "RegionFilter.h"
#include "VPXFile.h"

#include <SDL3_image/SDL_image.h>
#include <SDL3/SDL_platform.h>

#include <sstream>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if SDL_PLATFORM_WINDOWS
   #undef RGB
   #undef GetRValue
   #undef GetGValue
   #undef GetBValue
#endif

namespace Flex {

AssetManager::AssetManager(VPXPluginAPI* vpxApi) :
   m_vpxApi(vpxApi) {
   m_szBasePath = "./";
}

AssetManager::~AssetManager()
{
   ClearAll();
}

void AssetManager::ClearAll()
{
   for (const auto& it : m_cachedBitmaps)
      it.second->Release();

   m_cachedBitmaps.clear();

   for (const auto& it : m_cachedFonts)
      it.second->Release();

   m_cachedFonts.clear();
}

void AssetManager::SetBasePath(const string& szBasePath)
{
   m_szBasePath = normalize_path_separators(szBasePath);
   if (!m_szBasePath.ends_with(PATH_SEPARATOR_CHAR))
      m_szBasePath += PATH_SEPARATOR_CHAR;
   LOGI("Base path set to: " + m_szBasePath);
}

AssetSrc* AssetManager::ResolveSrc(const string& src, AssetSrc* pBaseSrc)
{
   string normalizedSrc = normalize_path_separators(src);

   if (normalizedSrc.find('|') != string::npos) {
      LOGE("'|' is not allowed inside file names as it is the separator for image sequences: " + normalizedSrc);
      return nullptr;
   }

   AssetSrc* pAssetSrc = new AssetSrc();

   if (normalizedSrc.empty())
      return pAssetSrc;

   vector<string> parts;
   std::stringstream ss(normalizedSrc);
   string token;
   while (std::getline(ss, token, '&'))
      parts.push_back(token);

   if (pBaseSrc) {
      if (pBaseSrc->GetSrcType() == AssetSrcType_FlexResource)
         parts[0] = "FlexDMD.Resources." + parts[0];
      else if (pBaseSrc->GetSrcType() == AssetSrcType_VPXResource)
         parts[0] = "VPX." + parts[0];
      else if (pBaseSrc->GetSrcType() == AssetSrcType_File) {
         std::filesystem::path path = PluginStrings::PathFromUTF8(pBaseSrc->GetPath()).parent_path() / PluginStrings::PathFromUTF8(parts[0]);
         parts[0] = PluginStrings::PathToUTF8(path.lexically_normal());
      }
   }

   string id;
   for (size_t i = 0; i < parts.size(); ++i) {
      if (i != 0)
         id += '&';
      id += parts[i];
   }

   pAssetSrc->SetId(id);
   string ext = extension_from_path(parts[0]);
   if (parts[0].starts_with("FlexDMD.Resources.")) {
      pAssetSrc->SetSrcType(AssetSrcType_FlexResource);
      string path = parts[0].substr(18);
      if (path.starts_with("dmds.")) {
         path[4] = PATH_SEPARATOR_CHAR;
      }
      pAssetSrc->SetPath(path);
   }
   else if (parts[0].starts_with("VPX.")) {
      pAssetSrc->SetSrcType(AssetSrcType_VPXResource);
      pAssetSrc->SetPath(parts[0].substr(4));
      ext.clear();
      if (m_vpxFile == nullptr)
      {
         const std::filesystem::path tablePath = find_case_insensitive_file_path(PluginStrings::PathFromUTF8(m_szBasePath + m_szTableFile));
         if (!tablePath.empty())
            m_vpxFile = new VPXFile(PluginStrings::PathToUTF8(tablePath));
         //log.Info("Path for resolving VPX embedded resources defined to '{0}'", _vpxFile.ToString());
      }
      if (m_vpxFile != nullptr)
      {
         const string& file = m_vpxFile->GetImportFile(pAssetSrc->GetPath());
         if (file.empty())
         {
            //log.Error("Embedded VPX resource was not found: '{0}'", def.Path);
         }
         else
         {
            pAssetSrc->SetAssetType(AssetType_Image);
            if (file.size() > 4)
               ext = extension_from_path(file);
         }
      }
   }
   else {
      pAssetSrc->SetSrcType(AssetSrcType_File);
      if (!pBaseSrc && !PluginStrings::PathFromUTF8(parts[0]).is_absolute())
         pAssetSrc->SetPath(m_szBasePath + parts[0]);
      else
         pAssetSrc->SetPath(parts[0]);
   }

   if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp")
      pAssetSrc->SetAssetType(AssetType_Image);
   else if (ext == "wmv" || ext == "avi" || ext == "mp4")
      pAssetSrc->SetAssetType(AssetType_Video);
   else if (ext == "gif")
      pAssetSrc->SetAssetType(AssetType_GIF);
   else if (ext == "fnt")
      pAssetSrc->SetAssetType(AssetType_BMFont);
   else {
      LOGE("Unsupported asset extension: " + ext);
   }

   if (pAssetSrc->GetAssetType() == AssetType_Image) {
      for (size_t i = 1; i < parts.size(); i++) {
         const string& definition = parts[i];
         int dotSize;

         if (definition.starts_with("dmd=") && try_parse_int(definition.substr(4), dotSize)) {
            DotFilter* pFilter = new DotFilter();
            pFilter->SetDotSize(dotSize);
            pAssetSrc->GetBitmapFilters().push_back(pFilter);
         }
         else if (definition.starts_with("dmd2=") && try_parse_int(definition.substr(5), dotSize)) {
            DotFilter* pFilter = new DotFilter();
            pFilter->SetDotSize(dotSize);
            pFilter->SetOffset(1);
            pAssetSrc->GetBitmapFilters().push_back(pFilter);
         }
         else if (definition.starts_with("add")) {
            AdditiveFilter* pFilter = new AdditiveFilter();
            pAssetSrc->GetBitmapFilters().push_back(pFilter);
         }
         else if (definition.starts_with("region=")) {
            vector<int> rparts;
            std::stringstream rss(definition.substr(7));
            string rtoken;
            while (std::getline(rss, rtoken, ','))
               rparts.push_back(string_to_int(rtoken));
            if (rparts.size() < 4)
            {
               LOGE("region= bitmap parameter needs 4 comma-separated values: " + definition);
               continue;
            }
            RegionFilter* pFilter = new RegionFilter();
            pFilter->SetX(rparts[0]);
            pFilter->SetY(rparts[1]);
            pFilter->SetWidth(rparts[2]);
            pFilter->SetHeight(rparts[3]);
            pAssetSrc->GetBitmapFilters().push_back(pFilter);
         }
         else if (definition.starts_with("pad=")) {
            vector<int> pparts;
            std::stringstream pss(definition.substr(4));
            string ptoken;
            while (std::getline(pss, ptoken, ','))
               pparts.push_back(string_to_int(ptoken));
            if (pparts.size() < 4)
            {
               LOGE("pad= bitmap parameter needs 4 comma-separated values: " + definition);
               continue;
            }
            PadFilter* pFilter = new PadFilter();
            pFilter->SetLeft(pparts[0]);
            pFilter->SetTop(pparts[1]);
            pFilter->SetRight(pparts[2]);
            pFilter->SetBottom(pparts[3]);
            pAssetSrc->GetBitmapFilters().push_back(pFilter);
         }
         else {
            LOGE("Unknown bitmap parameter: " + definition);
         }
      }
   }
   else if (pAssetSrc->GetAssetType() == AssetType_BMFont) {
      uint32_t tint;
      uint32_t borderTint;
      int borderSize;

      for (size_t i = 1; i < parts.size(); i++) {
         const string& definition = parts[i];

         if (definition.starts_with("tint=") && try_parse_color(definition.substr(5), tint))
            pAssetSrc->SetFontTint(tint);
         else if (definition.starts_with("border_tint=") && try_parse_color(definition.substr(12), borderTint))
            pAssetSrc->SetFontBorderTint(borderTint);
         else if (definition.starts_with("border_size=") && try_parse_int(definition.substr(12), borderSize))
            pAssetSrc->SetFontBorderSize(borderSize);
         else {
            LOGE("Unknown font definition: " + definition);
         }
      }
   }
   else if (pAssetSrc->GetAssetType() == AssetType_Unknown) {
      LOGE("Failed to resolve asset: " + normalizedSrc);
   }

   return pAssetSrc;
}

static SDL_Surface* NormalizeSurface(SDL_Surface* pSurface)
{
   if (pSurface == nullptr || pSurface->format == SDL_PIXELFORMAT_ABGR8888)
      return pSurface;
   SDL_Surface* const pConverted = SDL_ConvertSurface(pSurface, SDL_PIXELFORMAT_ABGR8888);
   if (pConverted == nullptr)
      return pSurface;
   SDL_DestroySurface(pSurface);
   return pConverted;
}

static IMG_Animation* NormalizeAnimation(IMG_Animation* pAnimation)
{
   if (pAnimation != nullptr)
      for (int i = 0; i < pAnimation->count; i++)
         pAnimation->frames[i] = NormalizeSurface(pAnimation->frames[i]);
   return pAnimation;
}

// TODO: .webp images fail to load: SDL_image is built without WebP (SDLIMAGE_WEBP=OFF in platforms/*/external.sh). Tables made for
// the C# FlexDMD do not use WebP (.NET could not load it either), but new content may
void* AssetManager::Open(AssetSrc* pSrc)
{
   void* pAsset = nullptr;

   switch(pSrc->GetSrcType()) {
      case AssetSrcType_File:
      {
        std::filesystem::path path = find_case_insensitive_file_path(PluginStrings::PathFromUTF8(pSrc->GetPath()));
        if (!path.empty()) {
           if (pSrc->GetAssetType() == AssetType_BMFont)
              pAsset = BitmapFont::Create(path);
           else if (pSrc->GetAssetType() != AssetType_GIF)
              pAsset = NormalizeSurface(IMG_Load(PluginStrings::PathToUTF8(path).c_str()));
           else
              pAsset = NormalizeAnimation(IMG_LoadAnimation(PluginStrings::PathToUTF8(path).c_str()));
        }
      }
      break;
      case AssetSrcType_FlexResource:
      {
         // Load assets provided with plugin
         std::filesystem::path path;
         #if (defined(__APPLE__) && ((defined(TARGET_OS_IOS) && TARGET_OS_IOS) || (defined(TARGET_OS_TV) && TARGET_OS_TV))) || defined(__ANDROID__) || defined(__EMSCRIPTEN__)
         VPXInfo vpxInfo {};
         m_vpxApi->GetVpxInfo(&vpxInfo);
         path = PluginStrings::PathFromNative(vpxInfo.path) / "plugins" / "flexdmd";
         #else
         path = GetPluginPath();
         #endif
         path = find_case_insensitive_file_path(path / "assets" / PluginStrings::PathFromUTF8(pSrc->GetPath()));
         if (!path.empty()) {
            if (pSrc->GetAssetType() == AssetType_BMFont)
               pAsset = BitmapFont::Create(path);
            else if (pSrc->GetAssetType() != AssetType_GIF)
               pAsset = NormalizeSurface(IMG_Load(PluginStrings::PathToUTF8(path).c_str()));
            else
               pAsset = NormalizeAnimation(IMG_LoadAnimation(PluginStrings::PathToUTF8(path).c_str()));
         }
      }
      break;
      case AssetSrcType_VPXResource:
      {
         if (m_vpxFile == nullptr)
         {
            const std::filesystem::path tablePath = find_case_insensitive_file_path(PluginStrings::PathFromUTF8(m_szBasePath + m_szTableFile));
            if (!tablePath.empty())
               m_vpxFile = new VPXFile(PluginStrings::PathToUTF8(tablePath));
            //log.Info("Path for resolving VPX embedded resources defined to '{0}'", _vpxFile.ToString());
         }
         if (m_vpxFile != nullptr)
         {
            auto data = m_vpxFile->GetImage(pSrc->GetPath());
            if (data.first != 0)
            {
               SDL_IOStream* rwops = SDL_IOFromConstMem(data.second, data.first);
               if (pSrc->GetAssetType() != AssetType_GIF)
                  pAsset = NormalizeSurface(IMG_Load_IO(rwops, false));
               else
                  pAsset = NormalizeAnimation(IMG_LoadAnimation_IO(rwops, false));
               SDL_CloseIO(rwops);
               delete[] data.second;
            }
         }
      }
      break;
   }

   if (!pAsset) {
      LOGE("Asset not loaded: " + pSrc->GetPath());
   }

   return pAsset;
}

Bitmap* AssetManager::GetBitmap(AssetSrc* pSrc)
{
   if (pSrc->GetAssetType() != AssetType_Image && pSrc->GetAssetType() != AssetType_GIF) {
      LOGE("Asked to load a bitmap from a resource of type: " + std::to_string(pSrc->GetAssetType()));
   }
   const auto it = m_cachedBitmaps.find(pSrc->GetId());
   if (it != m_cachedBitmaps.end())
   {
      it->second->AddRef();
      return it->second;
   }
   const auto itwo = m_cachedBitmaps.find(pSrc->GetIdWithoutOptions());
   if (itwo != m_cachedBitmaps.end()) {
      // The bitmap from which the requested one is derived is cached
      Bitmap* pCachedBitmap = new Bitmap(itwo->second);
      pCachedBitmap->AddRef();
      m_cachedBitmaps[pSrc->GetId()] = pCachedBitmap;
      LOGI("Bitmap added to cache: " + pSrc->GetId());
      if (pSrc->GetAssetType() == AssetType_Image) {
         for (BitmapFilter* pFilter : pSrc->GetBitmapFilters())
            pFilter->Filter(pCachedBitmap);
      }
      return pCachedBitmap;
   }
   else {
      // This is a new bitmap that should be added to the cache
      void* pData = Open(pSrc);
      if (pData) {
          Bitmap* pCachedBitmap = new Bitmap(pData, pSrc->GetAssetType());
          pCachedBitmap->AddRef();
          m_cachedBitmaps[pSrc->GetIdWithoutOptions()] = pCachedBitmap;
          LOGI("Bitmap added to cache: " + pSrc->GetIdWithoutOptions());
          if (pSrc->GetAssetType() == AssetType_Image) {
             if (!pSrc->GetBitmapFilters().empty()) {
                pCachedBitmap = new Bitmap(pCachedBitmap);
                pCachedBitmap->AddRef();
                m_cachedBitmaps[pSrc->GetId()] = pCachedBitmap;
                for (BitmapFilter* pFilter : pSrc->GetBitmapFilters())
                   pFilter->Filter(pCachedBitmap);
                LOGI("Bitmap added to cache: " + pSrc->GetId());
             }
          }
          return pCachedBitmap;
      }
   }
   return nullptr;
}

Font* AssetManager::GetFont(AssetSrc* pSrc)
{
   if (pSrc->GetAssetType() != AssetType_BMFont) {
      LOGE("Asked to load a font from a resource of type: " + std::to_string(pSrc->GetAssetType()));
   }
   const auto it = m_cachedFonts.find(pSrc->GetId());
   if (it != m_cachedFonts.end())
   {
      it->second->AddRef();
      return it->second;
   }
   Font* pFont = new Font(this, pSrc);
   pFont->AddRef();
   m_cachedFonts[pSrc->GetId()] = pFont;
   LOGI("Font added to cache: " + pSrc->GetId());
   return pFont;
}

}
