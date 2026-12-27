// AsrProbe —— 实时字幕原型：抓声音 → 流式识别 → 打印文本 + 延迟数据
//
//   AsrProbe.exe --model <dir>              抓默认扬声器环回，实时识别
//   AsrProbe.exe --model <dir> --wav a.wav  按实时速度喂 wav（离线验证）
//   AsrProbe.exe --model <dir> --secs 20    跑 20 秒自动退出
//
// 唯一的目的是量数据：单块解码耗时、音频/墙钟是否追平、定稿出字时刻。

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <ksmedia.h>
#include <propsys.h>
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audioclientactivationparams.h>
#include <objidl.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <algorithm>
#include <functional>

#include "c-api.h"

namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point g_start;
double g_audioSeconds = 0.0;
unsigned long long g_packets = 0;
unsigned long long g_silentPackets = 0;

double WallSeconds() {
  return std::chrono::duration<double>(Clock::now() - g_start).count();
}

double MsSince(Clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

// ------------------------------------------------------------ 重采样到 16k 单声道

class Resampler16k {
 public:
  void Prepare(int srcRate, int channels) {
    srcRate_ = srcRate > 0 ? srcRate : 16000;
    channels_ = channels > 0 ? channels : 1;
    pos_ = 0.0;
    pending_.clear();
  }

  std::vector<float> PushFloat(const float* src, int frames) {
    std::vector<float> mono;
    mono.reserve(size_t(frames));
    for (int i = 0; i < frames; ++i) {
      float acc = 0.f;
      for (int c = 0; c < channels_; ++c) acc += src[size_t(i) * channels_ + c];
      mono.push_back(acc / float(channels_));
    }
    return Resample(mono);
  }

  std::vector<float> PushShort(const int16_t* src, int frames) {
    std::vector<float> mono;
    mono.reserve(size_t(frames));
    for (int i = 0; i < frames; ++i) {
      float acc = 0.f;
      for (int c = 0; c < channels_; ++c)
        acc += float(src[size_t(i) * channels_ + c]) / 32768.f;
      mono.push_back(acc / float(channels_));
    }
    return Resample(mono);
  }

 private:
  std::vector<float> Resample(const std::vector<float>& in) {
    std::vector<float> out;
    if (in.empty()) return out;
    pending_.insert(pending_.end(), in.begin(), in.end());

    const double step = double(srcRate_) / 16000.0;
    while (pos_ + 2.0 < double(pending_.size())) {
      const size_t i = size_t(pos_);
      // 三点均值当低通，抑制 48k→16k 的混叠
      const float a = pending_[i > 0 ? i - 1 : i];
      const float b = pending_[i];
      const float c = pending_[i + 1];
      const float s = std::clamp((a + b + c) / 3.f, -1.f, 1.f);
      out.push_back(s);
      pos_ += step;
    }
    const size_t drop = size_t(pos_);
    if (drop > 0) {
      pending_.erase(pending_.begin(), pending_.begin() + std::min(drop, pending_.size()));
      pos_ -= double(drop);
    }
    return out;
  }

  int srcRate_ = 48000;
  int channels_ = 2;
  double pos_ = 0.0;
  std::vector<float> pending_;
};

// ------------------------------------------------------------ 流式识别

class Asr {
 public:
  bool Init(const std::string& dir, int threads) {
    SherpaOnnxOnlineRecognizerConfig cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.feat_config.sample_rate = 16000;
    cfg.feat_config.feature_dim = 80;

    std::string enc = dir + "/encoder.int8.onnx";
    std::string dec = dir + "/decoder.onnx";
    std::string joi = dir + "/joiner.int8.onnx";
    std::string tok = dir + "/tokens.txt";

    cfg.model_config.transducer.encoder = enc.c_str();
    cfg.model_config.transducer.decoder = dec.c_str();
    cfg.model_config.transducer.joiner = joi.c_str();
    cfg.model_config.tokens = tok.c_str();
    cfg.model_config.provider = "cpu";
    cfg.model_config.num_threads = threads;

    cfg.decoding_method = "greedy_search";
    cfg.max_active_paths = 4;
    cfg.enable_endpoint = 1;
    cfg.rule1_min_trailing_silence = 2.4f;
    cfg.rule2_min_trailing_silence = 1.0f;
    cfg.rule3_min_utterance_length = 20.0f;

    rec_ = SherpaOnnxCreateOnlineRecognizer(&cfg);
    if (!rec_) return false;
    stream_ = SherpaOnnxCreateOnlineStream(rec_);
    return stream_ != nullptr;
  }

  void Close() {
    if (stream_) SherpaOnnxDestroyOnlineStream(stream_);
    if (rec_) SherpaOnnxDestroyOnlineRecognizer(rec_);
    stream_ = nullptr;
    rec_ = nullptr;
  }

  void Feed(const std::vector<float>& samples, bool autoEndpoint = true) {
    if (samples.empty() || !stream_) return;
    const auto t0 = Clock::now();
    SherpaOnnxOnlineStreamAcceptWaveform(stream_, 16000, samples.data(),
                                         int32_t(samples.size()));
    g_audioSeconds += double(samples.size()) / 16000.0;

    const auto td = Clock::now();
    int decoded = 0;
    while (SherpaOnnxIsOnlineStreamReady(rec_, stream_)) {
      SherpaOnnxDecodeOnlineStream(rec_, stream_);
      if (++decoded > 500) break;
    }
    // 峰值按区间统计：正好压在静音块上也不会报 0（PrintStatus 之后清零）
    for (float v : samples) peak_ = std::max(peak_, std::fabs(v));
    if (decoded > 0) {
      const double ms = MsSince(td);
      decodeSum_ += ms;
      decodeMax_ = std::max(decodeMax_, ms);
      ++decodeCount_;
    }
    (void)t0;

    EmitPartial();
    if (autoEndpoint && SherpaOnnxOnlineStreamIsEndpoint(rec_, stream_)) {
      EmitFinal();
      SherpaOnnxOnlineStreamReset(rec_, stream_);
      last_.clear();
    }
  }

  // 给 --ass 模式用：喂完返回当前累计文本，断句由调用方自己决定
  std::string FeedText(const std::vector<float>& samples) {
    Feed(samples, false);
    return last_;
  }
  bool Endpoint() const {
    if (!rec_ || !stream_) return false;
    return SherpaOnnxOnlineStreamIsEndpoint(rec_, stream_) != 0;
  }
  void ResetStream() {
    if (rec_ && stream_) SherpaOnnxOnlineStreamReset(rec_, stream_);
    last_.clear();
  }

  void PrintStatus() {
    const double avg = decodeCount_ ? decodeSum_ / decodeCount_ : 0.0;
    std::printf("[状态] 音频 %.2fs / 墙钟 %.2fs / 解码 均%.1f 峰%.1f ms / 定稿 %d 句 / 峰值 %.3f / 包 %llu(静音 %llu)\n",
                g_audioSeconds, WallSeconds(), avg, decodeMax_, finals_, peak_, g_packets, g_silentPackets);
    std::fflush(stdout);
    peak_ = 0.f;   // 下一段重新统计
  }

  int finals() const { return finals_; }

 private:
  std::string Text() {
    const SherpaOnnxOnlineRecognizerResult* r =
        SherpaOnnxGetOnlineStreamResult(rec_, stream_);
    std::string t = (r && r->text) ? r->text : "";
    if (r) SherpaOnnxDestroyOnlineRecognizerResult(r);
    return t;
  }

  void EmitPartial() {
    std::string t = Text();
    if (t == last_) return;
    last_ = t;
    if (t.empty()) return;
    std::printf("[部分 %.2fs] %s\n", g_audioSeconds, t.c_str());
    std::fflush(stdout);
  }

  void EmitFinal() {
    std::string t = Text();
    if (t.empty()) return;
    ++finals_;
    const double avg = decodeCount_ ? decodeSum_ / decodeCount_ : 0.0;
    std::printf("[定稿 %.2fs] %s   {解码 均%.1f 峰%.1f ms}\n", g_audioSeconds, t.c_str(),
                avg, decodeMax_);
    std::fflush(stdout);
  }

  const SherpaOnnxOnlineRecognizer* rec_ = nullptr;
  const SherpaOnnxOnlineStream* stream_ = nullptr;
  std::string last_;
  int finals_ = 0;
  int decodeCount_ = 0;
  double decodeSum_ = 0.0;
  double decodeMax_ = 0.0;
  float peak_ = 0.f;
};

// ------------------------------------------------------------ WASAPI 环回采集

// 进程环回（Win10 20H1+）：只抓指定进程树的音频，不受系统其它声音干扰。
// 走 ActivateAudioInterfaceAsync + VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK，
// 激活是异步的，用一个小 COM 回调把结果搬进事件里。
class ActivateHandler : public IActivateAudioInterfaceCompletionHandler {
 public:
  ActivateHandler() { ev_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); }
  HANDLE event() const { return ev_; }
  IAudioClient* TakeClient() { IAudioClient* c = client_; client_ = nullptr; return c; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler) ||
        riid == __uuidof(IAgileObject)) {
      *ppv = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&ref_)); }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG r = ULONG(InterlockedDecrement(&ref_));
    if (r == 0) delete this;
    return r;
  }
  HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) override {
    HRESULT activateHr = E_FAIL;
    IUnknown* unk = nullptr;
    if (op) op->GetActivateResult(&activateHr, &unk);
    if (SUCCEEDED(activateHr) && unk)
      unk->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void**>(&client_));
    if (unk) unk->Release();
    hr_ = activateHr;
    SetEvent(ev_);
    return S_OK;
  }
  HRESULT result() const { return hr_; }

 private:
  ~ActivateHandler() { if (ev_) CloseHandle(ev_); }
  LONG ref_ = 1;
  HANDLE ev_ = nullptr;
  IAudioClient* client_ = nullptr;
  HRESULT hr_ = E_FAIL;
};

class LoopbackCapture {
 public:
  ~LoopbackCapture() { Close(); }

  static std::string ToUtf8(const wchar_t* w) {
    if (!w) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    s.resize(size_t(n - 1));
    return s;
  }

  static std::string NameOf(IMMDevice* dev) {
    std::string out;
    if (!dev) return out;
    IPropertyStore* store = nullptr;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &store)) && store) {
      PROPVARIANT v;
      PropVariantInit(&v);
      if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &v))) {
        if (v.vt == VT_LPWSTR && v.pwszVal) out = ToUtf8(v.pwszVal);
        else if (v.vt == VT_BSTR && v.bstrVal) out = ToUtf8(v.bstrVal);
      }
      PropVariantClear(&v);
      store->Release();
    }
    return out;
  }

  static std::string IdOf(IMMDevice* dev) {
    LPWSTR id = nullptr;
    std::string out;
    if (dev && SUCCEEDED(dev->GetId(&id)) && id) {
      out = ToUtf8(id);
      CoTaskMemFree(id);
    }
    return out;
  }

  // 列出所有活动的播放设备，编号给 --device 用。
  static void ListDevices() {
    IMMDeviceEnumerator* e = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&e))))
      return;
    IMMDeviceCollection* coll = nullptr;
    if (SUCCEEDED(e->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll)) && coll) {
      IMMDevice* def = nullptr;
      e->GetDefaultAudioEndpoint(eRender, eConsole, &def);
      const std::string defId = IdOf(def);
      UINT count = 0;
      coll->GetCount(&count);
      for (UINT i = 0; i < count; ++i) {
        IMMDevice* d = nullptr;
        if (FAILED(coll->Item(i, &d)) || !d) continue;
        const bool isDef = !defId.empty() && IdOf(d) == defId;
        // 音量/静音：环回抓不到声音时，先看这个
        BOOL mute = FALSE;
        float vol = -1.f;
        IAudioEndpointVolume* ev = nullptr;
        if (SUCCEEDED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(&ev))) &&
            ev) {
          ev->GetMute(&mute);
          ev->GetMasterVolumeLevelScalar(&vol);
          ev->Release();
        }
        std::printf("[%u] %s%s  音量 %.0f%%%s\n", i, NameOf(d).c_str(),
                    isDef ? "   <== 默认" : "", double(vol * 100.f), mute ? " [静音]" : "");
        d->Release();
      }
      if (def) def->Release();
      coll->Release();
    }
    e->Release();
    std::fflush(stdout);
  }

  // 测试用：把默认播放设备音量设成 pct%，并取消静音（pct=0 则静音）
  static void SetDefaultVolume(int pct) {
    IMMDeviceEnumerator* e = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&e))))
      return;
    IMMDevice* d = nullptr;
    if (SUCCEEDED(e->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && d) {
      IAudioEndpointVolume* ev = nullptr;
      if (SUCCEEDED(d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(&ev))) &&
          ev) {
        ev->SetMute(pct <= 0 ? TRUE : FALSE, nullptr);
        if (pct > 0) ev->SetMasterVolumeLevelScalar(float(pct) / 100.f, nullptr);
        ev->Release();
      }
      d->Release();
    }
    e->Release();
    std::printf("默认设备音量 -> %d%%\n", pct);
    std::fflush(stdout);
  }

  bool PickDevice(int index) {
    IMMDeviceCollection* coll = nullptr;
    if (FAILED(enum_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &coll))) return false;
    UINT count = 0;
    coll->GetCount(&count);
    bool ok = false;
    if (index >= 0 && UINT(index) < count) ok = SUCCEEDED(coll->Item(UINT(index), &dev_));
    coll->Release();
    return ok;
  }

  bool Open(int deviceIndex) {
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&enum_))))
      return false;
    if (deviceIndex < 0) {
      if (FAILED(enum_->GetDefaultAudioEndpoint(eRender, eConsole, &dev_))) return false;
    } else if (!PickDevice(deviceIndex)) {
      return false;
    }
    if (FAILED(dev_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void**>(&client_))))
      return false;
    if (FAILED(client_->GetMixFormat(&fmt_))) return false;

    std::printf("设备: %s\n", NameOf(dev_).c_str());
    {
      IPropertyStore* store = nullptr;
      if (SUCCEEDED(dev_->OpenPropertyStore(STGM_READ, &store)) && store) {
        store->Release();
      }
      std::printf("格式: %u Hz / %d ch / %d bit / tag=%u%s\n", fmt_->nSamplesPerSec,
                  int(fmt_->nChannels), int(fmt_->wBitsPerSample), fmt_->wFormatTag,
                  IsFloatFormat(fmt_) ? " (float)" : " (int)");
      std::fflush(stdout);
    }
    return StartCapture();
  }

  // 只抓指定进程（含它的子进程）发出来的声音。
  // 传自己的 PID 就是"只抓本 app"，系统里别的声音不会被识别进去。
  bool OpenProcess(unsigned long pid) {
    PROPVARIANT pv;
    PropVariantInit(&pv);
    AUDIOCLIENT_ACTIVATION_PARAMS params = {};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode =
        PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    ActivateHandler* handler = new ActivateHandler();
    IActivateAudioInterfaceAsyncOperation* op = nullptr;
    const HRESULT hr = ActivateAudioInterfaceAsync(
        VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &pv, handler, &op);
    if (op) op->Release();
    if (FAILED(hr)) {
      std::printf("进程环回不可用（0x%08X）：系统版本太旧或音频服务拒绝\n", unsigned(hr));
      handler->Release();
      std::fflush(stdout);
      return false;
    }
    const DWORD wait = WaitForSingleObject(handler->event(), 5000);
    client_ = handler->TakeClient();
    const HRESULT activateHr = handler->result();
    handler->Release();
    if (wait != WAIT_OBJECT_0 || !client_) {
      std::printf("进程环回激活失败（0x%08X）\n", unsigned(activateHr));
      std::fflush(stdout);
      return false;
    }

    if (FAILED(client_->GetMixFormat(&fmt_)) || !fmt_) {
      // 少数机器上虚拟设备不给混音格式，按 48k/双声道/32bit float 兜底
      auto* f = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
      if (!f) return false;
      ZeroMemory(f, sizeof(WAVEFORMATEXTENSIBLE));
      f->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
      f->Format.nChannels = 2;
      f->Format.nSamplesPerSec = 48000;
      f->Format.wBitsPerSample = 32;
      f->Format.nBlockAlign = WORD(f->Format.nChannels * f->Format.wBitsPerSample / 8);
      f->Format.nAvgBytesPerSec = f->Format.nSamplesPerSec * f->Format.nBlockAlign;
      f->Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
      f->Samples.wValidBitsPerSample = 32;
      f->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
      fmt_ = &f->Format;
    }
    std::printf("抓取: 进程环回 pid=%lu（只抓这个进程树）\n", pid);
    std::printf("格式: %u Hz / %d ch / %d bit / tag=%u%s\n", fmt_->nSamplesPerSec,
                int(fmt_->nChannels), int(fmt_->wBitsPerSample), fmt_->wFormatTag,
                IsFloatFormat(fmt_) ? " (float)" : " (int)");
    std::fflush(stdout);
    return StartCapture();
  }

  bool StartCapture() {
    isFloat_ = IsFloatFormat(fmt_);
    channels_ = fmt_->nChannels;
    rs_.Prepare(int(fmt_->nSamplesPerSec), int(fmt_->nChannels));

    // 轮询模式：环回 + 事件回调在共享混音下不太靠谱，直接每 10ms 问一次
    REFERENCE_TIME dur = 4 * 1000000;  // 400ms
    HRESULT hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                     dur, 0, fmt_, nullptr);
    if (FAILED(hr)) {
      // 进程环回的虚拟设备有时需要显式允许重采样/格式转换
      hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                               AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                   AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                               dur, 0, fmt_, nullptr);
    }
    if (FAILED(hr)) {
      std::printf("Initialize 失败 0x%08X\n", unsigned(hr));
      std::fflush(stdout);
      return false;
    }
    if (FAILED(client_->GetService(__uuidof(IAudioCaptureClient),
                                   reinterpret_cast<void**>(&cap_))))
      return false;
    if (FAILED(client_->Start())) return false;
    running_ = true;
    return true;
  }

  // 取一批数据（最多等 timeoutMs），转成 16k 单声道。
  bool Read(std::vector<float>& out, int timeoutMs) {
    if (!running_) return false;
    out.clear();
    const DWORD deadline = GetTickCount() + DWORD(timeoutMs);
    while (GetTickCount() < deadline) {
      UINT32 packet = 0;
      if (FAILED(cap_->GetNextPacketSize(&packet))) return false;
      if (packet == 0) {
        Sleep(5);
        continue;
      }
      break;
    }
    UINT32 packet = 0;
    if (FAILED(cap_->GetNextPacketSize(&packet))) return false;
    while (packet > 0) {
      BYTE* data = nullptr;
      UINT32 frames = 0;
      DWORD flags = 0;
      if (FAILED(cap_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return false;
      if (frames > 0) {
        ++packets_;
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT) { ++silentPackets_; }
        if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
          // 静音也要喂进去，保持时间轴连续
          const size_t muteSamples =
              size_t(double(frames) * 16000.0 / double(fmt_->nSamplesPerSec));
          out.insert(out.end(), muteSamples, 0.f);
        } else if (isFloat_) {
          auto v = rs_.PushFloat(reinterpret_cast<const float*>(data), int(frames));
          out.insert(out.end(), v.begin(), v.end());
        } else if (fmt_->wBitsPerSample == 16) {
          auto v = rs_.PushShort(reinterpret_cast<const int16_t*>(data), int(frames));
          out.insert(out.end(), v.begin(), v.end());
        }
      }
      cap_->ReleaseBuffer(frames);
      if (FAILED(cap_->GetNextPacketSize(&packet))) break;
    }
    return true;
  }

  unsigned long long packets() const { return packets_; }
  unsigned long long silentPackets() const { return silentPackets_; }

  void Close() {
    if (client_ && running_) client_->Stop();
    running_ = false;
    if (cap_) { cap_->Release(); cap_ = nullptr; }
    if (client_) { client_->Release(); client_ = nullptr; }
    if (fmt_) { CoTaskMemFree(fmt_); fmt_ = nullptr; }
    if (dev_) { dev_->Release(); dev_ = nullptr; }
    if (evt_) { CloseHandle(evt_); evt_ = nullptr; }
    if (enum_) { enum_->Release(); enum_ = nullptr; }
  }

 private:
  static bool IsFloatFormat(const WAVEFORMATEX* f) {
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
      const auto* e = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f);
      return IsEqualGUID(e->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
    }
    return false;
  }


  unsigned long long packets_ = 0;
  unsigned long long silentPackets_ = 0;
  bool running_ = false;
  bool isFloat_ = false;
  int channels_ = 2;
  IMMDeviceEnumerator* enum_ = nullptr;
  IMMDevice* dev_ = nullptr;
  IAudioClient* client_ = nullptr;
  IAudioCaptureClient* cap_ = nullptr;
  WAVEFORMATEX* fmt_ = nullptr;
  HANDLE evt_ = nullptr;
  Resampler16k rs_;
};

// ------------------------------------------------------------ WAV 读取

struct WavData {
  int rate = 0;
  int channels = 0;
  std::vector<float> samples;  // 交错
};

bool LoadWav(const wchar_t* path, WavData& out) {
  FILE* f = _wfopen(path, L"rb");
  if (!f) return false;
  struct Closer { FILE* f; ~Closer() { fclose(f); } } closer{f};

  char riff[12];
  if (fread(riff, 1, 12, f) != 12) return false;
  if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return false;

  int bits = 0, tag = 0;
  std::vector<char> dataBytes;
  while (true) {
    char hdr[8];
    if (fread(hdr, 1, 8, f) != 8) break;
    uint32_t size = 0;
    std::memcpy(&size, hdr + 4, 4);
    if (std::memcmp(hdr, "fmt ", 4) == 0) {
      std::vector<char> b(size);
      if (fread(b.data(), 1, size, f) != size) return false;
      uint16_t ch = 0, bt = 0;
      uint32_t rate = 0;
      std::memcpy(&tag, b.data(), 2);
      std::memcpy(&ch, b.data() + 2, 2);
      std::memcpy(&rate, b.data() + 4, 4);
      std::memcpy(&bt, b.data() + 14, 2);
      out.channels = int(ch);
      out.rate = int(rate);
      bits = int(bt);
    } else if (std::memcmp(hdr, "data", 4) == 0) {
      dataBytes.resize(size);
      if (fread(dataBytes.data(), 1, size, f) != size) return false;
    } else {
      fseek(f, long(size + (size & 1)), SEEK_CUR);
    }
  }
  if (out.rate <= 0 || out.channels <= 0 || dataBytes.empty()) return false;

  const bool isFloat = (tag == WAVE_FORMAT_IEEE_FLOAT) || (tag == 3);
  if (isFloat && bits == 32) {
    const size_t n = dataBytes.size() / 4;
    out.samples.resize(n);
    std::memcpy(out.samples.data(), dataBytes.data(), n * 4);
  } else if (bits == 16) {
    const size_t n = dataBytes.size() / 2;
    out.samples.resize(n);
    const int16_t* s = reinterpret_cast<const int16_t*>(dataBytes.data());
    for (size_t i = 0; i < n; ++i) out.samples[i] = float(s[i]) / 32768.f;
  } else {
    return false;
  }
  return true;
}

// ------------------------------------------------------------ main

// UTF-8 → 宽字符（_wfopen 用，避免中文路径按 ANSI 解析）
std::wstring Utf8ToWidePath(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
  return w;
}

// ------------------------------------------------------------ 标点模型

// sherpa-onnx 的 ct-transformer 标点模型（CT-Transformer，中英混排 vocab 272727）。
// 它只负责"给一整句没有标点的话补上，。？！"，不负责决定在哪断句——
// 离线标点必须拿到一句完整的话才能判，边界还是靠主循环的能量停顿来切。
class Punct {
 public:
  ~Punct() { Close(); }

  bool Init(const std::string& modelPath, int threads) {
    if (modelPath.empty()) return false;
    SherpaOnnxOfflinePunctuationConfig cfg;
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.model.ct_transformer = modelPath.c_str();
    cfg.model.num_threads = threads > 0 ? threads : 1;
    cfg.model.debug = 0;
    cfg.model.provider = "cpu";
    const auto t0 = Clock::now();
    handle_ = SherpaOnnxCreateOfflinePunctuation(&cfg);
    loadMs_ = MsSince(t0);
    return handle_ != nullptr;
  }

  void Close() {
    if (handle_) {
      SherpaOnnxDestroyOfflinePunctuation(handle_);
      handle_ = nullptr;
    }
  }

  bool ready() const { return handle_ != nullptr; }
  double loadMs() const { return loadMs_; }
  double lastMs() const { return lastMs_; }
  unsigned long long calls() const { return calls_; }
  double totalMs() const { return totalMs_; }

  // 加标点。一两个字（"好的""这"）没必要跑一次推理，直接原样返回。
  std::string Add(const std::string& text) {
    if (!handle_ || text.empty()) return text;
    size_t n = 0;
    for (unsigned char c : text) {
      if ((c & 0xC0) != 0x80) ++n;   // 数 UTF-8 字符
    }
    if (n < 4) return text;
    const auto t0 = Clock::now();
    const char* out = SherpaOfflinePunctuationAddPunct(handle_, text.c_str());
    lastMs_ = MsSince(t0);
    totalMs_ += lastMs_;
    ++calls_;
    std::string res = out ? std::string(out) : std::string();
    if (out) SherpaOfflinePunctuationFreeText(out);
    return res.empty() ? text : res;
  }

 private:
  const SherpaOnnxOfflinePunctuation* handle_ = nullptr;
  double loadMs_ = 0.0;
  double lastMs_ = 0.0;
  double totalMs_ = 0.0;
  unsigned long long calls_ = 0;
};

// ------------------------------------------------------------ 滚动 ASS

class AssWriter {
 public:
  void SetPath(const std::string& path) { path_ = path; }
  bool enabled() const { return !path_.empty(); }
  const std::string& lastCommittedUtf8() const { return lastCommitted_; }

  // 字幕样式：原来是写死的（微软雅黑 / 54 号 / 底部 60），设置页改了也用不上。
  // 现在由主程序按设置传进来，这里只负责写进 ASS 头。
  void SetStyle(const std::string& font, int size, int margin) {
    if (!font.empty()) font_ = font;
    if (size >= 12 && size <= 200) size_ = size;
    if (margin >= 0 && margin <= 600) margin_ = margin;
  }

  void SetDraft(const std::string& text) {
    if (text == draft_) return;
    draft_ = text;
    lastChange_ = NowMs();
  }
  // 定稿前先过一遍标点模型（没配模型时这个回调是空的，行为跟以前完全一样）。
  void SetPunctFn(std::function<std::string(const std::string&)> fn) {
    punctFn_ = std::move(fn);
  }
  void Commit(const std::string& tail = "。") {
    if (draft_.empty()) return;
    std::string sentence = draft_;
    bool fromModel = false;
    if (punctFn_) {
      const std::string punctuated = punctFn_(sentence);
      // 模型真的改了（加了标点）才算"这句的标点由模型说了算"；
      // 短句（"好的"）模型原样返回，仍按老逻辑补句号、仍可在长静音后升级句号。
      if (!punctuated.empty() && punctuated != sentence) {
        sentence = punctuated;
        fromModel = true;
      }
    }
    // 标点模型自己会在句尾给，。？！；它没给的（短句、纯语气词）再按老规矩补。
    lastCommitted_ = WithPunct(sentence, tail);
    punctFromModel_ = fromModel;
    draft_.clear();
    lastChange_ = 0.0;
    upgraded_ = false;
  }
  // 短停顿先当逗号；如果之后真的没下文了，再把它升级成句号。
  // 标点模型给过的句子不升级：那个逗号/句号是它按语义判的，别再猜。
  bool UpgradePunct() {
    if (upgraded_ || punctFromModel_ || lastCommitted_.empty()) return false;
    const std::string comma = "，";
    if (lastCommitted_.size() >= comma.size() &&
        lastCommitted_.compare(lastCommitted_.size() - comma.size(), comma.size(), comma) == 0) {
      lastCommitted_.replace(lastCommitted_.size() - comma.size(), comma.size(), "。");
      upgraded_ = true;
      return true;
    }
    return false;
  }
  // 有没有待提交的内容（主循环用来判断"现在能不能切句"）
  bool HasDraft() const { return !draft_.empty(); }
  // 丢草稿但保留上一句：静音段模型常蹦出"这""句"这种一两个字，
  // 提交它会变成一行碎片字幕，直接丢掉更干净。
  void DropDraft() {
    draft_.clear();
    lastChange_ = 0.0;
  }
  bool IsStale(double ms) const {
    return !draft_.empty() && lastChange_ > 0.0 && NowMs() - lastChange_ > ms;
  }
  void Clear() { draft_.clear(); lastCommitted_.clear(); lastChange_ = 0.0; punctFromModel_ = false; }
  // 立刻写一次，不管节流
  void Force() { lastWrite_ = -1e18; MaybeWrite(NowMs()); }

  void MaybeWrite(double now) {
    if (!enabled()) return;
    if (now - lastWrite_ < 150.0) return;
    lastWrite_ = now;
    // 屏幕上永远只留一句：正在说的那句优先，说完了才换成上一句的定稿。
    // 之前把"两句定稿 + 草稿"一起铺出来，三行各自居中，看起来是错位的，块状很难读。
    // 只有一个字的草稿不顶上来——静音时模型常蹦出单个幻觉字（"案""这"），
    // 显示它会把刚说完的完整句子顶掉，屏幕上就剩一个字。
    const std::string shown =
        (CharCount(draft_) >= 2 || lastCommitted_.empty()) ? draft_ : lastCommitted_;
    std::string text = Wrap(!shown.empty() ? shown : lastCommitted_);
    while (text.size() >= 2 && text.compare(text.size() - 2, 2, "\\N") == 0) text.resize(text.size() - 2);
    if (text.empty() || text == lastText_) return;
    lastText_ = text;

    char style[512];
    std::snprintf(style, sizeof(style),
                  "Style: LiveSub,%s,%d,&H00FFFFFF,&H00FFFFFF,&H00101010,&H80000000,"
                  "0,0,0,0,100,100,0,0,1,2.6,0,2,190,190,%d,1\n",
                  font_.c_str(), size_, margin_);

    std::string ass =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 1920\n"
        "PlayResY: 1080\n"
        "WrapStyle: 0\n"
        "ScaledBorderAndShadow: yes\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, "
        "BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, "
        "BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n";
    ass += style;
    ass +=
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,00:00:00.00,10:00:00.00,LiveSub,,0,0,0,," + text + "\n";

    FILE* f = _wfopen(Utf8ToWide(path_).c_str(), L"wb");
    if (!f) return;
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    fwrite(bom, 1, 3, f);
    fwrite(ass.data(), 1, ass.size(), f);
    fclose(f);
  }

 private:
  static double NowMs() {
    static const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  }
  static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
  }
  // 换行交给 libass：自己按 26 字硬切会把"识别"切成"识 / 别准不准"，
  // 用 WrapStyle 0 + 左右各 190 的 Margin，让它自己折成两行。
  static std::string Wrap(const std::string& utf8) { return utf8; }

  // 句末补个「。」：这个模型（zipformer-zh-int8）的词表里没有任何标点，
  // 不补的话屏幕上永远是一长串汉字，跟"没断句"看起来一样。
  static bool EndsWithPunct(const std::string& s) {
    if (s.empty()) return true;
    static const char* kTail[] = {"。", "，", "、", "？", "！", "；", "：", "…",
                                  ".", ",", "?", "!", ";", ":"};
    for (const char* t : kTail) {
      const size_t n = std::strlen(t);
      if (s.size() >= n && s.compare(s.size() - n, n, t) == 0) return true;
    }
    return false;
  }
  static std::string WithPunct(const std::string& s, const std::string& tail) {
    return EndsWithPunct(s) ? s : s + tail;
  }
  // 数 UTF-8 字符（不用 wstring，避免再踩编码坑）
  static size_t CharCount(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) {
      if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
  }

  std::string path_;
  std::string lastCommitted_;
  std::string draft_;
  std::string lastText_;
  std::function<std::string(const std::string&)> punctFn_;
  std::string font_ = "Microsoft YaHei";
  int size_ = 54;
  int margin_ = 60;
  double lastChange_ = 0.0;
  double lastWrite_ = 0.0;
  bool upgraded_ = false;
  bool punctFromModel_ = false;   // 当前这句的标点是标点模型给的 → 不再自动升级逗号
};

struct Options {
  std::string model = "D:\\vs project\\MediaHub\\models\\asr\\streaming-zipformer-zh-int8-2025-06-30";
  // 标点模型（sherpa-onnx ct-transformer）。空 = 不加标点，退回"静音断句 + 补句号"的老逻辑。
  std::string punct;
  std::wstring wav;
  int secs = 0;
  int threads = 0;
  int device = -1;
  int pid = 0;   // >0 走进程环回，只抓这个进程树
  bool list = false;
  int setvol = -1;
  std::string ass;
  // 字幕样式（设置页可改）
  std::string subFont = "Microsoft YaHei";
  int subSize = 54;
  int subMargin = 60;
  // 自检：只按给定样式写一次 ASS 就退出，用来核对"设置改了什么、文件里就是什么"，
  // 不需要真的抓声音识别。
  bool selftestAss = false;
  // 只测标点模型：把 --punct-text / --punct-file 里的句子逐句加标点打出来就退出，不碰麦克风。
  // 句子之间用 | 分隔；带中文的句子走 --punct-file（命令行参数在控制台里会被按 ANSI 转码）。
  std::string punctText;
  std::string punctFile;
};

Options ParseArgs(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&](const char* name) -> std::string {
      if (i + 1 >= argc) {
        std::printf("参数 %s 缺少值\n", name);
        return {};
      }
      return argv[++i];
    };
    if (a == "--model") {
      o.model = next("--model");
    } else if (a == "--subfont") {
      o.subFont = next("--subfont");
    } else if (a == "--subsize") {
      o.subSize = std::atoi(next("--subsize").c_str());
    } else if (a == "--submargin") {
      o.subMargin = std::atoi(next("--submargin").c_str());
    } else if (a == "--selftest-ass") {
      o.selftestAss = true;
    } else if (a == "--punct") {
      o.punct = next("--punct");
    } else if (a == "--punct-text") {
      o.punctText = next("--punct-text");
    } else if (a == "--punct-file") {
      o.punctFile = next("--punct-file");
    } else if (a == "--secs") {
      o.secs = std::atoi(next("--secs").c_str());
    } else if (a == "--threads") {
      o.threads = std::atoi(next("--threads").c_str());
    } else if (a == "--device") {
      o.device = std::atoi(next("--device").c_str());
    } else if (a == "--pid") {
      o.pid = std::atoi(next("--pid").c_str());
    } else if (a == "--list") {
      o.list = true;
    } else if (a == "--ass") {
      o.ass = next("--ass");
    } else if (a == "--setvol") {
      o.setvol = std::atoi(next("--setvol").c_str());
    } else if (a == "--wav") {
      std::string v = next("--wav");
      o.wav.assign(v.begin(), v.end());
    }
  }
  if (o.threads <= 0) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    o.threads = std::max(2, std::min(4, int(si.dwNumberOfProcessors) / 2));
  }
  return o;
}

}  // namespace

int main(int argc, char** argv) {
  SetConsoleOutputCP(CP_UTF8);
  setvbuf(stdout, nullptr, _IONBF, 0);
  HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const Options opt = ParseArgs(argc, argv);

  std::printf("模型: %s\n线程: %d\n", opt.model.c_str(), opt.threads);

  if (opt.list) {
    LoopbackCapture::ListDevices();
    return 0;
  }
  if (opt.setvol >= 0) {
    LoopbackCapture::SetDefaultVolume(opt.setvol);
    if (opt.secs <= 0 && opt.wav.empty()) return 0;
  }

  AssWriter ass;
  ass.SetStyle(opt.subFont, opt.subSize, opt.subMargin);
  if (!opt.ass.empty()) {
    ass.SetPath(opt.ass);
    std::printf("字幕文件: %s\n", opt.ass.c_str());
  }

  if (opt.selftestAss) {
    if (opt.ass.empty()) {
      std::printf("自检需要 --ass <路径>\n");
      return 2;
    }
    ass.SetDraft("实时字幕样式自检");
    ass.Force();
    std::printf("自检完成：%s（字体 %s / 字号 %d / 底部 %d）\n", opt.ass.c_str(),
                opt.subFont.c_str(), opt.subSize, opt.subMargin);
    return 0;
  }
  // 先落一版占位，调用方可以马上 sub-add
  ass.SetDraft("正在听取声音…");
  ass.Force();

  Asr asr;
  if (!asr.Init(opt.model, opt.threads)) {
    std::printf("识别器初始化失败（检查模型目录）\n");
    return 2;
  }

  // 标点模型：配了就挂上，没配（或加载失败）就退回"只补句号"的老行为。
  Punct punct;
  if (!opt.punct.empty()) {
    if (punct.Init(opt.punct, std::min(2, opt.threads))) {
      std::printf("标点模型: %s（加载 %.0f ms）\n", opt.punct.c_str(), punct.loadMs());
      ass.SetPunctFn([&punct](const std::string& s) { return punct.Add(s); });
    } else {
      std::printf("标点模型加载失败，退回只补句号：%s\n", opt.punct.c_str());
    }
  }

  // 只测标点：逐句跑一遍，打印耗时，不碰麦克风。
  if (!opt.punctText.empty() || !opt.punctFile.empty()) {
    if (!punct.ready()) {
      std::printf("没有可用的标点模型，先用 --punct 指定 model.onnx\n");
      return 2;
    }
    std::string all = opt.punctText;
    if (!opt.punctFile.empty()) {
      // 文件按 UTF-8 读，支持「一行一句」，也兼容用 | 分隔
      FILE* f = _wfopen(Utf8ToWidePath(opt.punctFile).c_str(), L"rb");
      if (!f) {
        std::printf("读不了 %s\n", opt.punctFile.c_str());
        return 3;
      }
      std::string raw;
      char buf[4096];
      size_t n = 0;
      while ((n = fread(buf, 1, sizeof(buf), f)) > 0) raw.append(buf, n);
      fclose(f);
      for (char& c : raw) {
        if (c == '\r' || c == '\n') c = '|';
      }
      if (!all.empty()) all += '|';
      all += raw;
    }
    size_t pos = 0;
    while (pos <= all.size()) {
      const size_t bar = all.find('|', pos);
      const std::string one =
          all.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
      if (!one.empty()) {
        const std::string out = punct.Add(one);
        std::printf("输入: %s\n输出: %s\n耗时: %.0f ms\n\n", one.c_str(), out.c_str(), punct.lastMs());
      }
      if (bar == std::string::npos) break;
      pos = bar + 1;
    }
    std::printf("共 %llu 句 / 平均 %.0f ms\n", punct.calls(),
                punct.calls() ? punct.totalMs() / double(punct.calls()) : 0.0);
    return 0;
  }

  g_start = Clock::now();

  if (!opt.wav.empty()) {
    WavData wav;
    if (!LoadWav(opt.wav.c_str(), wav)) {
      std::printf("读不了这个 wav\n");
      return 3;
    }
    std::printf("wav: %d Hz / %d ch / %.2f s\n", wav.rate, wav.channels,
                double(wav.samples.size()) / wav.channels / wav.rate);
    Resampler16k rs;
    rs.Prepare(wav.rate, wav.channels);
    const size_t blockFrames = size_t(wav.rate) * 100 / 1000;  // 100ms
    size_t pos = 0;
    const size_t total = wav.samples.size() / size_t(wav.channels);
    int lastStatus = 0;
    while (pos < total) {
      const size_t n = std::min(blockFrames, total - pos);
      auto pcm = rs.PushFloat(wav.samples.data() + pos * size_t(wav.channels), int(n));
      asr.Feed(pcm);
      pos += n;
      // 按音频时间轴走，模拟实时
      const double target = double(pos) / double(wav.rate);
      const double now = WallSeconds();
      if (target > now) std::this_thread::sleep_for(std::chrono::milliseconds(int((target - now) * 1000)));
      if (int(WallSeconds()) / 5 != lastStatus) {
        lastStatus = int(WallSeconds()) / 5;
        asr.PrintStatus();
      }
      if (opt.secs > 0 && WallSeconds() >= opt.secs) break;
    }
    asr.PrintStatus();
    asr.Close();
    return 0;
  }

  if (FAILED(hrCom)) {
    std::printf("COM 初始化失败\n");
    return 4;
  }
  LoopbackCapture cap;
  bool opened = false;
  if (opt.pid > 0) {
    opened = cap.OpenProcess(unsigned long(opt.pid));
    if (!opened) {
      // 老系统不支持进程环回就退回设备环回：功能还能用，只是会连别的声音一起识别
      std::printf("进程环回用不了，退回默认扬声器环回（会把系统其它声音也识别进去）\n");
      std::fflush(stdout);
      opened = cap.Open(opt.device);
    }
  } else {
    opened = cap.Open(opt.device);
  }
  if (!opened) {
    std::printf("打开环回失败\n");
    return 5;
  }
  std::printf("开始采集（Ctrl+C 结束）\n");

  int lastStatus = 0;
  double lastWrite = 0.0;
  std::vector<float> pcm;

  // ---- 自己判停顿 ----
  // 模型自带的端点检测（sherpa rule1/rule2）在这套 int8 zipformer 上判不出来：
  // 纯静音段它照样吐字（幻觉 token），尾静音计数永远被清零，所以 [状态] 里
  // 定稿一直是 0 句，字幕只能靠 20 秒的 rule3 强切——用户看到的就是"不会断句"。
  // 这里改成直接看波形能量：连续 0.45 秒低于阈值就当这句说完了。
  const float kQuietPeak = 0.02f;     // 约 -34 dBFS，正常人声峰值 0.2~0.8
  const double kQuietHold = 0.80;     // 停这么久才断句：0.45 会把句中换气切开（实测过）；
                                      // 0.8 是为了等模型把最后一个字吐出来（0.6 会吃掉尾字）
  const size_t kMaxChars = 40;        // 一句超过 40 字强制切，避免一行铺满屏
  const size_t kMinCommitChars = 3;   // 短于 3 字的碎片不提交（静音段的幻觉字）
  double quietSince = -1.0;
  int dbgCommits = 0;

  const auto countChars = [](const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) {
      if ((c & 0xC0) != 0x80) ++n;  // 数 UTF-8 起始字节
    }
    return n;
  };

  while (true) {
    if (!cap.Read(pcm, 200)) {
      if (opt.secs > 0 && WallSeconds() >= opt.secs) break;
      continue;
    }
    float pk = 0.f;
    for (float v : pcm) pk = std::max(pk, std::fabs(v));

    const std::string text = asr.FeedText(pcm);
    if (ass.enabled()) {
      ass.SetDraft(text);

      const double nowS = WallSeconds();
      if (pk < kQuietPeak) {
        if (quietSince < 0.0) quietSince = nowS;
      } else {
        quietSince = -1.0;
      }

      const bool quietLongEnough = quietSince >= 0.0 && (nowS - quietSince) >= kQuietHold;
      const bool tooLong = countChars(text) >= kMaxChars;
      const bool modelEndpoint = asr.Endpoint();
      const bool cut = modelEndpoint
                    || (quietLongEnough && ass.HasDraft())
                    || (tooLong && ass.HasDraft());

      if (cut) {
        const size_t n = countChars(text);
        const bool kept = n >= kMinCommitChars;
        // 短停顿（刚过 0.6s）先按逗号收尾；一直静下去再升级成句号。
        // 20 秒强切和"太长"也是逗号——话明显没说完。
        const bool shortPause = !modelEndpoint && !tooLong;
        if (kept) {
          ass.Commit(shortPause ? "，" : "。");
        } else {
          ass.DropDraft();
        }
        asr.ResetStream();
        quietSince = -1.0;
        if (kept) {
          ++dbgCommits;
          const std::string punctTag =
              punct.ready() ? ("[标点 " + std::to_string(int(punct.lastMs())) + "ms] ") : std::string();
          std::printf("[断句 %d] 音频 %.2fs（%s）%s%s\n", dbgCommits, g_audioSeconds,
                      tooLong ? "太长强切" : (modelEndpoint ? "模型端点" : "静音停顿"),
                      punctTag.c_str(), ass.lastCommittedUtf8().c_str());
          std::fflush(stdout);
        } else if (!text.empty()) {
          std::printf("[丢弃] 音频 %.2fs（%s）碎片：%s\n", g_audioSeconds,
                      tooLong ? "太长强切" : (modelEndpoint ? "模型端点" : "静音停顿"),
                      text.c_str());
          std::fflush(stdout);
        }
      } else if (ass.IsStale(900.0)) {
        ass.Commit("，");
        asr.ResetStream();
        quietSince = -1.0;
      }

      // 停够 1.4 秒还没有下文 → 把刚才那个逗号补成句号，一眼能看出这是一句结束。
      if (!ass.HasDraft() && quietSince >= 0.0 && (nowS - quietSince) >= 1.4 && ass.UpgradePunct()) {
        lastWrite = 0.0;   // 立刻重写 ASS，不等节流
      }

      const double now = WallSeconds() * 1000.0;
      if (now - lastWrite >= 250.0) {
        lastWrite = now;
        ass.MaybeWrite(now);
      }
    }
    if (int(WallSeconds()) / 5 != lastStatus) {
      lastStatus = int(WallSeconds()) / 5;
      asr.PrintStatus();
    }
    if (opt.secs > 0 && WallSeconds() >= opt.secs) break;
  }
  asr.PrintStatus();
  cap.Close();
  asr.Close();
  CoUninitialize();
  return 0;
}
