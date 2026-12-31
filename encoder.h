#pragma once
#include <d3d11.h>
#include "nvEncodeAPI.h"

// NVENC emits Annex B. Matroska AVC uses a decoder configuration record
// and length-prefixed NAL units instead of start codes.
namespace capture {
struct Encoder {
 HMODULE dll=nullptr;
 NV_ENCODE_API_FUNCTION_LIST api{};
 void* session=nullptr;
 NV_ENC_REGISTERED_PTR registered=nullptr;
 NV_ENC_OUTPUT_PTR output=nullptr;
 ComPtr<ID3D11Texture2D> input;
 Bytes config;
 bool broken=false;
 unsigned w=2560,h=1440;
 bool rtx=false;
 static constexpr auto format=NV_ENC_BUFFER_FORMAT_ABGR; // DXGI RGBA, little endian
 template<class Fn> static void units(const BYTE* data,size_t size,Fn emit){
  size_t start=0,zeros=0;
  for(size_t i=0;i<size;++i){
   if(!data[i]){++zeros;continue;}
   if(data[i]==1 && zeros>=2){
    if(start && i-zeros>start)emit(data+start,i-zeros-start);
    start=i+1;
   }
   zeros=0;
  }
  if(start && size>start)emit(data+start,size-start);
 }
 bool open(ID3D11Device* dev,bool enhanced,int width,int height){
  rtx=enhanced;w=rtx?2560:width;h=rtx?1440:height;
  broken=false;
  dll=LoadLibraryExW(L"nvEncodeAPI64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
  if(!dll)return false;
  auto create=(decltype(&NvEncodeAPICreateInstance))GetProcAddress(dll,"NvEncodeAPICreateInstance");
  api={};api.version=NV_ENCODE_API_FUNCTION_LIST_VER;
  if(!create || create(&api))return false;
  NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS openParams{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
  openParams.deviceType=NV_ENC_DEVICE_TYPE_DIRECTX;openParams.device=dev;
  openParams.apiVersion=NVENCAPI_VERSION;
  if(api.nvEncOpenEncodeSessionEx(&openParams,&session))return false;
  NV_ENC_INITIALIZE_PARAMS init{NV_ENC_INITIALIZE_PARAMS_VER};
  init.encodeGUID=NV_ENC_CODEC_H264_GUID;init.presetGUID=NV_ENC_PRESET_P4_GUID;
  init.tuningInfo=NV_ENC_TUNING_INFO_LOW_LATENCY;
  init.encodeWidth=init.darWidth=w;init.encodeHeight=init.darHeight=h;
  init.frameRateNum=60;init.frameRateDen=1;init.enablePTD=1;
  NV_ENC_PRESET_CONFIG preset{NV_ENC_PRESET_CONFIG_VER};
  auto& cfg=preset.presetCfg;cfg.version=NV_ENC_CONFIG_VER;
  if(api.nvEncGetEncodePresetConfigEx(session,init.encodeGUID,init.presetGUID,init.tuningInfo,&preset))return false;
  cfg.profileGUID=NV_ENC_H264_PROFILE_HIGH_GUID;
  cfg.frameIntervalP=1;cfg.gopLength=60;
  cfg.encodeCodecConfig.h264Config.idrPeriod=60;
  auto& rc=cfg.rcParams;
  rc.enableLookahead=0;rc.lookaheadDepth=0;rc.zeroReorderDelay=1;
  rc.rateControlMode=NV_ENC_PARAMS_RC_VBR;
  rc.averageBitRate=32000000;rc.maxBitRate=60000000;rc.targetQuality=18;
  init.encodeConfig=&cfg;
  if(api.nvEncInitializeEncoder(session,&init))return false;
  BYTE buf[4096];uint32_t count=0;
  NV_ENC_SEQUENCE_PARAM_PAYLOAD seq{NV_ENC_SEQUENCE_PARAM_PAYLOAD_VER};
  seq.spsppsBuffer=buf;seq.inBufferSize=sizeof(buf);seq.outSPSPPSPayloadSize=&count;
  if(api.nvEncGetSequenceParams(session,&seq))return false;
  Bytes sps,pps;
  units(buf,count,[&](const BYTE* p,size_t n){
   if((*p&31)==7)sps.assign(p,p+n);
   if((*p&31)==8)pps.assign(p,p+n);
  });
  if(sps.size()<4 || pps.empty())return false;
  config={1,sps[1],sps[2],sps[3],255,225};
  put(config,sps.size(),2);config.insert(config.end(),sps.begin(),sps.end());
  config.push_back(1);put(config,pps.size(),2);config.insert(config.end(),pps.begin(),pps.end());
  D3D11_TEXTURE2D_DESC desc{w,h,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET};
  if(FAILED(dev->CreateTexture2D(&desc,nullptr,&input)))return false;
  NV_ENC_REGISTER_RESOURCE reg{NV_ENC_REGISTER_RESOURCE_VER};
  reg.resourceType=NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX;
  reg.resourceToRegister=input.Get();reg.width=w;reg.height=h;reg.bufferFormat=format;
  if(api.nvEncRegisterResource(session,&reg))return false;
  registered=reg.registeredResource;
  NV_ENC_CREATE_BITSTREAM_BUFFER bit{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
  if(api.nvEncCreateBitstreamBuffer(session,&bit))return false;
  output=bit.bitstreamBuffer;
  return true;
 }
 bool submit(ID3D11DeviceContext* ctx,ID3D11Texture2D* src){
  ctx->CopyResource(input.Get(),src);
  NV_ENC_MAP_INPUT_RESOURCE map{NV_ENC_MAP_INPUT_RESOURCE_VER};
  map.registeredResource=registered;
  if(api.nvEncMapInputResource(session,&map))return false;
  NV_ENC_PIC_PARAMS pic{NV_ENC_PIC_PARAMS_VER};
  pic.inputBuffer=map.mappedResource;pic.bufferFmt=format;pic.outputBitstream=output;
  pic.inputWidth=w;pic.inputHeight=h;pic.pictureStruct=NV_ENC_PIC_STRUCT_FRAME;
  NV_ENC_LOCK_BITSTREAM bit{NV_ENC_LOCK_BITSTREAM_VER};
  bit.outputBitstream=output;
  bool ok=false;
  if(!api.nvEncEncodePicture(session,&pic) && !api.nvEncLockBitstream(session,&bit)){
   try{
    Bytes frame;bool key=false;
    units((BYTE*)bit.bitstreamBufferPtr,bit.bitstreamSizeInBytes,[&](const BYTE* p,size_t n){
     if((*p&31)==5)key=true;
     put(frame,n,4);frame.insert(frame.end(),p,p+n);
    });
    if(!frame.empty()){writer.push(false,frame.data(),long(frame.size()),true,key);ok=true;}
   }catch(...){ok=false;}
   api.nvEncUnlockBitstream(session,output);
  }
  api.nvEncUnmapInputResource(session,map.mappedResource);
  return ok;
 }
 void close(){
  rtx=false;
  if(output)api.nvEncDestroyBitstreamBuffer(session,output);
  if(registered)api.nvEncUnregisterResource(session,registered);
  if(session)api.nvEncDestroyEncoder(session);
  input.Reset();session=nullptr;registered=nullptr;output=nullptr;
  if(dll)FreeLibrary(dll);
  dll=nullptr;config.clear();
 }
} encoder;
}
