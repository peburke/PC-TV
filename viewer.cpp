#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#pragma comment(lib,"dwmapi.lib")
#include <cmath>
#include <algorithm>
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"advapi32.lib")
#include <dshow.h>
#include <d3d9.h>
#include <vmr9.h>
#include <wrl/client.h>
#include <vector>
#include <string>
using namespace Microsoft::WRL;
using namespace std;
HWND win;
HMENU bar,inputs,modes;
DWORD mode=4;
const wchar_t* labels[]={L"Original",L"GPU Enhanced",L"RTX Low",L"RTX Medium",L"RTX High",L"RTX Ultra"};
vector<pair<wstring,ComPtr<IMoniker>>> devices;
ComPtr<IGraphBuilder> graph;
ComPtr<IMediaControl> control;
ComPtr<IVMRWindowlessControl9> display;
ComPtr<IMediaEventEx> events;
ComPtr<IQualProp> quality;
wstring status=L"Choose a video source from the Input menu.";
RECT saved;
bool full=false;
int selected=-1;
ComPtr<IGraphBuilder> soundGraph;
ComPtr<IMediaControl> soundControl;
ComPtr<IBasicAudio> volume;
bool muted=false;
HWND slider;
DWORD level=100;
bool recording=false;
#include "sources.h"
namespace theme {
 constexpr COLORREF navy=RGB(12,25,45),hover=RGB(27,63,104),ice=RGB(217,234,255),
  accent=RGB(85,180,255),dim=RGB(124,151,183),track=RGB(45,73,108);
 HFONT font;
 HBRUSH brush;
 int dpi;
 int px(int size){return MulDiv(size,dpi,96);}
 void fill(HDC dc,RECT r,COLORREF c){
  SetDCBrushColor(dc,c);
  FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
 }
 void style(HMENU menu){
  MENUINFO info{sizeof(info)};
  info.fMask=MIM_BACKGROUND;info.hbrBack=brush;
  SetMenuInfo(menu,&info);
  for(int n=0;n<GetMenuItemCount(menu);++n){
   MENUITEMINFO item{sizeof(item)};
   item.fMask=MIIM_FTYPE|MIIM_DATA;
   item.fType=MFT_OWNERDRAW;
   item.dwItemData=menu==bar?n:menu==modes?10000+n:menu==audioMenu?11000+n:menu==formatMenu?(n?60000+n-1:12000):menu==inputs?100+n:12000+GetMenuItemID(menu,n)-30000;
   SetMenuItemInfo(menu,n,TRUE,&item);
  }
 }
 wstring label(size_t index){
  static const wchar_t* names[]={L"Input  \x25BE",L"Stop preview",L"Mute  (M)",L"Full screen  (F11)"};
  if(index==7)return L"Audio  \x25BE";
  if(index==8)return L"Format  \x25BE";
  if(index>=60000)return groups.at(index-60000);
  if(index>12000){
   auto& name=formatNames.at(index-12000);
   return name.substr(name.find(L"   ")+3);
  }
  if(index==12000)return L"Automatic";
  if(index>=11000)return audioNames.at(index-11000);
  if(index==6)return L"Record RTX 1440p  (Shift+R)";
  if(index==5)return L"Video Quality  \x25BE";
  if(index>=10000)return labels[index-10000];
  if(index==4)return recording?L"Stop recording  (R)":L"Record  (R)";
  if(index<4)return names[index];
  return index-100<devices.size()?devices[index-100].first:L"Refresh devices";
 }
 void measure(MEASUREITEMSTRUCT& item){
  auto name=item.itemData==4?wstring(L"Stop recording  (R)"):label(item.itemData);
  HDC dc=GetDC(nullptr);auto old=SelectObject(dc,font);
  SIZE size{};GetTextExtentPoint32(dc,name.c_str(),(int)name.size(),&size);
  SelectObject(dc,old);ReleaseDC(nullptr,dc);
  item.itemWidth=size.cx+px(item.itemData<100?18:44);
  item.itemHeight=px(32);
 }
 void draw(DRAWITEMSTRUCT& item){
  HDC dc=item.hDC; int savedDC=SaveDC(dc);
  RECT r=item.rcItem;
  auto flags=item.itemState;
  bool checked=flags&ODS_CHECKED;
  fill(dc,r,(flags&(ODS_SELECTED|ODS_HOTLIGHT))?hover:navy);
  SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);
  SetTextColor(dc,(flags&ODS_DISABLED)?dim:checked?accent:ice);
  UINT align=DT_CENTER;
  if(item.itemData>=100){
   align=DT_LEFT;
   if(checked)fill(dc,{r.left+px(8),r.top+px(8),r.left+px(12),r.bottom-px(8)},accent);
   r.left+=px(22);
  }
  if(item.itemData==4 && recording)SetTextColor(dc,RGB(255,114,124));
  DrawText(dc,label(item.itemData).c_str(),-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
  RestoreDC(dc,savedDC);
 }
}
RECT videoRect{},footer{};
HWND volumePopup;
HWND recBadge;
void updateBadge(){
 if(!full || !recording){ShowWindow(recBadge,SW_HIDE);return;}
 using namespace theme;
 POINT origin{px(20),px(20)};
 ClientToScreen(win,&origin);
 SetWindowPos(recBadge,HWND_TOP,origin.x,origin.y,px(72),px(32),SWP_NOACTIVATE|SWP_SHOWWINDOW);
}
void hideVolume(){
 if(!volumePopup)return;
 KillTimer(volumePopup,1);
 ShowWindow(volumePopup,SW_HIDE);
}
LRESULT CALLBACK volumeProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 using namespace theme;
 if(msg==WM_TIMER){hideVolume();return 0;}
 if(msg==WM_NCHITTEST)return HTTRANSPARENT;
 if(msg==WM_PAINT){
  PAINTSTRUCT p;
  HDC dc=BeginPaint(w,&p);
  RECT r;GetClientRect(w,&r);
  fill(dc,r,navy);
  SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);
  if(w==recBadge){
   SetTextColor(dc,RGB(255,114,124));
   DrawText(dc,L"%CF  REC",-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
   EndPaint(w,&p);
   return 0;
  }
  RECT text{px(18),px(6),r.right-px(18),px(36)};
  SetTextColor(dc,ice);
  DrawText(dc,L"Volume",-1,&text,DT_SINGLELINE|DT_VCENTER);
  SetTextColor(dc,accent);
  DrawText(dc,muted?L"Muted":(to_wstring(level)+L"%").c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
  RECT line{text.left,px(41),text.right,px(46)};
  fill(dc,line,track);
  line.right=line.left+MulDiv(line.right-line.left,muted?0:level,100);
  fill(dc,line,accent);
  EndPaint(w,&p);
  return 0;
 }
 return DefWindowProc(w,msg,wp,lp);
}
void showVolume(){
 using namespace theme;
 if(!volumePopup || !full)return;
 RECT r;GetClientRect(win,&r);
 POINT origin{(r.right-px(248))/2,r.bottom-px(116)};
 ClientToScreen(win,&origin);
 SetWindowPos(volumePopup,HWND_TOP,origin.x,origin.y,px(248),px(62),SWP_NOACTIVATE|SWP_SHOWWINDOW);
 InvalidateRect(volumePopup,nullptr,FALSE);
 SetTimer(volumePopup,1,1400,nullptr);
}

HRESULT applyLevel(int value,bool silent){
 value=std::max(0,std::min(value,100));
 // IBasicAudio uses hundredths of a decibel, with zero at unity gain.
 long gain=silent || !value ? -10000 : lround(2000*log10(value/100.0));
 HRESULT result=volume->put_Volume(gain);
 if(FAILED(result)) return result;
 muted=silent;
 level=value;
 if(IsWindowVisible(volumePopup)) InvalidateRect(volumePopup,nullptr,FALSE);
 SendMessage(slider,TBM_SETPOS,TRUE,level);
 InvalidateRect(slider,nullptr,FALSE);
 if(!full) InvalidateRect(win,&footer,FALSE);
 CheckMenuItem(bar,4,MF_BYCOMMAND|(muted?MF_CHECKED:MF_UNCHECKED));
 DrawMenuBar(win);
 SendMessage(win,WM_TIMER,1,0);
 return S_OK;
}
int audioBlockMs=0;
void stopSound(){
 audioBlockMs=0;
 hideVolume();
 if(soundControl) soundControl->Stop();
 ShowWindow(slider,SW_HIDE); volume.Reset(); soundControl.Reset(); soundGraph.Reset();
 EnableMenuItem(bar,4,MF_BYCOMMAND|MF_GRAYED);
 DrawMenuBar(win);
}
#define CHECK(x) {HRESULT hr=(x); if(FAILED(hr)) return hr;}
#include "recording.h"
#include "encoder.h"
#include "preview.h"
void refreshSources(){
 bool running=display||gpu.active;
 EnableMenuItem(bar,0,MF_BYPOSITION|(recording?MF_GRAYED:MF_ENABLED));
 EnableMenuItem(bar,7,MF_BYPOSITION|(running&&!recording?MF_ENABLED:MF_GRAYED));
 EnableMenuItem(bar,8,MF_BYPOSITION|(running&&!recording&&choices.size()>1?MF_ENABLED:MF_GRAYED));
 if(!audioNames.empty()){
  CheckMenuRadioItem(audioMenu,21000,21000+(UINT)microphones.size(),21001+audioIndex,MF_BYCOMMAND);
  CheckMenuItem(audioMenu,20999,MF_BYCOMMAND|(includeAudio?MF_CHECKED:MF_UNCHECKED));
  EnableMenuItem(audioMenu,20999,MF_BYCOMMAND|(soundControl?MF_ENABLED:MF_GRAYED));
 }
}
#include "record-ui.h"
void stop(){
 saveDevice();finishRecord();
 capture::writer.video={};capture::writer.audio={};
 EnableMenuItem(bar,6,MF_BYCOMMAND|MF_GRAYED);
 EnableMenuItem(bar,7,MF_BYCOMMAND|MF_GRAYED);
 KillTimer(win,1);
 stopSound();
 if(events) events->SetNotifyWindow(0,0,0);
 if(control) control->Stop();
 gpu.close();
 EnableMenuItem(bar,5,MF_BYPOSITION|MF_GRAYED);DrawMenuBar(win);
 quality.Reset(); events.Reset(); display.Reset(); control.Reset(); graph.Reset();
 refreshSources();DrawMenuBar(win);
 SetWindowText(win,L"PC TV");
 InvalidateRect(win,nullptr,TRUE);
}
void clearPopup(HMENU menu){
 while(GetMenuItemCount(menu)>0)DeleteMenu(menu,0,MF_BYPOSITION);
}
void scan(){
 selected=-1;profile.clear();
 clearPopup(inputs);clearPopup(audioMenu);
 enumerateDevices(CLSID_VideoInputDeviceCategory,devices);
 enumerateDevices(CLSID_AudioInputDeviceCategory,microphones);
 for(size_t i=0;i<devices.size();++i)AppendMenu(inputs,MF_STRING,100+i,devices[i].first.c_str());
 AppendMenu(inputs,MF_STRING,2,L"Refresh devices");
 theme::style(inputs);
 audioNames={L"No audio"};
 for(auto& d:microphones)audioNames.push_back(d.first);
 for(size_t i=0;i<audioNames.size();++i)AppendMenu(audioMenu,MF_STRING,21000+i,audioNames[i].c_str());
 audioNames.push_back(L"Include audio in recordings");
 AppendMenu(audioMenu,MF_STRING,20999,audioNames.back().c_str());
 theme::style(audioMenu);
 if(devices.empty()) status=L"Connect a video device, then choose Input > Refresh devices.";
}
void resize(){
 if(!win)return;
 RECT r; GetClientRect(win,&r);
 SetRectEmpty(&footer);
 if(slider){
  bool visible=!full && volume.Get();
  if(visible){
   int height=theme::px(44);
   footer=r;
   r.bottom=std::max(0L,r.bottom-height);
   footer.top=r.bottom;
   MoveWindow(slider,theme::px(84),r.bottom,std::max(1L,r.right-theme::px(160)),height,TRUE);
  }
  ShowWindow(slider,visible?SW_SHOWNA:SW_HIDE);
 }
 if(!full){
  int bezel=std::min<int>(theme::px(16),std::min(r.right,r.bottom)/4);
  InflateRect(&r,-bezel,-bezel);
 }
 videoRect=r;gpu.place(r);
 if(display && !IsRectEmpty(&r)) display->SetVideoPosition(nullptr,&r);
 InvalidateRect(win,nullptr,FALSE);
}
HRESULT startSound(){
 if(audioIndex<0)return S_FALSE;
 auto match=microphones[audioIndex].second;
 // Separate clocks allow the preview to continue if the audio endpoint fails.
 ComPtr<ICaptureGraphBuilder2> builder;
 ComPtr<IBaseFilter> source,output;
 CHECK(CoCreateInstance(CLSID_FilterGraph,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&soundGraph)))
 CHECK(CoCreateInstance(CLSID_CaptureGraphBuilder2,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&builder)))
 CHECK(builder->SetFiltergraph(soundGraph.Get()))
 CHECK(match->BindToObject(nullptr,nullptr,IID_PPV_ARGS(&source)))
 CHECK(soundGraph->AddFilter(source.Get(),L"USB audio"))
 // Request short capture blocks before connecting the audio pin.
 audioBlockMs=0;
 ComPtr<IAMBufferNegotiation> buffers;
 ComPtr<IAMStreamConfig> format;
 DWORD bytesPerSec=0;
 if(SUCCEEDED(builder->FindInterface(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Audio,source.Get(),IID_PPV_ARGS(&buffers))) &&
    SUCCEEDED(builder->FindInterface(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Audio,source.Get(),IID_PPV_ARGS(&format)))){
  AM_MEDIA_TYPE* mt=nullptr;
  if(format->GetFormat(&mt)==S_OK && mt){
   if(mt->formattype==FORMAT_WaveFormatEx && mt->cbFormat>=sizeof(WAVEFORMATEX)){
    auto wave=(WAVEFORMATEX*)mt->pbFormat;
    bytesPerSec=wave->nAvgBytesPerSec;
    LONG bytes=(wave->nSamplesPerSec/100)*wave->nBlockAlign;
    ALLOCATOR_PROPERTIES request{4,bytes,-1,-1};
#ifndef MEASURE_DEFAULT
    if(bytes>0) buffers->SuggestAllocatorProperties(&request);
#endif
   }
   if(mt->pUnk) mt->pUnk->Release();
   CoTaskMemFree(mt->pbFormat); CoTaskMemFree(mt);
  }
 }
 CHECK(CoCreateInstance(CLSID_DSoundRender,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&output)))
 CHECK(soundGraph->AddFilter(output.Get(),L"Default playback"))
 CHECK(capture::sound.connect(builder.Get(),soundGraph.Get(),source.Get(),output.Get()))
 CHECK(output.As(&volume))
 CHECK(applyLevel(level,muted))
 CHECK(soundGraph.As(&soundControl))
 CHECK(soundControl->Run())
 ALLOCATOR_PROPERTIES actual{};
 if(bytesPerSec && SUCCEEDED(buffers->GetAllocatorProperties(&actual)))
  audioBlockMs=int(1000LL*actual.cbBuffer/bytesPerSec);
 EnableMenuItem(bar,4,MF_BYCOMMAND|MF_ENABLED);
 DrawMenuBar(win);
 return S_OK;
}
HRESULT start(int i,bool modern=true){
 ComPtr<ICaptureGraphBuilder2> builder;
 ComPtr<IBaseFilter> source,renderer;
 ComPtr<IVMRFilterConfig9> cfg;
 CHECK(CoCreateInstance(CLSID_FilterGraph,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&graph)))
 CHECK(CoCreateInstance(CLSID_CaptureGraphBuilder2,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&builder)))
 CHECK(builder->SetFiltergraph(graph.Get()))
 CHECK(devices[i].second->BindToObject(nullptr,nullptr,IID_PPV_ARGS(&source)))
 CHECK(graph->AddFilter(source.Get(),L"Input"))
 configure(builder.Get(),source.Get());
 if(mjpeg){
  ComPtr<IAMBufferNegotiation> buffers;
  if(SUCCEEDED(builder->FindInterface(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,source.Get(),IID_PPV_ARGS(&buffers)))){
   ALLOCATOR_PROPERTIES request{2,-1,-1,-1};
   buffers->SuggestAllocatorProperties(&request);
  }
 }
 if(modern){
  CHECK(gpu.connectVideo(builder.Get(),source.Get()))
  CHECK(gpu.init())
  EnableMenuItem(bar,5,MF_BYPOSITION|MF_ENABLED);DrawMenuBar(win);
 }else{
  CHECK(CoCreateInstance(CLSID_VideoMixingRenderer9,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&renderer)))
  CHECK(graph->AddFilter(renderer.Get(),L"Preview"))
  CHECK(renderer.As(&cfg))
  CHECK(cfg->SetRenderingMode(VMR9Mode_Windowless))
  CHECK(renderer.As(&display))
  CHECK(display->SetVideoClippingWindow(win))
  display->SetAspectRatioMode(VMR9ARMode_LetterBox);
  // Feed the single capture pin directly to the decoder, without a Smart Tee.
  CHECK(builder->RenderStream(&PIN_CATEGORY_PREVIEW,&MEDIATYPE_Video,source.Get(),nullptr,renderer.Get()))
  renderer->QueryInterface(IID_IQualProp,(void**)quality.GetAddressOf());
 }
 if(modern){
  // Present each decoded frame immediately. Audio retains its own clock.
  ComPtr<IMediaFilter> filter;
  CHECK(graph.As(&filter))
  CHECK(filter->SetSyncSource(nullptr))
 }
 resize();
 CHECK(graph.As(&events))
 CHECK(events->SetNotifyWindow((OAHWND)win,WM_APP,0))
 CHECK(graph.As(&control))
 CHECK(control->Run())
 if(FAILED(startSound()))stopSound();
 resize();
 SetTimer(win,1,1000,nullptr);
 refreshRecord();
 return S_OK;
}
void openInput(int i){
 stop(); selected=i;loadDevice(i);clearPopup(formatMenu);
 CheckMenuRadioItem(inputs,100,99+(UINT)devices.size(),100+i,MF_BYCOMMAND);
 status=L"Opening video...";
 UpdateWindow(win);
 HRESULT hr=start(i);
 if(FAILED(hr)){
  stop();hr=start(i,false);
 }
 if(SUCCEEDED(hr)){
  groups.clear();
  AppendMenu(formatMenu,MF_STRING|(chosenFormat?0:MF_CHECKED),30000,L"Automatic");
  map<wstring,HMENU> submenus;
  for(size_t j=1;j<formatNames.size() && j<30000;j++){
   auto group=formatNames[j].substr(0,formatNames[j].find(L"   "));
   auto& sub=submenus[group];
   if(!sub){
    sub=CreatePopupMenu();groups.push_back(group);
    AppendMenu(formatMenu,MF_POPUP,(UINT_PTR)sub,group.c_str());
   }
   AppendMenu(sub,MF_STRING|(j==chosenFormat?MF_CHECKED:0),30000+j,formatNames[j].c_str());
   if(j==chosenFormat){
    auto pos=find(groups.begin(),groups.end(),group)-groups.begin();
    CheckMenuItem(formatMenu,UINT(pos+1),MF_BYPOSITION|MF_CHECKED);
   }
  }
  for(auto& pair:submenus)theme::style(pair.second);
  theme::style(formatMenu);
  saveName(settings,L"LastSource",profile);
  if(!requestedFormat.empty() && !chosenFormat){
   requestedFormat.clear();
   MessageBox(win,L"The driver did not accept the selected format. PC TV is using Automatic.",L"PC TV",MB_ICONINFORMATION);
  }
 }else{
  stop();
  wchar_t msg[200];
  swprintf_s(msg,L"Could not open video (0x%08X). Close other camera apps and retry from Input.",hr);
  status=msg;
 }
}
constexpr UINT_PTR cursorTimer=2;
bool cursorHidden=false;
POINT lastPointer{};
void resetPointer(bool arm){
 KillTimer(win,cursorTimer);
 if(cursorHidden) SetCursor(LoadCursor(nullptr,IDC_ARROW));
 cursorHidden=false;
 if(!arm || !full || !GetCursorPos(&lastPointer) || WindowFromPoint(lastPointer)!=win)return;
 TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,win,0};
 TrackMouseEvent(&tracking);
 SetTimer(win,cursorTimer,2000,nullptr);
}
void toggle(){
 resetPointer(false);
 hideVolume();
 full=!full;
 RECT r;
 if(full){
  GetWindowRect(win,&saved);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfo(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi);
  r=mi.rcMonitor;
 }else r=saved;
 SetMenu(win,full?nullptr:bar);
 SetWindowLong(win,GWL_STYLE,(full?WS_POPUP:WS_OVERLAPPEDWINDOW)|WS_VISIBLE|WS_CLIPCHILDREN);
 SetWindowPos(win,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
 resize();
 if(full) resetPointer(true);
 updateBadge();
}
LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
 switch(msg){
 case WM_MEASUREITEM:theme::measure(*(MEASUREITEMSTRUCT*)lp);return TRUE;
 case WM_DRAWITEM:theme::draw(*(DRAWITEMSTRUCT*)lp);return TRUE;
 case WM_NOTIFY:{
  auto draw=(NMCUSTOMDRAW*)lp;
  if(draw->hdr.hwndFrom!=slider || draw->hdr.code!=NM_CUSTOMDRAW) break;
  if(draw->dwDrawStage!=CDDS_PREPAINT)return CDRF_DODEFAULT;
  using namespace theme;
  RECT r,thumb;
  GetClientRect(slider,&r);
  SendMessage(slider,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);
  int x=(thumb.left+thumb.right)/2,y=r.bottom/2;
  HDC dc=draw->hdc;
  fill(dc,r,navy);
  fill(dc,{px(5),y-px(2),r.right-px(5),y+px(2)},track);
  fill(dc,{px(5),y-px(2),x,y+px(2)},muted?dim:accent);
  int savedDC=SaveDC(dc);
  SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
  SetDCBrushColor(dc,muted?dim:ice);
  Ellipse(dc,x-px(7),y-px(7),x+px(7),y+px(7));
  RestoreDC(dc,savedDC);
  return CDRF_SKIPDEFAULT;
 }
 case WM_APP+2:
  if(FAILED(gpu.present())){
   stop();status=L"GPU preview interrupted. Select your input to restart.";
  }
  return 0;
 case WM_APP+1:finishRecord();return 0;
 case WM_COMMAND:
  if(wp>=30000 && wp-30000<choices.size() && !recording && selected>=0){
   int j=int(wp-30000);
   if(j!=chosenFormat){
    auto old=requestedFormat;
    requestedFormat=j?formatNames[j]:L"";
    openInput(selected);
    if(!gpu.active && !display){
     requestedFormat=old;openInput(selected);
     MessageBox(win,L"The selected format could not start. Restored the previous selection.",L"PC TV",MB_ICONWARNING);
    }
   }
   return 0;
  }
  if(wp==20999 && !recording && soundControl){
   includeAudio=!includeAudio;saveDevice();refreshRecord();return 0;
  }
  if(wp>=21000 && wp-21000<=microphones.size() && !recording && (display||gpu.active)){
   stopSound();capture::writer.audio={};
   audioIndex=int(wp-21000)-1;
   audioId=audioIndex<0?L"":identity(microphones[audioIndex]);
   if(audioIndex>=0 && microphones[audioIndex].first.find(L"Microphone")!=wstring::npos)muted=true;
   if(FAILED(startSound())){stopSound();MessageBox(win,L"Audio input unavailable. Video can still be recorded.",L"PC TV",MB_ICONWARNING);}
   saveDevice();resize();refreshRecord();return 0;
  }
  if(wp==6) recordCommand();
  if(wp==7 && !recording)recordCommand(true);
  if(wp>=20000 && wp<20006 && gpu.active && !capture::encoder.session){
   mode=DWORD(wp-20000);
   CheckMenuRadioItem(modes,20000,20005,UINT(wp),MF_BYCOMMAND);
   saveDevice();
   return 0;
  }
  if(!recording && wp>=100 && wp-100<devices.size()) openInput(int(wp-100));
  if(wp==1){stop();status=L"Preview stopped. Choose a source from Input.";}
  if(wp==2 && !recording){
   auto previous=profile;
   stop();status=L"Choose a source from Input.";scan();
   for(int i=0;i<(int)devices.size();i++)if(deviceKey(i)==previous){openInput(i);break;}
  }
  if(wp==3) toggle();
  if(wp==4 && volume) applyLevel(level,!muted);
  return 0;
 case WM_HSCROLL:
  if(volume && (HWND)lp==slider && LOWORD(wp)!=TB_ENDTRACK)
   applyLevel((int)SendMessage(slider,TBM_GETPOS,0,0),false);
  return 0;
 case WM_SETCURSOR:
  if(full && cursorHidden && LOWORD(lp)==HTCLIENT){
   SetCursor(nullptr);
   return TRUE;
  }
  break;
 case WM_MOUSEMOVE:
  // Window changes can produce mouse messages without physical movement.
  if(full){
   POINT pt;
   if(GetCursorPos(&pt) && (pt.x!=lastPointer.x || pt.y!=lastPointer.y)) resetPointer(true);
  }
  return 0;
 case WM_MOUSELEAVE:
  if(full) resetPointer(false);
  return 0;
 case WM_ACTIVATE:
  if(full) resetPointer(LOWORD(wp)!=WA_INACTIVE);
  break;
 case WM_MOUSEWHEEL:{
  // Accumulate partial detents from high-resolution wheels and touchpads.
  static int remainder=0;
  if(!volume){remainder=0;return 0;}
  remainder+=GET_WHEEL_DELTA_WPARAM(wp);
  int steps=remainder/WHEEL_DELTA;
  remainder%=WHEEL_DELTA;
  if(steps && SUCCEEDED(applyLevel(int(level)+5*steps,false))) showVolume();
  return 0;
 }
 case WM_KEYDOWN:
  if(volume && (wp==VK_UP || wp==VK_DOWN))
   applyLevel(int(level)+(wp==VK_UP?5:-5),false);
  if(wp=='R' && !(lp&(1<<30))) recordCommand((GetKeyState(VK_SHIFT)&0x8000)!=0);
  if(wp=='M' && !(lp&(1<<30))) SendMessage(w,WM_COMMAND,4,0);
  if(!(lp&(1<<30)) && (wp==VK_F11 || (wp==VK_ESCAPE && full))) toggle();
  return 0;
 case WM_LBUTTONDBLCLK: toggle();return 0;
 case WM_SIZE: resize();return 0;
 case WM_DISPLAYCHANGE: if(display) display->DisplayModeChanged();return 0;
 case WM_TIMER:
 if(wp==cursorTimer){
  KillTimer(w,cursorTimer);
  POINT pt;
  if(full && GetCursorPos(&pt) && WindowFromPoint(pt)==w){
   if(pt.x!=lastPointer.x || pt.y!=lastPointer.y) resetPointer(true);
   else {cursorHidden=true;SetCursor(nullptr);}
  }
  return 0;
 }
 if(display||gpu.active){
  LONG x=gpu.width,y=gpu.height; int n=0;
  if(display)display->GetNativeVideoSize(&x,&y,nullptr,nullptr);
  if(quality) quality->get_FramesDrawn(&n);
  wstring title=L"PC TV   |   "+devices[selected].first+L"   |   "+to_wstring(x)+L" x "+to_wstring(y);
  if(gpu.active && gpu.actual>=0){
   title+=L"   |   "+wstring(labels[gpu.actual]);
   if(gpu.actual>=2)title+=L" "+to_wstring(gpu.ow)+L"x"+to_wstring(gpu.oh);
   if(mode>=2 && gpu.actual<2)title+=L" (RTX unavailable)";
   if(gpu.fps)title+=L"   "+to_wstring(gpu.fps)+L" fps live";
   if(chosenFormat && choices[chosenFormat].interval){
    wchar_t rate[48];
    swprintf_s(rate,L" (%.2f requested)",1e7/choices[chosenFormat].interval);
    title+=rate;
   }
  }
  if(display)title+=L"   |   Compatibility preview";
  if(quality && n>0){
   int rate=0;
   title+=L"   |   Live";
   if(SUCCEEDED(quality->get_AvgFrameRate(&rate)) && rate>0)
    title+=L" "+to_wstring((rate+50)/100)+L" fps";
  }
  {
   OAFilterState state=State_Stopped;
   if(soundControl && soundControl->GetState(0,&state)==S_OK && state==State_Running)
    title+=(muted?L"   |   Muted  ":L"   |   Volume  ")+to_wstring(level)+L"%";
   else title+=audioId.empty()?L"   |   No audio":L"   |   Audio unavailable";
   if(audioBlockMs>0) title+=L" ("+to_wstring(audioBlockMs)+L" ms blocks)";
  }
  if(recording){
   auto sec=(GetTickCount64()-capture::writer.started)/1000;
   wchar_t clock[64];swprintf_s(clock,L"REC %02llu:%02llu:%02llu   |   ",sec/3600,sec/60%60,sec%60);
   title=clock+title;
   if(!capture::writer.withAudio)title+=L"   |   Video only";
   if(capture::encoder.rtx)title+=L"   |   REC 1440p";
   title+=capture::writer.mp4.process?L"   MP4":L"   MKV";
  }
  SetWindowText(w,title.c_str());
 }return 0;
 case WM_APP:{
  long code; LONG_PTR a,b;
  while(events && events->GetEvent(&code,&a,&b,0)==S_OK){
   events->FreeEventParams(code,a,b);
   if(code==EC_ERRORABORT || code==EC_DEVICE_LOST || code==EC_COMPLETE){
    stop();status=L"Video interrupted. Reconnect the device and refresh inputs.";
   }
  }
 }return 0;
 case WM_PAINT:{
  PAINTSTRUCT p; HDC dc=BeginPaint(w,&p);
  using namespace theme;
  RECT client;GetClientRect(w,&client);
  int background=SaveDC(dc);
  if(display) ExcludeClipRect(dc,videoRect.left,videoRect.top,videoRect.right,videoRect.bottom);
  fill(dc,client,RGB(0,0,0));
  if(!IsRectEmpty(&footer)){
   fill(dc,footer,navy);
   SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ice);
   RECT text=footer;InflateRect(&text,-px(16),0);
   DrawText(dc,L"Volume",-1,&text,DT_SINGLELINE|DT_VCENTER);
   SetTextColor(dc,accent);
   DrawText(dc,muted?L"Muted":(to_wstring(level)+L"%").c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
  }
  RestoreDC(dc,background);
  if(display) display->RepaintVideo(w,dc);
  else if(!gpu.active){
   RECT r=videoRect;
   fill(dc,r,RGB(6,14,27));
   SetTextColor(dc,ice); SetBkMode(dc,TRANSPARENT);
   SelectObject(dc,font);
   DrawText(dc,status.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  }
  EndPaint(w,&p);
 }return 0;
 case WM_CLOSE:

  stop();DestroyWindow(w);return 0;
 case WM_DESTROY:PostQuitMessage(0);return 0;
 }
 return DefWindowProc(w,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){
 SetProcessDPIAware();
 theme::dpi=GetDpiForSystem();
 theme::font=CreateFont(-theme::px(14),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
  OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
 theme::brush=CreateSolidBrush(theme::navy);
 INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
 InitCommonControlsEx(&controls);
 DWORD bytes=sizeof(level);
 if(RegGetValue(HKEY_CURRENT_USER,settings,L"Volume",RRF_RT_REG_DWORD,nullptr,&level,&bytes)!=ERROR_SUCCESS || level>100) level=100;
 CoInitialize(nullptr);
 WNDCLASS wc{};
 wc.style=CS_DBLCLKS;wc.hInstance=instance;wc.lpfnWndProc=proc;
 wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.lpszClassName=L"PCTVViewer";
 wc.hIcon=LoadIcon(instance,MAKEINTRESOURCE(101));
 RegisterClass(&wc);
 bytes=sizeof(mode);
 if(RegGetValue(HKEY_CURRENT_USER,settings,L"VideoQuality",RRF_RT_REG_DWORD,nullptr,&mode,&bytes)!=ERROR_SUCCESS || mode>5) mode=4;
 defaultLevel=level;defaultMode=mode;defaultContainer=readOption(settings,L"RecordingFormat",1);
 audioMenu=CreatePopupMenu();formatMenu=CreatePopupMenu();
 bar=CreateMenu();inputs=CreatePopupMenu();modes=CreatePopupMenu();
 for(int j=0;j<6;++j)AppendMenu(modes,MF_STRING,20000+j,labels[j]);
 theme::style(modes);
 CheckMenuRadioItem(modes,20000,20005,20000+mode,MF_BYCOMMAND);
 AppendMenu(bar,MF_POPUP,(UINT_PTR)inputs,L"&Input");
 AppendMenu(bar,MF_STRING,1,L"&Stop");
 AppendMenu(bar,MF_STRING|MF_GRAYED,4,L"Mute (M)");
 AppendMenu(bar,MF_STRING,3,L"Full screen (F11)");
 AppendMenu(bar,MF_STRING|MF_GRAYED,6,L"Record (R)");
 AppendMenu(bar,MF_POPUP|MF_GRAYED,(UINT_PTR)modes,L"Video Quality");
 AppendMenu(bar,MF_STRING|MF_GRAYED,7,L"Record RTX 1440p (Shift+R)");
 AppendMenu(bar,MF_POPUP|MF_GRAYED,(UINT_PTR)audioMenu,L"Audio");
 AppendMenu(bar,MF_POPUP|MF_GRAYED,(UINT_PTR)formatMenu,L"Format");
 theme::style(bar);
 win=CreateWindow(wc.lpszClassName,L"PC TV",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1152,744,nullptr,bar,instance,nullptr);
 if(!win) return 1;
 HICON smallIcon=(HICON)LoadImage(instance,MAKEINTRESOURCE(101),IMAGE_ICON,GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
 SendMessage(win,WM_SETICON,ICON_SMALL,(LPARAM)smallIcon);
 SendMessage(win,WM_SETICON,ICON_BIG,(LPARAM)wc.hIcon);
 WNDCLASS popupClass{};
 popupClass.hInstance=instance;
 popupClass.lpfnWndProc=volumeProc;
 popupClass.lpszClassName=L"PCTVVolumePopup";
 RegisterClass(&popupClass);
 volumePopup=CreateWindowEx(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
  popupClass.lpszClassName,L"",WS_POPUP,0,0,0,0,win,nullptr,instance,nullptr);
 SetLayeredWindowAttributes(volumePopup,0,235,LWA_ALPHA);
 recBadge=CreateWindowEx(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
  popupClass.lpszClassName,L"REC",WS_POPUP,0,0,0,0,win,nullptr,instance,nullptr);
 SetLayeredWindowAttributes(recBadge,0,235,LWA_ALPHA);
 BOOL dark=TRUE;
 DwmSetWindowAttribute(win,20,&dark,sizeof(dark));
 DwmSetWindowAttribute(win,35,&theme::navy,sizeof(COLORREF));
 DwmSetWindowAttribute(win,36,&theme::ice,sizeof(COLORREF));
 DwmSetWindowAttribute(win,34,&theme::track,sizeof(COLORREF));
 slider=CreateWindow(TRACKBAR_CLASS,L"PC TV volume",WS_CHILD|TBS_NOTICKS|TBS_TOOLTIPS,
                     0,0,0,0,win,(HMENU)5,instance,nullptr);
 SendMessage(slider,TBM_SETRANGE,TRUE,MAKELONG(0,100));
 scan();resize();ShowWindow(win,SW_SHOW);
 auto last=readName(settings,L"LastSource");
 for(int i=0;i<(int)devices.size();i++)
  if(last.empty()?devices[i].first==L"USB3.0 HD Video":deviceKey(i)==last){openInput(i);break;}
 MSG msg;
 while(GetMessage(&msg,nullptr,0,0)>0){
  // The trackbar's native wheel handler uses a different step size.
  if(msg.hwnd==slider && msg.message==WM_MOUSEWHEEL) msg.hwnd=win;
  if(msg.hwnd==slider && msg.message==WM_KEYDOWN && (msg.wParam==VK_UP ||
     msg.wParam==VK_DOWN || msg.wParam=='R' || msg.wParam=='M' || msg.wParam==VK_ESCAPE || msg.wParam==VK_F11))
   msg.hwnd=win;
  TranslateMessage(&msg);DispatchMessage(&msg);
 }
 DeleteObject(theme::font);DeleteObject(theme::brush);
 devices.clear();microphones.clear();CoUninitialize();return 0;
}





