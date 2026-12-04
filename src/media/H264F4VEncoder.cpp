// license:GPLv3+

#include "core/stdafx.h"
#include "H264F4VEncoder.h"

#include "media/LibAv.h"

#include <fstream>

#define QOI_API static
#define QOI_IMPLEMENTATION
#define QOI_NO_STDIO
#include "qoi/qoi.h"

namespace H264F4VEncoder
{

static bool ReadFile(const std::filesystem::path& path, std::vector<uint8_t>& data)
{
   std::ifstream input(path, std::ios::binary | std::ios::ate);
   if (!input.is_open())
      return false;
   const std::streamsize size = input.tellg();
   if (size <= 0)
      return false;
   input.seekg(0, std::ios::beg);
   data.resize(static_cast<size_t>(size));
   input.read(reinterpret_cast<char*>(data.data()), size);
   return input.good();
}

bool EncodeF4V(const std::vector<std::filesystem::path>& qoiFrames, int width, int height, int fps, int crf, const std::string& preset, const std::filesystem::path& output,
   const std::function<bool(int frame, int total)>& progress, std::string& error)
{
   const LibAV::LibAV& av = LibAV::LibAV::GetInstance();
   if (!av.isLoaded)
   {
      error = "FFmpeg runtime is not available"s;
      return false;
   }
   const AVCodec* codec = av._avcodec_find_encoder_by_name("libx264");
   if (codec == nullptr)
   {
      error = "FFmpeg libx264 encoder is not available"s;
      return false;
   }
   if (qoiFrames.empty() || width <= 0 || height <= 0 || fps <= 0)
   {
      error = "Invalid video encoder input"s;
      return false;
   }

   AVFormatContext* formatContext = nullptr;
   const string outputUtf8 = PathToUTF8(output);
   if (av._avformat_alloc_output_context2(&formatContext, nullptr, "f4v", outputUtf8.c_str()) < 0 || formatContext == nullptr)
   {
      error = "Failed to allocate F4V output context"s;
      return false;
   }

   AVCodecContext* codecContext = av._avcodec_alloc_context3(codec);
   codecContext->width = width;
   codecContext->height = height;
   codecContext->time_base = AVRational { 1, fps };
   codecContext->framerate = AVRational { fps, 1 };
   // 4:2:0 chroma subsampling requires even dimensions. Use lossless-to-encode 4:4:4 for
   // odd sizes instead of rejecting or silently changing the user-selected capture size.
   const AVPixelFormat pixelFormat = (width % 2) == 0 && (height % 2) == 0 ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_YUV444P;
   codecContext->pix_fmt = pixelFormat;
   codecContext->gop_size = fps * 2;
   if ((formatContext->oformat->flags & AVFMT_GLOBALHEADER) != 0)
      codecContext->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

   AVDictionary* codecOptions = nullptr;
   av._av_dict_set(&codecOptions, "crf", std::to_string(crf).c_str(), 0);
   av._av_dict_set(&codecOptions, "preset", preset.c_str(), 0);
   int ret = av._avcodec_open2(codecContext, codec, &codecOptions);
   av._av_dict_free(&codecOptions);
   if (ret < 0)
   {
      error = "Failed to open libx264 encoder"s;
      av._avcodec_free_context(&codecContext);
      av._avformat_free_context(formatContext);
      return false;
   }

   AVStream* stream = av._avformat_new_stream(formatContext, nullptr);
   if (stream == nullptr || av._avcodec_parameters_from_context(stream->codecpar, codecContext) < 0)
   {
      error = "Failed to create F4V video stream"s;
      av._avcodec_free_context(&codecContext);
      av._avformat_free_context(formatContext);
      return false;
   }
   stream->time_base = codecContext->time_base;

   if (av._avio_open(&formatContext->pb, outputUtf8.c_str(), AVIO_FLAG_WRITE) < 0)
   {
      error = "Failed to open F4V output file"s;
      av._avcodec_free_context(&codecContext);
      av._avformat_free_context(formatContext);
      return false;
   }
   if (av._avformat_write_header(formatContext, nullptr) < 0)
   {
      error = "Failed to write F4V header"s;
      av._avio_closep(&formatContext->pb);
      av._avcodec_free_context(&codecContext);
      av._avformat_free_context(formatContext);
      return false;
   }

   AVFrame* frame = av._av_frame_alloc();
   const int bufferSize = av._av_image_get_buffer_size(pixelFormat, width, height, 1);
   uint8_t* frameBuffer = bufferSize > 0 ? static_cast<uint8_t*>(av._av_malloc(bufferSize)) : nullptr;
   if (frame != nullptr && frameBuffer != nullptr)
   {
      frame->format = pixelFormat;
      frame->width = width;
      frame->height = height;
      av._av_image_fill_arrays(frame->data, frame->linesize, frameBuffer, pixelFormat, width, height, 1);
   }
   SwsContext* scaleContext = nullptr;
   AVPacket* packet = av._av_packet_alloc();
   bool ok = frame != nullptr && frameBuffer != nullptr && packet != nullptr;
   string localError = ok ? string() : "Failed to allocate video encoder resources"s;

   const auto encodeFrame = [&](AVFrame* inputFrame) -> bool
   {
      int sendResult = av._avcodec_send_frame(codecContext, inputFrame);
      if (sendResult < 0)
      {
         localError = "Failed to submit frame to libx264"s;
         return false;
      }
      for (;;)
      {
         const int receiveResult = av._avcodec_receive_packet(codecContext, packet);
         if (receiveResult == AVERROR(EAGAIN) || receiveResult == AVERROR_EOF)
            break;
         if (receiveResult < 0)
         {
            localError = "Failed to receive packet from libx264"s;
            return false;
         }
         av._av_packet_rescale_ts(packet, codecContext->time_base, stream->time_base);
         packet->stream_index = stream->index;
         if (av._av_interleaved_write_frame(formatContext, packet) < 0)
         {
            av._av_packet_unref(packet);
            localError = "Failed to write F4V packet"s;
            return false;
         }
         av._av_packet_unref(packet);
      }
      return true;
   };

   for (size_t frameIndex = 0; ok && frameIndex < qoiFrames.size(); frameIndex++)
   {
      std::vector<uint8_t> encoded;
      if (!ReadFile(qoiFrames[frameIndex], encoded))
      {
         localError = "Failed to read capture frame '"s + PathToUTF8(qoiFrames[frameIndex]) + '\'';
         ok = false;
         break;
      }
      qoi_desc desc {};
      void* pixels = qoi_decode(encoded.data(), static_cast<int>(encoded.size()), &desc, 4);
      if (pixels == nullptr || static_cast<int>(desc.width) != width || static_cast<int>(desc.height) != height)
      {
         if (pixels != nullptr)
            free(pixels);
         localError = "Capture frame has invalid QOI data or dimensions"s;
         ok = false;
         break;
      }

      scaleContext = av._sws_getCachedContext(scaleContext, width, height, AV_PIX_FMT_RGBA, width, height, pixelFormat, SWS_BILINEAR, nullptr, nullptr, nullptr);
      if (scaleContext == nullptr)
      {
         free(pixels);
         localError = "Failed to allocate video frame converter"s;
         ok = false;
         break;
      }
      const uint8_t* srcSlices[4] = { static_cast<const uint8_t*>(pixels), nullptr, nullptr, nullptr };
      const int srcStrides[4] = { width * 4, 0, 0, 0 };
      av._sws_scale(scaleContext, srcSlices, srcStrides, 0, height, frame->data, frame->linesize);
      frame->pts = static_cast<int64_t>(frameIndex);
      ok = encodeFrame(frame);
      free(pixels);
      if (ok && progress && !progress(static_cast<int>(frameIndex + 1), static_cast<int>(qoiFrames.size())))
      {
         localError = "Video encode cancelled"s;
         ok = false;
      }
   }

   if (ok)
      ok = encodeFrame(nullptr);
   if (ok && av._av_write_trailer(formatContext) < 0)
   {
      localError = "Failed to write F4V trailer"s;
      ok = false;
   }

   if (scaleContext != nullptr)
      av._sws_freeContext(scaleContext);
   if (packet != nullptr)
      av._av_packet_free(&packet);
   if (frameBuffer != nullptr)
      av._av_free(frameBuffer);
   if (frame != nullptr)
      av._av_frame_free(&frame);
   av._avio_closep(&formatContext->pb);
   av._avcodec_free_context(&codecContext);
   av._avformat_free_context(formatContext);

   if (!ok)
   {
      error = localError.empty() ? "Failed to encode F4V video"s : localError;
      std::error_code ec;
      std::filesystem::remove(output, ec);
   }
   return ok;
}

}
