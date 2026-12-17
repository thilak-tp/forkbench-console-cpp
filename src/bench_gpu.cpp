#include "bench.hpp"

#include "cancel.hpp"
#include "collect.hpp"
#include "console.hpp"
#include "winutil.hpp"

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cstring>
#include <iostream>
#include <string>

namespace fb {
namespace {

constexpr uint32_t kGroups = 2048;
constexpr uint32_t kThreadsPerGroup = 64;
constexpr uint32_t kThreads = kGroups * kThreadsPerGroup;
constexpr int kGpuFlopsPerIter = 16;

const char* kShader = R"HLSL(
cbuffer Params : register(b0) {
    uint g_iter;
    uint g_count;
    uint g_pad0;
    uint g_pad1;
};

RWStructuredBuffer<float> Out : register(u0);

[numthreads(64, 1, 1)]
void FlopCS(uint3 id : SV_DispatchThreadID) {
    float b = 1.000000119f + float(id.x & 255u) * 0.000000119f;
    float c = 0.999999881f;
    float a0 = 0.20f + b;
    float a1 = 0.31f + c;
    float a2 = 0.42f + b;
    float a3 = 0.53f + c;
    float a4 = 0.64f + b;
    float a5 = 0.75f + c;
    float a6 = 0.86f + b;
    float a7 = 0.97f + c;
    uint n = g_iter;
    [loop]
    for (uint i = 0; i < n; ++i) {
        a0 = mad(a0, b, c);
        a1 = mad(a1, b, c);
        a2 = mad(a2, b, c);
        a3 = mad(a3, b, c);
        a4 = mad(a4, c, b);
        a5 = mad(a5, c, b);
        a6 = mad(a6, c, b);
        a7 = mad(a7, c, b);
    }
    Out[id.x] = a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7;
}

StructuredBuffer<float4> Src : register(t0);
RWStructuredBuffer<float4> Dst : register(u0);

[numthreads(64, 1, 1)]
void CopyCS(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= g_count) return;
    float4 v = Src[i];
    Dst[i] = v * 1.000000119f + 0.000000119f;
}
)HLSL";

template <class T>
struct ComPtr {
    T* p = nullptr;
    ~ComPtr() { if (p) p->Release(); }
    T** put() {
        if (p) {
            p->Release();
            p = nullptr;
        }
        return &p;
    }
    T* get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
};

struct Params {
    uint32_t iter;
    uint32_t count;
    uint32_t pad0;
    uint32_t pad1;
};

bool compileShader(const char* entry, ComPtr<ID3DBlob>& blob, std::string& error) {
    ID3DBlob* code = nullptr;
    ID3DBlob* errors = nullptr;
    const HRESULT hr = D3DCompile(kShader, std::strlen(kShader), "forkbench.hlsl", nullptr, nullptr, entry, "cs_5_0",
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        if (errors && errors->GetBufferPointer()) error = static_cast<const char*>(errors->GetBufferPointer());
        else error = "The compute shader failed to compile.";
        if (errors) errors->Release();
        if (code) code->Release();
        return false;
    }
    if (errors) errors->Release();
    blob.p = code;
    return true;
}

double dispatchSeconds(ID3D11DeviceContext* context, ID3D11Query* begin, ID3D11Query* end, ID3D11Query* disjoint,
                       uint32_t groups) {
    const long long freq = qpcFreq();
    const long long cpuStart = qpcNow();
    context->Begin(disjoint);
    context->End(begin);
    context->Dispatch(groups, 1, 1);
    context->End(end);
    context->End(disjoint);
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
    for (;;) {
        const HRESULT hr = context->GetData(disjoint, &data, sizeof(data), 0);
        if (hr != S_FALSE) break;
        if (gCancel.load(std::memory_order_relaxed)) return -1;
        Sleep(0);
    }
    const double cpuSeconds = qpcElapsed(cpuStart, freq);
    uint64_t t0 = 0;
    uint64_t t1 = 0;
    if (!data.Disjoint && data.Frequency != 0 &&
        context->GetData(begin, &t0, sizeof(t0), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
        context->GetData(end, &t1, sizeof(t1), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && t1 > t0) {
        return static_cast<double>(t1 - t0) / static_cast<double>(data.Frequency);
    }
    return cpuSeconds;
}

}  // namespace

void runGpuBench(const SystemSnapshot& system, const RunOptions& opt, GpuBenchResult& out) {
    if (gCancel.load(std::memory_order_relaxed)) return;
    const int index = primaryGpuIndex(system.gpus);
    if (index < 0) {
        out.note = "No hardware GPU was available for DirectCompute.";
        return;
    }
    const GpuInfo& chosen = system.gpus[static_cast<size_t>(index)];
    out.adapter = chosen.name;
    if (!chosen.computeCapable) {
        out.note = "This adapter does not support Direct3D feature level 11.0 compute.";
        return;
    }

    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.put()))) || !factory) {
        out.note = "DXGI could not be created for the GPU benchmark.";
        return;
    }
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapters1(static_cast<UINT>(index), adapter.put())) || !adapter) {
        out.note = "The selected GPU adapter could not be opened.";
        return;
    }

    static const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
    };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL got = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(adapter.get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels, 4, D3D11_SDK_VERSION,
                                   device.put(), &got, context.put());
    if (FAILED(hr) || !device || !context) {
        out.note = "Direct3D 11 could not create a device on the selected GPU.";
        return;
    }

    ComPtr<ID3DBlob> flopBlob;
    ComPtr<ID3DBlob> copyBlob;
    std::string compileError;
    if (!compileShader("FlopCS", flopBlob, compileError) || !compileShader("CopyCS", copyBlob, compileError)) {
        out.note = compileError.empty() ? "Compute shader compilation failed." : compileError;
        return;
    }
    ComPtr<ID3D11ComputeShader> flopShader;
    ComPtr<ID3D11ComputeShader> copyShader;
    if (FAILED(device->CreateComputeShader(flopBlob->GetBufferPointer(), flopBlob->GetBufferSize(), nullptr, flopShader.put())) ||
        FAILED(device->CreateComputeShader(copyBlob->GetBufferPointer(), copyBlob->GetBufferSize(), nullptr, copyShader.put()))) {
        out.note = "The GPU rejected the compute shaders.";
        return;
    }

    Params params{64, kThreads, 0, 0};
    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(Params);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ComPtr<ID3D11Buffer> constants;
    if (FAILED(device->CreateBuffer(&cbDesc, nullptr, constants.put()))) {
        out.note = "The GPU constant buffer could not be created.";
        return;
    }
    auto updateParams = [&](uint32_t iter, uint32_t count) {
        params.iter = iter;
        params.count = count;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(constants.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, &params, sizeof(params));
            context->Unmap(constants.get(), 0);
        }
    };

    D3D11_BUFFER_DESC outDesc{};
    outDesc.ByteWidth = kThreads * sizeof(float);
    outDesc.Usage = D3D11_USAGE_DEFAULT;
    outDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    outDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    outDesc.StructureByteStride = sizeof(float);
    ComPtr<ID3D11Buffer> flopOut;
    if (FAILED(device->CreateBuffer(&outDesc, nullptr, flopOut.put()))) {
        out.note = "The GPU result buffer could not be created.";
        return;
    }
    D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
    uavDesc.Format = DXGI_FORMAT_UNKNOWN;
    uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavDesc.Buffer.NumElements = kThreads;
    ComPtr<ID3D11UnorderedAccessView> flopUav;
    if (FAILED(device->CreateUnorderedAccessView(flopOut.get(), &uavDesc, flopUav.put()))) {
        out.note = "The GPU result view could not be created.";
        return;
    }

    D3D11_QUERY_DESC eventDesc{D3D11_QUERY_TIMESTAMP, 0};
    D3D11_QUERY_DESC disjointDesc{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
    ComPtr<ID3D11Query> tsBegin;
    ComPtr<ID3D11Query> tsEnd;
    ComPtr<ID3D11Query> tsDisjoint;
    if (FAILED(device->CreateQuery(&eventDesc, tsBegin.put())) || FAILED(device->CreateQuery(&eventDesc, tsEnd.put())) ||
        FAILED(device->CreateQuery(&disjointDesc, tsDisjoint.put()))) {
        out.note = "GPU timing queries could not be created.";
        return;
    }

    consoleStatus("Measuring graphics compute on " + chosen.name);
    context->CSSetShader(flopShader.get(), nullptr, 0);
    ID3D11UnorderedAccessView* flopViews[] = {flopUav.get()};
    context->CSSetUnorderedAccessViews(0, 1, flopViews, nullptr);
    ID3D11Buffer* cb = constants.get();
    context->CSSetConstantBuffers(0, 1, &cb);

    auto timeFlops = [&](uint32_t iter) {
        updateParams(iter, kThreads);
        return dispatchSeconds(context.get(), tsBegin.get(), tsEnd.get(), tsDisjoint.get(), kGroups);
    };
    uint32_t iters = 64;
    double sample = timeFlops(iters);
    if (sample < 0) return;
    if (sample > 0.005) {
        const double scaled = static_cast<double>(iters) * (0.20 / sample);
        iters = static_cast<uint32_t>(std::max(16.0, std::min(scaled, 200000.0)));
    }
    sample = timeFlops(iters);
    if (sample > 0.70 && iters > 16) {
        iters = std::max(16u, iters / 2);
        sample = timeFlops(iters);
    }
    double flopSeconds = 0;
    double flopWork = 0;
    int flopPasses = 0;
    while (!gCancel.load(std::memory_order_relaxed) && flopSeconds < opt.gpuSeconds && flopPasses < 12) {
        const double seconds = timeFlops(iters);
        if (seconds <= 0) break;
        flopSeconds += seconds;
        flopWork += static_cast<double>(kThreads) * iters * kGpuFlopsPerIter;
        ++flopPasses;
    }
    if (flopSeconds > 0) out.flops = flopWork / flopSeconds;

    ID3D11UnorderedAccessView* none = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);

    uint64_t copyBytes = 256ull << 20;
    if (chosen.dedicatedVram >= (2ull << 30)) copyBytes = 512ull << 20;
    else if (chosen.dedicatedVram > 0 && chosen.dedicatedVram < copyBytes * 2) {
        copyBytes = std::max<uint64_t>(32ull << 20, chosen.dedicatedVram / 2);
    }
    if (chosen.dedicatedVram == 0) copyBytes = 64ull << 20;

    ComPtr<ID3D11Buffer> src;
    ComPtr<ID3D11Buffer> dst;
    ComPtr<ID3D11ShaderResourceView> srcView;
    ComPtr<ID3D11UnorderedAccessView> dstView;
    uint32_t elements = 0;
    bool copyReady = false;
    while (copyBytes >= (32ull << 20)) {
        elements = static_cast<uint32_t>((copyBytes / 16ull) & ~63ull);
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = elements * 16u;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = 16;
        if (FAILED(device->CreateBuffer(&desc, nullptr, src.put()))) {
            copyBytes /= 2;
            continue;
        }
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(device->CreateBuffer(&desc, nullptr, dst.put()))) {
            copyBytes /= 2;
            continue;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_UNKNOWN;
        srv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        srv.Buffer.NumElements = elements;
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_UNKNOWN;
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = elements;
        if (FAILED(device->CreateShaderResourceView(src.get(), &srv, srcView.put())) ||
            FAILED(device->CreateUnorderedAccessView(dst.get(), &uav, dstView.put()))) {
            copyBytes /= 2;
            continue;
        }
        copyReady = true;
        break;
    }

    if (copyReady && !gCancel.load(std::memory_order_relaxed)) {
        consoleStatus("Measuring video memory copy");
        context->CSSetShader(copyShader.get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[] = {srcView.get()};
        context->CSSetShaderResources(0, 1, srvs);
        ID3D11UnorderedAccessView* uavs[] = {dstView.get()};
        context->CSSetUnorderedAccessViews(0, 1, uavs, nullptr);
        updateParams(1, elements);
        const uint32_t groups = elements / kThreadsPerGroup;
        double seconds = 0;
        int passes = 0;
        while (!gCancel.load(std::memory_order_relaxed) && seconds < opt.gpuSeconds && passes < 40) {
            const double one = dispatchSeconds(context.get(), tsBegin.get(), tsEnd.get(), tsDisjoint.get(), groups);
            if (one <= 0) break;
            seconds += one;
            ++passes;
        }
        if (seconds > 0 && passes > 0) {
            out.copyBytes = (static_cast<double>(passes) * elements * 16.0 * 2.0) / seconds;
        }
        ID3D11ShaderResourceView* noSrv = nullptr;
        context->CSSetShaderResources(0, 1, &noSrv);
        context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    }

    out.ran = out.flops > 0 && !gCancel.load(std::memory_order_relaxed);
    if (out.note.empty()) {
        out.note = "DirectX compute, with no window. Copy speed counts data read and data written.";
        if (out.copyBytes <= 0) out.note += " The video-memory copy did not finish.";
    }
}

}  // namespace fb
