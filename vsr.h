#pragma once
#include <d3d11.h>
#include "ngx/nvsdk_ngx.h"
#pragma comment(lib,"ngx/nvsdk_ngx_s.lib")
#pragma comment(lib,"d3d11.lib")
struct Vsr {
 NVSDK_NGX_Parameter* params=nullptr;
 NVSDK_NGX_Handle* feature=nullptr;
 ID3D11Device* device=nullptr;
 NVSDK_NGX_Result result{};
 bool init(ID3D11Device* d,ID3D11DeviceContext* c){
  NVSDK_NGX_FeatureCommonInfo info{};
  wchar_t dir[MAX_PATH];GetTempPathW(MAX_PATH,dir);
  result=NVSDK_NGX_D3D11_Init_with_ProjectID("a6320888-9ac2-4e85-87b1-258c66f6368d",NVSDK_NGX_ENGINE_TYPE_CUSTOM,"1.0",dir,d,&info);
  if(NVSDK_NGX_FAILED(result))return false;
  device=d;
  result=NVSDK_NGX_D3D11_GetCapabilityParameters(&params);
  if(NVSDK_NGX_FAILED(result))return false;
  // The NGX 1.5 common header labels the RTX Video slot Reserved16.
  // Guard it with the driver's VSR capability (legacy feature 5 is different).
  int available=0;
  result=params->Get("VSR.Available",&available);
  if(NVSDK_NGX_FAILED(result) || !available)return false;
  params->Set("CreationNodeMask",1u);
  params->Set("VisibilityNodeMask",1u);
  result=NVSDK_NGX_D3D11_CreateFeature(c,NVSDK_NGX_Feature_Reserved16,params,&feature);
  return NVSDK_NGX_SUCCEED(result);
 }
 bool evaluate(ID3D11DeviceContext* c,ID3D11Texture2D* src,ID3D11Texture2D* dst,unsigned level){
  D3D11_TEXTURE2D_DESC a,b;src->GetDesc(&a);dst->GetDesc(&b);
  params->Set("Input1",(ID3D11Resource*)src);params->Set("Output",(ID3D11Resource*)dst);
  params->Set("Rect.X",0u);params->Set("Rect.Y",0u);
  params->Set("Rect.W",a.Width);params->Set("Rect.H",a.Height);
  params->Set("OutRect.X",0u);params->Set("OutRect.Y",0u);
  params->Set("OutRect.W",b.Width);params->Set("OutRect.H",b.Height);
  params->Set("VSR.QualityLevel",level);
  result=NVSDK_NGX_D3D11_EvaluateFeature(c,feature,params);
  return NVSDK_NGX_SUCCEED(result);
 }
 void close(){
  if(feature)NVSDK_NGX_D3D11_ReleaseFeature(feature);
  if(params)NVSDK_NGX_D3D11_DestroyParameters(params);
  if(device)NVSDK_NGX_D3D11_Shutdown1(device);
  device=nullptr;params=nullptr;feature=nullptr;
 }
};
#pragma comment(lib,"advapi32.lib")








