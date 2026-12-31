#include <windows.h>
#include <stdio.h>
#include <vector>
#include <wrl/client.h>
#include "vsr.h"
using namespace Microsoft::WRL;
int main(){
 ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;
 HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c);
 printf("gpu %x\n",hr);if(FAILED(hr))return 1;
 Vsr v; bool ok=v.init(d.Get(),c.Get());printf("init %x params %p\n",v.result,v.params);fflush(stdout);
 if(ok){
 ComPtr<ID3D11Texture2D>a,b;
 D3D11_TEXTURE2D_DESC t{1920,1080,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_RENDER_TARGET};
 d->CreateTexture2D(&t,nullptr,&a);t.Width=2560;t.Height=1440;d->CreateTexture2D(&t,nullptr,&b);

 std::vector<unsigned> pattern(1920*1080);
 for(int y=0;y<1080;y++)for(int x=0;x<1920;x++){
  unsigned k=((x/5+y/4)%2)*120+((x^y)%64);
  pattern[y*1920+x]=0xff000000|k*0x10101;
 }
 c->UpdateSubresource(a.Get(),0,nullptr,pattern.data(),1920*4,0);
 ComPtr<ID3D11Texture2D> read;
 t.BindFlags=0;t.Usage=D3D11_USAGE_STAGING;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
 d->CreateTexture2D(&t,nullptr,&read);
 std::vector<BYTE> prev;
 for(int i=1;i<=5;i++){
 int q=i==5?4:i;
 for(int j=0;j<5;j++)if(!v.evaluate(c.Get(),a.Get(),b.Get(),q))return 2;
 c->CopyResource(read.Get(),b.Get());
 D3D11_MAPPED_SUBRESOURCE data{};
 if(FAILED(c->Map(read.Get(),0,D3D11_MAP_READ,0,&data)))return 3;
 int changes=0;std::vector<BYTE> curr;
 for(int y=0;y<1440;y+=4)for(int x=0;x<2560;x+=4){
  BYTE val=((BYTE*)data.pData)[y*data.RowPitch+x*4];
  if(prev.size() && prev[curr.size()]!=val)++changes;
  curr.push_back(val);
 }
 prev.swap(curr);c->Unmap(read.Get(),0);
 printf("level %d result %x changed samples %d\n",q,v.result,changes);
 }
 }
 v.close();
}
