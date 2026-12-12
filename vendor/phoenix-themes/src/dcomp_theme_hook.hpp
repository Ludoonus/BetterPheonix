// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <windows.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <d3d11.h>
#include "lease.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <type_traits>

// SDK-declared dcomp.h ABI, checked against the selected Windows SDK.
// Diagnostic-only: no pixels, presentation
// acknowledgements, filesystem work, render-thread logging, or owning textures.
namespace phoenix_dcomp {
namespace detail {
using CreateDeviceFn=HRESULT(WINAPI*)(IDXGIDevice*,REFIID,void**);
using CreateDevice3Fn=HRESULT(WINAPI*)(IUnknown*,REFIID,void**);
static_assert(std::is_same_v<CreateDeviceFn,decltype(&DCompositionCreateDevice)>);
static_assert(std::is_same_v<CreateDevice3Fn,decltype(&DCompositionCreateDevice3)>);
// SDK STDMETHOD carries COM_DECLSPEC_NOTHROW on MSVC. Validate the actual SDK
// member's receiver, arguments, exact result and arity without synthesizing a
// differently annotated member-pointer type. Export ABI checks above stay exact.
template<class Method,class Interface,class... Args>
inline constexpr bool sdkCall=std::is_same_v<std::invoke_result_t<Method,Interface*,Args...>,HRESULT>;
static_assert(sdkCall<decltype(&IDCompositionDevice::Commit),IDCompositionDevice>);
static_assert(!std::is_invocable_v<decltype(&IDCompositionDevice::Commit),IDCompositionDevice*,UINT>);
static_assert(sdkCall<decltype(&IDCompositionDevice2::Commit),IDCompositionDevice2>);
static_assert(!std::is_invocable_v<decltype(&IDCompositionDevice2::Commit),IDCompositionDevice2*,UINT>);
static_assert(sdkCall<decltype(&IDCompositionSurface::BeginDraw),IDCompositionSurface,const RECT*,REFIID,void**,POINT*>);
static_assert(!std::is_invocable_v<decltype(&IDCompositionSurface::BeginDraw),IDCompositionSurface*,const RECT*,REFIID,void**,POINT*,UINT>);
static_assert(sdkCall<decltype(&IDCompositionVisual::SetContent),IDCompositionVisual,IUnknown*>);
static_assert(!std::is_invocable_v<decltype(&IDCompositionVisual::SetContent),IDCompositionVisual*>);
static_assert(sdkCall<decltype(&IDCompositionTarget::SetRoot),IDCompositionTarget,IDCompositionVisual*>);
static_assert(!std::is_invocable_v<decltype(&IDCompositionTarget::SetRoot),IDCompositionTarget*>);
inline CreateDeviceFn g_createDevice=nullptr;
inline CreateDevice3Fn g_createDevice3=nullptr;
inline SRWLOCK g_lock=SRWLOCK_INIT;
inline thread_local unsigned g_depth=0;
struct Depth { Depth(){++g_depth;} ~Depth(){--g_depth;} };
struct Counter {
    std::atomic<uint64_t> calls{0},successes{0}; std::atomic<HRESULT> last{S_FALSE};
    void record(HRESULT hr){calls.fetch_add(1);last.store(hr);if(SUCCEEDED(hr))successes.fetch_add(1);}
};
struct Entry {
    Counter result; std::atomic<int> iatState{0},kind{0}; std::atomic<DWORD> error{0};
    std::atomic<bool> originalPresent{false},targetInstalled{false},returnedTableKnown{false}; GUID requested{};
};
inline Entry g_entry1,g_entry3;
inline Counter g_commit,g_visual,g_surface,g_virtualSurface,g_surfaceFactory,g_begin,g_end,g_content,g_target,g_root,g_handle;
inline Counter g_addVisual,g_removeVisual,g_removeAllVisuals,g_fromWindow;
inline std::atomic<uint64_t> g_patches{0},g_patchFailures{0},g_capacity{0},g_missingOriginal{0};
inline std::atomic<uint32_t> g_supportedKinds{0},g_contentKinds{0};
inline std::atomic<uint64_t> g_targetObject{0},g_targetWindow{0},g_rootTarget{0},g_rootVisual{0},g_contentVisual{0},g_contentObject{0},g_beginSurface{0},g_beginObject{0};
inline GUID g_beginIID{};
struct SurfaceState : phoenix_lease::Extent {
    uint64_t id=0,beginSequence=0,endSequence=0,resourceLeaseId=0;
    UINT format=0,alpha=0,resourceWidth=0,resourceHeight=0,resourceFormat=0;
    bool active=false,rectProvided=false;RECT rect{};POINT offset{};GUID requested{};
    HRESULT beginResult=S_FALSE,endResult=S_FALSE,resourceResult=E_NOINTERFACE;
    IUnknown* resource=nullptr; // Extra reference only for the active update lease.
};
struct VisualState {uint64_t id=0,content=0;uint32_t contentKinds=0;};
struct TargetState {uint64_t id=0,root=0;HWND window=nullptr;};
struct VisualEdge {uint64_t parent=0,child=0;};
inline std::array<SurfaceState,16> g_surfaces{};inline size_t g_surfaceCount=0;
inline std::array<VisualState,64> g_visuals{};inline size_t g_visualCount=0;
inline std::array<TargetState,16> g_targets{};inline size_t g_targetCount=0;
inline std::array<VisualEdge,128> g_edges{};inline size_t g_edgeCount=0;
inline std::atomic<uint64_t> g_sequence{0},g_resourceSequence{0};
struct Hook {void** table=nullptr;size_t slot=0;void* original=nullptr;void* replacement=nullptr;};
inline std::array<Hook,256> g_hooks{};inline size_t g_hookCount=0;
inline std::array<IUnknown*,128> g_objects{};inline size_t g_objectCount=0;
// Bounded canonical references pin graph-node identity until process exit,
// preventing address-reuse aliases. Update resources have separate short leases.
inline uint64_t identify(IUnknown* value){
    if(!value)return 0;IUnknown* id=nullptr;
    if(FAILED(value->QueryInterface(__uuidof(IUnknown),reinterpret_cast<void**>(&id)))||!id)return 0;
    uint64_t result=0;bool retained=false;AcquireSRWLockExclusive(&g_lock);
    for(size_t i=0;i<g_objectCount;++i)if(g_objects[i]==id){result=i+1;break;}
    if(!result&&g_objectCount<g_objects.size()){g_objects[g_objectCount++]=id;result=g_objectCount;retained=true;}
    if(!result)g_capacity.fetch_add(1);
    ReleaseSRWLockExclusive(&g_lock);if(!retained)id->Release();return result;
}
// The following lookup helpers are called only while g_lock is held exclusively.
inline SurfaceState* surfaceState(uint64_t id){if(!id)return nullptr;for(size_t i=0;i<g_surfaceCount;++i)if(g_surfaces[i].id==id)return &g_surfaces[i];if(g_surfaceCount==g_surfaces.size()){g_capacity.fetch_add(1);return nullptr;}auto& state=g_surfaces[g_surfaceCount++];state.id=id;return &state;}
inline VisualState* visualState(uint64_t id){if(!id)return nullptr;for(size_t i=0;i<g_visualCount;++i)if(g_visuals[i].id==id)return &g_visuals[i];if(g_visualCount==g_visuals.size()){g_capacity.fetch_add(1);return nullptr;}auto& state=g_visuals[g_visualCount++];state.id=id;return &state;}
inline TargetState* targetState(uint64_t id){if(!id)return nullptr;for(size_t i=0;i<g_targetCount;++i)if(g_targets[i].id==id)return &g_targets[i];if(g_targetCount==g_targets.size()){g_capacity.fetch_add(1);return nullptr;}auto& state=g_targets[g_targetCount++];state.id=id;return &state;}
inline void surfaceSize(IUnknown* object,UINT w,UINT h){auto id=identify(object);AcquireSRWLockExclusive(&g_lock);auto state=surfaceState(id);if(state){state->resized(S_OK,w,h);}ReleaseSRWLockExclusive(&g_lock);}
inline void surfaceExtent(IUnknown* object,UINT w,UINT h,DXGI_FORMAT format,DXGI_ALPHA_MODE alpha){auto id=identify(object);AcquireSRWLockExclusive(&g_lock);auto state=surfaceState(id);if(state){state->resized(S_OK,w,h);state->format=static_cast<UINT>(format);state->alpha=static_cast<UINT>(alpha);}ReleaseSRWLockExclusive(&g_lock);}
inline void targetWindow(IDCompositionTarget* object,HWND window){auto id=identify(object);AcquireSRWLockExclusive(&g_lock);auto state=targetState(id);if(state)state->window=window;ReleaseSRWLockExclusive(&g_lock);}
inline void rootVisual(IDCompositionTarget* object,IDCompositionVisual* visual){auto id=identify(object),child=identify(visual);AcquireSRWLockExclusive(&g_lock);auto state=targetState(id);if(state)state->root=child;visualState(child);ReleaseSRWLockExclusive(&g_lock);}
inline void visualContent(IDCompositionVisual* visual,IUnknown* content,uint32_t kinds){auto id=identify(visual),child=identify(content);AcquireSRWLockExclusive(&g_lock);auto state=visualState(id);if(state){state->content=child;state->contentKinds=kinds;}if(kinds&1)surfaceState(child);ReleaseSRWLockExclusive(&g_lock);}
inline void childVisual(IDCompositionVisual* parent,IDCompositionVisual* child,bool add,bool all=false){auto id=identify(parent),childId=identify(child);AcquireSRWLockExclusive(&g_lock);visualState(id);visualState(childId);bool found=false;for(size_t i=0;i<g_edgeCount;){auto& edge=g_edges[i];if(edge.parent==id&&(all||edge.child==childId)){found=true;if(!add){edge=g_edges[--g_edgeCount];continue;}}++i;}if(add&&!found&&id&&childId){if(g_edgeCount<g_edges.size())g_edges[g_edgeCount++]={id,childId};else g_capacity.fetch_add(1);}ReleaseSRWLockExclusive(&g_lock);}
// Frame-end notification for the wallpaper/presentation owner (set by the
// renderer bootstrap; called on the render thread after EndDraw).
inline void (*g_frameEndCallback)(bool wallpaperDrawn) = nullptr;
// Pre-commit overlay: called on the render thread with the lease texture just
// before the original EndDraw, so compositors can draw on top of the frame.
inline void (*g_preEndDrawCallback)(ID3D11Texture2D*) = nullptr;

inline void recordBegin(IDCompositionSurface* self,const RECT* rectangle,REFIID requested,void** output,POINT* offset,HRESULT result){
    const auto id=identify(self);IUnknown* resource=nullptr;IUnknown* previous=nullptr;UINT width=0,height=0,format=0;HRESULT resourceResult=E_NOINTERFACE;ID3D11Texture2D* texture=nullptr;
    if(SUCCEEDED(result)&&output&&*output){auto object=reinterpret_cast<IUnknown*>(*output);object->QueryInterface(__uuidof(IUnknown),reinterpret_cast<void**>(&resource));resourceResult=object->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&texture));if(SUCCEEDED(resourceResult)&&texture){D3D11_TEXTURE2D_DESC desc{};texture->GetDesc(&desc);width=desc.Width;height=desc.Height;format=static_cast<UINT>(desc.Format);}}
    bool retained = false;
    phoenix_lease::Extent extent;
    AcquireSRWLockExclusive(&g_lock);
    if (auto state = surfaceState(id)) {
        state->beginResult = result;
        if (SUCCEEDED(result)) {
            previous = state->resource;
            state->resource = resource;
            retained = true;
            state->active = true;
            state->beginSequence = g_sequence.fetch_add(1) + 1;
            state->resourceLeaseId = resource ? g_resourceSequence.fetch_add(1) + 1 : 0;
            state->rectProvided = rectangle != nullptr;
            state->rect = rectangle ? *rectangle : RECT{};
            state->offset = offset ? *offset : POINT{};
            state->requested = requested;
            state->resourceWidth = width;
            state->resourceHeight = height;
            state->resourceFormat = format;
            state->resourceResult = resourceResult;
            extent = *state;
            g_beginSurface.store(id);
            g_beginObject.store(state->resourceLeaseId);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (previous) previous->Release();
    if (resource && !retained) resource->Release();
    if (SUCCEEDED(result)) {
        RECT update{};
        if (retained && texture && offset && extent.resolve(rectangle, update))
            phoenix_lease::BeginLease(texture, extent.width, extent.height, update, *offset);
        else
            phoenix_lease::EndLease();
    }
    if (texture) texture->Release();
}
inline void recordEnd(IDCompositionSurface* self,HRESULT result){const auto id=identify(self);IUnknown* previous=nullptr;AcquireSRWLockExclusive(&g_lock);auto state=surfaceState(id);if(state){state->endResult=result;if(SUCCEEDED(result)){state->active=false;state->endSequence=g_sequence.fetch_add(1)+1;previous=state->resource;state->resource=nullptr;}}ReleaseSRWLockExclusive(&g_lock);if(previous)previous->Release();}
inline bool install(IUnknown* self,size_t slot,void* replacement){
    if(!self||slot>=32)return false;auto table=*reinterpret_cast<void***>(self);AcquireSRWLockExclusive(&g_lock);
    for(size_t i=0;i<g_hookCount;++i)if(g_hooks[i].table==table&&g_hooks[i].slot==slot){
        bool ok=g_hooks[i].replacement==replacement&&table[slot]==replacement;
        if(!ok)g_patchFailures.fetch_add(1);ReleaseSRWLockExclusive(&g_lock);return ok;
    }
    if(g_hookCount==g_hooks.size()){g_capacity.fetch_add(1);ReleaseSRWLockExclusive(&g_lock);return false;}
    void* previous=table[slot];DWORD protection=0;
    if(!previous||previous==replacement||!VirtualProtect(&table[slot],sizeof(void*),PAGE_READWRITE,&protection)){g_patchFailures.fetch_add(1);ReleaseSRWLockExclusive(&g_lock);return false;}
    g_hooks[g_hookCount++]={table,slot,previous,replacement};table[slot]=replacement;DWORD ignored=0;VirtualProtect(&table[slot],sizeof(void*),protection,&ignored);
    g_patches.fetch_add(1);ReleaseSRWLockExclusive(&g_lock);return true;
}
template<class Fn,class Interface> Fn original(Interface* self,size_t slot){
    auto table=*reinterpret_cast<void***>(self);void* fn=nullptr;AcquireSRWLockShared(&g_lock);
    for(size_t i=0;i<g_hookCount;++i)if(g_hooks[i].table==table&&g_hooks[i].slot==slot){fn=g_hooks[i].original;break;}
    ReleaseSRWLockShared(&g_lock);if(!fn)g_missingOriginal.fetch_add(1);return reinterpret_cast<Fn>(fn);
}
inline bool knownTable(IUnknown* self){auto table=*reinterpret_cast<void***>(self);bool found=false;AcquireSRWLockShared(&g_lock);for(size_t i=0;i<g_hookCount;++i)if(g_hooks[i].table==table)found=true;ReleaseSRWLockShared(&g_lock);return found;}
inline void probeSurface(IUnknown*);
inline void probeVisual(IUnknown*);
inline void probeKnownSurface(IDCompositionSurface*);
inline void probeKnownVisual(IDCompositionVisual*);
inline void probeTarget(IDCompositionTarget*);
inline void probeSurfaceFactory(IDCompositionSurfaceFactory*);
template<class I> HRESULT STDMETHODCALLTYPE commit(I* self){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*);auto fn=original<Fn>(self,3);if(!fn)return E_FAIL;if(g_depth)return fn(self);Depth guard;auto hr=fn(self);g_commit.record(hr);return hr;}
template<class I,size_t Slot,class V> HRESULT STDMETHODCALLTYPE createVisual(I* self,V** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,V**);auto fn=original<Fn>(self,Slot);if(!fn)return E_FAIL;if(g_depth)return fn(self,out);Depth guard;auto hr=fn(self,out);g_visual.record(hr);if(SUCCEEDED(hr)&&out&&*out)probeKnownVisual(*out);return hr;}
template<class I> HRESULT STDMETHODCALLTYPE createSurface(I* self,UINT w,UINT h,DXGI_FORMAT f,DXGI_ALPHA_MODE a,IDCompositionSurface** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,UINT,UINT,DXGI_FORMAT,DXGI_ALPHA_MODE,IDCompositionSurface**);auto fn=original<Fn>(self,8);if(!fn)return E_FAIL;if(g_depth)return fn(self,w,h,f,a,out);Depth guard;auto hr=fn(self,w,h,f,a,out);g_surface.record(hr);if(SUCCEEDED(hr)&&out&&*out){surfaceExtent(*out,w,h,f,a);probeKnownSurface(*out);}return hr;}
template<class I> HRESULT STDMETHODCALLTYPE createVirtualSurface(I* self,UINT w,UINT h,DXGI_FORMAT f,DXGI_ALPHA_MODE a,IDCompositionVirtualSurface** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,UINT,UINT,DXGI_FORMAT,DXGI_ALPHA_MODE,IDCompositionVirtualSurface**);auto fn=original<Fn>(self,9);if(!fn)return E_FAIL;if(g_depth)return fn(self,w,h,f,a,out);Depth guard;auto hr=fn(self,w,h,f,a,out);g_virtualSurface.record(hr);if(SUCCEEDED(hr)&&out&&*out){surfaceExtent(*out,w,h,f,a);probeKnownSurface(*out);}return hr;}
template<class I,size_t Slot> HRESULT STDMETHODCALLTYPE createTarget(I* self,HWND window,BOOL topmost,IDCompositionTarget** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,HWND,BOOL,IDCompositionTarget**);auto fn=original<Fn>(self,Slot);if(!fn)return E_FAIL;if(g_depth)return fn(self,window,topmost,out);Depth guard;auto hr=fn(self,window,topmost,out);g_target.record(hr);if(SUCCEEDED(hr)&&out&&*out){probeTarget(*out);targetWindow(*out,window);g_targetObject.store(identify(*out));g_targetWindow.store(reinterpret_cast<uintptr_t>(window));}return hr;}
template<class I,size_t Slot> HRESULT STDMETHODCALLTYPE surfaceFromHandle(I* self,HANDLE handle,IUnknown** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,HANDLE,IUnknown**);auto fn=original<Fn>(self,Slot);if(!fn)return E_FAIL;if(g_depth)return fn(self,handle,out);Depth guard;auto hr=fn(self,handle,out);g_handle.record(hr);if(SUCCEEDED(hr)&&out&&*out)probeSurface(*out);return hr;}
inline HRESULT STDMETHODCALLTYPE beginDraw(IDCompositionSurface* self,const RECT* rect,REFIID iid,void** out,POINT* offset){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionSurface*,const RECT*,REFIID,void**,POINT*);auto fn=original<Fn>(self,3);if(!fn)return E_FAIL;if(g_depth)return fn(self,rect,iid,out,offset);Depth guard;auto hr=fn(self,rect,iid,out,offset);g_begin.record(hr);AcquireSRWLockExclusive(&g_lock);g_beginIID=iid;ReleaseSRWLockExclusive(&g_lock);recordBegin(self,rect,iid,out,offset,hr);return hr;}
inline HRESULT STDMETHODCALLTYPE endDraw(IDCompositionSurface* self){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionSurface*);auto fn=original<Fn>(self,4);if(!fn)return E_FAIL;if(g_depth)return fn(self);Depth guard;if(g_preEndDrawCallback){const auto lease=phoenix_lease::Get();if(lease.active&&lease.resource)g_preEndDrawCallback(lease.resource);}auto hr=fn(self);g_end.record(hr);const bool drawn=phoenix_lease::Get().wallpaperDrawn;recordEnd(self,hr);phoenix_lease::EndLease();if(SUCCEEDED(hr)&&g_frameEndCallback)g_frameEndCallback(drawn);return hr;}
// IUnknown occupies 0–2. IDCompositionSurface ends with Scroll at 7.
inline constexpr size_t kVirtualResize = 8;
inline HRESULT STDMETHODCALLTYPE resizeVirtual(IDCompositionVirtualSurface* self,UINT width,UINT height){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionVirtualSurface*,UINT,UINT);auto fn=original<Fn>(self,kVirtualResize);if(!fn)return E_FAIL;if(g_depth)return fn(self,width,height);Depth guard;auto hr=fn(self,width,height);if(SUCCEEDED(hr))surfaceSize(self,width,height);return hr;}
inline HRESULT STDMETHODCALLTYPE setContent(IDCompositionVisual* self,IUnknown* content){
    using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionVisual*,IUnknown*);auto fn=original<Fn>(self,15);if(!fn)return E_FAIL;if(g_depth)return fn(self,content);Depth guard;auto hr=fn(self,content);g_content.record(hr);
    if(SUCCEEDED(hr)){uint32_t kinds=0;g_contentVisual.store(identify(self));g_contentObject.store(identify(content));if(content){
        IDCompositionSurface* surface=nullptr;if(SUCCEEDED(content->QueryInterface(__uuidof(IDCompositionSurface),reinterpret_cast<void**>(&surface)))&&surface){kinds|=1;probeKnownSurface(surface);surface->Release();}
        IDXGISwapChain* chain=nullptr;if(SUCCEEDED(content->QueryInterface(__uuidof(IDXGISwapChain),reinterpret_cast<void**>(&chain)))&&chain){kinds|=2;chain->Release();}
        IDXGISwapChain1* chain1=nullptr;if(SUCCEEDED(content->QueryInterface(__uuidof(IDXGISwapChain1),reinterpret_cast<void**>(&chain1)))&&chain1){kinds|=4;chain1->Release();}
    }g_contentKinds.fetch_or(kinds);visualContent(self,content,kinds);}return hr;
}
inline HRESULT STDMETHODCALLTYPE setRoot(IDCompositionTarget* self,IDCompositionVisual* visual){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionTarget*,IDCompositionVisual*);auto fn=original<Fn>(self,3);if(!fn)return E_FAIL;if(g_depth)return fn(self,visual);Depth guard;auto hr=fn(self,visual);g_root.record(hr);if(SUCCEEDED(hr)){g_rootTarget.store(identify(self));g_rootVisual.store(identify(visual));rootVisual(self,visual);if(visual)probeKnownVisual(visual);}return hr;}
inline HRESULT STDMETHODCALLTYPE addVisual(IDCompositionVisual* self,IDCompositionVisual* child,BOOL above,IDCompositionVisual* reference){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionVisual*,IDCompositionVisual*,BOOL,IDCompositionVisual*);auto fn=original<Fn>(self,16);if(!fn)return E_FAIL;if(g_depth)return fn(self,child,above,reference);Depth guard;auto hr=fn(self,child,above,reference);g_addVisual.record(hr);if(SUCCEEDED(hr)){childVisual(self,child,true);if(child)probeKnownVisual(child);}return hr;}
inline HRESULT STDMETHODCALLTYPE removeVisual(IDCompositionVisual* self,IDCompositionVisual* child){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionVisual*,IDCompositionVisual*);auto fn=original<Fn>(self,17);if(!fn)return E_FAIL;if(g_depth)return fn(self,child);Depth guard;auto hr=fn(self,child);g_removeVisual.record(hr);if(SUCCEEDED(hr))childVisual(self,child,false);return hr;}
inline HRESULT STDMETHODCALLTYPE removeAllVisuals(IDCompositionVisual* self){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionVisual*);auto fn=original<Fn>(self,18);if(!fn)return E_FAIL;if(g_depth)return fn(self);Depth guard;auto hr=fn(self);g_removeAllVisuals.record(hr);if(SUCCEEDED(hr))childVisual(self,nullptr,false,true);return hr;}
inline HRESULT STDMETHODCALLTYPE createSurfaceFactory(IDCompositionDevice2* self,IUnknown* rendering,IDCompositionSurfaceFactory** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionDevice2*,IUnknown*,IDCompositionSurfaceFactory**);auto fn=original<Fn>(self,7);if(!fn)return E_FAIL;if(g_depth)return fn(self,rendering,out);Depth guard;auto hr=fn(self,rendering,out);g_surfaceFactory.record(hr);if(SUCCEEDED(hr)&&out&&*out)probeSurfaceFactory(*out);return hr;}
template<bool Virtual> HRESULT STDMETHODCALLTYPE factorySurface(IDCompositionSurfaceFactory* self,UINT w,UINT h,DXGI_FORMAT f,DXGI_ALPHA_MODE a,std::conditional_t<Virtual,IDCompositionVirtualSurface,IDCompositionSurface>** out){using S=std::conditional_t<Virtual,IDCompositionVirtualSurface,IDCompositionSurface>;using Fn=HRESULT(STDMETHODCALLTYPE*)(IDCompositionSurfaceFactory*,UINT,UINT,DXGI_FORMAT,DXGI_ALPHA_MODE,S**);auto fn=original<Fn>(self,Virtual?4:3);if(!fn)return E_FAIL;if(g_depth)return fn(self,w,h,f,a,out);Depth guard;auto hr=fn(self,w,h,f,a,out);(Virtual?g_virtualSurface:g_surface).record(hr);if(SUCCEEDED(hr)&&out&&*out){surfaceExtent(*out,w,h,f,a);probeKnownSurface(*out);}return hr;}
template<class I,size_t Slot> HRESULT STDMETHODCALLTYPE surfaceFromWindow(I* self,HWND window,IUnknown** out){using Fn=HRESULT(STDMETHODCALLTYPE*)(I*,HWND,IUnknown**);auto fn=original<Fn>(self,Slot);if(!fn)return E_FAIL;if(g_depth)return fn(self,window,out);Depth guard;auto hr=fn(self,window,out);g_fromWindow.record(hr);if(SUCCEEDED(hr)&&out&&*out)probeSurface(*out);return hr;}

inline void installSurface(IDCompositionSurface* value){install(value,3,reinterpret_cast<void*>(&beginDraw));install(value,4,reinterpret_cast<void*>(&endDraw));IDCompositionVirtualSurface* virtualSurface=nullptr;if(SUCCEEDED(value->QueryInterface(__uuidof(IDCompositionVirtualSurface),reinterpret_cast<void**>(&virtualSurface)))&&virtualSurface){install(virtualSurface,kVirtualResize,reinterpret_cast<void*>(&resizeVirtual));virtualSurface->Release();}}
inline void installVisual(IDCompositionVisual* value){install(value,15,reinterpret_cast<void*>(&setContent));install(value,16,reinterpret_cast<void*>(&addVisual));install(value,17,reinterpret_cast<void*>(&removeVisual));install(value,18,reinterpret_cast<void*>(&removeAllVisuals));}
inline void probeSurface(IUnknown* object){IDCompositionSurface* value=nullptr;if(object&&SUCCEEDED(object->QueryInterface(__uuidof(IDCompositionSurface),reinterpret_cast<void**>(&value)))&&value){installSurface(value);value->Release();}}
inline void probeKnownSurface(IDCompositionSurface* value){if(value){installSurface(value);probeSurface(value);}}
inline void probeVisual(IUnknown* object){IDCompositionVisual* value=nullptr;if(object&&SUCCEEDED(object->QueryInterface(__uuidof(IDCompositionVisual),reinterpret_cast<void**>(&value)))&&value){installVisual(value);value->Release();}}
inline void probeKnownVisual(IDCompositionVisual* value){if(value){installVisual(value);probeVisual(value);}}
inline void probeTarget(IDCompositionTarget* value){if(value)install(value,3,reinterpret_cast<void*>(&setRoot));}
inline void probeSurfaceFactory(IDCompositionSurfaceFactory* value){if(value){install(value,3,reinterpret_cast<void*>(&factorySurface<false>));install(value,4,reinterpret_cast<void*>(&factorySurface<true>));}}
inline void probeLegacy(IDCompositionDevice* value){
    install(value,3,reinterpret_cast<void*>(&commit<IDCompositionDevice>));install(value,6,reinterpret_cast<void*>(&createTarget<IDCompositionDevice,6>));
    install(value,7,reinterpret_cast<void*>(&createVisual<IDCompositionDevice,7,IDCompositionVisual>));install(value,8,reinterpret_cast<void*>(&createSurface<IDCompositionDevice>));
    install(value,9,reinterpret_cast<void*>(&createVirtualSurface<IDCompositionDevice>));install(value,10,reinterpret_cast<void*>(&surfaceFromHandle<IDCompositionDevice,10>));
    install(value,11,reinterpret_cast<void*>(&surfaceFromWindow<IDCompositionDevice,11>));
}
inline void probeModern(IDCompositionDevice2* value){install(value,3,reinterpret_cast<void*>(&commit<IDCompositionDevice2>));install(value,6,reinterpret_cast<void*>(&createVisual<IDCompositionDevice2,6,IDCompositionVisual2>));install(value,7,reinterpret_cast<void*>(&createSurfaceFactory));install(value,8,reinterpret_cast<void*>(&createSurface<IDCompositionDevice2>));install(value,9,reinterpret_cast<void*>(&createVirtualSurface<IDCompositionDevice2>));}
inline void probeDesktop(IDCompositionDesktopDevice* value){probeModern(value);install(value,24,reinterpret_cast<void*>(&createTarget<IDCompositionDesktopDevice,24>));install(value,25,reinterpret_cast<void*>(&surfaceFromHandle<IDCompositionDesktopDevice,25>));install(value,26,reinterpret_cast<void*>(&surfaceFromWindow<IDCompositionDesktopDevice,26>));}
inline int kind(REFIID iid){
    if(IsEqualIID(iid,__uuidof(IDCompositionDevice)))return 1;
    if(IsEqualIID(iid,__uuidof(IDCompositionDevice2)))return 2;
    if(IsEqualIID(iid,__uuidof(IDCompositionDevice3)))return 3;
    if(IsEqualIID(iid,__uuidof(IDCompositionDesktopDevice)))return 4;
    return 0;
}
inline void probeDevice(IUnknown* object,REFIID iid){
    // Exact requested IID decides the original view's supported ABI.
    int requested=kind(iid);
    if(requested==1)probeLegacy(reinterpret_cast<IDCompositionDevice*>(object));
    else if(requested>=2)probeModern(reinterpret_cast<IDCompositionDevice2*>(object));
    if(requested==4)probeDesktop(reinterpret_cast<IDCompositionDesktopDevice*>(object));
    IDCompositionDevice* legacy=nullptr;
    if(SUCCEEDED(object->QueryInterface(__uuidof(IDCompositionDevice),reinterpret_cast<void**>(&legacy)))&&legacy){g_supportedKinds.fetch_or(1);probeLegacy(legacy);legacy->Release();}
    IDCompositionDevice2* modern=nullptr;
    if(SUCCEEDED(object->QueryInterface(__uuidof(IDCompositionDevice2),reinterpret_cast<void**>(&modern)))&&modern){g_supportedKinds.fetch_or(2);probeModern(modern);modern->Release();}
    IDCompositionDesktopDevice* desktop=nullptr;
    if(SUCCEEDED(object->QueryInterface(__uuidof(IDCompositionDesktopDevice),reinterpret_cast<void**>(&desktop)))&&desktop){g_supportedKinds.fetch_or(8);probeDesktop(desktop);desktop->Release();}
}
inline void returned(Entry& value,REFIID iid,void** out,HRESULT hr){value.result.record(hr);value.kind.store(kind(iid));AcquireSRWLockExclusive(&g_lock);value.requested=iid;ReleaseSRWLockExclusive(&g_lock);if(SUCCEEDED(hr)&&out&&*out){auto object=reinterpret_cast<IUnknown*>(*out);probeDevice(object,iid);value.returnedTableKnown.store(knownTable(object));}}
inline HRESULT WINAPI createDevice(IDXGIDevice* rendering,REFIID iid,void** out){if(!g_createDevice){returned(g_entry1,iid,nullptr,E_FAIL);return E_FAIL;}if(g_depth)return g_createDevice(rendering,iid,out);Depth guard;auto hr=g_createDevice(rendering,iid,out);returned(g_entry1,iid,out,hr);return hr;}
inline HRESULT WINAPI createDevice3(IUnknown* rendering,REFIID iid,void** out){if(!g_createDevice3){returned(g_entry3,iid,nullptr,E_FAIL);return E_FAIL;}if(g_depth)return g_createDevice3(rendering,iid,out);Depth guard;auto hr=g_createDevice3(rendering,iid,out);returned(g_entry3,iid,out,hr);return hr;}
inline std::string guid(const GUID& value){char text[40]{};snprintf(text,sizeof(text),"%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",static_cast<unsigned long>(value.Data1),static_cast<unsigned>(value.Data2),static_cast<unsigned>(value.Data3),static_cast<unsigned>(value.Data4[0]),static_cast<unsigned>(value.Data4[1]),static_cast<unsigned>(value.Data4[2]),static_cast<unsigned>(value.Data4[3]),static_cast<unsigned>(value.Data4[4]),static_cast<unsigned>(value.Data4[5]),static_cast<unsigned>(value.Data4[6]),static_cast<unsigned>(value.Data4[7]));return text;}
inline std::string counter(const Counter& value){return "{\"calls\":"+std::to_string(value.calls.load())+",\"successes\":"+std::to_string(value.successes.load())+",\"lastHRESULT\":"+std::to_string(static_cast<unsigned long>(value.last.load()))+"}";}
inline std::string entry(const Entry& value,const GUID& iid){return "{\"result\":"+counter(value.result)+",\"iatState\":"+std::to_string(value.iatState.load())+",\"iatError\":"+std::to_string(value.error.load())+",\"targetInstalled\":"+(value.targetInstalled.load()?"true":"false")+",\"requestedIID\":\""+guid(iid)+"\",\"requestedKind\":"+std::to_string(value.kind.load())+",\"returnedTableKnown\":"+(value.returnedTableKnown.load()?"true":"false")+"}";}
inline std::string graphJson(){
    std::array<SurfaceState,16> surfaces{};std::array<VisualState,64> visuals{};std::array<TargetState,16> targets{};std::array<VisualEdge,128> edges{};
    size_t surfaceCount=0,visualCount=0,targetCount=0,edgeCount=0,objectCount=0;
    AcquireSRWLockShared(&g_lock);surfaces=g_surfaces;visuals=g_visuals;targets=g_targets;edges=g_edges;surfaceCount=g_surfaceCount;visualCount=g_visualCount;targetCount=g_targetCount;edgeCount=g_edgeCount;objectCount=g_objectCount;ReleaseSRWLockShared(&g_lock);
    std::string json="{\"identityLifetime\":\"bounded-retained-until-process-exit\",\"updateResourceLifetime\":\"successful-BeginDraw-to-successful-EndDraw\",\"objectCount\":"+std::to_string(objectCount)+",\"objectCapacity\":128,\"incomplete\":"+(g_capacity.load()?"true":"false")+",\"targets\":[";
    for(size_t i=0;i<targetCount;++i){if(i)json+=',';const auto& state=targets[i];json+="{\"id\":"+std::to_string(state.id)+",\"window\":"+std::to_string(reinterpret_cast<uintptr_t>(state.window))+",\"root\":"+std::to_string(state.root)+"}";}
    json+="],\"visuals\":[";
    for(size_t i=0;i<visualCount;++i){if(i)json+=',';const auto& state=visuals[i];json+="{\"id\":"+std::to_string(state.id)+",\"content\":"+std::to_string(state.content)+",\"contentKinds\":"+std::to_string(state.contentKinds)+"}";}
    json+="],\"children\":[";
    for(size_t i=0;i<edgeCount;++i){if(i)json+=',';json+="{\"parent\":"+std::to_string(edges[i].parent)+",\"child\":"+std::to_string(edges[i].child)+"}";}
    json+="],\"surfaces\":[";
    for(size_t i=0;i<surfaceCount;++i){if(i)json+=',';const auto& state=surfaces[i];
        json+="{\"id\":"+std::to_string(state.id)+",\"width\":"+std::to_string(state.width)+",\"height\":"+std::to_string(state.height)+",\"format\":"+std::to_string(state.format)+",\"alphaMode\":"+std::to_string(state.alpha)+",\"extentKnown\":"+(state.extentKnown?"true":"false")+",\"active\":"+(state.active?"true":"false")+
            ",\"beginSequence\":"+std::to_string(state.beginSequence)+",\"endSequence\":"+std::to_string(state.endSequence)+",\"beginHRESULT\":"+std::to_string(static_cast<unsigned long>(state.beginResult))+",\"endHRESULT\":"+std::to_string(static_cast<unsigned long>(state.endResult))+
            ",\"requestedIID\":\""+guid(state.requested)+"\",\"rectProvided\":"+(state.rectProvided?"true":"false")+",\"updateRect\":["+std::to_string(state.rect.left)+","+std::to_string(state.rect.top)+","+std::to_string(state.rect.right)+","+std::to_string(state.rect.bottom)+"],\"updateOffset\":["+std::to_string(state.offset.x)+","+std::to_string(state.offset.y)+"]"+
            ",\"resource\":{\"leaseId\":"+std::to_string(state.resourceLeaseId)+",\"width\":"+std::to_string(state.resourceWidth)+",\"height\":"+std::to_string(state.resourceHeight)+",\"format\":"+std::to_string(state.resourceFormat)+",\"queryHRESULT\":"+std::to_string(static_cast<unsigned long>(state.resourceResult))+",\"retained\":"+(state.resource?"true":"false")+"}}";
    }
    return json+"]}";
}
}
inline void* GetCreateDeviceHookPtr(){return reinterpret_cast<void*>(&detail::createDevice);}
inline void** GetCreateDeviceOrigSlot(){return reinterpret_cast<void**>(&detail::g_createDevice);}
inline void* GetCreateDevice3HookPtr(){return reinterpret_cast<void*>(&detail::createDevice3);}
inline void** GetCreateDevice3OrigSlot(){return reinterpret_cast<void**>(&detail::g_createDevice3);}
// Renderer bootstrap registers this once; the EndDraw hook calls it on the render thread.
inline void SetFrameEndCallback(void (*fn)(bool)) { detail::g_frameEndCallback = fn; }
// Renderer bootstrap registers this once; the EndDraw hook calls it with the
// lease texture before the original EndDraw commits the frame.
inline void SetPreEndDrawCallback(void (*fn)(ID3D11Texture2D*)) { detail::g_preEndDrawCallback = fn; }
inline void RecordIatPatch(unsigned version,bool patched,DWORD error,bool originalPresent,bool installedTarget){auto& value=version==3?detail::g_entry3:detail::g_entry1;value.error.store(error);value.originalPresent.store(originalPresent);value.targetInstalled.store(installedTarget);value.iatState.store(patched?1:-1);}
// Watcher only: hooks never format JSON or perform IO.
inline std::string DiagnosticsJson(){
    GUID first{},third{},begin{};AcquireSRWLockShared(&detail::g_lock);first=detail::g_entry1.requested;third=detail::g_entry3.requested;begin=detail::g_beginIID;ReleaseSRWLockShared(&detail::g_lock);
    return "{\"schemaVersion\":1,\"diagnosticOnly\":true,\"modernSurfaceHooks\":true,\"compositionTextureHooked\":false,\"createDevice\":"+detail::entry(detail::g_entry1,first)+",\"createDevice3\":"+detail::entry(detail::g_entry3,third)+
        ",\"supportedDeviceKinds\":"+std::to_string(detail::g_supportedKinds.load())+",\"patches\":"+std::to_string(detail::g_patches.load())+",\"patchFailures\":"+std::to_string(detail::g_patchFailures.load())+",\"capacityExceeded\":"+std::to_string(detail::g_capacity.load())+",\"missingOriginal\":"+std::to_string(detail::g_missingOriginal.load())+
        ",\"commit\":"+detail::counter(detail::g_commit)+",\"createVisual\":"+detail::counter(detail::g_visual)+",\"createSurface\":"+detail::counter(detail::g_surface)+",\"createVirtualSurface\":"+detail::counter(detail::g_virtualSurface)+",\"createSurfaceFactory\":"+detail::counter(detail::g_surfaceFactory)+",\"beginDraw\":"+detail::counter(detail::g_begin)+",\"endDraw\":"+detail::counter(detail::g_end)+",\"setContent\":"+detail::counter(detail::g_content)+",\"createTargetForHwnd\":"+detail::counter(detail::g_target)+",\"setRoot\":"+detail::counter(detail::g_root)+",\"surfaceFromHandle\":"+detail::counter(detail::g_handle)+",\"surfaceFromHwnd\":"+detail::counter(detail::g_fromWindow)+",\"addVisual\":"+detail::counter(detail::g_addVisual)+",\"removeVisual\":"+detail::counter(detail::g_removeVisual)+",\"removeAllVisuals\":"+detail::counter(detail::g_removeAllVisuals)+
        ",\"lastTarget\":"+std::to_string(detail::g_targetObject.load())+",\"lastTargetWindow\":"+std::to_string(detail::g_targetWindow.load())+",\"lastRootTarget\":"+std::to_string(detail::g_rootTarget.load())+",\"lastRootVisual\":"+std::to_string(detail::g_rootVisual.load())+",\"lastContentVisual\":"+std::to_string(detail::g_contentVisual.load())+",\"lastContentObject\":"+std::to_string(detail::g_contentObject.load())+",\"contentKinds\":"+std::to_string(detail::g_contentKinds.load())+
        ",\"lastBeginSurface\":"+std::to_string(detail::g_beginSurface.load())+",\"lastBeginObject\":"+std::to_string(detail::g_beginObject.load())+",\"lastBeginIID\":\""+detail::guid(begin)+"\",\"graph\":"+detail::graphJson()+"}";
}
}
