/* Research reproducer for upstream report draft #11 (not for upstream inclusion).
 *
 * Clears the rectangle (2,3)-(6,7) of an 8x8 RGBA8 render target with
 * ID3D11DeviceContext1::ClearView and reads the texture back.
 * Expected: only those 16 pixels change.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o d3d11-clearview.exe d3d11-clearview.c -ld3d11 -ldxguid
 */
#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>

int main(void)
{
    static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_1};
    D3D11_TEXTURE2D_DESC desc = {8, 8, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
            D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    const float black[4] = {0, 0, 0, 0}, red[4] = {1, 0, 0, 1};
    const D3D11_RECT rect = {2, 3, 6, 7};
    ID3D11DeviceContext1 *context1;
    ID3D11RenderTargetView *rtv;
    ID3D11DeviceContext *context;
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Texture2D *tex, *staging;
    D3D_FEATURE_LEVEL level;
    ID3D11Device *device;
    unsigned int inside = 0, outside = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, levels, ARRAYSIZE(levels),
                           D3D11_SDK_VERSION, &device, &level, &context);
    printf("D3D11CreateDevice: %#lx, feature level %#x\n", hr, level);
    if (FAILED(hr)) return 1;
    if (FAILED(hr = ID3D11DeviceContext_QueryInterface(context, &IID_ID3D11DeviceContext1, (void **)&context1)))
    {
        printf("no ID3D11DeviceContext1: %#lx\n", hr);
        return 1;
    }

    ID3D11Device_CreateTexture2D(device, &desc, NULL, &tex);
    ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)tex, NULL, &rtv);
    ID3D11DeviceContext_ClearRenderTargetView(context, rtv, black);
    ID3D11DeviceContext1_ClearView(context1, (ID3D11View *)rtv, red, &rect, 1);

    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device_CreateTexture2D(device, &desc, NULL, &staging);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)staging, (ID3D11Resource *)tex);
    ID3D11DeviceContext_Map(context, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &map);
    for (unsigned int y = 0; y < 8; y++)
    {
        const DWORD *row = (const DWORD *)((const BYTE *)map.pData + y * map.RowPitch);
        for (unsigned int x = 0; x < 8; x++)
        {
            BOOL in = x >= 2 && x < 6 && y >= 3 && y < 7;
            BOOL is_red = row[x] == 0xff0000ff;
            putchar(is_red ? 'R' : '.');
            if (in && is_red) inside++;
            if (!in && is_red) outside++;
        }
        putchar('\n');
    }
    ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)staging, 0);
    printf("red inside rect: %u/16, red outside rect: %u (expect 16 and 0)\n", inside, outside);
    return inside == 16 && !outside ? 0 : 1;
}
