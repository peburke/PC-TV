#pragma once
#include <dvdmedia.h>
#include <set>
#include <map>

HMENU audioMenu,formatMenu;
using Endpoint=pair<wstring,ComPtr<IMoniker>>;
vector<Endpoint> microphones;
vector<wstring> audioNames,formatNames,groups;
GUID pixelType{};
struct Choice{int index;REFERENCE_TIME interval;bool jpeg;};
vector<Choice> choices;
wstring profile,audioId,requestedFormat;
DWORD defaultLevel,defaultMode,defaultContainer,container;
bool includeAudio=true,mjpeg=false;
int audioIndex=-1,chosenFormat=0;
constexpr auto settings=L"Software\\PCTVViewer";

wstring identity(const Endpoint& device){
 ComPtr<IBindCtx> ctx;
 LPOLESTR value=nullptr;
 if(SUCCEEDED(CreateBindCtx(0,&ctx)) && SUCCEEDED(device.second->GetDisplayName(ctx.Get(),nullptr,&value))){
  wstring id=value;CoTaskMemFree(value);return id;
 }
 return device.first;
}
wstring deviceKey(int i){
 // A stable key keeps identical camera names separate across reordering.
 unsigned long long hash=14695981039346656037ULL;
 for(auto ch:identity(devices[i]))hash=(hash^ch)*1099511628211ULL;
 return wstring(settings)+L"\\Sources\\"+to_wstring(hash);
}
DWORD readOption(const wstring& key,const wchar_t* name,DWORD def){
 DWORD value,size=sizeof(value);
 return RegGetValue(HKEY_CURRENT_USER,key.c_str(),name,RRF_RT_REG_DWORD,nullptr,&value,&size)==ERROR_SUCCESS?value:def;
}
wstring readName(const wstring& key,const wchar_t* name,wstring def=L""){
 wchar_t value[4096];DWORD size=sizeof(value);
 return RegGetValue(HKEY_CURRENT_USER,key.c_str(),name,RRF_RT_REG_SZ,nullptr,value,&size)==ERROR_SUCCESS?value:def;
}
void saveName(const wstring& key,const wchar_t* name,const wstring& value){
 RegSetKeyValue(HKEY_CURRENT_USER,key.c_str(),name,REG_SZ,value.c_str(),DWORD((value.size()+1)*sizeof(wchar_t)));
}
void saveDevice(){
 if(profile.empty())return;
 auto put=[](const wchar_t* name,DWORD v){RegSetKeyValue(HKEY_CURRENT_USER,profile.c_str(),name,REG_DWORD,&v,sizeof(v));};
 put(L"Volume",level);put(L"Muted",muted);put(L"Quality",mode);
 put(L"Container",container);put(L"RecordAudio",includeAudio);
 saveName(profile,L"Audio",audioId);saveName(profile,L"Format",requestedFormat);
}
void loadDevice(int i){
 profile=deviceKey(i);
 mode=min(5UL,readOption(profile,L"Quality",defaultMode));
 level=min(100UL,readOption(profile,L"Volume",defaultLevel));
 muted=readOption(profile,L"Muted",0)!=0;
 container=readOption(profile,L"Container",defaultContainer)==2?2:1;
 includeAudio=readOption(profile,L"RecordAudio",1)!=0;
 requestedFormat=readName(profile,L"Format");
 audioId=readName(profile,L"Audio",L"auto");
 // Migrate the previously paired adapter only. Never auto-monitor a webcam mic.
 if(audioId==L"auto"){
  audioId.clear();
  if(devices[i].first==L"USB3.0 HD Video"){
   for(auto& d:microphones)if(d.first.find(L"USB Digital Audio")!=wstring::npos){
    if(!audioId.empty()){audioId.clear();break;}
    audioId=identity(d);
   }
  }
 }
 audioIndex=-1;
 for(int j=0;j<(int)microphones.size();j++)if(identity(microphones[j])==audioId)audioIndex=j;
 CheckMenuRadioItem(modes,20000,20005,20000+mode,MF_BYCOMMAND);
 CheckMenuItem(bar,4,MF_BYCOMMAND|(muted?MF_CHECKED:MF_UNCHECKED));
}
void enumerateDevices(const GUID& category,vector<Endpoint>& list){
 list.clear();
 ComPtr<ICreateDevEnum> de;ComPtr<IEnumMoniker> en;
 if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&de))) ||
    de->CreateClassEnumerator(category,&en,0)!=S_OK)return;
 ComPtr<IMoniker> m;
 map<wstring,int> seen;
 while(en->Next(1,&m,nullptr)==S_OK){
  ComPtr<IPropertyBag> bag;VARIANT v{};
  if(SUCCEEDED(m->BindToStorage(nullptr,nullptr,IID_PPV_ARGS(&bag))) &&
     SUCCEEDED(bag->Read(L"FriendlyName",&v,nullptr)) && v.vt==VT_BSTR){
   wstring name=v.bstrVal;int number=++seen[name];
   if(number>1)name+=L" ("+to_wstring(number)+L")";
   list.emplace_back(name,m);
  }
  VariantClear(&v);m.Reset();
 }
}
struct Media {
 AM_MEDIA_TYPE* mt=nullptr;
 ~Media(){if(mt){if(mt->pUnk)mt->pUnk->Release();CoTaskMemFree(mt->pbFormat);CoTaskMemFree(mt);}}
 REFERENCE_TIME* duration(BITMAPINFOHEADER*& b){
  if(!mt)return nullptr;
  if(mt->formattype==FORMAT_VideoInfo && mt->cbFormat>=sizeof(VIDEOINFOHEADER)){
   auto p=(VIDEOINFOHEADER*)mt->pbFormat;b=&p->bmiHeader;return &p->AvgTimePerFrame;
  }
  if(mt->formattype==FORMAT_VideoInfo2 && mt->cbFormat>=sizeof(VIDEOINFOHEADER2)){
   auto p=(VIDEOINFOHEADER2*)mt->pbFormat;b=&p->bmiHeader;return &p->AvgTimePerFrame;
  }
  return nullptr;
 }
};
wstring pixelName(const GUID& sub){
 if(sub==MEDIASUBTYPE_RGB24)return L"RGB24";
 if(sub==MEDIASUBTYPE_RGB32)return L"RGB32";
 wstring name;
 for(int j=0;j<4;j++){
  int ch=(sub.Data1>>(j*8))&255;
  if(ch<32||ch>126)return L"Video";
  name+=wchar_t(ch);
 }
 return name;
}
void configure(ICaptureGraphBuilder2* builder,IBaseFilter* source){
 choices={{-1,0,false}};formatNames={L"Automatic"};chosenFormat=0;mjpeg=false;pixelType={};
 ComPtr<IAMStreamConfig> config;
 if(FAILED(builder->FindInterface(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,source,IID_PPV_ARGS(&config))))return;
 int count,size;
 if(FAILED(config->GetNumberOfCapabilities(&count,&size)) || size<0 || size>65536)return;
 vector<BYTE> caps(max(size,1));
 ComPtr<IPin> pin;config.As(&pin);
 ComPtr<IAMVideoControl> video;source->QueryInterface(IID_PPV_ARGS(&video));
 set<wstring> seen;
 int automatic=0,best=-1;
 for(int i=0;i<count;i++){
  Media type;
  if(config->GetStreamCaps(i,&type.mt,caps.data())!=S_OK)continue;
  BITMAPINFOHEADER* b=nullptr;auto time=type.duration(b);if(!time)continue;
  int w=b->biWidth,h=abs(b->biHeight);if(w<=0||h<=0)continue;
  bool jpeg=type.mt->subtype==MEDIASUBTYPE_MJPG;
  set<REFERENCE_TIME> rates;
  if(*time>0)rates.insert(*time);
  LONG total=0;LONGLONG* list=nullptr;
  if(video && pin && SUCCEEDED(video->GetFrameRateList(pin.Get(),i,{w,h},&total,&list)) && list){
   for(int k=0;k<total;k++)if(list[k]>0)rates.insert(list[k]);
  }
  CoTaskMemFree(list);
  if(total<=0 && size>=sizeof(VIDEO_STREAM_CONFIG_CAPS)){
   auto c=(VIDEO_STREAM_CONFIG_CAPS*)caps.data();
   auto lo=c->MinFrameInterval,hi=c->MaxFrameInterval;
   if(lo>0 && hi>=lo){
    rates.insert(lo);rates.insert(hi);
    for(int fps:{15,24,25,30,50,60,90,120}){
     auto t=llround(1e7/fps);
     if(t>=lo && t<=hi)rates.insert(t);
    }
   }
  }
  if(rates.empty())rates.insert(0);
  for(auto rate:rates){
   double fps=rate?1e7/rate:0;
   wchar_t label[120];
   swprintf_s(label,L"%d x %d   %s   %s",w,h,pixelName(type.mt->subtype).c_str(),L"default rate");
   if(rate)swprintf_s(label,L"%d x %d   %s   %.2f fps",w,h,pixelName(type.mt->subtype).c_str(),fps);
   if(!seen.insert(label).second)continue;
   int j=(int)choices.size();
   choices.push_back({i,rate,jpeg});formatNames.push_back(label);
   if(requestedFormat==label)chosenFormat=j;
   if(w==1920 && h==1080 && fps<60.1){
    int score=(jpeg?1000:0)+int(fps+0.5);
    if(score>best){best=score;automatic=j;}
   }
  }
 }
 int j=chosenFormat?chosenFormat:automatic;
 if(j){
  Media type;
  auto choice=choices[j];
  if(config->GetStreamCaps(choice.index,&type.mt,caps.data())==S_OK){
   BITMAPINFOHEADER* b=nullptr;auto time=type.duration(b);
   if(time)*time=choice.interval;
   if(time && SUCCEEDED(config->SetFormat(type.mt))){mjpeg=choice.jpeg;pixelType=type.mt->subtype;return;}
  }
  chosenFormat=0;
 }
 Media current;
 if(SUCCEEDED(config->GetFormat(&current.mt)) && current.mt){pixelType=current.mt->subtype;mjpeg=pixelType==MEDIASUBTYPE_MJPG;}
}
