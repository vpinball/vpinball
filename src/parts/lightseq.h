// license:GPLv3+

// Definition of the LightSeq class

#pragma once

#include "core/resourceid.h"
#include "parts/pintable.h"
#include "renderer/Renderable.h"
#include "utils/eventproxy.h"

class LightSeqData final
{
public:
   Vertex2D      m_v;          // UI position
   Vertex2D      m_vCenter;    // Center position used to compute light animations
   string        m_collection; // Name of the collection to animate
   int           m_updateinterval;
};

struct LightSeqQueueData
{
   SequencerState Animation;
   int            TailLength;
   int            Repeat;
   int            Pause;
   int            UpdateRate;
};

struct LightSeqQueue
{
   int               Head;
   int               Tail;
   LightSeqQueueData Data[LIGHTSEQQUEUESIZE];
};

enum
{
   eSeqNull,
   eSeqBlink,
   eSeqRandom,
   eSeqLine,
   eSeqCircle,
   eSeqRadar
};

struct _tracer
{
   int   type;         // type of tracer processing required
   int   delay;
   int   length;
   int   frameCount;
   float x;            // current grid coordinates
   float stepX;        // step to next grid coordinate for the next frame
   float processStepX; // step to next grid coordinate for processing this frame
   float y;
   float stepY;
   float processStepY;
   float radius;
   float stepRadius;
   bool  processRadiusNeg;
   float angle;
   float stepAngle;
};

class LightSeq :
   public CComObjectRootEx<CComSingleThreadModel>,
   public IDispatchImpl<ILightSeq, &IID_ILightSeq, &LIBID_VPinballLib>,
   //public ISupportErrorInfo,
   //public CComObjectRoot,
   public CComCoClass<LightSeq, &CLSID_LightSeq>,
   public IConnectionPointContainerImpl<LightSeq>,
   public IProvideClassInfo2Impl<&CLSID_LightSeq, &DIID_ILightSeqEvents, &LIBID_VPinballLib>,
   public EventProxy<LightSeq, &DIID_ILightSeqEvents>,
   public IEditable,
   public IScriptable,
   public IFireEvents,
   //public Hitable, // FIXME implement UI picking
   public IRenderable,
   public IPerPropertyBrowsing // Ability to fill in dropdown(s) in property browser
{
public:
#ifdef VPX_MANUAL_SCRIPT_DISPATCH
   STDMETHOD(GetIDsOfNames)(REFIID /*riid*/, LPOLESTR* rgszNames, UINT cNames, LCID lcid,DISPID* rgDispId);
   STDMETHOD(Invoke)(DISPID dispIdMember, REFIID /*riid*/, LCID lcid, WORD wFlags, DISPPARAMS* pDispParams, VARIANT* pVarResult, EXCEPINFO* pExcepInfo, UINT* puArgErr);
   STDMETHOD(GetDocumentation)(MEMBERID index, BSTR *pBstrName, BSTR *pBstrDocString, DWORD *pdwHelpContext, BSTR *pBstrHelpFile);
   HRESULT FireDispID(const DISPID dispid, DISPPARAMS * const pdispparams) final;
#endif
   LightSeq() { }
   ~LightSeq() { }

   //HRESULT Init(PinTable * const ptable, const float x, const float y);

   BEGIN_COM_MAP(LightSeq)
      COM_INTERFACE_ENTRY(IDispatch)
      COM_INTERFACE_ENTRY(ILightSeq)
      COM_INTERFACE_ENTRY_IMPL(IConnectionPointContainer)
      COM_INTERFACE_ENTRY(IProvideClassInfo)
      COM_INTERFACE_ENTRY(IProvideClassInfo2)
      COM_INTERFACE_ENTRY(IPerPropertyBrowsing)
      //COM_INTERFACE_ENTRY(ISupportErrorInfo)
   END_COM_MAP()

   BEGIN_CONNECTION_POINT_MAP(LightSeq)
      CONNECTION_POINT_ENTRY(DIID_ILightSeqEvents)
   END_CONNECTION_POINT_MAP()

   void Translate(const Vertex2D &offset) final;
   // Multi-object manipulation
   Vertex2D GetCenter() const final;

   void WriteRegDefaults() final;

   STANDARD_EDITABLE_DECLARES_NO_HITABLE(LightSeq, eItemLightSeq, LIGHTSEQ)

   //DECLARE_NOT_AGGREGATABLE(LightSeq)
   // Remove the comment from the line above if you don't want your object to
   // support aggregation.

   DECLARE_REGISTRY_RESOURCEID(IDR_LIGHT_SEQ)
   // ISupportsErrorInfo
   STDMETHOD(InterfaceSupportsErrorInfo)(REFIID riid);

private:
   uint32_t       m_timeNextUpdate = 0;
   float          m_GridXCenter = 0.f;
   float          m_GridYCenter = 0.f;
   int            m_lightSeqGridHeight = 0;
   int            m_lightSeqGridWidth = 0;
   int            m_GridXCenterAdjust = 0;
   int            m_GridYCenterAdjust = 0;
   _tracer        m_th1 = {}, m_th2 = {}, m_tt1 = {}, m_tt2 = {};
   Collection     *m_pcollection = nullptr;
   short          *m_pgridData = nullptr;
   LightSeqQueue  m_queue = {};
   SequencerState m_playAnimation = {};
   int            m_tailLength = 0;
   int            m_pauseValue = 0;
   int            m_replayCount = 0;
   int            m_updateRate = 1;
   bool           m_playInProgress = false;
   bool           m_pauseInProgress = false;

   // ILightSeq
public:
   STDMETHOD(get_Collection)(/*[out, retval]*/ BSTR *pVal);
   STDMETHOD(put_Collection)(/*[in]*/ BSTR newVal);
   STDMETHOD(get_CenterX)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_CenterX)(/*[in]*/ float newVal);
   STDMETHOD(get_CenterY)(/*[out, retval]*/ float *pVal);
   STDMETHOD(put_CenterY)(/*[in]*/ float newVal);
   STDMETHOD(get_UpdateInterval)(/*[out, retval]*/ LONG *pVal);
   STDMETHOD(put_UpdateInterval)(/*[in]*/ LONG newVal);
   // methods
   STDMETHOD(Play)(/*[in]*/ SequencerState Animation, /*[in]*/ LONG TailLength, /*[in]*/ LONG Repeat, /*[in]*/ LONG Pause);
   STDMETHOD(StopPlay)();

   float    GetX() const { return m_d.m_vCenter.x; }
   void     SetX(const float value)
   {
       const float maxX = (m_ptable != nullptr) ? (m_ptable->m_right - m_ptable->m_left) : (float)EDITOR_BG_WIDTH;
       if ((value < 0.f) || (value >= maxX))
           return;

       m_d.m_vCenter.x = value;
       // set the center point of the grid for effects which start from the center
       m_GridXCenter = floorf(m_d.m_vCenter.x * (float)(1.0 / LIGHTSEQGRIDSCALE));
       m_GridXCenterAdjust = abs(m_lightSeqGridWidth / 2 - (int)m_GridXCenter);
   }
   float    GetY() const { return m_d.m_vCenter.y; }
   void     SetY(const float value)
   {
       const float maxY = (m_ptable != nullptr) ? (m_ptable->m_bottom - m_ptable->m_top) : (float)(2 * EDITOR_BG_WIDTH);
       if ((value < 0.f) || (value >= maxY))
           return;

       m_d.m_vCenter.y = value;
       // set the center point of the grid for effects which start from the center
       m_GridYCenter = floorf(m_d.m_vCenter.y * (float)(1.0 / LIGHTSEQGRIDSCALE));
       m_GridYCenterAdjust = abs(m_lightSeqGridHeight / 2 - (int)m_GridYCenter);
   }

   int      GetUpdateInterval() const { return m_d.m_updateinterval; }
   void     SetUpdateInterval(const int value) { m_d.m_updateinterval = max(1, value); }

   LightSeqData m_d;

private:
   void     SetupTracers(const SequencerState Animation, int TailLength, int Repeat, int Pause);
   bool     ProcessTracer(_tracer * const pTracer, const LightState State);
   void     SetAllLightsToState(const LightState State);
   void     SetElementToState(const int index, const LightState State);
   LightState GetElementState(const int index) const;
   bool     VerifyAndSetGridElement(const int x, const int y, const LightState State);
};
