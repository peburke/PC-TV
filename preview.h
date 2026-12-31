#pragma once
#include "vsr.h"
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#pragma comment(lib,"d3dcompiler.lib")

// The DirectShow thread only copies the newest decoded image. Direct3D, NGX,
// swap chain resizing and presentation all run on the window thread.
struct Preview : capture::Tap {
 Preview():Tap(false){}
 HWND surface=nullptr;
 bool planar=false;
 bool active=false,flip=false,waiting=false;
 int width=0,height=0,actual=-1,frames=0,fps=0;
 ULONGLONG since=0;
 mutex gate;
 vector<BYTE> next,current;
 ComPtr<ID3D11Device> dev;
 ComPtr<ID3D11DeviceContext> ctx;
 ComPtr<IDXGISwapChain> chain;
 ComPtr<ID3D11VertexShader> vertex;
 ComPtr<ID3D11PixelShader> convert,copy,sharpen;
 ComPtr<ID3D11SamplerState> sampler;
 ComPtr<ID3D11RenderTargetView> screen;
 struct Texture {
  ComPtr<ID3D11Texture2D> image;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11RenderTargetView> target;
 } raw,rgb,enhanced,letterbox;
 Vsr vsr;
 bool attempted=false;
 unsigned sw=0,sh=0,ow=0,oh=0;
 HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample* sample) override{
  BYTE* p=nullptr;
  if(FAILED(sample->GetPointer(&p)) || sample->GetActualDataLength()<(planar?width*height*3/2:width*height*4))return S_OK;
  lock_guard<mutex> guard(gate);
  memcpy(next.data(),p,next.size());
  if(!waiting)waiting=PostMessage(win,WM_APP+2,0,0)!=0;
  return S_OK;
 }
 HRESULT connectVideo(ICaptureGraphBuilder2* builder,IBaseFilter* source){
  const CLSID cls={0xc1f400a0,0x3f08,0x11d3,{0x9f,0x0b,0,0x60,8,3,0x9e,0x37}};
  ComPtr<IBaseFilter> filter,sink;
  ComPtr<capture::Grabber> grab;
  CHECK(CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&filter)))
  CHECK(filter.As(&grab))
  AM_MEDIA_TYPE type{};
  auto fmt=pixelName(pixelType);
  planar=fmt==L"NV12" || fmt==L"I420" || fmt==L"IYUV" || fmt==L"YV12";
  type.majortype=MEDIATYPE_Video;type.subtype=planar?pixelType:MEDIASUBTYPE_RGB32;
  type.formattype=planar?GUID_NULL:FORMAT_VideoInfo;
  CHECK(grab->SetMediaType(&type))
  CHECK(grab->SetCallback(this,0))
  CHECK(graph->AddFilter(filter.Get(),L"Decoded preview"))
  if(mjpeg){CHECK(capture::picture.connect(builder,graph.Get(),source,filter.Get()))}
  else CHECK(builder->RenderStream(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,source,nullptr,filter.Get()))
  const CLSID CLSID_NullRenderer={0xc1f400a4,0x3f08,0x11d3,{0x9f,0x0b,0,0x60,8,3,0x9e,0x37}}; CHECK(CoCreateInstance(CLSID_NullRenderer,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&sink)))
  CHECK(graph->AddFilter(sink.Get(),L"Preview sink"))
  CHECK(builder->RenderStream(nullptr,&MEDIATYPE_Video,filter.Get(),nullptr,sink.Get()))
  AM_MEDIA_TYPE mt{};
  CHECK(grab->GetConnectedMediaType(&mt))
  if(mt.formattype==FORMAT_VideoInfo2 && mt.cbFormat>=sizeof(VIDEOINFOHEADER2)){
   auto& b=((VIDEOINFOHEADER2*)mt.pbFormat)->bmiHeader;
   width=b.biWidth;height=abs(b.biHeight);flip=b.biHeight>0;
  }
  if(mt.cbFormat>=sizeof(VIDEOINFOHEADER) && mt.formattype==FORMAT_VideoInfo){
   auto& b=((VIDEOINFOHEADER*)mt.pbFormat)->bmiHeader;
   width=b.biWidth;height=abs(b.biHeight);flip=b.biHeight>0;
  }
  CoTaskMemFree(mt.pbFormat);if(mt.pUnk)mt.pUnk->Release();
  if(width<=0||height<=0||width>8192||height>8192)return E_FAIL;
  next.resize(planar?width*height*3/2:width*height*4);current.resize(next.size());
  return S_OK;
 }
 HRESULT texture(Texture& out,unsigned w,unsigned h){
  out={};
  D3D11_TEXTURE2D_DESC t{w,h,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,
   D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET|D3D11_BIND_UNORDERED_ACCESS};
  CHECK(dev->CreateTexture2D(&t,nullptr,&out.image))
  CHECK(dev->CreateShaderResourceView(out.image.Get(),nullptr,&out.view))
  return dev->CreateRenderTargetView(out.image.Get(),nullptr,&out.target);
 }
 HRESULT init(){
  surface=CreateWindowEx(0,L"STATIC",nullptr,WS_CHILD|WS_DISABLED,0,0,1,1,win,nullptr,GetModuleHandle(nullptr),nullptr);
  if(!surface)return E_FAIL;
  DXGI_SWAP_CHAIN_DESC desc{};
  desc.BufferDesc.Width=desc.BufferDesc.Height=1;
  desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.SampleDesc.Count=1;
  desc.BufferCount=2;desc.OutputWindow=surface;desc.Windowed=TRUE;
  desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
  CHECK(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
   D3D11_SDK_VERSION,&desc,&chain,&dev,nullptr,&ctx))
  ComPtr<IDXGIDevice1> dxgi;
  if(SUCCEEDED(dev.As(&dxgi)))dxgi->SetMaximumFrameLatency(1);
  ComPtr<IDXGIFactory> factory;
  CHECK(chain->GetParent(IID_PPV_ARGS(&factory)))
  factory->MakeWindowAssociation(win,DXGI_MWA_NO_ALT_ENTER);
  const char* code=R"(
   Texture2D img : register(t0); SamplerState smp : register(s0);
   struct Out {float4 pos:SV_POSITION;float2 uv:TEXCOORD;};
   Out vs(uint id:SV_VertexID){
    Out o;o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);return o;
   }
   float4 yuv(Out i,int layout){
    uint w,rows;img.GetDimensions(w,rows);
    int h=rows*2/3;
    int2 xy=int2(i.pos.xy);
    int2 uv=xy/2;
    float y=(img.Load(int3(xy,0)).r*255-16)/219;
    int a=uv.y*(w/2)+uv.x,b=a+w*h/4;
    if(layout==0){a*=2;b=a+1;}
    float u=(img.Load(int3(a%w,h+a/w,0)).r*255-128)/224;
    float v=(img.Load(int3(b%w,h+b/w,0)).r*255-128)/224;
    if(layout==2){float t=u;u=v;v=t;}
    float3 col=h>=720?float3(1.5748*v,-0.1873*u-0.4681*v,1.8556*u):
                       float3(1.402*v,-0.3441*u-0.7141*v,1.772*u);
    return float4(saturate(y+col),1);
   }
   float4 nv12(Out i):SV_TARGET{return yuv(i,0);}
   float4 i420(Out i):SV_TARGET{return yuv(i,1);}
   float4 yv12(Out i):SV_TARGET{return yuv(i,2);}
   float4 convert(Out i):SV_TARGET{return float4(img.Sample(smp,i.uv).bgr,1);}
   float4 invertY(Out i):SV_TARGET{return float4(img.Sample(smp,float2(i.uv.x,1-i.uv.y)).bgr,1);}
   float4 copy(Out i):SV_TARGET{return float4(img.Sample(smp,i.uv).rgb,1);}
   float4 sharpen(Out i):SV_TARGET{
    float2 p=i.uv;float3 c=img.Sample(smp,p).rgb;
    float3 avg=(img.Sample(smp,p,int2(-1,0)).rgb+img.Sample(smp,p,int2(1,0)).rgb+
     img.Sample(smp,p,int2(0,1)).rgb+img.Sample(smp,p,int2(0,-1)).rgb)*0.25;
    return float4(saturate(c+clamp(0.6*(c-avg),-0.06,0.06)),1);
   }
  )";
  ComPtr<ID3DBlob> blob;
  auto compile=[&](const char* entry,const char* profile){
   return D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,entry,profile,0,0,blob.ReleaseAndGetAddressOf(),nullptr);
  };
  CHECK(compile("vs","vs_5_0"))
  CHECK(dev->CreateVertexShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&vertex))
  auto pixel=[&](const char* entry,ID3D11PixelShader** shader)->HRESULT{
   CHECK(compile(entry,"ps_5_0"))
   return dev->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,shader);
  };
  auto fmt=pixelName(pixelType);
  const char* conversion=planar?(fmt==L"NV12"?"nv12":fmt==L"YV12"?"yv12":"i420"):(flip?"invertY":"convert");
  CHECK(pixel(conversion,&convert))
  CHECK(pixel("copy",&copy))
  CHECK(pixel("sharpen",&sharpen))
  D3D11_SAMPLER_DESC s{};
  s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
  s.ComparisonFunc=D3D11_COMPARISON_NEVER;
  CHECK(dev->CreateSamplerState(&s,&sampler))
  if(planar){
   D3D11_TEXTURE2D_DESC spec{UINT(width),UINT(height*3/2),1,1,DXGI_FORMAT_R8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE};
   CHECK(dev->CreateTexture2D(&spec,nullptr,&raw.image))
   CHECK(dev->CreateShaderResourceView(raw.image.Get(),nullptr,&raw.view))
  }else CHECK(texture(raw,width,height))
  CHECK(texture(rgb,width,height))
  if(mode>=2)prepareRTX();
  active=true;since=GetTickCount64();return S_OK;
 }
 void prepareRTX(){
  if(attempted)return;
  attempted=true;
  if(!vsr.init(dev.Get(),ctx.Get()))vsr.close();
 }
 void place(RECT r){
  if(!active||IsRectEmpty(&r))return;
  int w=r.right-r.left,h=r.bottom-r.top;
  int x=min(w,h*width/height),y=min(h,w*height/width);
  SetWindowPos(surface,HWND_BOTTOM,r.left+(w-x)/2,r.top+(h-y)/2,x,y,SWP_SHOWWINDOW|SWP_NOACTIVATE);
 }
 void draw(Texture& src,ID3D11RenderTargetView* out,ID3D11PixelShader* shader,unsigned w,unsigned h,float x=0,float y=0){
  D3D11_VIEWPORT port{x,y,float(w),float(h),0,1};
  ctx->RSSetViewports(1,&port);
  ctx->OMSetRenderTargets(1,&out,nullptr);
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  ctx->VSSetShader(vertex.Get(),nullptr,0);
  ctx->PSSetShader(shader,nullptr,0);
  ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
  ctx->PSSetShaderResources(0,1,src.view.GetAddressOf());
  ctx->Draw(3,0);
  ctx->ClearState();
 }
 HRESULT present(){
  {lock_guard<mutex> guard(gate);
   if(!active || !waiting)return S_FALSE;
   current.swap(next);waiting=false;}
  bool saving=recording && capture::encoder.session;
  RECT r;GetClientRect(surface,&r);
  bool visible=!IsIconic(win) && !IsRectEmpty(&r);
  if(!visible && !saving)return S_FALSE;
  if(visible && (sw!=r.right||sh!=r.bottom)){
   screen.Reset();
   CHECK(chain->ResizeBuffers(0,r.right,r.bottom,DXGI_FORMAT_UNKNOWN,0))
   ComPtr<ID3D11Texture2D> back;
   CHECK(chain->GetBuffer(0,IID_PPV_ARGS(&back)))
   CHECK(dev->CreateRenderTargetView(back.Get(),nullptr,&screen))
   sw=r.right;sh=r.bottom;
  }
  ctx->UpdateSubresource(raw.image.Get(),0,nullptr,current.data(),planar?width:width*4,0);
  draw(raw,rgb.target.Get(),convert.Get(),width,height);
  actual=mode?1:0;
  if(mode>=2){
   prepareRTX();
   // Upscale to the monitor even for a smaller window, then downsample.
   MONITORINFO m{sizeof(m)};
   GetMonitorInfo(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&m);
   int w=max(width,int(m.rcMonitor.right-m.rcMonitor.left));
   int h=max(height,int(m.rcMonitor.bottom-m.rcMonitor.top));
   w=min(w,h*width/height);h=w*height/width;
   if(saving && capture::encoder.rtx){
    w=max(width,min(2560,1440*width/height));h=w*height/width;
   }
   if(vsr.feature && (ow!=w||oh!=h)){
    if(SUCCEEDED(texture(enhanced,w,h))){ow=w;oh=h;}
    else{enhanced={};ow=oh=0;}
   }
   if(vsr.feature && enhanced.image && vsr.evaluate(ctx.Get(),rgb.image.Get(),enhanced.image.Get(),mode-1))actual=mode;
   ctx->ClearState();
  }
  if(saving && !capture::encoder.broken){
   ID3D11Texture2D* frame=rgb.image.Get();
   if(capture::encoder.rtx){
    frame=actual>=2?enhanced.image.Get():nullptr;
    if(frame && (ow!=2560 || oh!=1440)){
     if(!letterbox.target)CHECK(texture(letterbox,2560,1440))
     const float black[]={0,0,0,1};
     ctx->ClearRenderTargetView(letterbox.target.Get(),black);
     int x=min(2560,1440*width/height),y=min(1440,2560*height/width);
     draw(enhanced,letterbox.target.Get(),copy.Get(),x,y,(2560-x)/2.0f,(1440-y)/2.0f);
     frame=letterbox.image.Get();
    }
   }
   if(!frame || !capture::encoder.submit(ctx.Get(),frame)){
    capture::encoder.broken=true;
    PostMessage(win,WM_APP+1,0,0);
   }
  }
  if(!visible)return S_OK;
  draw(actual>=2?enhanced:rgb,screen.Get(),actual==1?sharpen.Get():copy.Get(),sw,sh);
  CHECK(chain->Present(0,0))
  ++frames;auto now=GetTickCount64();
  if(now-since>=1000){fps=int((frames*1000ULL+(now-since)/2)/(now-since));frames=0;since=now;}
  return S_OK;
 }
 void close(){
  active=false;waiting=false;vsr.close();attempted=false;
  screen.Reset();letterbox={};raw={};rgb={};enhanced={};sampler.Reset();
  vertex.Reset();convert.Reset();copy.Reset();sharpen.Reset();
  chain.Reset();ctx.Reset();dev.Reset();
  if(surface)DestroyWindow(surface);
  surface=nullptr;sw=sh=ow=oh=0;frames=fps=width=height=0;actual=-1;
 }
} gpu;

