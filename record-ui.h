#include <shobjidl.h>
#pragma comment(lib,"uuid.lib")

// FileSaveDialog updates the suggested extension when the file type changes.
bool chooseRecordingPath(bool upscale,wstring& path){
 ComPtr<IFileSaveDialog> dialog;
 if(FAILED(CoCreateInstance(CLSID_FileSaveDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))))return false;
 COMDLG_FILTERSPEC types[]={{L"MP4 video - H.264 (*.mp4)",L"*.mp4"},
                            {L"Matroska video (*.mkv)",L"*.mkv"}};
 DWORD index=container;
 SYSTEMTIME t;GetLocalTime(&t);
 wchar_t stamp[80];
 swprintf_s(stamp,L"PC TV %04d-%02d-%02d %02d-%02d-%02d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
 wstring name=upscale?wstring(L"1440p ")+labels[mode]+L" - "+stamp:wstring(stamp);
 dialog->SetTitle(upscale?L"Save RTX 1440p recording":L"Save recording");
 dialog->SetOptions(FOS_FORCEFILESYSTEM|FOS_OVERWRITEPROMPT|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR);
 if(FAILED(dialog->SetFileTypes(2,types)) || FAILED(dialog->SetFileTypeIndex(index)) ||
    FAILED(dialog->SetDefaultExtension(index==1?L"mp4":L"mkv")) ||
    FAILED(dialog->SetFileName(name.c_str())) || FAILED(dialog->Show(win)))return false;
 ComPtr<IShellItem> item;
 PWSTR result=nullptr;
 if(FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&result)))return false;
 path=result;CoTaskMemFree(result);
 auto ext=wcsrchr(path.c_str(),L'.');
 if(!ext || (_wcsicmp(ext,L".mp4") && _wcsicmp(ext,L".mkv"))){
  MessageBox(win,L"Choose a filename ending in .mp4 or .mkv.",L"PC TV",MB_ICONWARNING);
  return false;
 }
 return true;
}
bool readyToRecord(){
 return gpu.active && gpu.width && gpu.height;
}
void refreshRecord(){
 recording=capture::writer.file!=nullptr;
 EnableMenuItem(bar,5,MF_BYPOSITION|(gpu.active && !capture::encoder.session?MF_ENABLED:MF_GRAYED));
 refreshSources();updateBadge();
 EnableMenuItem(bar,7,MF_BYCOMMAND|(!recording && readyToRecord() && gpu.active?MF_ENABLED:MF_GRAYED));
 EnableMenuItem(bar,6,MF_BYCOMMAND|(readyToRecord()?MF_ENABLED:MF_GRAYED));
 DrawMenuBar(win);
 if(display||gpu.active)SendMessage(win,WM_TIMER,1,0);
}
void finishRecord(){
 if(!recording)return;
 bool interrupted=capture::encoder.session && capture::encoder.broken;
 bool mp4=capture::writer.mp4.process!=nullptr;
 bool ok=capture::writer.finish();
 capture::encoder.close();
 refreshRecord();
 if(!ok && mp4){
  wstring message=L"MP4 could not be finalized. Check disk space and FFmpeg, or select MKV.";
  auto& partial=capture::writer.mp4.partial;
  if(GetFileAttributesW(partial.c_str())!=INVALID_FILE_ATTRIBUTES)
   message+=L"\n\nA temporary file remains at\n"+partial;
  MessageBox(win,message.c_str(),L"PC TV",MB_ICONWARNING);
 }
 else if(interrupted)MessageBox(win,L"RTX processing or hardware encoding stopped. Check the captured file.",L"PC TV",MB_ICONWARNING);
 else if(!ok)MessageBox(win,L"The recording may be incomplete. Check available space and the USB connection.",L"PC TV",MB_ICONWARNING);
}
void recordCommand(bool upscale=false){
 if(recording){finishRecord();return;}
 if(!readyToRecord()){
  MessageBox(win,L"Recording needs an active Direct3D preview. Try another capture format.",L"PC TV",MB_ICONINFORMATION);
  return;
 }
 if(upscale && (!gpu.active || mode<2 || gpu.actual!=mode || !gpu.vsr.feature)){
  MessageBox(win,L"Choose an available RTX level under Video Quality before recording at 1440p.",L"PC TV",MB_ICONINFORMATION);
  return;
 }
 if(includeAudio && !audioId.empty() && (!soundControl || !capture::writer.audio.nAvgBytesPerSec)){
  if(MessageBox(win,L"The selected audio input is unavailable. Record video only?",L"PC TV",MB_YESNO|MB_ICONWARNING)!=IDYES)return;
 }
 wstring path;
 if(!chooseRecordingPath(upscale,path) || !readyToRecord())return;
 DWORD format=_wcsicmp(wcsrchr(path.c_str(),L'.'),L".mp4")==0?1:2;
 bool encode=upscale || !capture::writer.video.biWidth;
 if(encode && !capture::encoder.open(gpu.dev.Get(),upscale,gpu.width,gpu.height)){
  capture::encoder.close();
  MessageBox(win,L"Could not start NVIDIA H.264 encoding. Check the driver or choose another capture format.",L"PC TV",MB_ICONERROR);
  return;
 }
 if(!capture::writer.begin(path.c_str(),encode?&capture::encoder.config:nullptr,includeAudio && soundControl && capture::writer.audio.nAvgBytesPerSec,capture::encoder.w,capture::encoder.h)){
  capture::encoder.close();
  MessageBox(win,format==1?L"Could not start MP4. Check the FFmpeg installation or select MKV.":L"Could not start recording. Choose a writable folder with enough space.",L"PC TV",MB_ICONERROR);
 }else{container=format;saveDevice();}
 refreshRecord();
}
