"""MediaHub TensorRT 超分助手（原型）
解码(ffmpeg) -> TensorRT FP16 (x4) -> rgb24(打包) 写到 stdout

用法:
  python trt_helper.py --input a.mp4 --model x4.onnx --start 0 --seconds 10 --stdout
  python trt_helper.py --input a.mp4 --model x4.onnx --start 0 --seconds 10 --out raw.bin
  python trt_helper.py --input a.mp4 --model x4.onnx --seconds 3 --png first.png   (只导一帧做肉眼校验)

要点:
  * 引擎把 Mul(255)/Clip(0,255)/Cast(uint8) 焊进 ONNX 尾巴，输出直接是 uint8 平面帧，
    省掉主机侧 44MB float 转换（13.4 ms/帧 @360p->1440p，RTX 5060）。
  * 输入按 8 对齐裁边，输出 4 倍。
  * ffmpeg 的 stderr 必须不接管道（否则 4KB 缓冲写满会死锁）。
"""
import argparse
import os
import sys
import time

PY = os.path.dirname(os.path.abspath(sys.executable))
SP = os.path.join(PY, r"Lib\site-packages")
for d in [os.path.join(SP, "tensorrt_libs"), os.path.join(SP, "nvidia", "cudnn", "bin"),
          os.path.join(SP, "nvidia", "cublas", "bin"), os.path.join(SP, "nvidia", "cuda_nvrtc", "bin")]:
    if os.path.isdir(d):
        os.add_dll_directory(d)

import numpy as np
import tensorrt as trt
from cuda.bindings import runtime as cc

FFMPEG = os.environ.get("MEDIAHUB_FFMPEG", r"D:\vs project\MediaHub\third_party\ffmpeg\ffmpeg.exe")
CACHE = os.path.join(os.environ.get("LOCALAPPDATA", os.environ.get("TEMP", ".")), "MediaHub", "engines")
SCALE = 4


def log(msg):
    sys.stderr.write(msg + "\n")
    sys.stderr.flush()


def make_u8_onnx(model, dst):
    """在 ONNX 末尾接 Mul/Clip/Cast(uint8)，输出即 0..255 的 uint8"""
    import onnx
    from onnx import helper, TensorProto
    m = onnx.load(model)
    out_name = m.graph.output[0].name
    m.graph.node.extend([
        helper.make_node("Mul", [out_name, "mh_scale"], [out_name + "_s"]),
        helper.make_node("Clip", [out_name + "_s", "mh_lo", "mh_hi"], [out_name + "_c"]),
        helper.make_node("Cast", [out_name + "_c"], [out_name + "_u8"], to=TensorProto.UINT8),
    ])
    m.graph.initializer.extend([
        helper.make_tensor("mh_scale", TensorProto.FLOAT, [], [255.0]),
        helper.make_tensor("mh_lo", TensorProto.FLOAT, [], [0.0]),
        helper.make_tensor("mh_hi", TensorProto.FLOAT, [], [255.0]),
    ])
    m.graph.output[0].name = out_name + "_u8"
    del m.graph.output[0].type.tensor_type.shape.dim[:]
    m.graph.output[0].type.tensor_type.elem_type = TensorProto.UINT8
    onnx.save(m, dst)


def get_engine(model, W, H):
    os.makedirs(CACHE, exist_ok=True)
    tag = os.path.splitext(os.path.basename(model))[0]
    eng_path = os.path.join(CACHE, f"{tag}_{W}x{H}_u8_fp16.engine")
    lg = trt.Logger(trt.Logger.ERROR)
    if os.path.exists(eng_path):
        return trt.Runtime(lg).deserialize_cuda_engine(open(eng_path, "rb").read())
    u8onnx = os.path.join(CACHE, f"{tag}_u8.onnx")
    if not os.path.exists(u8onnx):
        make_u8_onnx(model, u8onnx)
    t = time.time()
    b = trt.Builder(lg)
    net = b.create_network(1 << int(trt.NetworkDefinitionCreationFlag.EXPLICIT_BATCH))
    p = trt.OnnxParser(net, lg)
    if not p.parse(open(u8onnx, "rb").read()):
        log("ONNX 解析失败: " + str([str(p.get_error(i)) for i in range(p.num_errors)][:3]))
        sys.exit(2)
    cfg = b.create_builder_config()
    cfg.set_memory_pool_limit(trt.MemoryPoolType.WORKSPACE, 2 << 30)
    if b.platform_has_fast_fp16:
        cfg.set_flag(trt.BuilderFlag.FP16)
    inp = net.get_input(0)
    shp = [1, 3, H, W]
    inp.shape = shp
    prof = b.create_optimization_profile()
    prof.set_shape(inp.name, shp, shp, shp)
    cfg.add_optimization_profile(prof)
    data = bytes(b.build_serialized_network(net, cfg))
    open(eng_path, "wb").write(data)
    log(f"引擎构建 {time.time()-t:.1f}s  {len(data)/1e6:.1f}MB  -> {eng_path}")
    return trt.Runtime(lg).deserialize_cuda_engine(data)


def is_http(path):
    return path.lower().startswith(("http://", "https://"))


def http_args(referer, cookie):
    """在线源要带的请求头。B 站 CDN 只认 Referer，缺了直接 403；
    Cookie 决定能拿到 720P 还是 1080P+，也决定 m4s 分片能不能过。"""
    if not referer and not cookie:
        return []
    lines = []
    if referer:
        lines.append("Referer: " + referer)
    if cookie:
        lines.append("Cookie: " + cookie)
    args = ["-headers", "\r\n".join(lines) + "\r\n"]
    if referer:
        args += ["-referer", referer]
    args += ["-user_agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) MediaHub"]
    return args


def probe_size(path, referer="", cookie=""):
    fp = os.path.join(os.path.dirname(FFMPEG), "ffprobe.exe")
    cmd = [fp, "-v", "error"]
    if is_http(path):
        cmd += http_args(referer, cookie)
    cmd += ["-select_streams", "v:0", "-show_entries", "stream=width,height,r_frame_rate",
            "-of", "csv=p=0:s=,", path]
    out = __import__("subprocess").run(cmd, capture_output=True, text=True).stdout.strip()
    w, h, fps = (out.split(",") + ["30/1"])[:3]
    num, _, den = fps.partition("/")
    return int(w), int(h), (float(num) / float(den or 1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--input", required=True)
    ap.add_argument("--model", required=True)
    ap.add_argument("--start", type=float, default=0.0)
    ap.add_argument("--seconds", type=float, default=0.0, help="0=整段")
    ap.add_argument("--out")
    ap.add_argument("--stdout", action="store_true")
    ap.add_argument("--png", help="只导一帧 PNG 用来肉眼校验")
    ap.add_argument("--referer", default="", help="在线源防盗链用")
    ap.add_argument("--cookie", default="", help="在线源的登录态（决定能拿到多高的画质）")
    ap.add_argument("--out-height", type=int, default=0,
                    help="输出高度（0=保持 ×4）。与界面「输出」对齐，宽度按比例取 8 的倍数")
    a = ap.parse_args()

    W0, H0, fps = probe_size(a.input, a.referer, a.cookie)
    W, H = W0 // 8 * 8, H0 // 8 * 8
    ow, oh = W * SCALE, H * SCALE

    # 「输出」下拉：把 ×4 的结果再缩到用户要的高度，宽度按比例取 8 的倍数。
    # 和 Qt 侧算法必须一致（同样是 round(up_w*target/up_h/8)*8），否则 mpv 会按错误的
    # 行宽去切 rawvideo，画面会歪成斜的。
    final_w, final_h = ow, oh
    if a.out_height and a.out_height != oh:
        final_h = int(a.out_height)
        final_w = max(8, int(round(ow * final_h / oh / 8.0) * 8))

    log(f"源 {W0}x{H0} {fps:.2f}fps -> {W}x{H} -> TRT {ow}x{oh}"
        + (f" -> 输出 {final_w}x{final_h}" if (final_w, final_h) != (ow, oh) else ""))

    eng = get_engine(a.model, W, H)
    ctx = eng.create_execution_context()
    err, stream = cc.cudaStreamCreate()
    err, d_in = cc.cudaMalloc(3 * H * W * 4)
    err, d_out = cc.cudaMalloc(3 * oh * ow)
    ctx.set_tensor_address(eng.get_tensor_name(0), d_in)
    for j in range(1, eng.num_io_tensors):
        ctx.set_tensor_address(eng.get_tensor_name(j), d_out)

    cmd = [FFMPEG, "-nostdin", "-v", "error", "-ss", f"{a.start}"]
    if is_http(a.input):
        cmd += http_args(a.referer, a.cookie)
    cmd += ["-i", a.input]
    if a.seconds:
        cmd += ["-t", f"{a.seconds}"]
    cmd += ["-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
    dec = __import__("subprocess").Popen(cmd, stdout=__import__("subprocess").PIPE, stderr=None if a.png else __import__("subprocess").DEVNULL)

    def read_exact(n):
        buf = bytearray()
        while len(buf) < n:
            chunk = dec.stdout.read(n - len(buf))
            if not chunk:
                return None
            buf += chunk
        return bytes(buf)

    out = np.empty((SCALE * H, SCALE * W, 3), dtype=np.uint8)
    frame = np.empty((3, oh, ow), dtype=np.uint8)
    fsz = W * H * 3
    sink = None
    if a.stdout:
        sink = sys.stdout.buffer
    elif a.out:
        sink = open(a.out, "wb")

    n = 0
    t0 = time.time()
    while True:
        buf = read_exact(fsz)
        if buf is None:
            break
        src = np.frombuffer(buf, dtype=np.uint8).reshape(H, W, 3)
        plane = np.ascontiguousarray(src.transpose(2, 0, 1)).astype(np.float32) / 255.0
        cc.cudaMemcpyAsync(d_in, plane.ctypes.data, plane.nbytes, 1, stream)
        ctx.execute_async_v3(stream)
        cc.cudaStreamSynchronize(stream)
        cc.cudaMemcpyAsync(frame.ctypes.data, d_out, frame.nbytes, 2, stream)
        cc.cudaStreamSynchronize(stream)
        out[...] = frame.transpose(1, 2, 0)  # 平面->打包（memcpy 级别）
        if a.png:
            import cv2
            shot = out if (final_w, final_h) == (ow, oh) else cv2.resize(
                out, (final_w, final_h), interpolation=cv2.INTER_CUBIC)
            cv2.imwrite(a.png, shot[:, :, ::-1])
            log("已导出 PNG " + a.png)
            break
        if (final_w, final_h) == (ow, oh):
            sink.write(out.data)
        else:
            import cv2
            # 缩小用 INTER_AREA（不出锯齿），放大用 CUBIC。
            interp = cv2.INTER_AREA if final_h < oh else cv2.INTER_CUBIC
            sink.write(np.ascontiguousarray(
                cv2.resize(out, (final_w, final_h), interpolation=interp)).data)
        n += 1
        if n % 60 == 0:
            el = time.time() - t0
            log(f"  {n} 帧 {n/el:.1f}fps {el/n*1000:.1f}ms/帧")

    el = max(time.time() - t0, 1e-6)
    log(f"完成 {n} 帧 {n/el:.1f}fps {el/max(n,1)*1000:.1f}ms/帧")
    dec.wait()
    if a.out:
        sink.close()


if __name__ == "__main__":
    main()
