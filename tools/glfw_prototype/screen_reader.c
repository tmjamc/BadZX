#include "screen_reader.h"

#include <stdio.h>
#include <string.h>

#include "platform.h"

#ifdef _WIN32

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dwmapi.h>

#define ACQUIRE_TIMEOUT_MILLISECONDS 100
#define RESTARTS_MAX 50
#define NO_FRAME     (-1)

typedef struct
{
    IDXGIFactory1* factory;
    IDXGIAdapter1* adapter;
    IDXGIOutput* output;
    IDXGIOutput1* output1;
    ID3D11Device* device;
    ID3D11DeviceContext* context;
    IDXGIOutputDuplication* duplication;
    ID3D11Texture2D* staging; // Two rows, one for each mark
    RECT desktop;
} Reader;

#define RELEASE(object) if ((object) != NULL) { IUnknown_Release((IUnknown*)(object)); (object) = NULL; }

static bool fail(Screen_reader_Result* result, const char* what, HRESULT code)
{
    snprintf(result->error, sizeof(result->error), "%s (0x%08lx)", what, (unsigned long)code);
    return false;
}

// Finds the monitor that shows a point of the desktop
static bool find_output(Reader* reader, POINT point)
{
    for (UINT i = 0; IDXGIFactory1_EnumAdapters1(reader->factory, i, &reader->adapter) == S_OK; i++)
    {
        for (UINT j = 0; IDXGIAdapter1_EnumOutputs(reader->adapter, j, &reader->output) == S_OK; j++)
        {
            DXGI_OUTPUT_DESC desc;
            if (IDXGIOutput_GetDesc(reader->output, &desc) == S_OK && desc.AttachedToDesktop && PtInRect(&desc.DesktopCoordinates, point))
            {
                reader->desktop = desc.DesktopCoordinates;
                return true;
            }

            RELEASE(reader->output);
        }

        RELEASE(reader->adapter);
    }

    return false;
}

static bool open_reader(Reader* reader, POINT point, Screen_reader_Result* result)
{
    HRESULT code = CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&reader->factory);
    if (FAILED(code))
    {
        return fail(result, "CreateDXGIFactory1", code);
    }

    if (!find_output(reader, point))
    {
        return fail(result, "The monitor was not found", 0);
    }

    code = D3D11CreateDevice((IDXGIAdapter*)reader->adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &reader->device, NULL, &reader->context);
    if (FAILED(code))
    {
        return fail(result, "D3D11CreateDevice", code);
    }

    code = IDXGIOutput_QueryInterface(reader->output, &IID_IDXGIOutput1, (void**)&reader->output1);
    if (FAILED(code))
    {
        return fail(result, "IDXGIOutput1", code);
    }

    code = IDXGIOutput1_DuplicateOutput(reader->output1, (IUnknown*)reader->device, &reader->duplication);
    if (FAILED(code))
    {
        return fail(result, "DuplicateOutput", code);
    }

    DXGI_OUTDUPL_DESC desc;
    IDXGIOutputDuplication_GetDesc(reader->duplication, &desc);

    if (desc.ModeDesc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
    {
        return fail(result, "Unexpected pixel format", (HRESULT)desc.ModeDesc.Format);
    }

    const D3D11_TEXTURE2D_DESC staging_desc =
    {
        .Width = MARK_WIDTH, .Height = 2, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = { 1, 0 },
        .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ
    };

    code = ID3D11Device_CreateTexture2D(reader->device, &staging_desc, NULL, &reader->staging);
    return SUCCEEDED(code) || fail(result, "CreateTexture2D", code);
}

static void close_reader(Reader* reader)
{
    RELEASE(reader->staging);
    RELEASE(reader->duplication);
    RELEASE(reader->context);
    RELEASE(reader->device);
    RELEASE(reader->output1);
    RELEASE(reader->output);
    RELEASE(reader->adapter);
    RELEASE(reader->factory);
}

// Returns the number of the frame, or NO_FRAME if it isn't a mark
static int decode_mark(const uint8_t* row)
{
    int value = 0;

    for (int i = 0; i < MARK_CELLS; i++)
    {
        const uint8_t* pixel = row + (i * MARK_CELL_SIZE + MARK_CELL_SIZE / 2) * 4; // B, G, R
        const bool blue = pixel[0] > 127;
        const bool green = pixel[1] > 127;
        const bool red = pixel[2] > 127;

        if (blue != red || (i == 0 || i == MARK_CELLS - 1) != (red && !green) || (green && !red))
        {
            return NO_FRAME;
        }

        if (i > 0 && i < MARK_CELLS - 1)
        {
            value = value << 1 | green;
        }
    }

    return value;
}

static int read_frame(Reader* reader, IDXGIResource* resource, int x, int top, int bottom)
{
    ID3D11Texture2D* texture;
    if (FAILED(IDXGIResource_QueryInterface(resource, &IID_ID3D11Texture2D, (void**)&texture)))
    {
        return NO_FRAME;
    }

    const int rows[] = { top, bottom };
    for (UINT i = 0; i < 2; i++)
    {
        const UINT left = (UINT)(x - reader->desktop.left);
        const UINT y = (UINT)(rows[i] - reader->desktop.top + MARK_CELL_SIZE / 2);
        const D3D11_BOX box = { left, y, 0, left + MARK_WIDTH, y + 1, 1 };
        ID3D11DeviceContext_CopySubresourceRegion(reader->context, (ID3D11Resource*)reader->staging, 0, 0, i, 0, (ID3D11Resource*)texture, 0, &box);
    }

    ID3D11Texture2D_Release(texture);

    D3D11_MAPPED_SUBRESOURCE map;
    if (FAILED(ID3D11DeviceContext_Map(reader->context, (ID3D11Resource*)reader->staging, 0, D3D11_MAP_READ, 0, &map)))
    {
        return NO_FRAME;
    }

    const int first = decode_mark((const uint8_t*)map.pData);
    const int second = decode_mark((const uint8_t*)map.pData + map.RowPitch);
    ID3D11DeviceContext_Unmap(reader->context, (ID3D11Resource*)reader->staging, 0);

    return first == second ? first : NO_FRAME;
}

bool Screen_reader_run(int x, int top, int bottom, int milliseconds, Screen_reader_Result* result)
{
    memset(result, 0, sizeof(*result));

    Reader reader = { 0 };
    const POINT point = { x, top };
    bool ok = open_reader(&reader, point, result);

    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);

    const int64_t end_tick = Platform_get_ticks() + milliseconds * PLATFORM_TICKS_PER_MILLISECOND;
    int last_frame = NO_FRAME;

    while (ok && Platform_get_ticks() < end_tick)
    {
        DXGI_OUTDUPL_FRAME_INFO info;
        IDXGIResource* resource = NULL;

        const HRESULT code = IDXGIOutputDuplication_AcquireNextFrame(reader.duplication, ACQUIRE_TIMEOUT_MILLISECONDS, &info, &resource);
        if (code == DXGI_ERROR_WAIT_TIMEOUT)
        {
            continue;
        }

        if (code == DXGI_ERROR_ACCESS_LOST && result->restarts < RESTARTS_MAX)
        {
            result->restarts++;
            close_reader(&reader);
            ok = open_reader(&reader, point, result);
            continue;
        }

        if (FAILED(code))
        {
            ok = fail(result, "AcquireNextFrame", code);
            break;
        }

        // 0 when only the mouse moved
        if (info.LastPresentTime.QuadPart != 0)
        {
            const int frame = read_frame(&reader, resource, x, top, bottom);
            result->updates++;

            if (frame == NO_FRAME)
            {
                result->incomplete++;
            }
            else if (frame != last_frame && result->frame_count < SCREEN_READER_FRAMES_MAX)
            {
                const double seconds = (double)info.LastPresentTime.QuadPart / (double)frequency.QuadPart;
                result->frames[result->frame_count].tick = (int64_t)(seconds * (double)PLATFORM_TICKS_PER_SECOND);
                result->frames[result->frame_count].frame = (uint16_t)frame;
                result->frame_count++;
                last_frame = frame;
            }
        }

        RELEASE(resource);
        IDXGIOutputDuplication_ReleaseFrame(reader.duplication);
    }

    close_reader(&reader);
    return ok;
}

double Screen_reader_get_composition_rate(void)
{
    DWM_TIMING_INFO info = { .cbSize = sizeof(info) };

    if (FAILED(DwmGetCompositionTimingInfo(NULL, &info)) || info.rateRefresh.uiDenominator == 0)
    {
        return 0.0;
    }

    return (double)info.rateRefresh.uiNumerator / (double)info.rateRefresh.uiDenominator;
}

#else

bool Screen_reader_run(int x, int top, int bottom, int milliseconds, Screen_reader_Result* result)
{
    (void)x;
    (void)top;
    (void)bottom;
    (void)milliseconds;

    memset(result, 0, sizeof(*result));
    snprintf(result->error, sizeof(result->error), "only on Windows");
    return false;
}

double Screen_reader_get_composition_rate(void)
{
    return 0.0;
}

#endif
