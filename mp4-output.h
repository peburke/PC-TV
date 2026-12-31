#pragma once
#include <io.h>
#include <fcntl.h>

// Feed the capture muxer's live stream to FFmpeg. Only the two standard
// handles are inherited. Never pass a user-selected filename to a shell.
struct Mp4Output {
 HANDLE process=nullptr;
 wstring target,partial;
 FILE* start(const wchar_t* path,bool rtx){
  wchar_t local[MAX_PATH]{};
  DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
  if(!n || n>=MAX_PATH)return nullptr;
  wstring exe=wstring(local)+L"\\Microsoft\\WinGet\\Links\\ffmpeg.exe";
  if(GetFileAttributesW(exe.c_str())==INVALID_FILE_ATTRIBUTES)return nullptr;
  target=path;
  GUID id;wchar_t suffix[40];
  if(FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,suffix,40))return nullptr;
  partial=target.substr(0,target.find_last_of(L"\\/")+1)+L"PC-TV-"+suffix+L".partial.mp4";
  wstring cmd=L"\""+exe+L"\" -nostdin -hide_banner -loglevel error -n "
    L"-analyzeduration 400000 -probesize 4000000 -f matroska -i pipe:0 -map 0:v:0 -map 0:a:0? ";
  if(rtx)cmd+=L"-c:v copy ";
  else cmd+=L"-c:v h264_nvenc -preset p4 -pix_fmt yuv420p -rc vbr -cq 18 -b:v 18M -maxrate 36M "
            L"-fps_mode passthrough -enc_time_base:v 1:1000 ";
  cmd+=L"-c:a aac -b:a 192k -f mp4 \""+partial+L"\"";
  SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
  HANDLE reader,writer;
  if(!CreatePipe(&reader,&writer,&sa,1024*1024))return nullptr;
  SetHandleInformation(writer,HANDLE_FLAG_INHERIT,0);
  HANDLE nullOut=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_WRITE|FILE_SHARE_READ,&sa,OPEN_EXISTING,0,nullptr);
  HANDLE handles[]={reader,nullOut};
  STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);
  si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
  si.StartupInfo.hStdInput=reader;
  si.StartupInfo.hStdOutput=si.StartupInfo.hStdError=nullOut;
  SIZE_T bytes=0;
  InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
  vector<BYTE> attrs(bytes);
  si.lpAttributeList=(LPPROC_THREAD_ATTRIBUTE_LIST)attrs.data();
  PROCESS_INFORMATION pi{};
  if(InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes)){
   if(UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)
      && CreateProcessW(exe.c_str(),&cmd[0],nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,
                        nullptr,nullptr,&si.StartupInfo,&pi)){
    process=pi.hProcess;CloseHandle(pi.hThread);
   }
   DeleteProcThreadAttributeList(si.lpAttributeList);
  }
  CloseHandle(reader);
  if(nullOut!=INVALID_HANDLE_VALUE)CloseHandle(nullOut);
  if(!process){CloseHandle(writer);return nullptr;}
  int fd=_open_osfhandle((intptr_t)writer,_O_BINARY|_O_WRONLY);
  FILE* stream=fd<0?nullptr:_fdopen(fd,"wb");
  if(!stream){
   if(fd<0)CloseHandle(writer);else _close(fd);
   complete(false);
  }
  return stream;
 }
 bool complete(bool ok){
  if(!process)return ok;
  DWORD code=1;
  if(WaitForSingleObject(process,30000)==WAIT_OBJECT_0)GetExitCodeProcess(process,&code);
  CloseHandle(process);process=nullptr;
  // Keep the old destination intact until the MP4 trailer has been written.
  return ok && code==0 && MoveFileExW(partial.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING);
 }
};
