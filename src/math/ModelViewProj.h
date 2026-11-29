// license:GPLv3+

#pragma once

#include "math/matrix.h"

class ModelViewProj final
{
public:
   enum FlipMode { NONE, FLIPX, FLIPY };
   ModelViewProj(const unsigned int nEyes = 1) : m_nEyes(nEyes) {}

   void SetModel(const Matrix3D& model) { SetWithDirty(model, m_matModel); }
   void SetReflection(const Matrix3D& reflection) { SetWithDirty(reflection, m_matReflection); }
   void SetView(const unsigned int index, const Matrix3D& view) { SetWithDirty(view, m_matView[index]); }
   void SetProj(const unsigned int index, const Matrix3D& proj) { SetWithDirty(proj, m_matProj[index]); }
   void SetFlip(const FlipMode flip) { m_dirty = true; m_flip = flip; }

   void Set(const ModelViewProj& mvp) {
      assert(m_nEyes == mvp.m_nEyes);
      m_flip = mvp.m_flip;
      m_matModel = mvp.m_matModel;
      m_matReflection = mvp.m_matReflection;
      for (unsigned int i = 0; i < m_nEyes; i++)
      {
         m_matView[i] = mvp.m_matView[i];
         m_matProj[i] = mvp.m_matProj[i];
      }
      m_dirty = mvp.m_dirty;
      if (!m_dirty)
      {
         for (unsigned int i = 0; i < m_nEyes; i++)
         {
            m_matReflectedView[i] = mvp.m_matReflectedView[i];
            m_matModelView[i] = mvp.m_matModelView[i];
            m_matModelViewInverse[i] = mvp.m_matModelViewInverse[i];
            m_matModelViewInverseTranspose[i] = mvp.m_matModelViewInverseTranspose[i];
            m_matModelViewProj[i] = mvp.m_matModelViewProj[i];
            m_matFlippedProj[i] = mvp.m_matFlippedProj[i];
            m_matRotViewProj[i] = mvp.m_matRotViewProj[i];
            m_cameraPos[i] = mvp.m_cameraPos[i];
            m_viewVec[i] = mvp.m_viewVec[i];
         }
      }
   }
   void operator=(ModelViewProj& rhs) { Set(rhs); }

   const Matrix3D& GetModel() const { return m_matModel; }
   const Matrix3D& GetView(const unsigned int eye) const { Update(); return m_matReflectedView[eye]; }
   // Base view matrix, without the reflection applied (GetView returns the reflected view)
   const Matrix3D& GetBaseView(const unsigned int eye) const { return m_matView[eye]; }
   const Matrix3D& GetProj(const unsigned int eye) const { return m_matProj[eye]; }
   // Projection matching GetView, including the flip: maps view space positions to the rendered (possibly flipped) image
   const Matrix3D& GetFlippedProj(const unsigned int eye) const { Update(); return m_matFlippedProj[eye]; }
   const Matrix3D& GetModelView(const unsigned int eye) const { Update(); return m_matModelView[eye]; }
   const Matrix3D& GetModelViewInverse(const unsigned int eye) const { Update(); return m_matModelViewInverse[eye]; }
   const Matrix3D& GetModelViewInverseTranspose(const unsigned int eye) const { Update(); return m_matModelViewInverseTranspose[eye]; }
   const Matrix3D& GetModelViewProj(const unsigned int eye) const { Update(); return m_matModelViewProj[eye]; }
   const Vertex3Ds& GetViewVec(const unsigned int eye) const { Update(); return m_viewVec[eye]; }
   const Matrix3D& GetRotViewProj(const unsigned int eye) const { Update(); return m_matRotViewProj[eye]; }
   const vec4& GetCameraPos(const unsigned int eye) const { Update(); return m_cameraPos[eye]; }

   // Whether an object space box, placed by the current model matrix, may be seen by one of the eyes. Hidden only when, for every eye,
   // it lies entirely beyond a side plane of the view or behind the eye (conservative: boxes crossing a corner of the view outside of it
   // and boxes beyond the far plane are kept). Empty bounds are reported visible.
   // Each clip space plane (x+w, w-x, y+w, w-y >= 0 and w > 0) is tested against the box center c and half extent h: the box is beyond
   // plane p when p.c + |p|.h < 0. The 4 side planes are tested at once with SIMD.
   bool IsBoxVisible(const Vertex3Ds& boxMin, const Vertex3Ds& boxMax) const
   {
      if (!(boxMin.x <= boxMax.x && boxMin.y <= boxMax.y && boxMin.z <= boxMax.z))
         return true;
      Update();
      const float cx = 0.5f * (boxMin.x + boxMax.x), cy = 0.5f * (boxMin.y + boxMax.y), cz = 0.5f * (boxMin.z + boxMax.z);
      const float hx = 0.5f * (boxMax.x - boxMin.x), hy = 0.5f * (boxMax.y - boxMin.y), hz = 0.5f * (boxMax.z - boxMin.z);
#ifdef ENABLE_SSE_OPTIMIZATIONS
      const __m128 signs = _mm_set_ps(-1.f, 1.f, -1.f, 1.f); // Lanes (low to high): x+w, w-x, y+w, w-y
      const __m128 signMask = _mm_set1_ps(-0.f); // |v| = andnot(signMask, v), SSE1 only
      // Side plane coefficients of input component j (x, y, z, 1), from matrix row j (r.x, r.y, r.z, r.w): r.w + signs * (r.x, r.x, r.y, r.y)
      const auto planes = [&signs](const float* row) { return _mm_add_ps(_mm_set1_ps(row[3]), _mm_mul_ps(_mm_set_ps(row[1], row[1], row[0], row[0]), signs)); };
#endif
      for (unsigned int eye = 0; eye < m_nEyes; eye++)
      {
         const Matrix3D& mvp = m_matModelViewProj[eye];
         // Eye plane (w > 0): behind the eye when the largest w of the box is not positive
         if (mvp._14 * cx + mvp._24 * cy + mvp._34 * cz + mvp._44 + fabsf(mvp._14) * hx + fabsf(mvp._24) * hy + fabsf(mvp._34) * hz <= 0.f)
            continue;
#ifdef ENABLE_SSE_OPTIMIZATIONS
         const __m128 px = planes(mvp.m[0]), py = planes(mvp.m[1]), pz = planes(mvp.m[2]), pw = planes(mvp.m[3]);
         const __m128 dist = _mm_add_ps(_mm_add_ps(_mm_mul_ps(px, _mm_set1_ps(cx)), _mm_mul_ps(py, _mm_set1_ps(cy))), _mm_add_ps(_mm_mul_ps(pz, _mm_set1_ps(cz)), pw));
         const __m128 radius = _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_andnot_ps(signMask, px), _mm_set1_ps(hx)), _mm_mul_ps(_mm_andnot_ps(signMask, py), _mm_set1_ps(hy))),
            _mm_mul_ps(_mm_andnot_ps(signMask, pz), _mm_set1_ps(hz)));
         if (_mm_movemask_ps(_mm_cmplt_ps(_mm_add_ps(dist, radius), _mm_setzero_ps())) == 0)
            return true;
#else
         bool outside = false;
         for (int plane = 0; plane < 4 && !outside; plane++)
         {
            const int axis = plane >> 1; // x for the first 2 planes, y for the last 2
            const float sign = (plane & 1) ? -1.f : 1.f;
            const float px = mvp.m[0][3] + sign * mvp.m[0][axis], py = mvp.m[1][3] + sign * mvp.m[1][axis], pz = mvp.m[2][3] + sign * mvp.m[2][axis], pw = mvp.m[3][3] + sign * mvp.m[3][axis];
            outside = px * cx + py * cy + pz * cz + pw + fabsf(px) * hx + fabsf(py) * hy + fabsf(pz) * hz < 0.f;
         }
         if (!outside)
            return true;
#endif
      }
      return false;
   }

   const unsigned int m_nEyes;

private:
   void SetWithDirty(const Matrix3D& newMat, Matrix3D& localMat)
   {
      if (m_dirty)
         localMat = newMat;
      else if (memcmp(localMat.m, newMat.m, 4 * 4 * sizeof(float)) != 0)
      {
         m_dirty = true;
         localMat = newMat;
      }
   }

   void Update() const
   {
      if (m_dirty)
      {
         m_dirty = false;
         for (unsigned int eye = 0; eye < m_nEyes; eye++)
         {
            // Mirrored table: each eye shows the flipped view of the other eye, as flipping alone would invert the stereo depth
            const unsigned int srcEye = (m_flip != NONE && m_nEyes == 2) ? 1 - eye : eye;
            m_matReflectedView[eye] = m_matReflection * m_matView[srcEye];
            m_matModelView[eye] = m_matModel * m_matReflectedView[eye];
            m_matModelViewProj[eye] = m_matModelView[eye] * m_matProj[srcEye];
            m_matFlippedProj[eye] = m_matProj[srcEye];
            m_matModelViewInverse[eye] = Matrix3D::MatrixInverse(m_matModelView[eye]);
            m_matModelViewInverseTranspose[eye] = m_matModelViewInverse[eye];
            m_matModelViewInverseTranspose[eye].Transpose();

            const Matrix3D invReflectedView = Matrix3D::MatrixInverse(m_matReflectedView[eye]);

            const Vertex3Ds camPos = invReflectedView.GetOrthoNormalPos();
            m_cameraPos[eye] = vec4(camPos.x, camPos.y, camPos.z, 0.f);
            m_matRotViewProj[eye] = m_matReflectedView[eye].GetRotationPart() * m_matProj[srcEye];

            const Matrix3D viewRot = invReflectedView.GetRotationPart();
            m_viewVec[eye] = viewRot * Vertex3Ds { 0.f, 0.f, 1.f };
            m_viewVec[eye].NormalizeSafe();
         }

         // Flip is a clipspace flip, applied after projection to every matrix that projects to the rendered image
         switch (m_flip)
         {
         case NONE: break;
         case FLIPX:
         {
            static constexpr Matrix3D flipx{-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            for (unsigned int eye = 0; eye < m_nEyes; eye++)
            {
               m_matModelViewProj[eye] = m_matModelViewProj[eye] * flipx;
               m_matRotViewProj[eye] = m_matRotViewProj[eye] * flipx;
               m_matFlippedProj[eye] = m_matFlippedProj[eye] * flipx;
            }
            break;
         }
         case FLIPY:
         {
            static constexpr Matrix3D flipy{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            for (unsigned int eye = 0; eye < m_nEyes; eye++)
            {
               m_matModelViewProj[eye] = m_matModelViewProj[eye] * flipy;
               m_matRotViewProj[eye] = m_matRotViewProj[eye] * flipy;
               m_matFlippedProj[eye] = m_matFlippedProj[eye] * flipy;
            }
            break;
         }
         default: assert(false); break;
         }
      }
   }

   Matrix3D m_matModel { Matrix3D::MatrixIdentity() };
   Matrix3D m_matReflection { Matrix3D::MatrixIdentity() };
   Matrix3D m_matView[2];
   Matrix3D m_matProj[2];

   mutable bool m_dirty = true;
   FlipMode m_flip = NONE;
   mutable Matrix3D m_matReflectedView[2];
   mutable Matrix3D m_matModelView[2];
   mutable Matrix3D m_matFlippedProj[2];
   mutable Matrix3D m_matModelViewInverse[2];
   mutable Matrix3D m_matModelViewInverseTranspose[2];
   mutable Matrix3D m_matModelViewProj[2];
   mutable Matrix3D m_matRotViewProj[2];
   mutable vec4 m_cameraPos[2];
   mutable Vertex3Ds m_viewVec[2];
};
