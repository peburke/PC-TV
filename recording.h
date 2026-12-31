#pragma once
#include <commdlg.h>
#include <mutex>
#include <chrono>
#include <thread>
#include <deque>
#include <condition_variable>
#include <cstdio>
#include "mp4-output.h"
#pragma comment(lib,"comdlg32.lib")

// Matroska uses big-endian IDs, variable-sized lengths and millisecond timestamps.
namespace capture {
using Bytes=vector<BYTE>;
using U=unsigned long long;
void put(Bytes& b,U n,int count){
 for(int i=count-1;i>=0;--i)b.push_back(BYTE(n>>(8*i)));
}
void header(Bytes& b,unsigned id,U size){
 put(b,id,id>0xffffff?4:id>0xffff?3:id>255?2:1);
 int n=1;
 while(size>=(1ULL<<(7*n))-1)++n;
 put(b,size|(1ULL<<(7*n)),n);
}
void element(Bytes& b,unsigned id,const Bytes& data){
 header(b,id,data.size());b.insert(b.end(),data.begin(),data.end());
}
void number(Bytes& b,unsigned id,U value){
 Bytes data;put(data,value,value>0xffffffff?8:value>65535?4:value>255?2:1);
 element(b,id,data);
}
void text(Bytes& b,unsigned id,const char* s){
 element(b,id,Bytes(s,s+strlen(s)));
}
void real(Bytes& b,unsigned id,double value){
 U bits;memcpy(&bits,&value,8);Bytes data;put(data,bits,8);element(b,id,data);
}
struct Packet {U time;bool audio;Bytes data;bool key;};
struct Writer {
 BITMAPINFOHEADER video{};
 WAVEFORMATEX audio{};
 U interval=0,started=0;
 chrono::steady_clock::time_point epoch;
 FILE* file=nullptr;
 Mp4Output mp4;
 mutex lock;
 condition_variable wake;
 deque<Packet> queue;
 thread worker;
 bool active=false,failed=false,upscaled=false,withAudio=false;
 size_t pending=0;
 U durationAt=0,segment=0;
 bool write(const Bytes& data){
  return fwrite(data.data(),1,data.size(),file)==data.size();
 }
 bool begin(const wchar_t* path,const Bytes* avc,bool sound,int width,int height){
  withAudio=sound;
  upscaled=avc!=nullptr;
  file=_wcsicmp(wcsrchr(path,L'.'),L".mp4")==0?mp4.start(path,upscaled):_wfsopen(path,L"wb",_SH_DENYWR);
  if(!file)return false;
  Bytes b,h,info,tracks,v,a,format;
  number(h,0x4286,1);number(h,0x42f7,1);number(h,0x42f2,4);number(h,0x42f3,8);
  text(h,0x4282,"matroska");number(h,0x4287,4);number(h,0x4285,2);
  element(b,0x1a45dfa3,h);
  put(b,0x18538067,4);put(b,0x01ffffffffffffffULL,8);segment=b.size();
  number(info,0x2ad7b1,1000000);text(info,0x4d80,"PC TV");text(info,0x5741,"PC TV");
  if(!mp4.process)real(info,0x4489,0);
  element(b,0x1549a966,info);durationAt=b.size()-8;
  number(v,0xd7,1);number(v,0x73c5,1);number(v,0x83,1);
  if(avc){
   text(v,0x86,"V_MPEG4/ISO/AVC");element(v,0x63a2,*avc);
   number(format,0xb0,width);number(format,0xba,height);
  }else{
  text(v,0x86,"V_MS/VFW/FOURCC");
  auto p=(BYTE*)&video; element(v,0x63a2,Bytes(p,p+sizeof(video)));
  if(interval)number(v,0x23e383,interval*100);
  number(format,0xb0,video.biWidth);number(format,0xba,abs(video.biHeight));
  }
  element(v,0xe0,format);element(tracks,0xae,v);
  if(withAudio){
  format.clear();
  number(a,0xd7,2);number(a,0x73c5,2);number(a,0x83,2);
  text(a,0x86,"A_PCM/INT/LIT");real(format,0xb5,audio.nSamplesPerSec);
  number(format,0x9f,audio.nChannels);number(format,0x6264,audio.wBitsPerSample);
  element(a,0xe1,format);element(tracks,0xae,a);
  }
  element(b,0x1654ae6b,tracks);
  if(!write(b)||fflush(file)){fclose(file);mp4.complete(false);file=nullptr;return false;}
  failed=false;pending=0;epoch=chrono::steady_clock::now();started=GetTickCount64();
  try{worker=thread(&Writer::run,this);}catch(...){fclose(file);mp4.complete(false);file=nullptr;return false;}
  {lock_guard<mutex> g(lock);active=true;}
  return true;
 }
 void push(bool sound,BYTE* p,long n,bool encoded=false,bool key=true){
  lock_guard<mutex> g(lock);
  if(!active || failed || n<=0 || (sound && !withAudio) || (!sound && encoded!=upscaled))return;
  if(pending+n>64*1024*1024){failed=true;PostMessage(win,WM_APP+1,0,0);return;}
  try{
   // Some USB adapters send empty JPEG markers for repeated frames.
   if(!sound && n<=4)return;
   auto ms=chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now()-epoch).count();
   queue.push_back({U(ms),sound,Bytes(p,p+n),key});
   pending+=n;wake.notify_one();
  }catch(...){failed=true;PostMessage(win,WM_APP+1,0,0);}
 }
 void run(){
  U base=0,end=0,frames=0,samples=0,firstAudio=0;
  Bytes cues;
  bool io=true;
  for(;;){
   unique_lock<mutex> g(lock);
   wake.wait(g,[&]{return !active || !queue.empty();});
   if(queue.empty())break;
   Packet pkt=move(queue.front());queue.pop_front();pending-=pkt.data.size();g.unlock();
   if(!io)continue;
   if(pkt.audio){
    if(!samples)firstAudio=pkt.time;
    // Keep consecutive PCM blocks contiguous despite callback scheduling jitter.
    pkt.time=firstAudio+samples*1000/audio.nAvgBytesPerSec;
   }
   Bytes h;
   if((!frames && !samples) || (!pkt.audio && (!frames || (upscaled?pkt.key:pkt.time>=base+1000)))){
    base=pkt.time;
    if(!pkt.audio && !mp4.process){
     Bytes point,pos;
     number(point,0xb3,base);number(pos,0xf7,1);number(pos,0xf1,_ftelli64(file)-segment);
     element(point,0xb7,pos);element(cues,0xbb,point);
    }
    put(h,0x1f43b675,4);put(h,0x01ffffffffffffffULL,8);number(h,0xe7,base);
   }
   header(h,0xa3,pkt.data.size()+4);
   h.push_back(pkt.audio?0x82:0x81);put(h,pkt.time-base,2);h.push_back(pkt.key?0x80:0);
   if(pkt.audio)samples+=pkt.data.size();else ++frames;
   end=max(end,pkt.time+(pkt.audio?1000ULL*pkt.data.size()/audio.nAvgBytesPerSec:interval/10000));
   if(!write(h)||!write(pkt.data)){
    io=false;lock_guard<mutex> guard(lock);failed=true;PostMessage(win,WM_APP+1,0,0);
   }
  }
  if(mp4.process){
   if(fclose(file)||!io||(withAudio&&!samples)||!frames)failed=true;
   return;
  }
  Bytes index; element(index,0x1c53bb6b,cues);
  Bytes duration;real(duration,0x4489,double(end));
  bool ok=io && write(index) && !_fseeki64(file,durationAt-3,SEEK_SET) && write(duration);
  if(fclose(file)||!ok||(withAudio&&!samples)||!frames)failed=true;
 }
 bool finish(){
  {lock_guard<mutex> g(lock);active=false;wake.notify_one();}
  worker.join();file=nullptr;
  return mp4.complete(!failed);
 }
} writer;

// DirectShow Sample Grabber interfaces are no longer in the Windows SDK.
struct __declspec(uuid("0579154A-2B53-4994-B0D0-E773148EFF85")) Callback: IUnknown {
 virtual HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample*)=0;
 virtual HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long)=0;
};
struct __declspec(uuid("6B652FFF-11FE-4fce-92AD-0266B5D7C78F")) Grabber: IUnknown {
 virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL)=0;
 virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE*)=0;
 virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL)=0;
 virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long*,long*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample**)=0;
 virtual HRESULT STDMETHODCALLTYPE SetCallback(Callback*,long)=0;
};
struct Tap:Callback {
 bool audio;
 Tap(bool a):audio(a){}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** pp)override{
  if(!pp)return E_POINTER;
  *pp=nullptr;if(id!=IID_IUnknown && id!=__uuidof(Callback))return E_NOINTERFACE;
  *pp=this;AddRef();return S_OK;
 }
 // Both taps live for the lifetime of the application.
 ULONG STDMETHODCALLTYPE AddRef()override{return 2;}
 ULONG STDMETHODCALLTYPE Release()override{return 1;}
 HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample* sample)override{
  BYTE* p=nullptr;
  if(SUCCEEDED(sample->GetPointer(&p)))writer.push(audio,p,sample->GetActualDataLength());
  return S_OK;
 }
 HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long)override{return E_NOTIMPL;}
 HRESULT connect(ICaptureGraphBuilder2* builder,IGraphBuilder* graph,IBaseFilter* source,IBaseFilter* output){
  const CLSID cls={0xc1f400a0,0x3f08,0x11d3,{0x9f,0x0b,0,0x60,8,3,0x9e,0x37}};
  ComPtr<IBaseFilter> filter;ComPtr<Grabber> grab;
  CHECK(CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&filter)))
  CHECK(filter.As(&grab))
  AM_MEDIA_TYPE type{};
  type.majortype=audio?MEDIATYPE_Audio:MEDIATYPE_Video;
  type.subtype=audio?MEDIASUBTYPE_PCM:MEDIASUBTYPE_MJPG;
  CHECK(grab->SetMediaType(&type))
  CHECK(grab->SetCallback(this,0))
  CHECK(graph->AddFilter(filter.Get(),L"Recording tap"))
  CHECK(builder->RenderStream(&PIN_CATEGORY_CAPTURE,&type.majortype,source,filter.Get(),output))
  AM_MEDIA_TYPE mt{};
  CHECK(grab->GetConnectedMediaType(&mt))
  if(audio && mt.formattype==FORMAT_WaveFormatEx && mt.cbFormat>=sizeof(WAVEFORMATEX))
   writer.audio=*(WAVEFORMATEX*)mt.pbFormat;
  if(!audio && mt.formattype==FORMAT_VideoInfo && mt.cbFormat>=sizeof(VIDEOINFOHEADER)){
   auto info=(VIDEOINFOHEADER*)mt.pbFormat;
   writer.video=info->bmiHeader;writer.video.biSize=sizeof(BITMAPINFOHEADER);
   writer.interval=info->AvgTimePerFrame;
  }
  CoTaskMemFree(mt.pbFormat);if(mt.pUnk)mt.pUnk->Release();
  return S_OK;
 }
} picture(false),sound(true);
}
