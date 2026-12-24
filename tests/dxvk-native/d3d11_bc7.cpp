// Uploads BC7 textures through DXVK native in every way D3D11 has and compares the texels that
// shaders read with what the blocks hold: initial data with mips smaller than a block, a texture
// without data, a partial update, copies between textures, from a staging texture and from a
// texture of another format, an array slice and an sRGB view. Where DXVK encodes BC7 to ASTC, the
// smooth blocks of these checks come back within a few steps.
// With `d3d11_bc7 <blocks> <texels>` it also uploads the BC7 blocks of the first file, reads them
// back, prints the PSNR against the second file (16 RGBA8 texels per block, row by row), and the
// GPU time of the upload; a third argument names a file for the texels read back.
// Prints one PASS or FAIL line per check; exits nonzero on any failure.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include <d3d11.h>

#include "d3d11_bc7_shaders.h"

namespace {

using Texel = std::array<int, 4>;

struct Block {
    std::array<uint8_t, 16> data = {};
    std::array<Texel, 16> texels = {};
};

// A BC7 block of mode 6: a line between two RGBA colors with 16 steps.
Block makeBlock(const Texel& first, const Texel& second, const std::array<unsigned, 16>& indices) {
    static constexpr unsigned Weights[16] = {0,  4,  9,  13, 17, 21, 26, 30,
                                             34, 38, 43, 47, 51, 55, 60, 64};
    Block block;
    unsigned position = 0;
    auto put = [&](unsigned value, unsigned count) {
        for (unsigned i = 0; i < count; i++, position++) {
            block.data[position / 8] |= uint8_t(((value >> i) & 1u) << (position % 8));
        }
    };
    put(1u << 6, 7);
    for (unsigned c = 0; c < 4; c++) {
        put(unsigned(first[c]) >> 1, 7);
        put(unsigned(second[c]) >> 1, 7);
    }
    put(unsigned(first[0]) & 1u, 1);
    put(unsigned(second[0]) & 1u, 1);
    for (unsigned i = 0; i < 16; i++) {
        put(indices[i], i ? 4 : 3);
        for (unsigned c = 0; c < 4; c++) {
            const unsigned a = (unsigned(first[c]) & ~1u) | (unsigned(first[0]) & 1u);
            const unsigned b = (unsigned(second[c]) & ~1u) | (unsigned(second[0]) & 1u);
            const unsigned weight = Weights[indices[i]];
            block.texels[i][c] = int(((64 - weight) * a + weight * b + 32) / 64);
        }
    }
    return block;
}

// A block whose colors depend on its place and on the seed, with a ramp along its diagonal.
Block placedBlock(unsigned x, unsigned y, unsigned seed) {
    const int step = int((x * 11 + y * 7 + seed * 53) % 200);
    const Texel first = {step, 220 - step, 30 + step / 2, 90 + step / 2};
    const Texel second = {step + 20, 236 - step, 40 + step / 2, 106 + step / 2};
    std::array<unsigned, 16> indices = {};
    for (unsigned i = 0; i < 16; i++) {
        indices[i] = ((i & 3u) + (i >> 2)) * 2;
    }
    return makeBlock(first, second, indices);
}

// Blocks of one subresource, with the texels they hold.
struct Surface {
    UINT width = 0;
    UINT height = 0;
    std::vector<Block> blocks;

    UINT columns() const {
        return (width + 3) / 4;
    }
    UINT rows() const {
        return (height + 3) / 4;
    }
    UINT pitch() const {
        return columns() * 16;
    }

    std::vector<uint8_t> bytes() const {
        std::vector<uint8_t> result;
        for (const Block& block : blocks) {
            result.insert(result.end(), block.data.begin(), block.data.end());
        }
        return result;
    }

    Texel texel(UINT x, UINT y) const {
        return blocks[y / 4 * columns() + x / 4].texels[y % 4 * 4 + x % 4];
    }
};

Surface makeSurface(UINT width, UINT height, unsigned seed) {
    Surface surface = {width, height, {}};
    for (UINT y = 0; y < surface.rows(); y++) {
        for (UINT x = 0; x < surface.columns(); x++) {
            surface.blocks.push_back(placedBlock(x, y, seed));
        }
    }
    return surface;
}

struct Shape {
    UINT width;
    UINT height;
    UINT mips;
    UINT layers;
};

int linearFromSrgb(int value) {
    const double v = value / 255.0;
    return int(
        std::lround(255.0 * (v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4))));
}

std::vector<char> readFile(const char* path) {
    std::ifstream file(path, std::ios::binary);
    return std::vector<char>(std::istreambuf_iterator<char>(file), {});
}

class Harness {
  public:
    bool init() {
        D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr,
                                             0, D3D11_SDK_VERSION, &m_device, &level, &m_context);
        std::printf("D3D11CreateDevice hr=0x%08x level=0x%x\n", unsigned(hr), unsigned(level));
        return SUCCEEDED(hr) && SUCCEEDED(m_device->CreateComputeShader(
                                    cs_texels, sizeof(cs_texels), nullptr, &m_shader));
    }

    int failures() const {
        return m_failures;
    }

    // The first upload waits for its pipeline, which the driver compiles
    void firstUploadTest() {
        const auto start = std::chrono::steady_clock::now();
        std::vector<Surface> surface = {makeSurface(16, 16, 4)};
        ID3D11Texture2D* texture = create({16, 16, 1, 1}, &surface);
        expect("first upload", read(texture, 0, 0), surface[0]);
        release(texture);
        const std::chrono::duration<double, std::milli> passed =
            std::chrono::steady_clock::now() - start;
        std::printf("  first upload and read took %.0f ms\n", passed.count());
    }

    void initialDataTest() {
        // 20x12 has mips of 10x6, 5x3, 2x1 and 1x1
        std::vector<Surface> mips;
        mips.reserve(5);
        for (unsigned m = 0; m < 5; m++) {
            mips.push_back(makeSurface(std::max(20u >> m, 1u), std::max(12u >> m, 1u), m));
        }
        ID3D11Texture2D* texture = create({20, 12, 5, 1}, &mips);
        for (unsigned m = 0; m < 5; m++) {
            expect("initial data, mip " + std::to_string(m), read(texture, m, 0), mips[m]);
        }
        release(texture);
    }

    void emptyTest() {
        ID3D11Texture2D* texture = create({64, 32, 3, 2}, nullptr);
        for (unsigned layer = 0; layer < 2; layer++) {
            for (unsigned m = 0; m < 3; m++) {
                expectColor("texture without data, layer " + std::to_string(layer) + " mip " +
                                std::to_string(m),
                            read(texture, m, layer), {0, 0, 0, 0});
            }
        }
        release(texture);
    }

    void updateTest() {
        std::vector<Surface> whole = {makeSurface(62, 30, 1)};
        ID3D11Texture2D* texture = create({62, 30, 1, 1}, &whole);

        // Blocks in the middle, then those cut off by the right and bottom edges
        const D3D11_BOX boxes[] = {{8, 4, 0, 24, 16, 1}, {48, 20, 0, 64, 32, 1}};
        for (const D3D11_BOX& box : boxes) {
            const Surface part = makeSurface(box.right - box.left, box.bottom - box.top, 5);
            m_context->UpdateSubresource(texture, 0, &box, part.bytes().data(), part.pitch(), 0);
            place(whole[0], part, box.left, box.top);
        }
        expect("partial updates", read(texture, 0, 0), whole[0]);
        release(texture);
    }

    void copyTest() {
        std::vector<Surface> first = {makeSurface(64, 64, 2)};
        std::vector<Surface> second = {makeSurface(64, 64, 3)};
        ID3D11Texture2D* source = create({64, 64, 1, 1}, &first);
        ID3D11Texture2D* target = create({64, 64, 1, 1}, &second);

        const D3D11_BOX box = {16, 8, 0, 48, 24, 1};
        m_context->CopySubresourceRegion(target, 0, 4, 32, 0, source, 0, &box);
        place(second[0], cut(first[0], box), 4, 32);
        expect("copy between textures", read(target, 0, 0), second[0]);

        m_context->CopySubresourceRegion(target, 0, 20, 36, 0, target, 0, &box);
        place(second[0], cut(second[0], box), 20, 36);
        expect("copy within a texture", read(target, 0, 0), second[0]);

        const Surface staged = makeSurface(32, 16, 6);
        ID3D11Texture2D* staging = createFlat(DXGI_FORMAT_BC7_UNORM, 32, 16, D3D11_USAGE_STAGING, 0,
                                              D3D11_CPU_ACCESS_WRITE, nullptr, 0);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(m_context->Map(staging, 0, D3D11_MAP_WRITE, 0, &mapped))) {
            const std::vector<uint8_t> bytes = staged.bytes();
            for (UINT row = 0; row < staged.rows(); row++) {
                std::memcpy(static_cast<uint8_t*>(mapped.pData) + size_t(row) * mapped.RowPitch,
                            bytes.data() + size_t(row) * staged.pitch(), staged.pitch());
            }
            m_context->Unmap(staging, 0);
        }
        m_context->CopySubresourceRegion(target, 0, 32, 0, 0, staging, 0, nullptr);
        place(second[0], staged, 32, 0);
        expect("copy from a staging texture", read(target, 0, 0), second[0]);

        const D3D11_BOX inner = {4, 4, 0, 24, 12, 1};
        m_context->CopySubresourceRegion(target, 0, 40, 48, 0, staging, 0, &inner);
        place(second[0], cut(staged, inner), 40, 48);
        expect("copy from the middle of a staging texture", read(target, 0, 0), second[0]);

        const Surface words = makeSurface(32, 16, 8);
        ID3D11Texture2D* uints =
            createFlat(DXGI_FORMAT_R32G32B32A32_UINT, 8, 4, D3D11_USAGE_DEFAULT,
                       D3D11_BIND_SHADER_RESOURCE, 0, words.bytes().data(), words.pitch());
        m_context->CopySubresourceRegion(target, 0, 0, 48, 0, uints, 0, nullptr);
        place(second[0], words, 0, 48);
        expect("copy from a texture of blocks as texels", read(target, 0, 0), second[0]);

        release(uints);
        release(staging);
        release(target);
        release(source);
    }

    void viewTest() {
        std::vector<Surface> slices = {makeSurface(16, 16, 1), makeSurface(16, 16, 9)};
        ID3D11Texture2D* texture = create({16, 16, 1, 2}, &slices);
        expect("slice 0", read(texture, 0, 0), slices[0]);
        expect("slice 1", read(texture, 0, 1), slices[1]);

        Surface linear = slices[1];
        for (Block& block : linear.blocks) {
            for (Texel& texel : block.texels) {
                for (unsigned c = 0; c < 3; c++) {
                    texel[c] = linearFromSrgb(texel[c]);
                }
            }
        }
        expect("sRGB view", read(texture, 0, 1, DXGI_FORMAT_BC7_UNORM_SRGB), linear);
        release(texture);
    }

    void fileTest(const char* blockPath, const char* texelPath, const char* outPath) {
        std::vector<char> blocks = readFile(blockPath);
        const std::vector<char> texels = readFile(texelPath);
        const size_t count = blocks.size() / 16;
        if (count == 0 || texels.size() < count * 64) {
            check("files with blocks and their texels", false);
            return;
        }

        const UINT columns = std::min<UINT>(512u, UINT(count));
        const UINT rows = UINT((count + columns - 1) / columns);
        blocks.resize(size_t(columns) * rows * 16);
        ID3D11Texture2D* texture = create({columns * 4, rows * 4, 1, 1}, nullptr);

        // The upload before these compiled the pipeline; the first ones run at the clock of an idle
        // GPU
        double milliseconds = 0.0;
        for (unsigned i = 0; i < 8; i++) {
            milliseconds = gpuTime([&] {
                m_context->UpdateSubresource(texture, 0, nullptr, blocks.data(), columns * 16, 0);
            });
        }
        const std::vector<uint32_t> got = read(texture, 0, 0);
        release(texture);

        std::vector<uint32_t> ordered(count * 16);
        double squares[2] = {};
        double alphaSquares = 0.0;
        size_t samples[2] = {};
        int worst = 0;
        for (size_t b = 0; b < count; b++) {
            const uint8_t* want = reinterpret_cast<const uint8_t*>(texels.data()) + b * 64;
            bool opaque = true;
            for (unsigned i = 0; i < 16; i++) {
                opaque = opaque && want[i * 4 + 3] == 255;
            }
            for (unsigned i = 0; i < 16; i++) {
                const size_t x = b % columns * 4 + i % 4;
                const size_t y = b / columns * 4 + i / 4;
                const uint32_t texel = got[y * columns * 4 + x];
                ordered[b * 16 + i] = texel;
                for (unsigned c = 0; c < 4; c++) {
                    const int difference = int((texel >> (8 * c)) & 0xffu) - int(want[i * 4 + c]);
                    worst = std::max(worst, std::abs(difference));
                    squares[opaque ? 0 : 1] += double(difference) * difference;
                    if (c == 3) {
                        alphaSquares += double(difference) * difference;
                    }
                }
            }
            samples[opaque ? 0 : 1] += 64;
        }

        auto psnr = [](double sum, size_t n) {
            return sum > 0.0 ? 10.0 * std::log10(255.0 * 255.0 * double(n) / sum) : 99.0;
        };
        const double total = psnr(squares[0] + squares[1], samples[0] + samples[1]);
        std::printf("%zu blocks: PSNR %.2f dB (opaque %.2f, with alpha %.2f, alpha channel %.2f), "
                    "largest difference %d, upload %.2f ms on the GPU\n",
                    count, total, psnr(squares[0], samples[0]), psnr(squares[1], samples[1]),
                    psnr(alphaSquares, count * 16), worst, milliseconds);
        check("blocks of the file read back above 40 dB", total > 40.0);

        if (outPath) {
            std::ofstream(outPath, std::ios::binary)
                .write(reinterpret_cast<const char*>(ordered.data()),
                       std::streamsize(ordered.size() * 4));
        }
    }

  private:
    // Each channel may be this far off, which ASTC's coarser weights need.
    static constexpr int Tolerance = 4;

    void check(const std::string& what, bool passed) {
        std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
        m_failures += passed ? 0 : 1;
    }

    static Surface cut(const Surface& surface, const D3D11_BOX& box) {
        Surface part = {box.right - box.left, box.bottom - box.top, {}};
        for (UINT y = 0; y < part.rows(); y++) {
            for (UINT x = 0; x < part.columns(); x++) {
                part.blocks.push_back(
                    surface.blocks[(box.top / 4 + y) * surface.columns() + box.left / 4 + x]);
            }
        }
        return part;
    }

    static void place(Surface& surface, const Surface& part, UINT left, UINT top) {
        for (UINT y = 0; y < part.rows(); y++) {
            for (UINT x = 0; x < part.columns(); x++) {
                surface.blocks[(top / 4 + y) * surface.columns() + left / 4 + x] =
                    part.blocks[y * part.columns() + x];
            }
        }
    }

    // Surfaces are those of the mips of one layer, or those of the layers of one mip.
    ID3D11Texture2D* create(const Shape& shape, const std::vector<Surface>* surfaces) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = shape.width;
        desc.Height = shape.height;
        desc.MipLevels = shape.mips;
        desc.ArraySize = shape.layers;
        desc.Format = DXGI_FORMAT_BC7_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        std::vector<std::vector<uint8_t>> bytes;
        std::vector<D3D11_SUBRESOURCE_DATA> data;
        if (surfaces) {
            for (const Surface& surface : *surfaces) {
                bytes.push_back(surface.bytes());
                data.push_back({bytes.back().data(), surface.pitch(), 0});
            }
        }
        ID3D11Texture2D* texture = nullptr;
        m_device->CreateTexture2D(&desc, surfaces ? data.data() : nullptr, &texture);
        return texture;
    }

    ID3D11Texture2D* createFlat(DXGI_FORMAT format, UINT width, UINT height, D3D11_USAGE usage,
                                UINT binding, UINT access, const void* bytes, UINT pitch) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Usage = usage;
        desc.BindFlags = binding;
        desc.CPUAccessFlags = access;
        const D3D11_SUBRESOURCE_DATA data = {bytes, pitch, 0};
        ID3D11Texture2D* texture = nullptr;
        m_device->CreateTexture2D(&desc, bytes ? &data : nullptr, &texture);
        return texture;
    }

    std::vector<uint32_t> read(ID3D11Texture2D* texture, UINT mip, UINT layer,
                               DXGI_FORMAT format = DXGI_FORMAT_BC7_UNORM) {
        if (!texture) {
            return {};
        }
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        const UINT width = std::max(desc.Width >> mip, 1u);
        const UINT height = std::max(desc.Height >> mip, 1u);

        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
        viewDesc.Format = format;
        if (desc.ArraySize > 1) {
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            viewDesc.Texture2DArray = {mip, 1, layer, 1};
        } else {
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D = {mip, 1};
        }
        ID3D11ShaderResourceView* view = nullptr;
        m_device->CreateShaderResourceView(texture, &viewDesc, &view);

        D3D11_BUFFER_DESC bufferDesc = {};
        bufferDesc.ByteWidth = width * height * 4;
        bufferDesc.Usage = D3D11_USAGE_DEFAULT;
        bufferDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        bufferDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        ID3D11Buffer* buffer = nullptr;
        m_device->CreateBuffer(&bufferDesc, nullptr, &buffer);
        D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
        uavDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uavDesc.Buffer = {0, width * height, D3D11_BUFFER_UAV_FLAG_RAW};
        ID3D11UnorderedAccessView* uav = nullptr;
        m_device->CreateUnorderedAccessView(buffer, &uavDesc, &uav);

        m_context->CSSetShader(m_shader, nullptr, 0);
        m_context->CSSetShaderResources(0, 1, &view);
        m_context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
        m_context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
        m_context->ClearState();

        bufferDesc.Usage = D3D11_USAGE_STAGING;
        bufferDesc.BindFlags = 0;
        bufferDesc.MiscFlags = 0;
        bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Buffer* staging = nullptr;
        m_device->CreateBuffer(&bufferDesc, nullptr, &staging);
        m_context->CopyResource(staging, buffer);
        std::vector<uint32_t> texels(size_t(width) * height);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (SUCCEEDED(m_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
            std::memcpy(texels.data(), mapped.pData, texels.size() * 4);
            m_context->Unmap(staging, 0);
        }
        release(staging);
        release(uav);
        release(buffer);
        release(view);
        return texels;
    }

    double gpuTime(const std::function<void()>& work) {
        const D3D11_QUERY_DESC disjointDesc = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        const D3D11_QUERY_DESC stampDesc = {D3D11_QUERY_TIMESTAMP, 0};
        ID3D11Query* disjoint = nullptr;
        ID3D11Query* start = nullptr;
        ID3D11Query* end = nullptr;
        m_device->CreateQuery(&disjointDesc, &disjoint);
        m_device->CreateQuery(&stampDesc, &start);
        m_device->CreateQuery(&stampDesc, &end);
        m_context->Begin(disjoint);
        m_context->End(start);
        work();
        m_context->End(end);
        m_context->End(disjoint);

        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
        UINT64 from = 0;
        UINT64 to = 0;
        while (m_context->GetData(disjoint, &clock, sizeof(clock), 0) == S_FALSE) {
        }
        while (m_context->GetData(start, &from, sizeof(from), 0) == S_FALSE) {
        }
        while (m_context->GetData(end, &to, sizeof(to), 0) == S_FALSE) {
        }
        release(end);
        release(start);
        release(disjoint);
        return clock.Frequency ? double(to - from) * 1000.0 / double(clock.Frequency) : 0.0;
    }

    void expect(const std::string& what, const std::vector<uint32_t>& got, const Surface& want) {
        compare(what, got, want.width, want.height, [&](UINT x, UINT y) {
            return want.texel(x, y);
        });
    }

    void expectColor(const std::string& what, const std::vector<uint32_t>& got,
                     const Texel& color) {
        compare(what, got, UINT(got.size()), 1, [&](UINT, UINT) {
            return color;
        });
    }

    void compare(const std::string& what, const std::vector<uint32_t>& got, UINT width, UINT height,
                 const std::function<Texel(UINT, UINT)>& want) {
        int worst = got.empty() || got.size() != size_t(width) * height ? 255 : 0;
        for (UINT i = 0; worst < 255 && i < got.size(); i++) {
            const Texel texel = want(i % width, i / width);
            for (unsigned c = 0; c < 4; c++) {
                worst = std::max(worst, std::abs(int((got[i] >> (8 * c)) & 0xffu) - texel[c]));
            }
        }
        std::printf("  %s: largest difference %d\n", what.c_str(), worst);
        check(what, worst <= Tolerance);
    }

    static void release(IUnknown* object) {
        if (object) {
            object->Release();
        }
    }

    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    ID3D11ComputeShader* m_shader = nullptr;
    int m_failures = 0;
};

} // namespace

int main(int argc, char** argv) {
    Harness harness;
    if (!harness.init()) {
        return 1;
    }
    harness.firstUploadTest();
    harness.initialDataTest();
    harness.emptyTest();
    harness.updateTest();
    harness.copyTest();
    harness.viewTest();
    if (argc > 2) {
        harness.fileTest(argv[1], argv[2], argc > 3 ? argv[3] : nullptr);
    }
    std::printf("%d failures\n", harness.failures());
    return harness.failures() == 0 ? 0 : 1;
}
