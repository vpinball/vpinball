// license:GPLv3+

#pragma once

#include "RenderDevice.h"
#include "VertexBuffer.h"
#include "IndexBuffer.h"
#include "RenderState.h"
#include "Shader.h"


// Snapshot of a UI command list's geometry, recorded on the game thread and uploaded on the render thread at
// submit time, once per frame by the list's first draw command, into BGFX's transient buffers. Each draw
// command then draws its index range from that upload
struct UIListGeometry
{
   vector<uint8_t> vtx; // numVertices * sizeof(ImDrawVert)
   vector<uint8_t> idx; // numIndices * sizeof(ImDrawIdx)
   uint32_t numVertices = 0;
   uint32_t numIndices = 0;
   enum class Upload { None, Transient, Failed };
   Upload upload = Upload::None; // Where this frame's snapshot went (reset by LiveUI with each new snapshot)
#if defined(ENABLE_BGFX)
   bgfx::TransientVertexBuffer tvb {}; // Upload::Transient only, valid until the end of the BGFX frame
   bgfx::TransientIndexBuffer tib {};
#endif
};


class RenderCommand final
{
public:
   RenderCommand(RenderDevice* const m_rd);
   ~RenderCommand();

   void Clear();

   bool IsFullClear(const bool hasDepth) const;
   bool IsTransparent() const { return m_isTransparent; }
   bool IsDrawCommand() const { return m_command == RC_DRAW_MESH || m_command == RC_DRAW_TRANSIENT || m_command == RC_DRAW_QUAD_PT || m_command == RC_DRAW_QUAD_PNT; }
   bool IsDrawMeshCommand() const { return m_command == RC_DRAW_MESH; }
   RenderState GetRenderState() const { return m_renderState; }
   ShaderState* GetShaderState() const { return m_shaderState; }
   void* GetQuadVertices() { return m_vertices; }
   std::shared_ptr<MeshBuffer> GetMeshBuffer() const { return m_mb; }
   float GetDepth() const { return m_depth; }
   void SetTransparent(bool t) { m_isTransparent = t; }
   void SetDepth(float d) { m_depth = d; }
   bool IsAfterOpaques() const { return m_isAfterOpaques; }
   void SetAfterOpaques(bool a) { m_isAfterOpaques = a; }

   void Execute(const int nInstances, const bool log);

   // Build from render device live state
   void SetClear(DWORD clearFlags, DWORD clearARGB);
   void SetCopy(RenderTarget* from, RenderTarget* to, bool color, bool depth,
                const int x1 = -1, const int y1 = -1, const int w1 = -1, const int h1 = -1,
                const int x2 = -1, const int y2 = -1, const int w2 = -1, const int h2 = -1, const int srcLayer = -1, const int dstLayer = -1);
   void SetDrawMesh(Shader* shader, std::shared_ptr<MeshBuffer> mb, const RenderDevice::PrimitiveTypes type, const uint32_t startIndex, const uint32_t indexCount, const bool isTransparent, const float depth);
#if defined(ENABLE_BGFX)
   void SetDrawTransientMesh(Shader* shader, std::shared_ptr<UIListGeometry> geo, const RenderDevice::PrimitiveTypes type, const uint32_t startIndex,
      const uint32_t indexCount, const bool isTransparent, const float depth);
#endif
   void SetDrawTexturedQuad(Shader* shader, const Vertex3D_TexelOnly* vertices, const bool isTransparent = false, const float depth = 0.f);
   void SetDrawTexturedQuad(Shader* shader, const Vertex3D_NoTex2* vertices, const bool isTransparent = false, const float depth = 0.f);

   string ToString(bool detailled) const;

   RenderPass* m_dependency = nullptr;

private:
   enum Command
   {
      RC_CLEAR,
      RC_COPY,
      RC_DRAW_MESH,
      RC_DRAW_TRANSIENT,
      RC_DRAW_QUAD_PT,
      RC_DRAW_QUAD_PNT,
   };

   RenderDevice* const m_rd;

   Command m_command;
   Shader* m_shader = nullptr;
   ShaderState* m_shaderState = nullptr;
   RenderState m_renderState;
#if defined(ENABLE_DX9)
   vec4 m_clipPlane; // Clip space clip plane, set on the device when the render state enables it (see RenderDevice::GetRecordedClipPlane)
#endif
   bool m_isTransparent;
   bool m_isAfterOpaques = false; // Opaque overlay to draw after the other opaque parts (see RenderPass::SortCommands)

   // For RC_CLEAR
   DWORD m_clearARGB = 0;
   DWORD m_clearFlags = 0;

   // For RC_COPY
   RenderTarget* m_copyFrom = nullptr;
   RenderTarget* m_copyTo = nullptr;
   bool m_copyColor = true;
   bool m_copyDepth = true;
   vec4 m_copySrcRect;
   vec4 m_copyDstRect;
   int m_copySrcLayer;
   int m_copyDstLayer;

   // For RC_DRAW_QUAD_PT / RC_DRAW_QUAD_PNT
   uint8_t m_vertices[4 * sizeof(Vertex3D_NoTex2)]; 

   // For RC_DRAW_MESH
   std::shared_ptr<MeshBuffer> m_mb;
   RenderDevice::PrimitiveTypes m_primitiveType;
   unsigned int m_indicesCount = 0;
   unsigned int m_startIndex = 0;
   float m_depth = 0.f;

// For RC_DRAW_TRANSIENT (LiveUI uploads)
#if defined(ENABLE_BGFX)
   std::shared_ptr<UIListGeometry> m_uiGeo;
#endif
};
