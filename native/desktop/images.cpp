// SPDX-License-Identifier: Apache-2.0
#include "core.hpp"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <wincodec.h>
#include <roapi.h>
#include <bcrypt.h>
#include <objidl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace bp {
namespace {
constexpr std::uint64_t sourceLimit = 20ull * 1024 * 1024;
constexpr std::uint64_t assetLimit = 80ull * 1024 * 1024;
constexpr std::uint64_t pixelLimit = 32ull * 1000 * 1000;
constexpr UINT edgeLimit = 4096;
using Bytes = std::vector<BYTE>;
using namespace winrt::Windows::Data::Json;

struct Apartment {
    HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
    Apartment() { if (FAILED(result) && result != RPC_E_CHANGED_MODE) throw std::runtime_error("The Windows image runtime could not be initialized."); }
    ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
};
void check(HRESULT result, const char* stage) {
    if (SUCCEEDED(result)) return;
    std::ostringstream message;
    message << stage << " (Windows error 0x" << std::hex << static_cast<unsigned long>(result) << ").";
    throw std::runtime_error(message.str());
}
bool equal(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
bool inside(const fs::path& parent, const fs::path& child) {
    auto a = parent.begin(), b = child.begin();
    for (; a != parent.end(); ++a, ++b) if (b == child.end() || !equal(a->wstring(), b->wstring())) return false;
    return true;
}
fs::path safe(const fs::path& root, const fs::path& path) {
    const auto value = fs::weakly_canonical(path);
    if (!inside(root, value) || !equal(root.root_path().wstring(), value.root_path().wstring()))
        throw std::runtime_error("Background storage must remain inside this workspace.");
    return value;
}
fs::path assetsDirectory(const fs::path& inputRoot, bool create) {
    const auto root = fs::canonical(inputRoot);
    const auto path = safe(root, root / L".local" / L"assets");
    if (create) fs::create_directories(path);
    if (!fs::is_directory(path)) throw std::runtime_error("The saved background folder is missing.");
    return safe(root, fs::canonical(path));
}
Bytes read(const fs::path& path, std::uint64_t limit) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("Choose a regular image file.");
    const auto size = fs::file_size(path);
    if (!size || size > limit) throw std::runtime_error(limit == sourceLimit ? "Choose an image no larger than 20 MiB." : "The saved background exceeds its size limit.");
    Bytes bytes(static_cast<std::size_t>(size));
    std::ifstream stream(path, std::ios::binary);
    if (!stream || !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("The image could not be read completely.");
    return bytes;
}
std::wstring id() {
    GUID value{}; check(CoCreateGuid(&value), "A temporary background filename could not be created");
    wchar_t text[40]{}; StringFromGUID2(value, text, 40);
    return std::wstring(text + 1, 36);
}
void atomicWrite(const fs::path& root, const fs::path& target, const Bytes& bytes) {
    const auto path = safe(root, target);
    const auto temp = extendedFilePath(safe(root, path.parent_path() / (L".pending-" + id())));
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("The background could not be staged on this project drive.");
    try {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 1024 * 1024));
            DWORD written = 0;
            if (!WriteFile(file, bytes.data() + offset, chunk, &written, nullptr) || written != chunk)
                throw std::runtime_error("The background could not be written completely.");
            offset += written;
        }
        if (!FlushFileBuffers(file)) throw std::runtime_error("The background could not be flushed to disk.");
        CloseHandle(file); file = INVALID_HANDLE_VALUE;
        safe(root, path);
        if (!MoveFileExW(temp.c_str(), extendedFilePath(path).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("The background could not be committed. The previous image was kept.");
    } catch (...) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        DeleteFileW(temp.c_str()); throw;
    }
}
std::wstring sha256(const Bytes& bytes) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    auto status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0) throw std::runtime_error("Windows SHA-256 is unavailable.");
    try {
        DWORD length = 0, returned = 0;
        if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&length), sizeof(length), &returned, 0) < 0)
            throw std::runtime_error("The image hash could not be initialized.");
        Bytes state(length);
        if (BCryptCreateHash(algorithm, &hash, state.data(), length, nullptr, 0, 0) < 0 ||
            BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0) < 0)
            throw std::runtime_error("The image hash could not be calculated.");
        std::array<BYTE, 32> digest{};
        if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            throw std::runtime_error("The image hash could not be completed.");
        BCryptDestroyHash(hash); hash = nullptr;
        BCryptCloseAlgorithmProvider(algorithm, 0); algorithm = nullptr;
        std::wostringstream text;
        for (BYTE value : digest) text << std::hex << std::setfill(L'0') << std::setw(2) << static_cast<unsigned>(value);
        return text.str();
    } catch (...) {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        throw;
    }
}
struct Pixels {
    UINT width = 0, height = 0, sourceWidth = 0, sourceHeight = 0;
    Bytes rgba;
};
UINT orientation(IWICBitmapFrameDecode* frame) {
    winrt::com_ptr<IWICMetadataQueryReader> metadata;
    if (FAILED(frame->GetMetadataQueryReader(metadata.put()))) return 1;
    for (const auto name : { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" }) {
        PROPVARIANT value{};
        const HRESULT result = metadata->GetMetadataByName(name, &value);
        UINT number = 1;
        if (SUCCEEDED(result)) {
            if (value.vt == VT_UI2) number = value.uiVal;
            else if (value.vt == VT_UI4) number = value.ulVal;
            else if (value.vt == VT_I2 && value.iVal > 0) number = value.iVal;
        }
        PropVariantClear(&value);
        if (SUCCEEDED(result)) return number >= 1 && number <= 8 ? number : 1;
    }
    return 1;
}
void orient(Pixels& pixels, UINT value) {
    if (value == 1) return;
    const UINT oldWidth = pixels.width, oldHeight = pixels.height;
    const UINT newWidth = value >= 5 ? oldHeight : oldWidth;
    const UINT newHeight = value >= 5 ? oldWidth : oldHeight;
    Bytes output(pixels.rgba.size());
    for (UINT y = 0; y < oldHeight; ++y) for (UINT x = 0; x < oldWidth; ++x) {
        UINT targetX = x, targetY = y;
        switch (value) {
        case 2: targetX = oldWidth - x - 1; break;
        case 3: targetX = oldWidth - x - 1; targetY = oldHeight - y - 1; break;
        case 4: targetY = oldHeight - y - 1; break;
        case 5: targetX = y; targetY = x; break;
        case 6: targetX = oldHeight - y - 1; targetY = x; break;
        case 7: targetX = oldHeight - y - 1; targetY = oldWidth - x - 1; break;
        case 8: targetX = y; targetY = oldWidth - x - 1; break;
        }
        std::copy_n(pixels.rgba.data() + (static_cast<std::size_t>(y) * oldWidth + x) * 4, 4,
                    output.data() + (static_cast<std::size_t>(targetY) * newWidth + targetX) * 4);
    }
    pixels.width = newWidth; pixels.height = newHeight; pixels.rgba = std::move(output);
}
Pixels decode(IWICImagingFactory* factory, Bytes& bytes, bool resize) {
    winrt::com_ptr<IWICStream> stream;
    check(factory->CreateStream(stream.put()), "The image stream could not be created");
    check(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size())), "The image stream could not be opened");
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()), "The image is damaged or its format is unsupported");
    UINT frames = 0; check(decoder->GetFrameCount(&frames), "The image frame count could not be read");
    if (frames != 1) throw std::runtime_error("Choose a still image. Animated or multi-page images are not supported yet.");
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, frame.put()), "The image frame could not be opened");
    Pixels pixels;
    check(frame->GetSize(&pixels.width, &pixels.height), "The image dimensions could not be read");
    pixels.sourceWidth = pixels.width; pixels.sourceHeight = pixels.height;
    if (!pixels.width || !pixels.height || static_cast<std::uint64_t>(pixels.width) * pixels.height > pixelLimit)
        throw std::runtime_error("Choose an image with at most 32 megapixels.");
    winrt::com_ptr<IWICBitmapSource> source = frame.as<IWICBitmapSource>();
    // Honor an embedded color profile when the installed decoder exposes one.
    UINT contexts = 0;
    if (SUCCEEDED(frame->GetColorContexts(0, nullptr, &contexts)) && contexts) {
        if (contexts > 16) throw std::runtime_error("The image contains too many color profiles.");
        std::vector<winrt::com_ptr<IWICColorContext>> holders(contexts);
        std::vector<IWICColorContext*> pointers(contexts);
        for (UINT i = 0; i < contexts; ++i) { check(factory->CreateColorContext(holders[i].put()), "The image color profile could not be read"); pointers[i] = holders[i].get(); }
        check(frame->GetColorContexts(contexts, pointers.data(), &contexts), "The image color profile is damaged");
        if (contexts) {
            winrt::com_ptr<IWICColorContext> destination;
            check(factory->CreateColorContext(destination.put()), "The output color profile could not be created");
            check(destination->InitializeFromExifColorSpace(1), "The output color profile could not be initialized");
            winrt::com_ptr<IWICColorTransform> transform;
            check(factory->CreateColorTransformer(transform.put()), "The image color conversion could not be created");
            check(transform->Initialize(source.get(), holders[0].get(), destination.get(), GUID_WICPixelFormat32bppRGBA), "The image color profile could not be converted to sRGB");
            source = transform.as<IWICBitmapSource>();
        }
    }
    winrt::com_ptr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(converter.put()), "The image pixel conversion could not be created");
    check(converter->Initialize(source.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom), "The image pixels could not be converted");
    const UINT stride = pixels.width * 4;
    pixels.rgba.resize(static_cast<std::size_t>(stride) * pixels.height);
    // Reading every source pixel is mandatory: a plausible header is insufficient.
    check(converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.rgba.size()), pixels.rgba.data()), "The image is incomplete or damaged");
    orient(pixels, orientation(frame.get()));
    if (resize && std::max(pixels.width, pixels.height) > edgeLimit) {
        const double scale = static_cast<double>(edgeLimit) / std::max(pixels.width, pixels.height);
        const UINT width = std::max(1u, static_cast<UINT>(std::lround(pixels.width * scale)));
        const UINT height = std::max(1u, static_cast<UINT>(std::lround(pixels.height * scale)));
        winrt::com_ptr<IWICBitmap> bitmap;
        check(factory->CreateBitmapFromMemory(pixels.width, pixels.height, GUID_WICPixelFormat32bppRGBA, pixels.width * 4,
              static_cast<UINT>(pixels.rgba.size()), pixels.rgba.data(), bitmap.put()), "The decoded image could not be prepared for resizing");
        winrt::com_ptr<IWICBitmapScaler> scaler;
        check(factory->CreateBitmapScaler(scaler.put()), "The image resize could not be created");
        check(scaler->Initialize(bitmap.get(), width, height, WICBitmapInterpolationModeFant), "The image could not be resized");
        Bytes output(static_cast<std::size_t>(width) * height * 4);
        check(scaler->CopyPixels(nullptr, width * 4, static_cast<UINT>(output.size()), output.data()), "The resized image could not be decoded completely");
        pixels.width = width; pixels.height = height; pixels.rgba = std::move(output);
    }
    return pixels;
}
Bytes encodePng(IWICImagingFactory* factory, Pixels& pixels) {
    winrt::com_ptr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()), "The PNG output stream could not be created");
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()), "The Windows PNG encoder is unavailable");
    check(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache), "The PNG encoder could not be initialized");
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(frame.put(), nullptr), "The PNG output frame could not be created");
    check(frame->Initialize(nullptr), "The PNG output frame could not be initialized");
    check(frame->SetSize(pixels.width, pixels.height), "The PNG output dimensions could not be set");
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
    check(frame->SetPixelFormat(&format), "The PNG output pixel format could not be set");
    winrt::com_ptr<IWICBitmap> bitmap;
    check(factory->CreateBitmapFromMemory(pixels.width, pixels.height, GUID_WICPixelFormat32bppRGBA, pixels.width * 4,
          static_cast<UINT>(pixels.rgba.size()), pixels.rgba.data(), bitmap.put()), "The PNG output pixels could not be prepared");
    winrt::com_ptr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(converter.put()), "The PNG output conversion could not be created");
    check(converter->Initialize(bitmap.get(), format, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom), "The PNG output pixels could not be converted");
    check(frame->WriteSource(converter.get(), nullptr), "The PNG output pixels could not be encoded");
    check(frame->Commit(), "The PNG output frame could not be completed");
    check(encoder->Commit(), "The PNG output could not be completed");
    STATSTG stats{}; check(stream->Stat(&stats, STATFLAG_NONAME), "The PNG output size could not be read");
    if (!stats.cbSize.QuadPart || stats.cbSize.QuadPart > assetLimit) throw std::runtime_error("The normalized background exceeds its size limit.");
    LARGE_INTEGER start{}; check(stream->Seek(start, STREAM_SEEK_SET, nullptr), "The PNG output could not be rewound");
    Bytes bytes(static_cast<std::size_t>(stats.cbSize.QuadPart)); ULONG count = 0;
    check(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &count), "The PNG output could not be read");
    if (count != bytes.size()) throw std::runtime_error("The PNG output was incomplete.");
    return bytes;
}
winrt::com_ptr<IWICImagingFactory> factory() {
    winrt::com_ptr<IWICImagingFactory> value;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(value.put())), "The Windows image decoder is unavailable");
    return value;
}
std::string metadata(const ImageInfo& info) {
    JsonObject value;
    value.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
    value.Insert(L"displayName", JsonValue::CreateStringValue(info.displayName));
    value.Insert(L"sourceWidth", JsonValue::CreateNumberValue(info.sourceWidth));
    value.Insert(L"sourceHeight", JsonValue::CreateNumberValue(info.sourceHeight));
    value.Insert(L"sourceBytes", JsonValue::CreateNumberValue(static_cast<double>(info.sourceBytes)));
    return utf8(value.Stringify().c_str());
}
void readMetadata(const fs::path& path, ImageInfo& info) {
    if (!fs::is_regular_file(path)) return;
    try {
        auto bytes = read(path, 8192);
        auto value = JsonObject::Parse(wide(std::string(bytes.begin(), bytes.end())));
        if (value.GetNamedNumber(L"schemaVersion") != 1) return;
        auto name = std::wstring(value.GetNamedString(L"displayName").c_str());
        if (name.empty() || name.size() > 256 || name.find_first_of(L"/\\") != std::wstring::npos ||
            std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; })) return;
        auto width = value.GetNamedNumber(L"sourceWidth"), height = value.GetNamedNumber(L"sourceHeight"), size = value.GetNamedNumber(L"sourceBytes");
        if (!std::isfinite(width) || !std::isfinite(height) || !std::isfinite(size) || width < 1 || height < 1 ||
            std::floor(width) != width || std::floor(height) != height || width * height > pixelLimit || size < 1 || size > sourceLimit || std::floor(size) != size) return;
        info.displayName = std::move(name); info.sourceWidth = static_cast<unsigned>(width); info.sourceHeight = static_cast<unsigned>(height); info.sourceBytes = static_cast<std::uint64_t>(size);
    } catch (const winrt::hresult_error&) { /* Metadata is optional and never substitutes for decoding. */ }
      catch (const std::runtime_error&) {}
}
}

static ImageInfo normalizeImage(const fs::path& inputRoot, const std::wstring& displayName, Bytes original) {
    Apartment apartment;
    try {
        const auto root = fs::canonical(inputRoot);
        auto imaging = factory();
        auto pixels = decode(imaging.get(), original, true);
        auto png = encodePng(imaging.get(), pixels);
        auto verified = decode(imaging.get(), png, false);
        if (verified.width != pixels.width || verified.height != pixels.height) throw std::runtime_error("The normalized image dimensions did not match.");
        const auto directory = assetsDirectory(root, true);
        const auto filename = sha256(png) + L".png";
        ImageInfo info;
        info.file = safe(root, directory / filename); info.assetPath = L"assets/" + filename;
        info.displayName = displayName; info.width = pixels.width; info.height = pixels.height;
        info.sourceWidth = pixels.sourceWidth; info.sourceHeight = pixels.sourceHeight; info.sourceBytes = original.size();
        // Write only after full source decoding and verification of the PNG round trip.
        const auto details = metadata(info);
        if (!fs::exists(info.file) || sha256(read(info.file, assetLimit)) != filename.substr(0, 64)) atomicWrite(root, info.file, png);
        atomicWrite(root, safe(root, fs::path(info.file.wstring() + L".meta.json")), Bytes(details.begin(), details.end()));
        return info;
    } catch (const winrt::hresult_error& error) {
        throw std::runtime_error("The background metadata could not be saved: " + utf8(error.message().c_str()));
    }
}

ImageInfo importImageAsset(const fs::path& inputRoot, const fs::path& source) {
    if (!source.is_absolute()) throw std::runtime_error("Choose an image using its absolute file path.");
    return normalizeImage(inputRoot, source.filename().wstring(), read(source, sourceLimit));
}

ImageInfo importPastedImage(const fs::path& root, std::vector<BYTE> bytes, bool dib) {
    if (bytes.empty() || bytes.size() > sourceLimit)
        throw std::runtime_error("Paste an image up to 20 MiB.");
    if (dib) {
        // CF_DIB is a packed bitmap without a file header. Only direct-color
        // formats with an unambiguous pixel offset are accepted.
        BITMAPINFOHEADER info{};
        if (bytes.size() < sizeof(info)) throw std::runtime_error("Incomplete bitmap header.");
        std::memcpy(&info, bytes.data(), sizeof(info));
        if ((info.biSize != sizeof(info) && info.biSize != sizeof(BITMAPV4HEADER) && info.biSize != sizeof(BITMAPV5HEADER)) ||
            info.biSize > bytes.size() || info.biWidth <= 0 || !info.biHeight || info.biPlanes != 1 ||
            (info.biBitCount != 24 && info.biBitCount != 32) || info.biClrUsed ||
            (info.biCompression != BI_RGB && info.biCompression != BI_BITFIELDS))
            throw std::runtime_error("Paste a 24- or 32-bit bitmap or copy the image as PNG.");
        const size_t offset = info.biSize + (info.biSize == sizeof(info) && info.biCompression == BI_BITFIELDS ? 12u : 0u);
        const auto height = static_cast<std::uint64_t>(std::abs(static_cast<std::int64_t>(info.biHeight)));
        const auto width = static_cast<std::uint64_t>(info.biWidth);
        const auto stride = ((width * info.biBitCount + 31) / 32) * 4;
        if (width * height > pixelLimit || offset > bytes.size() || stride * height > bytes.size() - offset)
            throw std::runtime_error("The pasted bitmap is too large or incomplete.");
        BITMAPFILEHEADER header{};
        header.bfType = 0x4d42;
        header.bfSize = static_cast<DWORD>(sizeof(header) + bytes.size());
        header.bfOffBits = static_cast<DWORD>(sizeof(header) + offset);
        bytes.insert(bytes.begin(), sizeof(header), 0);
        std::memcpy(bytes.data(), &header, sizeof(header));
    }
    return normalizeImage(root, L"Pasted image", std::move(bytes));
}

ImageInfo Model::pasteImage() const {
    const UINT png = RegisterClipboardFormatW(L"PNG");
    const UINT format = png && IsClipboardFormatAvailable(png) ? png : CF_DIB;
    Bytes bytes;
    {
        if (!OpenClipboard(nullptr)) throw std::runtime_error("The clipboard is busy. Try pasting again.");
        struct Close { ~Close() { CloseClipboard(); } } close;
        auto data = GetClipboardData(format);
        if (!data) throw std::runtime_error("Copy an image first, or drag the image file here.");
        const auto size = GlobalSize(data);
        if (!size || size > sourceLimit) throw std::runtime_error("Paste an image up to 20 MiB.");
        bytes.resize(size);
        const auto* source = static_cast<const BYTE*>(GlobalLock(data));
        if (!source) throw std::runtime_error("Windows could not read the copied image.");
        std::memcpy(bytes.data(), source, size);
        GlobalUnlock(data);
    }
    return importPastedImage(root_, std::move(bytes), format == CF_DIB);
}

ImageInfo inspectImageAsset(const fs::path& inputRoot, const std::wstring& asset) {
    Apartment apartment;
    try {
        if (asset.size() < 75 || asset.compare(0, 7, L"assets/") != 0) throw std::runtime_error("Choose a background imported into this workspace.");
        const auto filename = asset.substr(7);
        const auto dot = filename.find(L'.');
        if (dot != 64 || filename.find(L'.', dot + 1) != std::wstring::npos ||
            !std::all_of(filename.begin(), filename.begin() + 64, [](wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'); }))
            throw std::runtime_error("The saved background filename is invalid.");
        const auto extension = filename.substr(dot);
        if (extension != L".png" && extension != L".jpg" && extension != L".webp" && extension != L".bmp") throw std::runtime_error("The saved background format is unsupported.");
        const auto root = fs::canonical(inputRoot), directory = assetsDirectory(root, false);
        const auto path = safe(root, directory / filename);
        if (!inside(directory, path) || path.parent_path() != directory) throw std::runtime_error("The saved background leaves its asset folder.");
        auto bytes = read(path, assetLimit);
        if (sha256(bytes) != filename.substr(0, 64)) throw std::runtime_error("The saved background has changed or is damaged. Import it again.");
        auto imaging = factory(); auto pixels = decode(imaging.get(), bytes, false);
        ImageInfo info;
        info.file = path; info.assetPath = asset; info.displayName = L"Saved background";
        info.width = pixels.width; info.height = pixels.height;
        info.sourceWidth = pixels.sourceWidth; info.sourceHeight = pixels.sourceHeight; info.sourceBytes = bytes.size();
        readMetadata(extendedFilePath(safe(root, fs::path(path.wstring() + L".meta.json"))), info);
        return info;
    } catch (const winrt::hresult_error& error) {
        throw std::runtime_error("The saved background metadata could not be read: " + utf8(error.message().c_str()));
    }
}
}
