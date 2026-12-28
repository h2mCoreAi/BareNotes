#include "win/win_image.hpp"

#include <objbase.h>
#include <objidl.h>
#include <wincodec.h>

#ifndef BI_ALPHABITFIELDS
#define BI_ALPHABITFIELDS 6
#endif

#include <cstring>
#include <string>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace bn {
namespace {

template <typename T>
class ComPtr {
 public:
  ComPtr() = default;
  ~ComPtr() { reset(); }
  ComPtr(const ComPtr&) = delete;
  ComPtr& operator=(const ComPtr&) = delete;

  T** put() {
    reset();
    return &ptr_;
  }
  T* get() const { return ptr_; }
  T* operator->() const { return ptr_; }
  explicit operator bool() const { return ptr_ != nullptr; }

  void reset() {
    if (ptr_) {
      ptr_->Release();
      ptr_ = nullptr;
    }
  }

 private:
  T* ptr_ = nullptr;
};

bool ensure_com() {
  const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
}

IWICImagingFactory* factory() {
  static IWICImagingFactory* cached = nullptr;
  if (cached) {
    return cached;
  }
  if (!ensure_com()) {
    return nullptr;
  }
  IWICImagingFactory* created = nullptr;
  const HRESULT hr = CoCreateInstance(
      CLSID_WICImagingFactory,
      nullptr,
      CLSCTX_INPROC_SERVER,
      IID_PPV_ARGS(&created));
  if (FAILED(hr) || !created) {
    return nullptr;
  }
  cached = created;
  return cached;
}

std::wstring utf8_to_wide_path(std::string_view path) {
  if (path.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(size), L'\0');
  if (MultiByteToWideChar(
          CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), static_cast<int>(path.size()), wide.data(), size) !=
      size) {
    return {};
  }
  for (wchar_t& ch : wide) {
    if (ch == L'/') {
      ch = L'\\';
    }
  }
  return wide;
}

void scaled_size(int src_w, int src_h, int pixel_width, int& dst_w, int& dst_h) {
  dst_w = src_w > 0 ? src_w : 1;
  dst_h = src_h > 0 ? src_h : 1;
  if (pixel_width < 1) {
    pixel_width = 1;
  }
  if (dst_w != pixel_width) {
    dst_h = static_cast<int>((static_cast<long long>(dst_h) * pixel_width + dst_w / 2) / dst_w);
    if (dst_h < 1) {
      dst_h = 1;
    }
    dst_w = pixel_width;
  }
}

bool copy_bgra(IWICBitmapSource* source, ScaledBitmap& out) {
  UINT width = 0;
  UINT height = 0;
  if (!source || FAILED(source->GetSize(&width, &height)) || width == 0 || height == 0) {
    return false;
  }
  if (width > 32767 || height > 32767) {
    return false;
  }
  const UINT stride = width * 4;
  const UINT bytes = stride * height;
  out.width = static_cast<int>(width);
  out.height = static_cast<int>(height);
  out.bgra.assign(bytes, 0);
  return SUCCEEDED(source->CopyPixels(nullptr, stride, bytes, out.bgra.data()));
}

bool convert_to_bgra(IWICImagingFactory* wic, IWICBitmapSource* source, ScaledBitmap& out) {
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(wic->CreateFormatConverter(converter.put())) || !converter) {
    return false;
  }
  if (FAILED(converter->Initialize(
          source,
          GUID_WICPixelFormat32bppBGRA,
          WICBitmapDitherTypeNone,
          nullptr,
          0.0,
          WICBitmapPaletteTypeCustom))) {
    return false;
  }
  return copy_bgra(converter.get(), out);
}

bool decode_source_scaled(IWICBitmapSource* source, int pixel_width, ScaledBitmap& out) {
  IWICImagingFactory* wic = factory();
  if (!wic || !source) {
    return false;
  }
  UINT src_w = 0;
  UINT src_h = 0;
  if (FAILED(source->GetSize(&src_w, &src_h)) || src_w == 0 || src_h == 0) {
    return false;
  }
  int dst_w = 0;
  int dst_h = 0;
  scaled_size(static_cast<int>(src_w), static_cast<int>(src_h), pixel_width, dst_w, dst_h);

  if (dst_w != static_cast<int>(src_w) || dst_h != static_cast<int>(src_h)) {
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) || !scaler) {
      return false;
    }
    if (FAILED(scaler->Initialize(
            source, static_cast<UINT>(dst_w), static_cast<UINT>(dst_h), WICBitmapInterpolationModeFant))) {
      return false;
    }
    return convert_to_bgra(wic, scaler.get(), out);
  }
  return convert_to_bgra(wic, source, out);
}

bool stream_from_bytes(const std::uint8_t* data, std::size_t size, IStream** stream) {
  if (!data || size == 0 || !stream) {
    return false;
  }
  const HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, size);
  if (!mem) {
    return false;
  }
  void* locked = GlobalLock(mem);
  if (!locked) {
    GlobalFree(mem);
    return false;
  }
  std::memcpy(locked, data, size);
  GlobalUnlock(mem);
  if (FAILED(CreateStreamOnHGlobal(mem, TRUE, stream)) || !*stream) {
    GlobalFree(mem);
    return false;
  }
  return true;
}

int mask_shift(std::uint32_t mask) {
  int shift = 0;
  if (mask == 0) {
    return 0;
  }
  while ((mask & 1u) == 0) {
    mask >>= 1;
    ++shift;
  }
  return shift;
}

int mask_bits(std::uint32_t mask) {
  int bits = 0;
  while (mask) {
    bits += static_cast<int>(mask & 1u);
    mask >>= 1;
  }
  return bits;
}

std::uint8_t extract_channel(std::uint32_t pixel, std::uint32_t mask) {
  if (mask == 0) {
    return 0;
  }
  const int shift = mask_shift(mask);
  const int bits = mask_bits(mask);
  const std::uint32_t value = (pixel & mask) >> shift;
  if (bits >= 8) {
    return static_cast<std::uint8_t>(value >> (bits - 8));
  }
  const std::uint32_t maxv = (1u << bits) - 1u;
  return static_cast<std::uint8_t>((value * 255u) / maxv);
}

const std::uint8_t* dib_bits(const std::uint8_t* dib, std::size_t size, const BITMAPINFOHEADER& hdr, std::size_t& bits_off) {
  bits_off = hdr.biSize;
  if (hdr.biCompression == BI_BITFIELDS || hdr.biCompression == BI_ALPHABITFIELDS) {
    if (hdr.biSize == sizeof(BITMAPINFOHEADER)) {
      bits_off += 12;
    }
  }
  int palette = 0;
  if (hdr.biBitCount <= 8) {
    palette = hdr.biClrUsed ? static_cast<int>(hdr.biClrUsed) : (1 << hdr.biBitCount);
  } else if (hdr.biClrUsed) {
    palette = static_cast<int>(hdr.biClrUsed);
  }
  bits_off += static_cast<std::size_t>(palette) * sizeof(RGBQUAD);
  if (bits_off > size) {
    return nullptr;
  }
  return dib + bits_off;
}

}  // namespace

bool wic_read_image_size(std::string_view path, int& width, int& height) {
  width = 0;
  height = 0;
  IWICImagingFactory* wic = factory();
  const std::wstring wide = utf8_to_wide_path(path);
  if (!wic || wide.empty()) {
    return false;
  }
  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(wic->CreateDecoderFromFilename(
          wide.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
      !decoder) {
    return false;
  }
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, frame.put())) || !frame) {
    return false;
  }
  UINT w = 0;
  UINT h = 0;
  if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) {
    return false;
  }
  width = static_cast<int>(w);
  height = static_cast<int>(h);
  return true;
}

bool wic_decode_image_scaled(std::string_view path, int pixel_width, ScaledBitmap& out) {
  out = {};
  IWICImagingFactory* wic = factory();
  const std::wstring wide = utf8_to_wide_path(path);
  if (!wic || wide.empty()) {
    return false;
  }
  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(wic->CreateDecoderFromFilename(
          wide.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
      !decoder) {
    return false;
  }
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, frame.put())) || !frame) {
    return false;
  }
  return decode_source_scaled(frame.get(), pixel_width, out);
}

static bool png_stream_to_bytes(IStream* stream, std::vector<std::uint8_t>& out) {
  STATSTG stat{};
  if (!stream || FAILED(stream->Stat(&stat, STATFLAG_NONAME))) {
    return false;
  }
  const ULONG size = stat.cbSize.LowPart;
  if (size == 0) {
    return false;
  }
  LARGE_INTEGER zero{};
  if (FAILED(stream->Seek(zero, STREAM_SEEK_SET, nullptr))) {
    return false;
  }
  out.resize(size);
  ULONG read = 0;
  if (FAILED(stream->Read(out.data(), size, &read)) || read != size) {
    out.clear();
    return false;
  }
  return true;
}

bool wic_encode_png(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& out) {
  out.clear();
  IWICImagingFactory* wic = factory();
  if (!wic || bitmap.width <= 0 || bitmap.height <= 0) {
    return false;
  }
  const std::size_t expected =
      static_cast<std::size_t>(bitmap.width) * static_cast<std::size_t>(bitmap.height) * 4u;
  if (bitmap.bgra.size() < expected) {
    return false;
  }

  ComPtr<IStream> stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put())) || !stream) {
    return false;
  }
  ComPtr<IWICBitmapEncoder> encoder;
  if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) || !encoder) {
    return false;
  }
  if (FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache))) {
    return false;
  }
  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> props;
  if (FAILED(encoder->CreateNewFrame(frame.put(), props.put())) || !frame) {
    return false;
  }
  if (FAILED(frame->Initialize(props.get()))) {
    return false;
  }
  if (FAILED(frame->SetSize(static_cast<UINT>(bitmap.width), static_cast<UINT>(bitmap.height)))) {
    return false;
  }
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  if (FAILED(frame->SetPixelFormat(&format))) {
    return false;
  }
  const UINT stride = static_cast<UINT>(bitmap.width) * 4u;
  if (FAILED(frame->WritePixels(
          static_cast<UINT>(bitmap.height), stride, static_cast<UINT>(expected), const_cast<BYTE*>(bitmap.bgra.data())))) {
    return false;
  }
  if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
    return false;
  }
  return png_stream_to_bytes(stream.get(), out);
}

bool wic_encode_png_from_file(std::string_view path, std::vector<std::uint8_t>& out) {
  out.clear();
  IWICImagingFactory* wic = factory();
  const std::wstring wide = utf8_to_wide_path(path);
  if (!wic || wide.empty()) {
    return false;
  }

  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(wic->CreateDecoderFromFilename(
          wide.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put())) ||
      !decoder) {
    return false;
  }
  ComPtr<IWICBitmapFrameDecode> source;
  if (FAILED(decoder->GetFrame(0, source.put())) || !source) {
    return false;
  }
  UINT width = 0;
  UINT height = 0;
  if (FAILED(source->GetSize(&width, &height)) || width == 0 || height == 0) {
    return false;
  }

  ComPtr<IWICFormatConverter> converter;
  if (FAILED(wic->CreateFormatConverter(converter.put())) || !converter) {
    return false;
  }
  if (FAILED(converter->Initialize(
          source.get(),
          GUID_WICPixelFormat32bppBGRA,
          WICBitmapDitherTypeNone,
          nullptr,
          0.0,
          WICBitmapPaletteTypeCustom))) {
    return false;
  }

  ComPtr<IStream> stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put())) || !stream) {
    return false;
  }
  ComPtr<IWICBitmapEncoder> encoder;
  if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) || !encoder) {
    return false;
  }
  if (FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache))) {
    return false;
  }
  ComPtr<IWICBitmapFrameEncode> frame;
  ComPtr<IPropertyBag2> props;
  if (FAILED(encoder->CreateNewFrame(frame.put(), props.put())) || !frame) {
    return false;
  }
  if (FAILED(frame->Initialize(props.get()))) {
    return false;
  }
  if (FAILED(frame->SetSize(width, height))) {
    return false;
  }
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  if (FAILED(frame->SetPixelFormat(&format))) {
    return false;
  }
  if (FAILED(frame->WriteSource(converter.get(), nullptr))) {
    return false;
  }
  if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
    return false;
  }
  return png_stream_to_bytes(stream.get(), out);
}

bool wic_png_bytes_to_bgra(const std::uint8_t* data, std::size_t size, ScaledBitmap& out) {
  out = {};
  IWICImagingFactory* wic = factory();
  if (!wic) {
    return false;
  }
  ComPtr<IStream> stream;
  if (!stream_from_bytes(data, size, stream.put())) {
    return false;
  }
  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(wic->CreateDecoderFromStream(
          stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put())) ||
      !decoder) {
    return false;
  }
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, frame.put())) || !frame) {
    return false;
  }
  UINT w = 0;
  UINT h = 0;
  if (FAILED(frame->GetSize(&w, &h))) {
    return false;
  }
  return decode_source_scaled(frame.get(), static_cast<int>(w), out);
}

bool dib_to_bgra(const void* dib, std::size_t size, ScaledBitmap& out) {
  out = {};
  if (!dib || size < sizeof(BITMAPINFOHEADER)) {
    return false;
  }
  const auto* bytes = static_cast<const std::uint8_t*>(dib);
  BITMAPINFOHEADER hdr{};
  std::memcpy(&hdr, bytes, sizeof(hdr));
  if (hdr.biSize < sizeof(BITMAPINFOHEADER) || hdr.biSize > size || hdr.biPlanes != 1) {
    return false;
  }
  const int width = hdr.biWidth;
  const int height_raw = hdr.biHeight;
  if (width <= 0 || height_raw == 0) {
    return false;
  }
  const bool top_down = height_raw < 0;
  const int height = top_down ? -height_raw : height_raw;
  if (width > 32767 || height > 32767) {
    return false;
  }

  std::uint32_t mask_r = 0x00FF0000;
  std::uint32_t mask_g = 0x0000FF00;
  std::uint32_t mask_b = 0x000000FF;
  std::uint32_t mask_a = 0;
  if (hdr.biSize >= sizeof(BITMAPV4HEADER) && size >= sizeof(BITMAPV4HEADER)) {
    BITMAPV4HEADER v4{};
    std::memcpy(&v4, bytes, sizeof(v4));
    if (v4.bV4RedMask) {
      mask_r = v4.bV4RedMask;
      mask_g = v4.bV4GreenMask;
      mask_b = v4.bV4BlueMask;
      mask_a = v4.bV4AlphaMask;
    }
  }
  if (hdr.biCompression == BI_BITFIELDS || hdr.biCompression == BI_ALPHABITFIELDS) {
    if (hdr.biSize == sizeof(BITMAPINFOHEADER) && size >= sizeof(BITMAPINFOHEADER) + 12) {
      std::memcpy(&mask_r, bytes + hdr.biSize, 4);
      std::memcpy(&mask_g, bytes + hdr.biSize + 4, 4);
      std::memcpy(&mask_b, bytes + hdr.biSize + 8, 4);
      if (hdr.biCompression == BI_ALPHABITFIELDS && size >= sizeof(BITMAPINFOHEADER) + 16) {
        std::memcpy(&mask_a, bytes + hdr.biSize + 12, 4);
      }
    }
  }

  std::size_t bits_off = 0;
  const std::uint8_t* bits = dib_bits(bytes, size, hdr, bits_off);
  if (!bits) {
    return false;
  }
  const int bpp = hdr.biBitCount;
  if (bpp != 24 && bpp != 32 && bpp != 16 && bpp != 8 && bpp != 1 && bpp != 4) {
    return false;
  }
  const int stride = ((width * bpp + 31) / 32) * 4;
  const std::size_t need = bits_off + static_cast<std::size_t>(stride) * static_cast<std::size_t>(height);
  if (need > size && hdr.biSizeImage == 0) {
    return false;
  }

  const RGBQUAD* palette = nullptr;
  int palette_count = 0;
  if (bpp <= 8) {
    palette_count = hdr.biClrUsed ? static_cast<int>(hdr.biClrUsed) : (1 << bpp);
    std::size_t pal_off = hdr.biSize;
    if ((hdr.biCompression == BI_BITFIELDS || hdr.biCompression == BI_ALPHABITFIELDS) &&
        hdr.biSize == sizeof(BITMAPINFOHEADER)) {
      pal_off += 12;
    }
    palette = reinterpret_cast<const RGBQUAD*>(bytes + pal_off);
  }

  out.width = width;
  out.height = height;
  out.bgra.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 0);

  for (int y = 0; y < height; ++y) {
    const int src_y = top_down ? y : (height - 1 - y);
    const std::uint8_t* row = bits + static_cast<std::size_t>(src_y) * static_cast<std::size_t>(stride);
    std::uint8_t* dest = out.bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
    for (int x = 0; x < width; ++x) {
      std::uint8_t b = 0;
      std::uint8_t g = 0;
      std::uint8_t r = 0;
      std::uint8_t a = 255;
      if (bpp == 32) {
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, row + x * 4, 4);
        if (hdr.biCompression == BI_RGB && mask_a == 0) {
          b = static_cast<std::uint8_t>(pixel);
          g = static_cast<std::uint8_t>(pixel >> 8);
          r = static_cast<std::uint8_t>(pixel >> 16);
          a = 255;
        } else {
          b = extract_channel(pixel, mask_b);
          g = extract_channel(pixel, mask_g);
          r = extract_channel(pixel, mask_r);
          a = mask_a ? extract_channel(pixel, mask_a) : 255;
        }
      } else if (bpp == 24) {
        b = row[x * 3];
        g = row[x * 3 + 1];
        r = row[x * 3 + 2];
      } else if (bpp == 16) {
        std::uint16_t pixel = 0;
        std::memcpy(&pixel, row + x * 2, 2);
        if (hdr.biCompression == BI_BITFIELDS) {
          b = extract_channel(pixel, mask_b);
          g = extract_channel(pixel, mask_g);
          r = extract_channel(pixel, mask_r);
        } else {
          b = static_cast<std::uint8_t>((pixel & 0x1F) * 255 / 31);
          g = static_cast<std::uint8_t>(((pixel >> 5) & 0x1F) * 255 / 31);
          r = static_cast<std::uint8_t>(((pixel >> 10) & 0x1F) * 255 / 31);
        }
      } else {
        int index = 0;
        if (bpp == 8) {
          index = row[x];
        } else if (bpp == 4) {
          index = (x & 1) ? (row[x / 2] & 0x0F) : (row[x / 2] >> 4);
        } else {
          index = (row[x / 8] >> (7 - (x & 7))) & 1;
        }
        if (palette && index >= 0 && index < palette_count) {
          b = palette[index].rgbBlue;
          g = palette[index].rgbGreen;
          r = palette[index].rgbRed;
        }
      }
      dest[x * 4] = b;
      dest[x * 4 + 1] = g;
      dest[x * 4 + 2] = r;
      dest[x * 4 + 3] = a;
    }
  }
  return true;
}

bool hbitmap_to_bgra(HBITMAP bitmap, ScaledBitmap& out) {
  out = {};
  if (!bitmap) {
    return false;
  }
  BITMAP info{};
  if (GetObjectW(bitmap, sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight <= 0) {
    return false;
  }
  BITMAPINFOHEADER hdr{};
  hdr.biSize = sizeof(hdr);
  hdr.biWidth = info.bmWidth;
  hdr.biHeight = -info.bmHeight;
  hdr.biPlanes = 1;
  hdr.biBitCount = 32;
  hdr.biCompression = BI_RGB;
  const int stride = info.bmWidth * 4;
  std::vector<std::uint8_t> bits(static_cast<std::size_t>(stride) * static_cast<std::size_t>(info.bmHeight));
  HDC hdc = GetDC(nullptr);
  if (!hdc) {
    return false;
  }
  const int got = GetDIBits(
      hdc, bitmap, 0, static_cast<UINT>(info.bmHeight), bits.data(), reinterpret_cast<BITMAPINFO*>(&hdr), DIB_RGB_COLORS);
  ReleaseDC(nullptr, hdc);
  if (got == 0) {
    return false;
  }
  out.width = info.bmWidth;
  out.height = info.bmHeight;
  out.bgra.resize(bits.size());
  for (std::size_t i = 0; i < bits.size(); i += 4) {
    out.bgra[i] = bits[i];
    out.bgra[i + 1] = bits[i + 1];
    out.bgra[i + 2] = bits[i + 2];
    out.bgra[i + 3] = bits[i + 3] ? bits[i + 3] : 255;
  }
  return true;
}

bool bgra_to_dib(const ScaledBitmap& bitmap, std::vector<std::uint8_t>& dib) {
  dib.clear();
  if (bitmap.width <= 0 || bitmap.height <= 0) {
    return false;
  }
  const std::size_t pixels =
      static_cast<std::size_t>(bitmap.width) * static_cast<std::size_t>(bitmap.height) * 4u;
  if (bitmap.bgra.size() < pixels) {
    return false;
  }
  BITMAPINFOHEADER hdr{};
  hdr.biSize = sizeof(hdr);
  hdr.biWidth = bitmap.width;
  hdr.biHeight = bitmap.height;
  hdr.biPlanes = 1;
  hdr.biBitCount = 32;
  hdr.biCompression = BI_RGB;
  hdr.biSizeImage = static_cast<DWORD>(pixels);
  dib.resize(sizeof(hdr) + pixels);
  std::memcpy(dib.data(), &hdr, sizeof(hdr));
  const int stride = bitmap.width * 4;
  for (int y = 0; y < bitmap.height; ++y) {
    const int src_y = bitmap.height - 1 - y;
    std::memcpy(
        dib.data() + sizeof(hdr) + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
        bitmap.bgra.data() + static_cast<std::size_t>(src_y) * static_cast<std::size_t>(stride),
        static_cast<std::size_t>(stride));
  }
  return true;
}

bool path_looks_like_image(std::string_view path) {
  const auto dot = path.find_last_of('.');
  if (dot == std::string_view::npos || dot + 1 >= path.size()) {
    int w = 0;
    int h = 0;
    return wic_read_image_size(path, w, h);
  }
  std::string ext(path.substr(dot + 1));
  for (char& ch : ext) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "jpe" || ext == "jfif" || ext == "gif" ||
      ext == "bmp" || ext == "dib" || ext == "tif" || ext == "tiff" || ext == "ico" || ext == "wdp" ||
      ext == "hdp" || ext == "jxr" || ext == "webp" || ext == "heic" || ext == "heif") {
    return true;
  }
  int w = 0;
  int h = 0;
  return wic_read_image_size(path, w, h);
}

}  // namespace bn
